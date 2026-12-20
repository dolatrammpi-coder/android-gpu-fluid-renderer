#pragma once
#include "StaticCollision.h"
#include "WaterBodyPhysics.h"
#include <cstdint>

namespace scenephysics {
enum class WaterDisturbanceKind { Wake, Collision, Entry };
struct WaterDisturbance {
    uint64_t body = 0;
    WaterDisturbanceKind kind = WaterDisturbanceKind::Wake;
    glm::vec3 origin{0}, velocity{0};
    glm::vec2 direction{0}; // motion relative to the water, not world motion
    float radius = .2f, strength = 0, time = 0, impulseSpeed = 0;
};
struct RigidWaterEffectState {
    long long wakeBin = -1;
    float lastCollision = -100;
};

// Called at physical ticks, never at export-frame intervals. These are bounded
// visual disturbances driven by the simulated motion, not a second fluid solver.
template<class Emit>
inline void emitRigidWaterEffects(const RigidBodyConfig& body, uint64_t key,
    RigidWaterEffectState& state, float seconds, const glm::vec3& previous,
    const glm::vec3& position, const glm::quat& rotation, const glm::vec3& velocity,
    const glm::vec3& angular, const glm::vec3& incomingVelocity,
    const WaterBodySample& before, const WaterBodySample& water,
    const StaticImpact& collision, Emit emit) {
    if (!body.buoyancyEnabled || !body.waterEffects || !water.wet) return;
    const auto extent = proxyExtent(body, rotation);
    const float radius = collisionProxy(body, position, rotation).radius;
    const auto make = [&](WaterDisturbanceKind kind, glm::vec3 point, float size, float strength) {
        WaterDisturbance event;
        event.body = key; event.kind = kind; event.time = seconds;
        event.origin = {point.x, water.level, point.z};
        event.radius = size; event.strength = glm::clamp(strength, 0.f, 1.f);
        event.velocity = velocity;
        return event;
    };
    const float entrySpeed = water.velocity.y - incomingVelocity.y;
    if (before.wet && previous.y - extent.y > before.level && position.y - extent.y <= water.level && entrySpeed > .2f) {
        auto event = make(WaterDisturbanceKind::Entry, position, radius, entrySpeed / 6);
        event.velocity = incomingVelocity; event.impulseSpeed = entrySpeed;
        emit(event);
    }
    // Fully submerged / airborne bodies cannot leave surface wakes or spray.
    if (std::fabs(position.y - water.level) > extent.y + .025f) return;
    if (collision.speed > .18f && seconds - state.lastCollision >= .3f &&
        std::fabs(collision.point.y - water.level) <= radius + .05f) {
        auto event = make(WaterDisturbanceKind::Collision,
            collision.point + collision.normal * std::min(.12f,radius*.65f), radius, collision.speed / 1.5f);
        event.velocity = collision.velocity; event.impulseSpeed = collision.speed;
        emit(event); state.lastCollision = seconds;
    }
    // A log carried with the current makes little wake. A log held against a
    // bank still disturbs the current; spin also moves its wetted ends.
    const glm::vec2 relative(velocity.x - water.velocity.x, velocity.z - water.velocity.z);
    const float speed = glm::length(relative);
    const float turning = glm::length(angular) * body.collisionHalfLength;
    const float activity = speed + turning * .45f;
    const auto bin = static_cast<long long>(std::floor(double(seconds) * 20 + 1e-5));
    if (bin <= state.wakeBin) return;
    state.wakeBin = bin;
    if (activity < .07f) return;
    const glm::vec2 direction = speed > .02f ? relative / speed : glm::vec2(0);
    const auto axis3 = rotation * body.collisionAxis;
    // Anchor on the actual trailing end, including when the log turns.
    const float alignment=glm::dot(glm::vec2(axis3.x,axis3.z),direction);
    const auto arm=axis3*(body.collisionHalfLength*glm::clamp(alignment*4.f,-1.f,1.f));
    auto event = make(WaterDisturbanceKind::Wake,
        position - arm - glm::vec3(direction.x,0,direction.y) * (radius*.3f),
        glm::clamp(radius + body.collisionHalfLength * .15f, .08f, 2.f), activity / .8f);
    event.direction = direction;
    emit(event);
}
} // namespace scenephysics
