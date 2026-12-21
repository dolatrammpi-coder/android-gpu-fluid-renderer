#pragma once

#include "ProjectConfig.h"
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace scenephysics {

// One clock per asset. Integral ticks prevent FPS-dependent fractional substeps;
// requesting the same time again must only reapply the cached physical pose.
struct PhysicsTicks {
    double first = 0;
    int count = 0;
    static constexpr double step = 1.0 / 120.0;
};
class AssetPhysicsClock {
public:
    PhysicsTicks advance(float seconds, float visibleFrom = 0) {
        if (!initialized_) {
            origin_ = visibleFrom;
            initialized_ = true;
        }
        // Account for the precision of the float scene timestamp, not frame rate.
        const double epsilon = 1e-7 + std::fabs(double(seconds)) * std::numeric_limits<float>::epsilon();
        const auto target = static_cast<long long>(std::floor((double(seconds) - origin_ + epsilon) / PhysicsTicks::step));
        const auto count = std::max(0LL, target - completed_);
        PhysicsTicks ticks{origin_ + (completed_ + 1) * PhysicsTicks::step, int(count)};
        completed_ += count;
        return ticks;
    }
private:
    bool initialized_ = false;
    double origin_ = 0;
    long long completed_ = 0;
};

struct WaterBodySample {
    bool wet = false;
    float level = 0;
    glm::vec3 velocity{0};
    glm::vec3 normal{0, 1, 0};
    float displacement = 0;
    glm::vec3 waveVelocity{0}; // orbital component, excluding the steady current
};

// Fit a local water plane across the actual horizontal body footprint.
// This treats waves from every direction equally and averages sub-body ripples.
template<class Sampler>
WaterBodySample sampleWaterFootprint(const RigidBodyConfig& body,glm::vec3 position,
    glm::quat rotation,float seconds,Sampler sample) {
    auto center=sample(position,seconds);
    if(!body.waveFollow || !center.wet)return center;
    glm::vec3 axis3=rotation*body.collisionAxis;
    glm::vec2 axis(axis3.x,axis3.z);
    if(glm::length(axis)<.1f)axis={1,0};else axis=glm::normalize(axis);
    const glm::vec2 across(-axis.y,axis.x);
    const float length=std::max(body.radius*.65f,body.collisionHalfLength);
    const float width=std::max(.04f,body.collisionRadius>0?body.collisionRadius:body.radius*.65f);
    const glm::vec2 arms[]={axis*length,across*width};
    float level=center.level*2, displacement=center.displacement*2,weight=2;
    auto velocity=center.velocity*2.f,orbital=center.waveVelocity*2.f;
    auto slope=-glm::vec2(center.normal.x,center.normal.z)/std::max(.35f,center.normal.y);
    for(auto arm:arms) {
        const glm::vec3 offset(arm.x,0,arm.y);
        const auto a=sample(position-offset,seconds),b=sample(position+offset,seconds);
        if(!a.wet || !b.wet)continue;
        level+=a.level+b.level;displacement+=a.displacement+b.displacement;
        velocity+=a.velocity+b.velocity;orbital+=a.waveVelocity+b.waveVelocity;weight+=2;
        slope+=arm*((.5f*(b.level-a.level)-glm::dot(slope,arm))/glm::dot(arm,arm));
    }
    center.level=level/weight;center.displacement=displacement/weight;
    center.velocity=velocity/weight;center.waveVelocity=orbital/weight;
    center.normal=glm::normalize(glm::vec3(-slope.x,1,-slope.y));
    return center;
}

// Exact submerged volume fraction of a sphere under a horizontal water plane.
inline float submergedSphereFraction(float centerY, float radius, float level) {
    const float u = std::clamp((level - centerY + radius) / radius, 0.0f, 2.0f);
    return u * u * (3.0f - u) * 0.25f;
}

inline void integrateWaterVelocity(const RigidBodyConfig& body, const WaterBodySample& water,
                                   float centerY, float dt, glm::vec3& velocity,
                                   glm::vec3& angularVelocity) {
    float submerged = 0;
    if (body.buoyancyEnabled && water.wet)
        submerged = submergedSphereFraction(centerY, body.radius, water.level);
    velocity.y += body.gravity * dt;
    if (submerged <= 0) return;
    // Archimedes: rho_water * V_submerged * |g| / (rho_body * V_sphere).
    velocity.y += std::fabs(body.gravity) * body.waterDensityKgM3 / body.densityKgM3 * submerged * dt;
    // The horizontal component of buoyant pressure follows the resolved
    // surface gradient. Bound it for under-resolved impact cells near a wall.
    const glm::vec2 grade=-glm::vec2(water.normal.x,water.normal.z)/std::max(water.normal.y,.35f);
    const auto force=-grade*(std::fabs(body.gravity)*submerged*.35f);
    const float limit=std::max(1.f,glm::length(force)/2.f);
    if(body.waveFollow) {
        velocity.x+=force.x/limit*dt;
        velocity.z+=force.y/limit*dt;
    }
    glm::vec3 relative = velocity - water.velocity;
    const float speed = glm::length(relative);
    if (speed > 1e-8f) {
        const float linear = body.waterLinearDrag * submerged;
        const float quadratic = 3.0f * body.waterDensityKgM3 * body.waterDragCoefficient * submerged /
                                (8.0f * body.densityKgM3 * body.radius);
        // Analytic drag decay never reverses velocity or adds energy, even at
        // high entry speeds / drag coefficients. Apply to water-relative velocity.
        const float decay = std::exp(-linear * dt);
        const float integral = linear > 1e-6f ? -std::expm1(-linear * dt) / linear : dt;
        relative *= decay / (1.0f + quadratic * speed * integral);
        velocity = water.velocity + relative;
    }
    angularVelocity *= std::exp(-body.waterAngularDrag * submerged * dt);
}

// Approximate restoring torque for a floating body. Preserve its authored rest
// pose/yaw and damp tilt velocity; a fully submerged object is not surface-aligned.
inline void integrateWaveTilt(const RigidBodyConfig& body, const WaterBodySample& water,
                              float centerY, float dt, const glm::quat& rotation,
                              const glm::quat& restRotation, glm::vec3& angularVelocity) {
    if (!body.buoyancyEnabled || !body.waveFollow || !water.wet || body.waveTiltStrength <= 0) return;
    const float f = submergedSphereFraction(centerY, body.radius, water.level);
    const float response = 4 * f * (1 - f);
    if (response <= 0) return;
    const glm::vec3 up = (rotation * glm::inverse(restRotation)) * glm::vec3(0, 1, 0);
    const float stiffness = std::min(80.0f, std::fabs(body.gravity) / std::max(body.radius, 0.05f) * body.waveTiltStrength);
    angularVelocity += glm::cross(up, water.normal) * (stiffness * response * dt);
    const glm::vec3 tiltVelocity = angularVelocity - water.normal * glm::dot(angularVelocity, water.normal);
    const float damping = 1 - std::exp(-1.7f * std::sqrt(stiffness * response) * dt);
    angularVelocity -= tiltVelocity * damping;
}

} // namespace scenephysics
