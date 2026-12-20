#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace prism {

struct SplashImpact {
    std::array<float, 3> origin{};
    std::array<float, 3> velocity{};
    float radius = 0.0f;
    float time = 0.0f;
    uint32_t seed = 0;
    float surfaceImpulse = 0; // m/s incoming normal speed from a wet static collision
};

// Two vec4 instance attributes. World-space positions also provide real depth
// testing against the scene and the water surface.
struct SplashDroplet {
    std::array<float, 3> position{};
    float radius = 0.0f;
    std::array<float, 3> velocity{};
    float opacity = 0.0f;
};
static_assert(sizeof(SplashDroplet) == 8 * sizeof(float), "Splash instance layout changed");

inline float splashRandom(uint32_t seed) {
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    seed ^= seed >> 16;
    return float(seed & 0x00ffffffu) / float(0x01000000u);
}

inline int splashDropletCount(const SplashImpact& hit) {
    if (!std::isfinite(hit.surfaceImpulse) || hit.surfaceImpulse < 0) return 0;
    if (!std::isfinite(hit.radius) || !std::isfinite(hit.time) || hit.radius <= 0) return 0;
    for (float value : hit.origin) if (!std::isfinite(value)) return 0;
    for (float value : hit.velocity) if (!std::isfinite(value)) return 0;
    const float speed = std::hypot(std::max(0.f,-hit.velocity[1]), hit.surfaceImpulse);
    if (speed < 0.2f) return 0;
    const float size = std::clamp(std::sqrt(hit.radius / 0.4f), 0.5f, 1.5f);
    const float strength = std::clamp(speed / 6.0f, 0.0f, 1.0f);
    return std::clamp(int((24.0f + strength * 64.0f) * size), 12, 96);
}

// Closed-form motion with gravity and linear air drag, independent of render
// frame rate. Retire each droplet at its first downward return to the water.
inline bool sampleSplashDroplet(const SplashImpact& hit, int index, float seconds, SplashDroplet& out) {
    if (!std::isfinite(seconds) || index < 0 || index >= splashDropletCount(hit)) return false;
    const uint32_t seed = hit.seed + uint32_t(index + 1) * 747796405u;
    const float age = seconds - hit.time - splashRandom(seed + 1u) * 0.035f;
    if (age <= 0.0f || age > 2.4f) return false;

    const float speed = std::clamp(std::hypot(std::max(0.f,-hit.velocity[1]), hit.surfaceImpulse), 0.0f, 14.0f);
    const float azimuth = splashRandom(seed + 11u) * 6.283185307f;
    const float cosine = std::cos(azimuth), sine = std::sin(azimuth);
    const float radialSpeed = speed * (0.20f + 0.30f * splashRandom(seed + 23u));
    const float upSpeed = speed * ((hit.surfaceImpulse > 0 ? .65f : .35f) + 0.25f * splashRandom(seed + 37u));
    const float offset = hit.radius * (0.80f + 0.30f * splashRandom(seed + 41u));
    const float sizeScale = std::clamp(std::sqrt(hit.radius / 0.4f), 0.5f, 1.8f);
    out.radius = sizeScale * (0.012f + 0.022f * splashRandom(seed + 53u));

    std::array<float, 3> v0{
        cosine * radialSpeed + std::clamp(hit.velocity[0] * 0.15f, -2.0f, 2.0f),
        upSpeed,
        sine * radialSpeed + std::clamp(hit.velocity[2] * 0.15f, -2.0f, 2.0f)
    };
    constexpr float drag = 0.30f;
    constexpr float gravity = 9.81f;
    const float decay = std::exp(-drag * age);
    const float travel = -std::expm1(-drag * age) / drag;
    out.position = {
        hit.origin[0] + cosine * offset + v0[0] * travel,
        hit.origin[1] + out.radius * 1.05f + v0[1] * travel - gravity * (age - travel) / drag,
        hit.origin[2] + sine * offset + v0[2] * travel
    };
    out.velocity = {v0[0] * decay, (v0[1] + gravity / drag) * decay - gravity / drag, v0[2] * decay};
    if (out.velocity[1] < 0.0f && out.position[1] - out.radius <= hit.origin[1]) return false;
    out.opacity = std::min(age / 0.015f, 1.0f) * 0.90f;
    return true;
}

} // namespace prism
