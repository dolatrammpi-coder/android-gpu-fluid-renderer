#include "ProjectConfig.h"
#include "json.hpp"
#include <fstream>
#include <algorithm>
#include <android/log.h>

using json = nlohmann::json;
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "ProjectConfig", __VA_ARGS__)

static bool loadJson(const std::string& path, json& out) {
    std::ifstream f(path);
    if (!f.is_open()) {
        LOGE("Cannot open JSON: %s", path.c_str());
        return false;
    }
    out = json::parse(f, nullptr, false);
    return !out.is_discarded();
}

static glm::vec3 readVec3(const json& j, const glm::vec3& def) {
    if (j.is_array() && j.size() >= 3) {
        return glm::vec3(j[0].get<float>(), j[1].get<float>(), j[2].get<float>());
    }
    return def;
}

std::string ProjectConfig::shaderPath(const std::string& filename) const {
    return rootDir + "/shaders/" + filename;
}

bool ProjectConfig::loadFromDirectory(const std::string& projectDir) {
    rootDir = projectDir;
    json manifest, scene, timeline, emitter, sim, col, wmat, wet;
    if (!loadJson(rootDir + "/manifest.json", manifest)) return false;

    projectName = manifest.value("project_name", "Untitled Fluid Project");
    if (manifest.contains("output_defaults")) {
        auto& o = manifest["output_defaults"];
        defaultWidth = o.value("width", 720);
        defaultHeight = o.value("height", 1280);
        defaultFps = o.value("fps", 30);
        durationSec = o.value("duration_seconds", 5.0f);
        totalFrames = o.value("total_frames", 150);
    }

    if (loadJson(rootDir + "/scene.json", scene)) {
        if (scene.contains("environment")) {
            auto& e = scene["environment"];
            hdriPath = rootDir + "/" + e.value("hdri", "");
            sunDir = glm::normalize(readVec3(e["sun_direction"], sunDir));
            sunColor = readVec3(e["sun_color"], sunColor);
            sunIntensity = e.value("sun_intensity", 3.4f);
            exposure = e.value("exposure", 1.05f);
        }
        models.clear();
        if (scene.contains("models") && scene["models"].is_array()) {
            for (auto& m : scene["models"]) {
                ModelEntry me;
                me.id = m.value("id", "");
                me.path = rootDir + "/" + m.value("path", "");
                me.isTerrain = m.value("is_terrain", false);
                if (m.contains("wet_mud_albedo")) {
                    me.wetMudAlbedo = rootDir + "/" + m.value("wet_mud_albedo", "");
                }
                models.push_back(me);
            }
        }
    }

    if (loadJson(rootDir + "/timeline.json", timeline)) {
        durationSec = timeline.value("duration_seconds", durationSec);
        defaultFps = timeline.value("fps", defaultFps);
        totalFrames = timeline.value("total_frames", totalFrames);
        cameraKeys.clear();
        if (timeline.contains("camera_keyframes")) {
            for (auto& k : timeline["camera_keyframes"]) {
                CameraKeyframe ck;
                ck.time = k.value("time", 0.0f);
                ck.position = readVec3(k["position"], ck.position);
                ck.target = readVec3(k["target"], ck.target);
                ck.fovDeg = k.value("fov_deg", 42.0f);
                cameraKeys.push_back(ck);
            }
        }
        emitterKeys.clear();
        if (timeline.contains("emitter_keyframes")) {
            for (auto& k : timeline["emitter_keyframes"]) {
                EmitterKeyframe ek;
                ek.time = k.value("time", 0.0f);
                ek.active = k.value("active", true);
                ek.flowScale = k.value("flow_scale", 1.0f);
                emitterKeys.push_back(ek);
            }
        }
    }

    if (loadJson(rootDir + "/fluid/emitter.json", emitter)) {
        emitterPos = readVec3(emitter["position"], emitterPos);
        emitterDir = glm::normalize(readVec3(emitter["direction"], emitterDir));
        emitterRight = glm::normalize(readVec3(emitter["right_axis"], emitterRight));
        pipeInnerRadius = emitter.value("inner_radius_m", pipeInnerRadius);
        dischargeVelocity = emitter.value("discharge_velocity_ms", dischargeVelocity);
        emitRate = emitter.value("particle_emission_rate_per_sec", emitRate);
        turbulence = emitter.value("turbulence_intensity", turbulence);
        particleLifetime = emitter.value("particle_lifetime_sec", particleLifetime);
    }

    if (loadJson(rootDir + "/fluid/simulation.json", sim)) {
        gravity = readVec3(sim["gravity"], gravity);
        domainMin = readVec3(sim["domain_min"], domainMin);
        domainMax = readVec3(sim["domain_max"], domainMax);
        particleRadius = sim.value("particle_radius_m", particleRadius);
        smoothingH = sim.value("smoothing_radius_h_m", smoothingH);
        cellSize = sim.value("grid_cell_size_m", cellSize);
        maxParticlesPerCell = sim.value("max_particles_per_cell", maxParticlesPerCell);
        restDensity = sim.value("rest_density_kg_m3", restDensity);
        vorticityEps = sim.value("vorticity_epsilon", vorticityEps);
        xsphViscosity = sim.value("xsph_viscosity", xsphViscosity);
        scorrK = sim.value("surface_tension_scorr_k", scorrK);
        scorrDqRatio = sim.value("surface_tension_dq_ratio", scorrDqRatio);
        scorrN = sim.value("surface_tension_n", scorrN);
        cfmEpsilon = sim.value("cfm_epsilon", cfmEpsilon);
    }

    if (loadJson(rootDir + "/fluid/collision.json", col)) {
        if (col.contains("pipe_collider")) {
            auto& pc = col["pipe_collider"];
            pipeStart = readVec3(pc["start_center"], pipeStart);
            pipeEnd = readVec3(pc["end_center"], pipeEnd);
            pipeOuterRadius = pc.value("outer_radius_m", pipeOuterRadius);
            pipeWallThickness = pc.value("wall_thickness_m", pipeWallThickness);
        }
        if (col.contains("terrain_heightfield")) {
            auto& th = col["terrain_heightfield"];
            terrainHeightfieldPath = rootDir + "/" + th.value("texture", "");
            if (th.contains("bounds")) {
                auto& b = th["bounds"];
                terrainBounds = glm::vec4(b.value("minX", -3.0f), b.value("minZ", -3.0f),
                                          b.value("sizeX", 6.0f), b.value("sizeZ", 6.0f));
            }
            if (th.contains("height_range")) {
                auto& hr = th["height_range"];
                terrainHeightRange = glm::vec2(hr.value("minY", -0.3f), hr.value("maxY", 0.3f));
            }
            splashThresholdSpeed = th.value("splash_threshold_speed_ms", splashThresholdSpeed);
        }
        stones.clear();
        if (col.contains("stone_colliders") && col["stone_colliders"].is_array()) {
            for (auto& s : col["stone_colliders"]) {
                StoneCollider sc;
                sc.center = readVec3(s["center"], sc.center);
                sc.radius = s.value("radius", 0.06f);
                stones.push_back(sc);
            }
        }
    }

    if (loadJson(rootDir + "/fluid/water_material.json", wmat)) {
        ior = wmat.value("ior", 1.333f);
        absorptionRgb = readVec3(wmat["absorption_rgb"], absorptionRgb);
        refractionScale = wmat.value("refraction_scale", 0.14f);
        specularStrength = wmat.value("specular_strength", 1.85f);
        foamThreshold = wmat.value("foam_threshold", 0.42f);
        if (wmat.contains("narrow_range_filter")) {
            auto& nf = wmat["narrow_range_filter"];
            filterMaxPx = nf.value("max_filter_size_px", 18);
            filterScale = nf.value("filter_scale", 2.4f);
            filterThresholdRatio = nf.value("threshold_ratio", 1.25f);
            filterPasses = nf.value("passes", 2);
        }
    }

    if (loadJson(rootDir + "/fluid/wetness.json", wet)) {
        wetnessRate = wet.value("wetness_accumulation_rate", 0.95f);
    }

    return true;
}

