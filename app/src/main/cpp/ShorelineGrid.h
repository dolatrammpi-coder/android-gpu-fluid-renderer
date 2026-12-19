#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace prism {

inline constexpr float dryShoreDepth = -0.08f;

// World XZ atlas. Sample coordinates are texel centers, matching GL filtering.
struct ShorelineGrid {
    glm::vec2 origin{0.0f};
    glm::vec2 extent{0.0f};
    glm::ivec2 size{0};
    std::vector<float> ground;
    std::vector<uint8_t> footprint;

    ShorelineGrid(glm::vec2 minXZ, glm::vec2 span) : origin(minXZ), extent(span) {
        const float cell = std::max(0.12f, std::max(span.x, span.y) / 768.0f);
        size = glm::clamp(glm::ivec2(glm::ceil(span / cell)), glm::ivec2(2), glm::ivec2(768));
        ground.assign(size.x * size.y, -std::numeric_limits<float>::infinity());
        footprint.assign(ground.size(), 0);
    }

    void rasterize(glm::vec3 a, glm::vec3 b, glm::vec3 c, bool terrain) {
        auto toGrid = [&](glm::vec3 p) {
            return (glm::vec2(p.x, p.z) - origin) / extent * glm::vec2(size) - 0.5f;
        };
        const glm::vec2 p = toGrid(a), q = toGrid(b), r = toGrid(c);
        const glm::vec2 s = q - p, t = r - p;
        const float det = s.x * t.y - s.y * t.x;
        if (!std::isfinite(det) || std::fabs(det) < 1e-7f) return;
        const glm::vec2 end = glm::vec2(size - 1);
        const glm::vec2 lower = glm::clamp(glm::ceil(glm::min(p, glm::min(q, r))), glm::vec2(-1), end + 1.0f);
        const glm::vec2 upper = glm::clamp(glm::floor(glm::max(p, glm::max(q, r))), glm::vec2(-1), end + 1.0f);
        for (int y = std::max(int(lower.y), 0); y <= std::min(int(upper.y), size.y - 1); ++y) {
            for (int x = std::max(int(lower.x), 0); x <= std::min(int(upper.x), size.x - 1); ++x) {
                const glm::vec2 d = glm::vec2(x, y) - p;
                const float u = (d.x * t.y - d.y * t.x) / det;
                const float v = (s.x * d.y - s.y * d.x) / det;
                if (u < -1e-5f || v < -1e-5f || u + v > 1.00001f) continue;
                const int i = y * size.x + x;
                if (terrain) ground[i] = std::max(ground[i], a.y + u * (b.y - a.y) + v * (c.y - a.y));
                else footprint[i] = 1;
            }
        }
    }

    // Flood into connected low cells up to the specified distance from the
    // authored water. Missing terrain can preserve existing coverage only.
    std::vector<float> depth(float surfaceY, float expansion) const {
        std::vector<float> distance(ground.size(), -1.0f);
        std::vector<float> result(ground.size(), dryShoreDepth);
        std::vector<int> queue;
        const glm::vec2 cell = extent / glm::vec2(size);
        bool hasTerrain = false;
        for (int i = 0; i < int(ground.size()); ++i) {
            const bool known = std::isfinite(ground[i]);
            hasTerrain |= known && footprint[i];
            if (!footprint[i] || (known && ground[i] >= surfaceY)) continue;
            distance[i] = 0.0f;
            result[i] = known ? std::min(surfaceY - ground[i], 24.0f) : 1.5f;
            queue.push_back(i);
        }
        if (queue.empty() || !hasTerrain) return {};
        // A conservative four-neighbour distance also prevents diagonal leaks
        // through narrow dry barriers. Cells near a wet seed are visited once.
        const float step = std::max(cell.x, cell.y);
        for (size_t index = 0; index < queue.size(); ++index) {
            const int i = queue[index], x = i % size.x, y = i / size.x;
            const float next = distance[i] + step;
            if (next > expansion) continue;
            const int neighbors[] = {x > 0 ? i - 1 : -1, x + 1 < size.x ? i + 1 : -1,
                                     y > 0 ? i - size.x : -1, y + 1 < size.y ? i + size.x : -1};
            for (int j : neighbors) {
                if (j < 0 || distance[j] >= 0.0f || !std::isfinite(ground[j]) || ground[j] >= surfaceY) continue;
                distance[j] = next;
                result[j] = std::min(surfaceY - ground[j], 24.0f);
                queue.push_back(j);
            }
        }
        for (size_t i = 0; i < ground.size(); ++i) {
            if (std::isfinite(ground[i]) && ground[i] >= surfaceY)
                result[i] = std::max(surfaceY - ground[i], -24.0f);
        }
        return result;
    }
};

} // namespace prism
