#pragma once
#include "ProjectConfig.h"
#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <algorithm>

namespace editorphysics {
inline bool matches(const ProjectConfig& cfg,size_t index,const std::string& key,const std::string& id) {
    // Legacy node-name bodies also run in standalone timelines without a model catalog.
    // Only explicit bindings require a catalog entry and must fail closed.
    if(key.empty() && id.empty())return true;
    if(index>=cfg.models.size())return false;
    const auto& m=cfg.models[index];
    if(!key.empty())return key=="source:"+std::to_string(m.editorSourceIndex<0?int(index):m.editorSourceIndex) || (!m.editorCopyId.empty() && key=="copy:"+m.editorCopyId);
    return id.empty() || id==m.id || (cfg.editorPhysicsLinked && id==m.editorSourceId);
}
inline bool finite(const glm::vec3& v) {return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);}
inline bool finite(const glm::mat4& m) {for(int c=0;c<4;c++)for(int r=0;r<4;r++)if(!std::isfinite(m[c][r]))return false;return true;}
// Gershgorin bound on A^T A: exact for rotation*axis-scale; conservative for shear.
inline float stretch(const glm::mat3& a) {
    const auto g=glm::transpose(a)*a;float maximum=0;
    for(int r=0;r<3;r++){float sum=0;for(int c=0;c<3;c++)sum+=std::fabs(g[c][r]);maximum=std::max(maximum,sum);}
    return std::sqrt(std::max(0.f,maximum));
}
inline bool pose(const glm::mat4& m,glm::quat& rotation) {
    if(!finite(m))return false;
    glm::mat3 r(m);for(int c=0;c<3;c++){const float n=glm::length(r[c]);if(n<1e-7f)return false;r[c]/=n;}
    if(glm::determinant(r)<0 || std::fabs(glm::dot(r[0],r[1]))>1e-4f || std::fabs(glm::dot(r[0],r[2]))>1e-4f || std::fabs(glm::dot(r[1],r[2]))>1e-4f)return false;
    rotation=glm::normalize(glm::quat_cast(r));return true;
}
inline bool body(RigidBodyConfig& b,const glm::mat4& base,const glm::mat4& edited) {
    if(!finite(base) || std::fabs(glm::determinant(base))<1e-12f)return false;
    const auto delta=edited*glm::inverse(base);const glm::mat3 linear(delta);
    glm::quat oldRotation,newRotation;if(!pose(base,oldRotation) || !pose(edited,newRotation))return false;
    const float scale=stretch(linear);if(!std::isfinite(scale) || scale<1e-7f)return false;
    b.radius*=scale;if(b.collisionRadius>0)b.collisionRadius*=scale;
    const auto arm=linear*(oldRotation*b.collisionAxis);const float length=glm::length(arm);
    if(length<1e-7f)return false;
    b.collisionAxis=glm::normalize(glm::inverse(newRotation)*(arm/length));b.collisionHalfLength*=length;
    if(b.editorLinkMotion){b.initialVelocity=linear*b.initialVelocity;b.angularVelocity=newRotation*glm::inverse(oldRotation)*b.angularVelocity;}
    if(b.editorLinkEnvironment) {
        // An axis-aligned floor cannot represent a tilted plane.
        if(std::fabs(linear[0].y)+std::fabs(linear[2].y)>1e-5f || linear[1].y<=0)return false;
        b.floorY=(delta*glm::vec4(0,b.floorY,0,1)).y;
        if(b.hasContainer) {
            auto lo=glm::vec3(1e30f),hi=glm::vec3(-1e30f);
            for(int c=0;c<8;c++){const auto p=glm::vec3(delta*glm::vec4(c&1?b.containerMax.x:b.containerMin.x,c&2?b.containerMax.y:b.containerMin.y,c&4?b.containerMax.z:b.containerMin.z,1));lo=glm::min(lo,p);hi=glm::max(hi,p);}
            b.containerMin=lo;b.containerMax=hi;
        }
    }
    if(!finite(glm::vec3(edited[3])) || glm::any(glm::greaterThan(glm::abs(glm::vec3(edited[3])),glm::vec3(1e6f))) ||
       !finite(b.initialVelocity) || !finite(b.angularVelocity) || !std::isfinite(b.floorY) || std::fabs(b.floorY)>1e6f)return false;
    if(b.hasContainer && (!finite(b.containerMin) || !finite(b.containerMax) || glm::any(glm::lessThanEqual(b.containerMax,b.containerMin)) ||
       glm::any(glm::greaterThan(glm::abs(b.containerMin),glm::vec3(1e6f))) || glm::any(glm::greaterThan(glm::abs(b.containerMax),glm::vec3(1e6f)))))return false;
    if((b.collisionRadius>0?b.collisionRadius:b.radius)<.001f)return false; // Solver minimum: reject instead of silently inflating.
    return std::isfinite(b.radius) && b.radius>0 && b.radius<=1e6f && std::isfinite(b.collisionRadius) && b.collisionRadius<=1e6f && std::isfinite(b.collisionHalfLength) && b.collisionHalfLength<=1e6f;
}
}