void ProjectConfig::evaluateCamera(float timeSec, glm::vec3& outPos, glm::vec3& outTarget, float& outFov) const {
    if (cameraKeys.empty()) {
        outPos = glm::vec3(0.6f, 0.9f, 1.5f);
        outTarget = glm::vec3(0.3f, 0.4f, 0.0f);
        outFov = 42.0f;
        return;
    }
    if (timeSec <= cameraKeys.front().time) {
        outPos = cameraKeys.front().position;
        outTarget = cameraKeys.front().target;
        outFov = cameraKeys.front().fovDeg;
        return;
    }
    for (size_t i = 0; i + 1 < cameraKeys.size(); ++i) {
        if (timeSec >= cameraKeys[i].time && timeSec <= cameraKeys[i + 1].time) {
            float span = std::max(1e-5f, cameraKeys[i + 1].time - cameraKeys[i].time);
            float t = (timeSec - cameraKeys[i].time) / span;
            // Smoothstep cinematic interpolation
            float s = t * t * (3.0f - 2.0f * t);
            outPos = glm::mix(cameraKeys[i].position, cameraKeys[i + 1].position, s);
            outTarget = glm::mix(cameraKeys[i].target, cameraKeys[i + 1].target, s);
            outFov = glm::mix(cameraKeys[i].fovDeg, cameraKeys[i + 1].fovDeg, s);
            return;
        }
    }
    outPos = cameraKeys.back().position;
    outTarget = cameraKeys.back().target;
    outFov = cameraKeys.back().fovDeg;
}

void ProjectConfig::evaluateEmitter(float timeSec, bool& outActive, float& outFlowScale) const {
    if (emitterKeys.empty()) {
        outActive = true;
        outFlowScale = 1.0f;
        return;
    }
    if (timeSec <= emitterKeys.front().time) {
        outActive = emitterKeys.front().active;
        outFlowScale = emitterKeys.front().flowScale;
        return;
    }
    for (size_t i = 0; i + 1 < emitterKeys.size(); ++i) {
        if (timeSec >= emitterKeys[i].time && timeSec <= emitterKeys[i + 1].time) {
            float span = std::max(1e-5f, emitterKeys[i + 1].time - emitterKeys[i].time);
            float t = (timeSec - emitterKeys[i].time) / span;
            outActive = emitterKeys[i].active || (t > 0.5f && emitterKeys[i + 1].active);
            outFlowScale = glm::mix(emitterKeys[i].flowScale, emitterKeys[i + 1].flowScale, t);
            return;
        }
    }
    outActive = emitterKeys.back().active;
    outFlowScale = emitterKeys.back().flowScale;
}
