#pragma once
#include "ProjectConfig.h"
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace scenephysics {
struct StaticCollider {
    bool sphere = false;
    glm::vec3 center{0}, halfExtents{0.5f};
    float radius = .5f, restitution = .15f, friction = .5f;
};
inline StaticCollider manualCollider(const StaticColliderConfig& c) {
    return {c.shape == "sphere", c.center, c.halfExtents + c.padding,
            c.radius + c.padding, c.restitution, c.friction};
}
struct CapsuleProxy { glm::vec3 a, b; float radius; };
inline CapsuleProxy collisionProxy(const RigidBodyConfig& b, glm::vec3 position, const glm::quat& rotation) {
    const float radius = std::max(.001f, b.collisionRadius > 0 ? b.collisionRadius : b.radius);
    const auto arm = rotation * b.collisionAxis * (b.collisionShape == "capsule" ? b.collisionHalfLength : 0);
    return {position-arm, position+arm, radius};
}
inline glm::vec3 proxyExtent(const RigidBodyConfig& b, const glm::quat& rotation) {
    const auto p = collisionProxy(b,glm::vec3(0),rotation);
    return glm::abs(p.b) + p.radius;
}
struct StaticContact {
    float gap = 1e30f;
    glm::vec3 normal{0,1,0}, point{0}; // normal points out of the obstacle
};

inline StaticContact staticContact(const CapsuleProxy& p, const StaticCollider& c) {
    const auto d = p.b-p.a;
    const float dd = glm::dot(d,d);
    glm::vec3 onBody, onStatic;
    if (c.sphere) {
        const float t = dd > 1e-16f ? glm::clamp(glm::dot(c.center-p.a,d)/dd,0.f,1.f) : 0;
        onBody = p.a+d*t;
        const auto diff = onBody-c.center;
        const float length = glm::length(diff);
        auto normal = length > 1e-8f ? diff/length : glm::cross(d, std::fabs(d.y) < .9f*std::sqrt(dd) ? glm::vec3(0,1,0) : glm::vec3(1,0,0));
        normal = glm::length(normal) > 1e-8f ? glm::normalize(normal) : glm::vec3(0,1,0);
        return {length-c.radius-p.radius, normal, onBody-normal*p.radius};
    }
    const auto lower = c.center-c.halfExtents, upper = c.center+c.halfExtents;
    // Segment/AABB distance is piecewise quadratic. Split at slab crossings
    // and minimize each interval; do not approximate a long plank by its center.
    std::array<float,8> cuts{};
    int count = 2; cuts[0]=0; cuts[1]=1;
    for (int axis=0;axis<3;++axis) if (std::fabs(d[axis]) > 1e-12f) {
        for (float face : {lower[axis],upper[axis]}) {
            const float t=(face-p.a[axis])/d[axis];
            if(t>0 && t<1) cuts[count++]=t;
        }
    }
    std::sort(cuts.begin(),cuts.begin()+count);
    float best=1e30f, bestT=0;
    auto evaluate = [&](float t) {
        const auto a=p.a+d*t, b=glm::clamp(a,lower,upper);
        const float distance=glm::dot(a-b,a-b);
        if(distance<best || (distance==best && std::fabs(t-.5f)<std::fabs(bestT-.5f))) {
            best=distance;bestT=t;onBody=a;onStatic=b;
        }
    };
    for(int i=0;i+1<count;++i) {
        const float lo=cuts[i], hi=cuts[i+1], mid=(lo+hi)*.5f;
        float numerator=0, denominator=0;
        for(int axis=0;axis<3;++axis) {
            const float x=p.a[axis]+d[axis]*mid;
            if(x<lower[axis] || x>upper[axis]) {
                const float bound=x<lower[axis]?lower[axis]:upper[axis];
                numerator+=d[axis]*(p.a[axis]-bound);
                denominator+=d[axis]*d[axis];
            }
        }
        evaluate(lo); evaluate(hi); evaluate(mid);
        if(denominator>1e-16f) evaluate(glm::clamp(-numerator/denominator,lo,hi));
    }
    if(best>1e-16f) {
        const float length=std::sqrt(best);
        const auto normal=(onBody-onStatic)/length;
        return {length-p.radius,normal,onBody-normal*p.radius};
    }
    // Initial overlap / segment through a solid box: separate the whole proxy
    // through the closest face. This also keeps coincident contacts finite.
    StaticContact result;
    float depth=1e30f;
    for(int axis=0;axis<3;++axis) for(int sign : {-1,1}) {
        const float push=sign>0 ? upper[axis]-std::min(p.a[axis],p.b[axis])+p.radius
                               : std::max(p.a[axis],p.b[axis])-lower[axis]+p.radius;
        if(push<depth) {
            depth=push; result.normal=glm::vec3(0); result.normal[axis]=float(sign);
            const auto end=std::fabs(d[axis])<1e-8f ? (p.a+p.b)*.5f :
                ((sign>0 ? p.a[axis]<p.b[axis] : p.a[axis]>p.b[axis])?p.a:p.b);
            result.point=end-result.normal*p.radius;
        }
    }
    result.gap=-depth;return result;
}

inline bool collisionBroadphase(const CapsuleProxy& p, glm::vec3 delta, const StaticCollider& c) {
    const auto lo=glm::min(glm::min(p.a,p.b),glm::min(p.a+delta,p.b+delta))-p.radius-.002f;
    const auto hi=glm::max(glm::max(p.a,p.b),glm::max(p.a+delta,p.b+delta))+p.radius+.002f;
    const auto extent=c.sphere?glm::vec3(c.radius):c.halfExtents;
    return !glm::any(glm::lessThan(hi,c.center-extent)) && !glm::any(glm::greaterThan(lo,c.center+extent));
}

inline glm::vec3 inverseCollisionInertia(const RigidBodyConfig& body, const glm::quat& rotation, glm::vec3 v) {
    const float r=std::max(.001f,body.collisionRadius>0?body.collisionRadius:body.radius);
    const float half=body.collisionShape=="capsule"?body.collisionHalfLength:0;
    const float parallel=1/std::max(.0001f,.4f*r*r);
    const float perpendicular=1/std::max(.0001f,.4f*r*r+half*half/3);
    const auto axis=rotation*body.collisionAxis;
    return v*perpendicular+axis*glm::dot(v,axis)*(parallel-perpendicular);
}
// Strongest actual incoming contact in a tick; resting constraint impulses
// remain below the surface-spray threshold and cannot emit every frame.
struct StaticImpact {
    float speed = 0;
    glm::vec3 point{0}, normal{0}, velocity{0};
};
inline void staticImpulse(const RigidBodyConfig& body, const StaticCollider& obstacle,
                          const StaticContact& hit, glm::vec3 center, const glm::quat& rotation,
                          glm::vec3& velocity, glm::vec3& angular, StaticImpact* impact = nullptr) {
    const auto arm=hit.point-center;
    const auto contactVelocity=velocity+glm::cross(angular,arm);
    const float incoming=glm::dot(contactVelocity,hit.normal);
    if(incoming>=0) return;
    if(impact && -incoming > impact->speed)
        *impact = {-incoming, hit.point, hit.normal, contactVelocity};
    auto invI=[&](glm::vec3 v){return inverseCollisionInertia(body,rotation,v);};
    auto denominator=[&](glm::vec3 n){return 1+glm::dot(n,glm::cross(invI(glm::cross(arm,n)),arm));};
    auto apply=[&](glm::vec3 impulse){velocity+=impulse;angular+=invI(glm::cross(arm,impulse));};
    const float restitution=incoming<-.25f?std::min(glm::clamp(body.restitution,0.f,1.f),obstacle.restitution):0;
    const float impulse=-(1+restitution)*incoming/std::max(1.f,denominator(hit.normal));
    apply(hit.normal*impulse);
    const auto after=velocity+glm::cross(angular,arm);
    const auto tangent=after-hit.normal*glm::dot(after,hit.normal);
    const float speed=glm::length(tangent);
    if(speed>1e-8f) {
        const auto direction=tangent/speed;
        const float friction=std::sqrt(glm::clamp(body.friction,0.f,2.f)*obstacle.friction);
        apply(-direction*std::min(friction*impulse,speed/std::max(1.f,denominator(direction))));
    }
}

inline void separateStatics(const RigidBodyConfig& body, const glm::quat& rotation, glm::vec3& position,
                            glm::vec3& velocity, glm::vec3& angular, const std::vector<StaticCollider>& obstacles, StaticImpact* impact = nullptr) {
    for(int iteration=0;iteration<8;++iteration) {
        bool changed=false;
        for(const auto& obstacle:obstacles) {
            const auto proxy=collisionProxy(body,position,rotation);
            if(!collisionBroadphase(proxy,glm::vec3(0),obstacle)) continue;
            const auto hit=staticContact(proxy,obstacle);
            if(hit.gap>=.001f) continue;
            staticImpulse(body,obstacle,hit,position,rotation,velocity,angular,impact);
            position+=hit.normal*(.001f-hit.gap);changed=true;
        }
        if(!changed) break;
    }
}

inline void moveAgainstStatics(const RigidBodyConfig& body, const glm::quat& rotation,
                              glm::vec3& position, glm::vec3& velocity, glm::vec3& angular,
                              float dt, const std::vector<StaticCollider>& obstacles, StaticImpact* impact = nullptr) {
    if(obstacles.empty()) {position+=velocity*dt;return;}
    separateStatics(body,rotation,position,velocity,angular,obstacles,impact);
    float remaining=dt;
    for(int contact=0;contact<8 && remaining>1e-8f;++contact) {
        const auto delta=velocity*remaining;
        if(glm::length(delta)<1e-9f) break;
        const StaticCollider* first=nullptr;
        StaticContact firstHit;
        float earliest=1;
        for(const auto& obstacle:obstacles) {
            const auto proxy=collisionProxy(body,position,rotation);
            if(!collisionBroadphase(proxy,delta,obstacle)) continue;
            float t=0;
            for(int iteration=0;iteration<48;++iteration) {
                auto moved=proxy;moved.a+=delta*t;moved.b+=delta*t;
                const auto hit=staticContact(moved,obstacle);
                const float closing=-glm::dot(delta,hit.normal);
                if(hit.gap<=.00101f) {
                    if(closing<=1e-9f && hit.gap>=0) break;
                    if(t<=earliest) {earliest=t;first=&obstacle;firstHit=hit;}
                    break;
                }
                if(closing<=1e-9f) break;
                const float advance=(hit.gap-.001f)/closing;
                if(t+advance>earliest) break;
                t+=advance;
                if(iteration==47 && t<=earliest) {
                    earliest=t;first=&obstacle;firstHit=staticContact({proxy.a+delta*t,proxy.b+delta*t,proxy.radius},obstacle);
                }
            }
        }
        if(!first) {position+=delta;return;}
        position+=delta*earliest;
        staticImpulse(body,*first,firstHit,position,rotation,velocity,angular,impact);
        position+=firstHit.normal*std::max(0.f,.001f-firstHit.gap);
        remaining*=1-earliest;
    }
    // If the contact iteration budget is exhausted, discard the remaining
    // motion rather than advancing through a wall/corner.
}
} // namespace scenephysics
