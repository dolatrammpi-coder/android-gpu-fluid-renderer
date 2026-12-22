#pragma once
#include <set>
#include "ProjectConfig.h"
#include "GltfRuntime.h"

namespace studio {
template<class T,class F> void sample(const std::vector<T>& keys,float time,F apply) {
    if(keys.empty())return;
    auto it=std::upper_bound(keys.begin(),keys.end(),time,[](float t,const T& k){return t<k.time;});
    if(it==keys.begin())apply(*it,*it,0.f);
    else if(it==keys.end())apply(keys.back(),keys.back(),0.f);
    else apply(*(it-1),*it,(time-(it-1)->time)/(it->time-(it-1)->time));
}
inline glm::vec3 safeDir(glm::vec3 v,glm::vec3 fallback) {
    return glm::length(v)>1e-6f?glm::normalize(v):fallback;
}
inline glm::quat between(glm::vec3 a,glm::vec3 b) {
    const float d=glm::clamp(glm::dot(a,b),-1.f,1.f);
    if(d<-.99999f) {
        const auto axis=glm::cross(a,std::fabs(a.y)<.9f?glm::vec3(0,1,0):glm::vec3(1,0,0));
        return glm::angleAxis(glm::radians(180.f),glm::normalize(axis));
    }
    return glm::normalize(glm::quat(1+d,glm::cross(a,b)));
}
inline LightKey light(const std::vector<LightKey>& keys,float time) {
    LightKey out;
    sample(keys,time,[&](const auto& a,const auto& b,float u){
        out.color=glm::mix(a.color,b.color,u);out.intensity=glm::mix(a.intensity,b.intensity,u);
        out.exposure=glm::mix(a.exposure,b.exposure,u);out.position=glm::mix(a.position,b.position,u);
        out.range=glm::mix(a.range,b.range,u);out.cone=glm::mix(a.cone,b.cone,u);
        out.direction=glm::slerp(glm::quat(1,0,0,0),between(a.direction,b.direction),u)*a.direction;
    });
    return out;
}
inline std::set<int> joints(const gltfruntime::SceneAnimation& t) {
    std::set<int> result;
    for(const auto& skin:t.skins)result.insert(skin.joints.begin(),skin.joints.end());
    return result;
}
// Add local offsets after sampling the clip. A fresh sample always restores
// bind/animation data, including when scrubbing backwards or replaying physics.
inline void pose(const ProjectConfig& cfg,int model,gltfruntime::SceneAnimation& t,float seconds) {
    if(cfg.jointEdits.empty())return;
    const auto bones=joints(t);
    std::vector<std::pair<const JointEdit*,glm::vec3>> targets;
    bool changed=false;
    for(const auto& e:cfg.jointEdits) {
        if(e.model!=model || !bones.count(e.node) || t.nodes[e.node].name!=e.name)continue;
        auto q=glm::quat(glm::radians(e.degrees));auto target=e.target;
        sample(e.keys,seconds,[&](const auto& a,const auto& b,float u){
            q=glm::slerp(glm::quat(glm::radians(a.degrees)),glm::quat(glm::radians(b.degrees)),u);
            target=glm::mix(a.target,b.target,u);
        });
        auto& p=t.nodes[e.node].pose;
        if(p.hasMatrix)p.matrix*=glm::mat4_cast(q);
        else p.rotation=glm::normalize(p.rotation*q);
        changed=true;
        if(e.chain)targets.emplace_back(&e,target);
    }
    if(!changed)return;
    t.updateWorld();
    // Bounded CCD in joint-local coordinates. Stop at a non-joint ancestor
    // instead of turning the imported scene root. Only propagate down the limb.
    std::vector<int> stack;
    for(const auto& [edit,target]:targets) {
        const auto& tip=t.nodes[edit->node];
        for(int pass=0;pass<12;++pass) {
            if(glm::distance(target,glm::vec3(tip.world[3]))<.0001f)break;
            int joint=tip.parent;
            for(int depth=0;depth<edit->chain && bones.count(joint);++depth) {
                auto& bone=t.nodes[joint];joint=bone.parent;
                if(std::fabs(glm::determinant(bone.world))<1e-12f)continue;
                const auto inv=glm::inverse(bone.world);
                const glm::vec3 a(inv*tip.world[3]),b(inv*glm::vec4(target,1));
                if(glm::length(a)<1e-6f || glm::length(b)<1e-6f)continue;
                const auto delta=bone.world*glm::mat4_cast(between(glm::normalize(a),glm::normalize(b)))*inv;
                bone.world=delta*bone.world;
                stack.assign(bone.children.begin(),bone.children.end());
                while(!stack.empty()) {
                    auto& child=t.nodes[stack.back()];stack.pop_back();
                    child.world=delta*child.world;
                    stack.insert(stack.end(),child.children.begin(),child.children.end());
                }
            }
        }
    }
}
}
