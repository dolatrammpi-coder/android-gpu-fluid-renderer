#include "WaterSplashMotion.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

struct Summary {
    float height = 0.0f;
    float spread = 0.0f;
    int liveSamples = 0;
    int descendingSamples = 0;
};

static Summary trace(const prism::SplashImpact& hit) {
    Summary result;
    for (int frame = 1; frame <= 336; ++frame) {
        const float time = hit.time + float(frame) / 120.0f;
        for (int i = 0; i < prism::splashDropletCount(hit); ++i) {
            prism::SplashDroplet drop;
            if (!prism::sampleSplashDroplet(hit, i, time, drop)) continue;
            ++result.liveSamples;
            result.descendingSamples += drop.velocity[1] < 0.0f;
            const float dx = drop.position[0] - hit.origin[0], dz = drop.position[2] - hit.origin[2];
            result.height = std::max(result.height, drop.position[1] - hit.origin[1]);
            result.spread = std::max(result.spread, std::sqrt(dx * dx + dz * dz));
            for (float p : drop.position) assert(std::isfinite(p));
            for (float v : drop.velocity) assert(std::isfinite(v));
            assert(drop.position[1] >= hit.origin[1]);
            assert(drop.radius > 0 && drop.opacity > 0 && drop.opacity <= 1);
        }
    }
    for (int i = 0; i < prism::splashDropletCount(hit); ++i) {
        prism::SplashDroplet drop;
        assert(!prism::sampleSplashDroplet(hit, i, hit.time, drop));
        assert(!prism::sampleSplashDroplet(hit, i, hit.time + 2.8f, drop));
    }
    return result;
}

int main() {
    prism::SplashImpact slow{{0, 0, 0}, {0, -1.0f, 0}, 0.433f, 1.05f, 123u};
    auto fast = slow;
    fast.velocity[1] = -6.3f;
    assert(prism::splashDropletCount(fast) > prism::splashDropletCount(slow));
    const auto a = trace(slow), b = trace(fast);
    assert(a.liveSamples > 0 && a.descendingSamples > 0 && b.descendingSamples > 0);
    assert(b.height > a.height * 3.0f && b.height > 0.4f);
    assert(b.spread > a.spread * 1.5f);
    auto miss = fast;
    miss.velocity[1] = 0.0f;
    assert(prism::splashDropletCount(miss) == 0);
    auto invalid = fast;
    invalid.radius = std::numeric_limits<float>::quiet_NaN();
    assert(prism::splashDropletCount(invalid) == 0);

    // Match physical samples at common timestamps, not at equal frame numbers.
    for (int fps : {24, 30, 60, 120}) {
        for (int frame = 0; frame < fps * 3; ++frame) {
            if ((frame * 120) % fps != 0) continue;
            const float seconds = float(frame) / float(fps);
            const float referenceSeconds = float(frame * 120 / fps) / 120.0f;
            for (int i = 0; i < prism::splashDropletCount(fast); ++i) {
                prism::SplashDroplet expected, actual;
                const bool x = prism::sampleSplashDroplet(fast, i, seconds, actual);
                const bool y = prism::sampleSplashDroplet(fast, i, referenceSeconds, expected);
                assert(x == y);
                if (!x) continue;
                for (int c = 0; c < 3; ++c) {
                    assert(std::fabs(actual.position[c] - expected.position[c]) < 1e-5f);
                    assert(std::fabs(actual.velocity[c] - expected.velocity[c]) < 1e-5f);
                }
            }
        }
    }
    const auto repeat = trace(fast);
    assert(repeat.height == b.height && repeat.liveSamples == b.liveSamples);
    std::cout << "PASS: speed-dependent splash count, height/spread, gravity return, "
              << "bounded lifetime and matching 24/30/60/120 FPS trajectories\n";
    std::cout << "Peak height slow=" << a.height << " m, fast=" << b.height << " m\n";
}
