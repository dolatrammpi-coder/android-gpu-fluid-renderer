#pragma once
#include "ProjectConfig.h"
#include <algorithm>
#include <cmath>

namespace scenephysics {
struct WaterWaveSample {
    float height = 0;
    glm::vec2 slope{0}; // d(height)/dx, d(height)/dz
    float verticalVelocity = 0; // Material/parcel velocity, not fixed-position advection speed.
};

// Keep current-coordinate and wave kernels in sync with PRISM_WAVE_KERNELS in pbr_scene.frag.
// A native GLES transform-feedback test compares the actual shader to this code.
inline glm::vec2 currentTextureCoordinates(glm::vec2 point, float seconds, glm::vec2 current) {
    const float speed = glm::length(current);
    const glm::vec2 along = speed > 1e-6f ? current / speed : glm::vec2(0, 1);
    const glm::vec2 across(along.y, -along.x);
    const auto advected = point - current * seconds;
    return {glm::dot(advected, across), glm::dot(advected, along)};
}

inline WaterWaveSample ambientWaterWave(const WaterWaveConfig& w, glm::vec2 point, float seconds,
                                        glm::vec2 current = glm::vec2(0)) {
    point -= current * seconds;
    const glm::vec2 d = glm::normalize(glm::vec2(w.direction.x, w.direction.z));
    const glm::vec2 e(0.6f * d.x - 0.8f * d.y, 0.8f * d.x + 0.6f * d.y);
    const float k = 6.2831853f / w.wavelength;
    const float a = std::sqrt(9.81f * k) * w.speed;
    const float b = std::sqrt(9.81f * k * 1.7f) * w.speed;
    const float p = glm::dot(point, d) * k - a * seconds;
    const float q = glm::dot(point, e) * (k * 1.7f) - b * seconds + 0.7f;
    return {w.amplitude * (std::sin(p) + 0.35f * std::sin(q)),
            w.amplitude * k * (d * std::cos(p) + 0.595f * e * std::cos(q)),
            -w.amplitude * (a * std::cos(p) + 0.35f * b * std::cos(q))};
}

inline WaterWaveSample impactWaterWave(glm::vec4 hit, float age, glm::vec2 point,
                                       glm::vec2 current = glm::vec2(0)) {
    if (age < 0 || age >= 2.8f) return {};
    const glm::vec2 offset = point - glm::vec2(hit) - current * age;
    const float r = glm::length(offset);
    const float front = hit.z * 0.55f + age * 1.90f;
    const float width = 0.48f + 0.45f * hit.z + 0.20f * age;
    const float band = r - front;
    if (std::fabs(band) >= 3 * width) return {};
    const float k = 6.28f / glm::clamp(0.34f + hit.z * 1.05f, 0.35f, 1.6f);
    const float phase = band * k;
    float amplitude = hit.w * glm::clamp(0.055f + 0.085f * hit.z, 0.055f, 0.14f);
    amplitude *= std::exp(-age * 0.72f - (band / width) * (band / width));
    amplitude *= 1 - glm::smoothstep(2.15f, 2.8f, age);
    amplitude *= glm::smoothstep(0.03f, 0.16f, r);
    const float gradient = amplitude * (-k * std::sin(phase) - 2 * band / (width * width) * std::cos(phase));
    return {amplitude * std::cos(phase), offset / std::max(r, 0.03f) * gradient, 0};
}
} // namespace scenephysics
