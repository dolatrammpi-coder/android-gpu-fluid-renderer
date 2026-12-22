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
            if(e.smooth)u=u*u*(3-2*u);
            q=glm::slerp(glm::quat(glm::radians(a.degrees)),glm::quat(glm::radians(b.degrees)),u);
            target=glm::mix(a.target,b.target,u);
        });
        q=glm::slerp(glm::quat(1,0,0,0),q,e.weight);
        auto& p=t.nodes[e.node].pose;
        if(p.hasMatrix)p.matrix*=glm::mat4_cast(q);
        else p.rotation=glm::normalize(p.rotation*q);
        changed=true;
        if(e.chain)targets.emplace_back(&e,target);
    }
    if(!changed)return;
    t.updateWorld();
    auto limit=[&](int index,glm::quat rotation) {
        const auto& bind=t.nodes[index].bindPose.rotation;
        for(const auto& e:cfg.jointEdits)if(e.model==model && e.node==index && e.name==t.nodes[index].name && e.limits) {
            const auto angles=glm::degrees(glm::eulerAngles(glm::inverse(bind)*rotation));
            return glm::normalize(bind*glm::quat(glm::radians(glm::clamp(angles,e.minimum,e.maximum))));
        }
        return glm::normalize(rotation);
    };
    // Constraints apply both to sampled clips and IK corrections. Matrix nodes
    // cannot be constrained as TRS without decomposing their authored matrix.
    for(int i:bones)if(!t.nodes[i].pose.hasMatrix)t.nodes[i].pose.rotation=limit(i,t.nodes[i].pose.rotation);
    t.updateWorld();
    auto rotate=[&](int i,glm::quat q) {
        auto& p=t.nodes[i].pose;
        if(p.hasMatrix)return;
        p.rotation=limit(i,p.rotation*q);t.updateWorld();
    };
    for(const auto& [edit,keyTarget]:targets) {
        auto& tip=t.nodes[edit->node];
        float weight=edit->weight;
        if(edit->lockUntil>edit->lockFrom) {
            if(seconds<edit->lockFrom || seconds>edit->lockUntil)continue;
            if(edit->fade>0)weight*=glm::smoothstep(0.f,edit->fade,seconds-edit->lockFrom)*
                glm::smoothstep(0.f,edit->fade,edit->lockUntil-seconds);
        }
        // A lock holds the static world target, independently of clip motion.
        const auto requested=edit->lockUntil>edit->lockFrom?edit->target:keyTarget;
        const auto target=glm::mix(glm::vec3(tip.world[3]),requested,weight);
        for(int pass=0;pass<16;++pass) {
            int joint=tip.parent;
            for(int depth=0;depth<edit->chain && bones.count(joint);++depth) {
                auto& bone=t.nodes[joint];
                const int current=joint;joint=bone.parent;
                if(std::fabs(glm::determinant(bone.world))<1e-12f)continue;
                const auto inv=glm::inverse(bone.world);
                const glm::vec3 a(inv*tip.world[3]),b(inv*glm::vec4(target,1));
                if(glm::length(a)>1e-6f && glm::length(b)>1e-6f)
                    rotate(current,between(glm::normalize(a),glm::normalize(b)));
            }
            // Two-bone pole correction rotates the limb plane about root-tip.
            const int mid=tip.parent,root=mid>=0?t.nodes[mid].parent:-1;
            if(edit->usePole && edit->chain==2 && bones.count(root) && std::fabs(glm::determinant(t.nodes[root].world))>1e-12f) {
                const auto& r=t.nodes[root];const auto inv=glm::inverse(r.world);
                const glm::vec3 axis=glm::vec3(inv*tip.world[3]);
                if(glm::length(axis)>1e-6f) {
                    const auto n=glm::normalize(axis);
                    auto a=glm::vec3(inv*t.nodes[mid].world[3]);a-=n*glm::dot(a,n);
                    auto b=glm::vec3(inv*glm::vec4(edit->pole,1));b-=n*glm::dot(b,n);
                    if(glm::length(a)>1e-6f && glm::length(b)>1e-6f)
                        rotate(root,glm::angleAxis(std::atan2(glm::dot(n,glm::cross(a,b)),glm::dot(a,b)),n));
                }
            }
        }
    }
}
}
