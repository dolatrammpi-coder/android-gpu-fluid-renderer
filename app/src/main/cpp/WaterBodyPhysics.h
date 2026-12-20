#pragma once

#include "ProjectConfig.h"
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
};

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

} // namespace scenephysics
