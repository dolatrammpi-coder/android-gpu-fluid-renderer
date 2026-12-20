#include "ScenePhysics.h"
#include <cassert>
#include <cmath>
#include <iostream>

namespace {
using scenephysics::ScenePhysicsSystem;
using scenephysics::WaterBodySample;
gltfruntime::SceneAnimation scene(const char* name, glm::vec3 position) {
    gltfruntime::SceneAnimation result;
    result.nodes.resize(1);
    result.order = {0};
    auto& node = result.nodes[0];
    node.name = name;
    node.active = true;
    node.bindPose.translation = position;
    result.sample(0);
    return result;
}
void near(float a, float b, float tolerance = 2e-5f) {
    if (std::fabs(a - b) > tolerance) {
        std::cerr << "Expected " << a << " ~= " << b << " within " << tolerance << '\n';
        std::abort();
    }
}
void clockAndPoseTests() {
    ProjectConfig cfg;
    RigidBodyConfig rb;
    rb.nodeName = "Drop"; rb.floorY = -100; rb.detachAt = 0;
    cfg.rigidBodies = {rb};
    SpringBoneConfig spring;
    spring.nodeName = "Tip"; spring.maxOffset = 1;
    cfg.springBones = {spring};
    auto a = scene("Drop", {4, 10, 2}), b = scene("Drop", {4, 10, 2});
    auto c = scene("Tip", {0, 3, 0}), d = scene("Tip", {0, 3, 0});
    ScenePhysicsSystem physics;
    auto frame = [&](float t, bool reverse) {
        physics.beginFrame(t);
        a.sample(t); b.sample(t); c.sample(t); d.sample(t);
        if (reverse) {
            physics.stepAsset(cfg, 3, d, t); physics.stepAsset(cfg, 2, c, t);
            physics.stepAsset(cfg, 1, b, t); physics.stepAsset(cfg, 0, a, t);
        } else {
            physics.stepAsset(cfg, 0, a, t); physics.stepAsset(cfg, 1, b, t);
            physics.stepAsset(cfg, 2, c, t); physics.stepAsset(cfg, 3, d, t);
        }
    };
    frame(0, false);
    near(a.nodes[0].world[3].x, 4); near(a.nodes[0].world[3].y, 10); // detach at zero keeps authored pose
    for (int i = 1; i <= 30; ++i) frame(float(i) / 30, i % 2);
    near(a.nodes[0].world[3].y, b.nodes[0].world[3].y);
    near(c.nodes[0].world[3].y, d.nodes[0].world[3].y);
    assert(a.nodes[0].world[3].y < 6 && c.nodes[0].world[3].y < 3);
    const float drop = a.nodes[0].world[3].y, tip = c.nodes[0].world[3].y;
    frame(1, true); near(a.nodes[0].world[3].y, drop); near(c.nodes[0].world[3].y, tip);
    frame(0, true); // a rewind resets all assets once, including reversed order
    near(a.nodes[0].world[3].y, 10); near(d.nodes[0].world[3].y, 3);
    frame(1, false); // a sparse sampling gap must not discard elapsed time
    near(a.nodes[0].world[3].y, drop); near(c.nodes[0].world[3].y, tip);
}

glm::vec3 simulate(int fps, float density, bool wet, float drag = 1.5f) {
    ProjectConfig cfg;
    RigidBodyConfig rb;
    rb.nodeName = "Body"; rb.radius = 0.4f; rb.floorY = -100;
    rb.buoyancyEnabled = true; rb.densityKgM3 = density; rb.waterLinearDrag = drag;
    cfg.rigidBodies = {rb};
    auto asset = scene("Body", {0, 1.6f, 0});
    ScenePhysicsSystem physics;
    for (int frame = 0; frame <= 16 * fps; ++frame) {
        const float t = float(frame) / fps;
        physics.beginFrame(t); asset.sample(t);
        physics.stepAsset(cfg, 0, asset, t, [wet](const glm::vec3&) { return WaterBodySample{wet, 0, glm::vec3(0)}; });
    }
    return glm::vec3(asset.nodes[0].world[3]);
}
void waterTests() {
    using scenephysics::submergedSphereFraction;
    near(submergedSphereFraction(1, 1, 0), 0);
    near(submergedSphereFraction(0, 1, 0), 0.5f);
    near(submergedSphereFraction(-1, 1, 0), 1);
    const auto floating = simulate(120, 450, true), sinking = simulate(120, 2600, true);
    assert(floating.y > -0.1f && floating.y < 0.15f);
    near(submergedSphereFraction(floating.y, .4f, 0), .45f, .015f);
    assert(sinking.y < -3 && simulate(120, 2600, false).y < sinking.y);
    for (int fps : {24, 30, 60}) {
        near(simulate(fps, 450, true).y, floating.y);
        near(simulate(fps, 2600, true).y, sinking.y);
    }

    RigidBodyConfig body; body.buoyancyEnabled = true; body.gravity = 0;
    body.waterLinearDrag = 100; body.waterDragCoefficient = 100;
    glm::vec3 velocity(1000, 0, 0), angular(0, 10, 0);
    scenephysics::integrateWaterVelocity(body, {true, 1, glm::vec3(0)}, 0, 1.f/120, velocity, angular);
    assert(std::isfinite(velocity.x) && velocity.x > 0 && velocity.x < 1000 && angular.y < 10);
    velocity = {2, -1, 0}; angular = {0, 2, 0};
    scenephysics::integrateWaterVelocity(body, {false, 1, glm::vec3(0)}, 0, 1.f/120, velocity, angular);
    near(velocity.x, 2); near(velocity.y, -1); near(angular.y, 2);
    body.densityKgM3 = 1000; body.gravity = -9.81f;
    velocity = {0, 0, 0}; angular = {0, 0, 0};
    scenephysics::integrateWaterVelocity(body, {true, 1, glm::vec3(0)}, 0, 1.f/120, velocity, angular);
    near(velocity.y, 0); // equal-density fully submerged body is neutrally buoyant
}

void releaseTimingTest() {
    for (int fps : {24, 30, 60, 120}) {
        ProjectConfig cfg;
        RigidBodyConfig rb; rb.nodeName = "Moving"; rb.detachAt = .317f; rb.gravity = 0; rb.floorY = -100;
        cfg.rigidBodies = {rb};
        auto asset = scene("Moving", {0, 3, 0});
        gltfruntime::Channel channel;
        channel.node = 0; channel.components = 3; channel.path = gltfruntime::Channel::Path::Translation;
        channel.interpolation = "LINEAR"; channel.times = {0, 1}; channel.values = {0,3,0, 10,3,0};
        asset.channels = {channel}; asset.duration = 1;
        ScenePhysicsSystem physics;
        for (int f = 0; f <= fps; ++f) {
            const float t = float(f) / fps;
            physics.beginFrame(t); asset.sample(t); physics.stepAsset(cfg, 0, asset, t);
        }
        near(asset.nodes[0].world[3].x, 3.17f);
    }
}
}
int main() {
    clockAndPoseTests();
    waterTests();
    releaseTimingTest();
    std::cout << "Scene physics: multi-asset clocks, replay, buoyancy, drag and 24/30/60/120 FPS passed\n";
}
