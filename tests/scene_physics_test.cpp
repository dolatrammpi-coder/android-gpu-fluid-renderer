#include "ScenePhysics.h"
#include "WaterWaves.h"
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
void bindingCompatibilityTests() {
    ProjectConfig cfg;
    assert(editorphysics::matches(cfg, 0, "", ""));
    assert(editorphysics::matches(cfg, 3, "", ""));
    assert(!editorphysics::matches(cfg, 0, "source:0", ""));
    assert(!editorphysics::matches(cfg, 0, "", "source-model"));
    cfg.models.resize(3);
    cfg.models[0].id="source-model";cfg.models[0].editorSourceIndex=0;
    cfg.models[1].id="copy-one";cfg.models[1].editorSourceIndex=0;
    cfg.models[1].editorCopyId="copy-one";cfg.models[1].editorSourceId="source-model";
    cfg.models[2].id="other";cfg.models[2].editorSourceIndex=1;
    cfg.editorPhysicsLinked=true;
    assert(editorphysics::matches(cfg,0,"source:0",""));
    assert(editorphysics::matches(cfg,1,"source:0",""));
    assert(!editorphysics::matches(cfg,2,"source:0",""));
    assert(editorphysics::matches(cfg,1,"copy:copy-one",""));
    assert(!editorphysics::matches(cfg,0,"copy:copy-one",""));
    assert(!editorphysics::matches(cfg,3,"source:0",""));
    assert(editorphysics::matches(cfg,1,"","source-model"));
    cfg.editorPhysicsLinked=false;
    assert(!editorphysics::matches(cfg,1,"","source-model"));
    assert(editorphysics::matches(cfg,0,"","source-model"));
    RigidBodyConfig rb;rb.nodeName="Drop";rb.modelId="source-model";rb.floorY=-100;
    cfg.rigidBodies={rb};
    auto selected=scene("Drop",{0,10,0}),other=scene("Drop",{0,10,0});
    ScenePhysicsSystem physics;
    for(int i=0;i<=120;++i) {
        const float t=float(i)/120;physics.beginFrame(t);selected.sample(t);other.sample(t);
        assert(physics.stepAsset(cfg,0,selected,t));assert(physics.stepAsset(cfg,2,other,t));
    }
    assert(selected.nodes[0].world[3].y<6);near(other.nodes[0].world[3].y,10);
    std::cout << "PASS: uncatalogued legacy bodies, fail-closed explicit scopes, source/copy links and scoped simulation\n";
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
        physics.stepAsset(cfg, 0, asset, t, [wet](const glm::vec3&, float) { return WaterBodySample{wet, 0, glm::vec3(0)}; });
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

struct WaveResult { glm::vec3 position; glm::quat rotation; float range, maxTilt; };
WaveResult waveResponse(int fps, bool follow = true, bool wet = true, float tilt = 1) {
    ProjectConfig cfg;
    cfg.waterWaves.amplitude = .12f; cfg.waterWaves.wavelength = 3.5f;
    RigidBodyConfig rb; rb.nodeName = "Wood"; rb.radius = .4f; rb.floorY = -100;
    rb.buoyancyEnabled = true; rb.densityKgM3 = 450; rb.waveFollow = follow; rb.waveTiltStrength = tilt;
    cfg.rigidBodies = {rb};
    auto asset = scene("Wood", {0, .03f, 0});
    ScenePhysicsSystem physics;
    float lowest = 100, highest = -100, maxTilt = 0;
    auto sample = [&](const glm::vec3& p, float t) {
        const auto wave = scenephysics::ambientWaterWave(cfg.waterWaves, {p.x,p.z}, t);
        return WaterBodySample{wet, wave.height, {0,wave.verticalVelocity,0},
            glm::normalize(glm::vec3(-wave.slope.x,1,-wave.slope.y)), wave.height};
    };
    for (int frame = 0; frame <= 12 * fps; ++frame) {
        const float time = float(frame) / fps;
        physics.beginFrame(time); asset.sample(time); physics.stepAsset(cfg, 0, asset, time, sample);
        if (time > 6) {
            const float y = asset.nodes[0].world[3].y;
            lowest = std::min(lowest, y); highest = std::max(highest, y);
            maxTilt = std::max(maxTilt, glm::length(glm::vec2(asset.nodes[0].world[1].x, asset.nodes[0].world[1].z)));
        }
    }
    const auto pose = asset.nodes[0].world;
    // Duplicate evaluation (Natural Pro samples) must not erase/advance tilt.
    asset.sample(12); physics.stepAsset(cfg, 0, asset, 12, sample);
    for (int col = 0; col < 4; ++col) for (int row = 0; row < 4; ++row) near(pose[col][row], asset.nodes[0].world[col][row]);
    physics.beginFrame(0); asset.sample(0); physics.stepAsset(cfg, 0, asset, 0, sample);
    near(asset.nodes[0].world[3].y, .03f); near(asset.nodes[0].world[1].y, 1);
    return {glm::vec3(pose[3]), glm::quat_cast(glm::mat3(pose)), highest-lowest, maxTilt};
}
void waveTests() {
    const auto baseline = waveResponse(120);
    assert(baseline.range > .12f && baseline.maxTilt > .05f);
    for (int fps : {24,30,60}) {
        const auto result = waveResponse(fps);
        near(result.position.y, baseline.position.y);
        near(std::fabs(glm::dot(result.rotation,baseline.rotation)),1);
    }
    const auto off = waveResponse(60,false), noTilt = waveResponse(60,true,true,0), dry = waveResponse(60,true,false);
    assert(off.range < .01f && off.maxTilt < 1e-6f);
    assert(noTilt.range > .12f && noTilt.maxTilt < 1e-6f);
    assert(dry.maxTilt < 1e-6f);
    WaterWaveConfig wave;
    for (float t : {0.f,.7f,2.3f}) {
        const auto w = scenephysics::ambientWaterWave(wave, {1,2},t);
        constexpr float h = .001f;
        near(w.slope.x, (scenephysics::ambientWaterWave(wave,{1+h,2},t).height-scenephysics::ambientWaterWave(wave,{1-h,2},t).height)/(2*h), 1e-4f);
        near(w.verticalVelocity, (scenephysics::ambientWaterWave(wave,{1,2},t+h).height-scenephysics::ambientWaterWave(wave,{1,2},t-h).height)/(2*h), 1e-4f);
    }
    std::cout << "Wave heave range=" << baseline.range << " m; max tilt sine=" << baseline.maxTilt << '\n';
}

glm::vec3 currentMotion(int fps, glm::vec3 current, bool wet = true, bool drag = true) {
    ProjectConfig cfg;
    RigidBodyConfig body; body.nodeName = "Drifter"; body.radius = .4f; body.floorY = -100;
    body.buoyancyEnabled = true; body.densityKgM3 = 450;
    if (!drag) body.waterLinearDrag = body.waterDragCoefficient = 0;
    cfg.rigidBodies = {body};
    auto asset = scene("Drifter", {0,.03f,0});
    ScenePhysicsSystem physics;
    for (int frame = 0; frame <= 12 * fps; ++frame) {
        const float t = float(frame) / fps;
        physics.beginFrame(t); asset.sample(t);
        physics.stepAsset(cfg,0,asset,t,[&](const glm::vec3&,float) { return WaterBodySample{wet,0,current}; });
    }
    return glm::vec3(asset.nodes[0].world[3]);
}
void currentTests() {
    const auto baseline = currentMotion(120,{.4f,0,0});
    assert(baseline.x > 3 && baseline.x < 4.8f);
    for (int fps : {24,30,60}) near(currentMotion(fps,{.4f,0,0}).x,baseline.x);
    near(currentMotion(60,{0,0,-.4f}).z,-baseline.x);
    const auto diagonal = currentMotion(60,{.3f,0,.4f});
    near(diagonal.x / diagonal.z,.75f);
    near(currentMotion(60,{0,0,0}).x,0);
    near(currentMotion(60,{.4f,0,0},false).x,0);
    near(currentMotion(60,{.4f,0,0},true,false).x,0);
    // The relative-velocity drag must converge, not overshoot or instantly snap.
    RigidBodyConfig body; body.buoyancyEnabled = true; body.gravity = 0;
    glm::vec3 v(0), angular(0), flow(2,0,-1);
    float error = glm::length(flow);
    for (int i = 0; i < 1200; ++i) {
        scenephysics::integrateWaterVelocity(body,{true,1,flow},0,1.f/120,v,angular);
        const float next = glm::length(v-flow);
        assert(next <= error + 1e-6f && glm::dot(flow-v,flow) >= -1e-5f);
        if (i == 0) assert(v.x > 0 && v.x < flow.x);
        error = next;
    }
    assert(error < .001f);
    const glm::vec2 u(.3f,-.2f), point(1,2);
    constexpr float t = 2, age = 1.1f, dt = .001f;
    const auto uv = scenephysics::currentTextureCoordinates(point + u*t,t,u);
    const auto stillUV = scenephysics::currentTextureCoordinates(point,0,u);
    near(uv.x,stillUV.x); near(uv.y,stillUV.y);
    WaterWaveConfig waves;
    const auto moving = scenephysics::ambientWaterWave(waves,point+u*t,t,u);
    const auto still = scenephysics::ambientWaterWave(waves,point,t);
    near(moving.height,still.height); near(moving.slope.x,still.slope.x);
    const auto parcelPlus = scenephysics::ambientWaterWave(waves,point+u*(t+dt),t+dt,u);
    const auto parcelMinus = scenephysics::ambientWaterWave(waves,point+u*(t-dt),t-dt,u);
    near(moving.verticalVelocity,(parcelPlus.height-parcelMinus.height)/(2*dt),1e-4f);
    const glm::vec4 hit(0,0,.4f,.8f);
    near(scenephysics::impactWaterWave(hit,age,point+u*age,u).height,
         scenephysics::impactWaterWave(hit,age,point).height);
    std::cout << "PASS: current drift, reverse/diagonal/zero/dry/zero-drag controls, advection and FPS invariance\n";
}
}
int main() {
    bindingCompatibilityTests();
    clockAndPoseTests();
    waterTests();
    releaseTimingTest();
    waveTests();
    currentTests();
    std::cout << "Scene physics: multi-asset clocks, replay, buoyancy, drag and 24/30/60/120 FPS passed\n";
}
