#include <set>
#include <unordered_set>
#include <unordered_map>
#include "ProjectConfig.h"
#include "json.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <sys/stat.h>

using json = nlohmann::json;

namespace {
const json kEmpty;
const json& member(const json& value, const char* key) {
    if (!value.is_object()) return kEmpty;
    auto it = value.find(key);
    return it == value.end() ? kEmpty : *it;
}
bool exists(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// The Android build disables C++ exceptions. Check types before asking json for
// values: malformed packages must return an error, never call abort().
struct Reader {
    std::string root;
    std::string error;
    void fail(const std::string& message) { if (error.empty()) error = message; }
    bool ok() const { return error.empty(); }
    float number(const json& j, const char* key, float def) {
        const auto& v = member(j, key);
        if (v.is_null()) return def;
        if (!v.is_number()) { fail(std::string(key) + " must be a number"); return def; }
        double d = v.get<double>();
        if (!std::isfinite(d) || std::abs(d) > std::numeric_limits<float>::max()) {
            fail(std::string(key) + " must be finite"); return def;
        }
        return static_cast<float>(d);
    }
    int integer(const json& j, const char* key, int def) {
        const auto& v = member(j, key);
        if (v.is_null()) return def;
        if (!v.is_number()) { fail(std::string(key) + " must be an integer"); return def; }
        double d = v.get<double>();
        if (!std::isfinite(d) || d != std::floor(d) || d < std::numeric_limits<int>::min() || d > std::numeric_limits<int>::max()) {
            fail(std::string(key) + " is not a supported integer"); return def;
        }
        return static_cast<int>(d);
    }
    bool boolean(const json& j, const char* key, bool def) {
        const auto& v = member(j, key);
        if (v.is_null()) return def;
        if (!v.is_boolean()) { fail(std::string(key) + " must be true or false"); return def; }
        return v.get<bool>();
    }
    std::string text(const json& j, const char* key, const std::string& def = "") {
        const auto& v = member(j, key);
        if (v.is_null()) return def;
        if (!v.is_string()) { fail(std::string(key) + " must be text"); return def; }
        return v.get<std::string>();
    }
    bool object(const json& j, const std::string& label, bool required = false) {
        if (j.is_null() && !required) return false;
        if (!j.is_object()) { fail(label + " must be an object"); return false; }
        return true;
    }
    bool values(const json& v, const std::string& label, float* dst, size_t count) {
        if (!v.is_array() || v.size() != count) { fail(label + " must have " + std::to_string(count) + " numbers"); return false; }
        for (size_t i = 0; i < count; ++i) {
            if (!v[i].is_number()) { fail(label + " must contain numbers"); return false; }
            double d = v[i].get<double>();
            if (!std::isfinite(d) || std::abs(d) > std::numeric_limits<float>::max()) {
                fail(label + " must contain finite numbers"); return false;
            }
            dst[i] = static_cast<float>(d);
        }
        return true;
    }
    glm::vec2 vec2(const json& j, const char* key, glm::vec2 def) {
        const auto& v = member(j, key);
        if (v.is_null()) return def;
        float x[2];
        return values(v, key, x, 2) ? glm::vec2(x[0], x[1]) : def;
    }
    glm::vec3 vec3(const json& j, const char* key, glm::vec3 def) {
        const auto& v = member(j, key);
        if (v.is_null()) return def;
        float x[3];
        return values(v, key, x, 3) ? glm::vec3(x[0], x[1], x[2]) : def;
    }
    glm::vec3 direction(const json& j, const char* key, glm::vec3 def) {
        auto v = vec3(j, key, def);
        float length = glm::length(v);
        if (!(length > 1e-6f)) { fail(std::string(key) + " cannot be zero"); return def; }
        return v / length;
    }
    std::vector<std::string> names(const json& j, const char* key) {
        std::vector<std::string> result;
        const auto& v = member(j, key);
        if (v.is_null()) return result;
        if (!v.is_array()) { fail(std::string(key) + " must be an array of node names"); return result; }
        for (const auto& name : v) {
            if (!name.is_string() || name.get<std::string>().empty()) { fail(std::string(key) + " contains an invalid node name"); continue; }
            result.push_back(name.get<std::string>());
        }
        return result;
    }
    std::string path(const std::string& rel, bool required = true) {
        if (rel.empty()) { if (required) fail("A required asset path is empty"); return ""; }
        if (rel[0] == '/' || rel.find('\\') != std::string::npos || rel.find(':') != std::string::npos || rel.find('\0') != std::string::npos) {
            fail("Only project-relative asset paths are supported: " + rel); return "";
        }
        std::istringstream parts(rel);
        std::string part;
        while (std::getline(parts, part, '/')) {
            if (part == ".." || part.empty()) { fail("Unsafe project path: " + rel); return ""; }
        }
        std::string full = root + "/" + rel;
        if (required && !exists(full)) fail("Missing project file: " + rel);
        return full;
    }
    bool load(const std::string& rel, json& out, bool required) {
        out = json::object();
        const auto full = path(rel, required);
        if (full.empty() || !exists(full)) return false;
        std::ifstream f(full, std::ios::binary | std::ios::ate);
        auto length = f.tellg();
        if (!f || length < 0 || length > 4 * 1024 * 1024) { fail("JSON file is unreadable or exceeds 4 MiB: " + rel); return false; }
        f.seekg(0);
        out = json::parse(f, nullptr, false);
        if (out.is_discarded() || !out.is_object()) { fail("Invalid JSON object: " + rel); out = json::object(); return false; }
        return true;
    }
    std::string file(const json& j, const char* key, const std::string& def = "", bool required = false) {
        auto rel = text(j, key, def);
        return rel.empty() && !required ? "" : path(rel, true);
    }
    glm::mat4 transform(const json& j) {
        const json& nested = member(j, "transform");
        const json& t = nested.is_object() ? nested : j;
        const json& matrix = nested.is_array() ? nested : member(t, "matrix");
        if (!nested.is_null() && !nested.is_array() && !nested.is_object()) fail("transform must be a matrix or an object");
        if (!matrix.is_null()) {
            float v[16];
            if (!values(matrix, "matrix", v, 16)) return glm::mat4(1.0f);
            glm::mat4 m(1.0f);
            for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) m[c][r] = v[c * 4 + r];
            return m;
        }
        auto translation = vec3(t, "translation", vec3(t, "position", glm::vec3(0.0f)));
        auto scale = vec3(t, "scale", glm::vec3(1.0f));
        glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
        if (!member(t, "rotation_deg").is_null()) {
            auto degrees = vec3(t, "rotation_deg", glm::vec3(0));
            rotation = glm::quat(glm::radians(degrees));
        }
        if (!member(t, "rotation").is_null()) {
            float v[4];
            if (values(member(t, "rotation"), "rotation", v, 4)) {
                rotation = glm::quat(v[3], v[0], v[1], v[2]);
                if (glm::length(rotation) < 1e-6f) { fail("rotation quaternion cannot be zero"); rotation = glm::quat(1, 0, 0, 0); }
                else rotation = glm::normalize(rotation);
            }
        }
        return glm::translate(glm::mat4(1), translation) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1), scale);
    }
};

void readEnvironment(Reader& r, const json& e, ProjectConfig& cfg) {
    if (!r.object(e, "environment")) return;
    cfg.hdriPath = r.file(e, "hdri", "", false);
    cfg.iblPath = r.file(e, "ibl", "", false);
    cfg.skyPath = r.file(e, "sky", "", false);
    const auto& lights = member(e, "local_lights");
    if (!lights.is_null()) {
        if (!lights.is_array() || lights.size() > 4) { r.fail("local_lights needs an array of up to four lights"); return; }
        for (const auto& item : lights) {
            if (!r.object(item, "local light")) return;
            PrismLight light;
            light.position = r.vec3(item, "position", light.position);
            light.color = r.vec3(item, "color", light.color);
            light.intensity = r.number(item, "intensity", light.intensity);
            light.range = r.number(item, "range", light.range);
            if (light.range <= 0 || light.intensity < 0 || glm::any(glm::lessThan(light.color, glm::vec3(0))))
                r.fail("Invalid local light intensity, range or color");
            const auto type = r.text(item, "type", "point");
            if (type == "spot") {
                light.direction = r.direction(item, "direction", light.direction);
                const float angle = r.number(item, "cone_degrees", 35);
                if (angle < 1 || angle > 89) r.fail("Spot half angle must be 1 to 89 degrees");
                light.outerCos = std::cos(glm::radians(angle));
                light.innerCos = std::cos(glm::radians(angle * 0.8f));
            } else if (type != "point") r.fail("Use point or spot for local light type");
            cfg.lights.push_back(light);
        }
    }
    cfg.sunDir = r.direction(e, "sun_direction", cfg.sunDir);
    cfg.sunColor = r.vec3(e, "sun_color", cfg.sunColor);
    cfg.sunIntensity = r.number(e, "sun_intensity", cfg.sunIntensity);
    cfg.exposure = r.number(e, "exposure", cfg.exposure);
    cfg.shadowsEnabled=r.boolean(e,"shadows_enabled",cfg.shadowsEnabled);
    cfg.shadowSoftness=r.number(e,"shadow_softness",cfg.shadowSoftness);
    cfg.shadowBias=r.number(e,"shadow_bias",cfg.shadowBias);
    cfg.shadowSlopeBias=r.number(e,"shadow_slope_bias",cfg.shadowSlopeBias);
    if(cfg.shadowSoftness<0 || cfg.shadowSoftness>8 || cfg.shadowBias<0 || cfg.shadowBias>.05f || cfg.shadowSlopeBias<0 || cfg.shadowSlopeBias>.05f)r.fail("Invalid shadow softness/bias");
    cfg.fogDensity = r.number(e, "fog_density", cfg.fogDensity);
    cfg.fogColor = r.vec3(e, "fog_color", cfg.fogColor);
    cfg.fogStart = r.number(e, "fog_start", cfg.fogStart);
    cfg.fogHeightFalloff = r.number(e, "fog_height_falloff", cfg.fogHeightFalloff);
    cfg.foliageSssStrength = r.number(e, "foliage_sss", cfg.foliageSssStrength);
    cfg.canopyDappleStrength = r.number(e, "canopy_dapple", cfg.canopyDappleStrength);
    cfg.godRaysIntensity = r.number(e, "god_rays", cfg.godRaysIntensity);
    cfg.colorGradeWarmth = r.number(e, "warmth", cfg.colorGradeWarmth);
}

void readCinema(Reader& r, const json& c, ProjectConfig& cfg) {
    if (!r.object(c, "cinema")) return;
    cfg.dofEnabled = r.boolean(c, "dof_enabled", cfg.dofEnabled);
    cfg.dofFocusDistance = r.number(c, "dof_focus_distance", cfg.dofFocusDistance);
    cfg.dofAperture = r.number(c, "dof_aperture", cfg.dofAperture);
    cfg.dofMaxBlurPx = r.number(c, "dof_max_blur_px", cfg.dofMaxBlurPx);
    cfg.bloomEnabled = r.boolean(c, "bloom_enabled", cfg.bloomEnabled);
    cfg.bloomThreshold = r.number(c, "bloom_threshold", cfg.bloomThreshold);
    cfg.bloomIntensity = r.number(c, "bloom_intensity", cfg.bloomIntensity);
    cfg.bloomRadius = r.number(c, "bloom_radius", cfg.bloomRadius);
    cfg.vignetteStrength = r.number(c, "vignette", cfg.vignetteStrength);
    cfg.clayRevealEnabled = r.boolean(c, "clay_reveal_enabled", cfg.clayRevealEnabled);
    cfg.clayProgress = r.number(c, "clay_progress", cfg.clayProgress);
    cfg.clayColor = r.vec3(c, "clay_color", cfg.clayColor);
    cfg.clayRoughness = r.number(c, "clay_roughness", cfg.clayRoughness);
    cfg.revealAxis = r.direction(c, "reveal_axis", cfg.revealAxis);
    cfg.revealRange = r.vec2(c, "reveal_range", cfg.revealRange);
    cfg.revealEdgeColor = r.vec3(c, "reveal_edge_color", cfg.revealEdgeColor);
    cfg.revealEdgeWidth = r.number(c, "reveal_edge_width", cfg.revealEdgeWidth);
    if (cfg.dofFocusDistance < 0 || cfg.dofAperture < 0 || cfg.dofMaxBlurPx < 0 || cfg.dofMaxBlurPx > 64)
        r.fail("Invalid cinema DoF settings");
    if (cfg.bloomThreshold < 0 || cfg.bloomIntensity < 0 || cfg.bloomRadius < 0 || cfg.vignetteStrength < 0 || cfg.vignetteStrength > 2.0f)
        r.fail("Invalid cinema bloom or vignette settings");
    if (cfg.clayProgress < 0 || cfg.clayProgress > 1 || cfg.clayRoughness < 0.045f || cfg.clayRoughness > 1.0f || cfg.revealEdgeWidth <= 0)
        r.fail("Invalid cinema clay reveal settings");
}

ParticleEmitterConfig readParticleEmitter(Reader& r,const json& item) {
    ParticleEmitterConfig c;
    c.type = r.text(item, "type", c.type);
    if (c.type == "smoke") {
        c.velocity = glm::vec3(0.0f, 0.85f, 0.0f);
        c.gravity = 0.25f;
        c.color = glm::vec4(0.75f, 0.75f, 0.75f, 0.45f);
        c.size = 0.28f;
        c.lifetime = 2.2f;
    } else if (c.type == "embers" || c.type == "sparks") {
        c.velocity = glm::vec3(0.0f, 1.4f, 0.0f);
        c.gravity = -0.6f;
        c.color = glm::vec4(1.0f, 0.58f, 0.16f, 0.95f);
        c.size = 0.045f;
        c.lifetime = 1.1f;
    } else if (c.type == "pollen") {
        c.velocity = glm::vec3(0.2f, 0.1f, 0.15f);
        c.gravity = 0.0f;
        c.color = glm::vec4(1.0f, 0.92f, 0.65f, 0.50f);
        c.size = 0.035f;
        c.lifetime = 3.0f;
    }
    c.position = r.vec3(item, "position", c.position);
    c.emitterVelocity = r.vec3(item, "emitter_velocity", c.emitterVelocity);
    c.startTime = r.number(item, "start_time", c.startTime);
    c.endTime = r.number(item, "end_time", c.endTime);
    c.count = r.integer(item, "count", c.count);
    c.velocity = r.vec3(item, "velocity", c.velocity);
    c.spread = r.number(item, "spread", c.spread);
    c.gravity = r.number(item, "gravity", c.gravity);
    c.drag = r.number(item, "drag", c.drag);
    c.floorY = r.number(item, "floor_y", c.floorY);
    c.size = r.number(item, "size", c.size);
    c.lifetime = r.number(item, "lifetime", c.lifetime);
    const auto col = member(item, "color");
    if (col.is_array() && col.size() == 4) {
        float rgba[4];
        if (r.values(col, "color", rgba, 4)) c.color = glm::vec4(rgba[0], rgba[1], rgba[2], rgba[3]);
    } else if (col.is_array() && col.size() == 3) {
        float rgb[3];
        if (r.values(col, "color", rgb, 3)) c.color = glm::vec4(rgb[0], rgb[1], rgb[2], c.color.a);
    }
    c.editorName=r.text(item,"name","");
    return c;
}

void readPhysics(Reader& r, const json& ph, ProjectConfig& cfg) {
    if (!r.object(ph, "physics")) return;
    const auto current = member(ph, "water_current");
    if (r.object(current, "water_current")) {
        auto& c = cfg.waterCurrent;
        c.direction = r.direction(current, "direction", c.direction);
        c.speed = r.number(current, "speed_m_s", c.speed);
        if (c.speed < 0 || c.speed > 20 || std::fabs(c.direction.y) > 1e-5f)
            r.fail("water_current requires horizontal direction and speed_m_s from 0 to 20");
    }
    const auto waves = member(ph, "water_waves");
    if (r.object(waves, "water_waves")) {
        auto& w = cfg.waterWaves;
        w.geometryEnabled = r.boolean(waves, "geometry_enabled", w.geometryEnabled);
        w.amplitude = r.number(waves, "amplitude_m", w.amplitude);
        w.wavelength = r.number(waves, "wavelength_m", w.wavelength);
        w.speed = r.number(waves, "speed_scale", w.speed);
        w.direction = r.direction(waves, "direction", w.direction);
        if (w.amplitude < 0 || w.amplitude > 1 || w.wavelength < 0.25f || w.wavelength > 1000 ||
            w.speed < 0 || w.speed > 4 || std::fabs(w.direction.y) > 1e-5f ||
            w.amplitude * 6.2831853f / w.wavelength > 0.6f)
            r.fail("Invalid water_waves amplitude, wavelength, speed or horizontal direction");
    }
    cfg.windStrength = r.number(ph, "wind_strength", cfg.windStrength);
    cfg.windSpeed = r.number(ph, "wind_speed", cfg.windSpeed);
    cfg.windDirection = r.direction(ph, "wind_direction", cfg.windDirection);
    cfg.ambientPollenCount = r.integer(ph, "ambient_pollen", cfg.ambientPollenCount);
    const auto wn = member(ph, "wind_nodes");
    if (wn.is_array()) {
        for (const auto& item : wn) {
            if (item.is_string() && !item.get<std::string>().empty())
                cfg.windNodeNames.push_back(item.get<std::string>());
        }
    }
    const auto sb = member(ph, "spring_bones");
    if (sb.is_array()) {
        for (const auto& item : sb) {
            if (!r.object(item, "spring_bone", true)) continue;
            SpringBoneConfig c;
            c.nodeName = r.text(item, "node");
            c.stiffness = r.number(item, "stiffness", c.stiffness);
            c.damping = r.number(item, "damping", c.damping);
            c.gravity = r.number(item, "gravity", c.gravity);
            c.maxOffset = r.number(item, "max_offset", c.maxOffset);
            if (!c.nodeName.empty()) cfg.springBones.push_back(std::move(c));
        }
    }
    const auto rb = member(ph, "rigid_bodies");
    const auto statics = member(ph, "static_colliders");
    if (!statics.is_null()) {
        if (!statics.is_array() || statics.size() > 256) r.fail("static_colliders must be an array of at most 256 entries");
        else for (const auto& item : statics) {
            if (!r.object(item, "static collider", true)) continue;
            StaticColliderConfig c;
            c.shape = r.text(item, "shape", c.shape);
            c.modelId = r.text(item, "model_id");
            c.nodeName = r.text(item, "node");
            c.fromNodeBounds=r.boolean(item,"from_node_bounds",!c.nodeName.empty());
            c.center = r.vec3(item, "center", c.center);
            c.halfExtents = r.vec3(item, "half_extents", c.halfExtents);
            c.radius = r.number(item, "radius_m", c.radius);
            c.padding = r.number(item, "padding_m", 0);
            c.restitution = r.number(item, "restitution", c.restitution);
            c.friction = r.number(item, "friction", c.friction);
            if ((c.shape != "sphere" && c.shape != "box") || c.radius <= 0 ||
                glm::any(glm::lessThanEqual(c.halfExtents, glm::vec3(0))) || c.padding < 0 || c.padding > 10 ||
                c.restitution < 0 || c.restitution > 1 || c.friction < 0 || c.friction > 2 ||
                ((!c.nodeName.empty() && c.modelId.empty()) || (c.fromNodeBounds && c.nodeName.empty()))) r.fail("Invalid static collider shape, size, material or model_id/node pair");
            cfg.staticColliders.push_back(c);
        }
    }
    if(cfg.staticColliders.size()>256) r.fail("Combined static_colliders limit is 256");
    if(!rb.is_null() && (!rb.is_array() || rb.size()>256))r.fail("rigid_bodies must contain at most 256 entries");
    if (rb.is_array()) {
        for (const auto& item : rb) {
            if (!r.object(item, "rigid_body", true)) continue;
            RigidBodyConfig c;
            c.nodeName = r.text(item, "node");
            c.modelId=r.text(item,"model_id");
            c.editorLinkEnvironment=r.boolean(item,"editor_link_environment",false);
            c.editorLinkMotion=r.boolean(item,"editor_link_motion",false);
            c.detachAt = r.number(item, "detach_at", c.detachAt);
            c.gravity = r.number(item, "gravity", c.gravity);
            c.restitution = r.number(item, "restitution", c.restitution);
            c.friction = r.number(item, "friction", c.friction);
            c.floorY = r.number(item, "floor_y", c.floorY);
            c.radius = r.number(item, "radius", c.radius);
            c.initialVelocity = r.vec3(item, "initial_velocity", c.initialVelocity);
            c.angularVelocity = r.vec3(item, "angular_velocity", c.angularVelocity);
            const auto collision = member(item, "collision");
            if (r.object(collision, "rigid body collision")) {
                c.collisionShape = r.text(collision, "shape", "sphere");
                c.collisionRadius = r.number(collision, "radius_m", c.radius);
                c.collisionHalfLength = r.number(collision, "half_length_m", 0);
                c.collisionAxis = r.direction(collision, "axis", c.collisionAxis);
                if ((c.collisionShape != "sphere" && c.collisionShape != "capsule") || c.collisionRadius < 0.001f ||
                    c.collisionRadius > 10000 || c.collisionHalfLength < 0 || c.collisionHalfLength > 10000 ||
                    (c.collisionShape == "sphere" && c.collisionHalfLength != 0) ||
                    (c.collisionShape == "capsule" && c.collisionHalfLength <= 0))
                    r.fail("Invalid rigid body collision shape, radius or capsule half length");
            }
            const auto buoyancy = member(item, "buoyancy");
            if (r.object(buoyancy, "rigid body buoyancy")) {
                c.buoyancyEnabled = r.boolean(buoyancy, "enabled", false);
                c.densityKgM3 = r.number(buoyancy, "density_kg_m3", c.densityKgM3);
                c.waterDensityKgM3 = r.number(buoyancy, "water_density_kg_m3", c.waterDensityKgM3);
                c.waterLinearDrag = r.number(buoyancy, "linear_drag", c.waterLinearDrag);
                c.waterDragCoefficient = r.number(buoyancy, "drag_coefficient", c.waterDragCoefficient);
                c.waterAngularDrag = r.number(buoyancy, "angular_drag", c.waterAngularDrag);
                c.waveFollow = r.boolean(buoyancy, "wave_follow", c.waveFollow);
                c.waterEffects = r.boolean(buoyancy, "surface_effects", c.waterEffects);
                c.waveTiltStrength = r.number(buoyancy, "wave_tilt_strength", c.waveTiltStrength);
                if (c.radius <= 0 || c.densityKgM3 < 1 || c.densityKgM3 > 100000 ||
                    c.waterDensityKgM3 < 1 || c.waterDensityKgM3 > 10000 ||
                    c.waterLinearDrag < 0 || c.waterLinearDrag > 100 ||
                    c.waterDragCoefficient < 0 || c.waterDragCoefficient > 100 ||
                    c.waterAngularDrag < 0 || c.waterAngularDrag > 100 ||
                    c.waveTiltStrength < 0 || c.waveTiltStrength > 4)
                    r.fail("Invalid rigid body buoyancy density, radius or drag");
            }
            const auto cmin = member(item, "container_min");
            const auto cmax = member(item, "container_max");
            if (cmin.is_array() && cmax.is_array()) {
                c.hasContainer = true;
                c.containerMin = r.vec3(item, "container_min", c.containerMin);
                c.containerMax = r.vec3(item, "container_max", c.containerMax);
            }
            if (!c.nodeName.empty()) cfg.rigidBodies.push_back(std::move(c));
        }
    }
    if(cfg.rigidBodies.size()>256)r.fail("Combined rigid body limit is 256");
    const auto em = member(ph, "emitters");
    if (em.is_array()) {
        for (const auto& item : em) {
            if (!r.object(item, "emitter", true)) continue;
            cfg.particleEmitters.push_back(readParticleEmitter(r,item));
        }
    }
}

void readModels(Reader& r, const json& models, ProjectConfig& cfg) {
    if (models.is_null()) return;
    if (!models.is_array()) { r.fail("models must be an array"); return; }
    for (const auto& m : models) {
        if (!r.object(m, "model", true)) continue;
        ModelEntry model;
        model.id = r.text(m, "id");
        model.path = r.file(m, "path", "", true);
        model.isTerrain = r.boolean(m, "is_terrain", false);
        model.shorelineTerrain = r.boolean(m, "shoreline_terrain", false);
        model.fitShoreline = r.boolean(m, "fit_shoreline", false);
        model.wetMudAlbedo = r.file(m, "wet_mud_albedo");
        model.modelTransform = r.transform(m);
        model.visibleFrom = r.number(m, "visible_from", 0);
        model.visibleUntil = r.number(m, "visible_until", 1e9f);
        model.animationStart = r.number(member(m, "animation"), "start_seconds", model.visibleFrom);
        if(model.visibleFrom<0 || model.visibleUntil<=model.visibleFrom || model.animationStart<0)
            r.fail("Invalid model time window");
        model.disabledNodeNames = r.names(m, "disabled_node_names");
        model.wetTerrainNodeNames = r.names(m, "terrain_nodes");
        cfg.models.push_back(std::move(model));
    }
}

CameraKeyframe readEditorCamera(Reader& r,const json& camera) {
    CameraKeyframe c;
    if(!r.object(camera,"Editor camera",true))return c;
    for(const char* field:{"position","target","fov_deg","ortho_height"})
        if(member(camera,field).is_null())r.fail(std::string("Editor camera missing ")+field);
    c.position=r.vec3(camera,"position",c.position);c.target=r.vec3(camera,"target",c.target);
    c.up=r.vec3(camera,"up",{0,1,0});c.fovDeg=r.number(camera,"fov_deg",42);
    c.orthoHeight=r.number(camera,"ortho_height",0);
    c.nearClip=r.number(camera,"near",c.orthoHeight>0?.0005f:.05f);c.farClip=r.number(camera,"far",200);
    c.aspect=r.number(camera,"aspect",0);
    const auto d=c.target-c.position;
    if(glm::any(glm::greaterThan(glm::abs(c.position),glm::vec3(10000))) ||
       glm::any(glm::greaterThan(glm::abs(c.target),glm::vec3(10000))) ||
       c.fovDeg<2 || c.fovDeg>178 || (c.orthoHeight!=0 && (c.orthoHeight<.01f || c.orthoHeight>1000)) ||
       glm::length(d)<.01f || glm::length(c.up)<.0001f ||
       glm::length(glm::cross(glm::normalize(d),glm::normalize(c.up)))<.0001f ||
       c.nearClip<=0 || c.farClip<=c.nearClip || c.farClip>1e7f || c.aspect<0 || c.aspect>100)
        r.fail("Invalid editor camera pose or lens");
    return c;
}
#include "StudioConfig.inc"

// Optional editor layer. Source files and their authored animation stay intact.
void readSceneEdits(Reader& r,ProjectConfig& cfg,const std::string& overrideLayer) {
    json doc;
    if(!overrideLayer.empty()) {
        if(overrideLayer.size()>4*1024*1024){r.fail("Editor layer exceeds 4 MiB");return;}
        doc=json::parse(overrideLayer,nullptr,false);
        if(doc.is_discarded() || !doc.is_object()){r.fail("Invalid editor layer");return;}
    } else {
        if(!exists(cfg.rootDir+"/scene_edits.json"))return;
        if(!r.load("scene_edits.json",doc,true))return;
    }
    if(r.integer(doc,"version",0)!=1){r.fail("Unsupported scene editor version");return;}
    cfg.editorPhysicsLinked=r.boolean(doc,"physics_linked",false);
    cfg.editorLive=!overrideLayer.empty() && r.boolean(doc,"_live_geometry",false);
    const auto& rows=member(doc,"objects");
    const auto original=cfg.models;const auto colliders=cfg.staticColliders;
    if(!rows.is_array() || rows.size()<original.size() || rows.size()>1024) {
        r.fail("Invalid scene editor object list");return;
    }
    std::unordered_set<std::string> ids;
    for(const auto& m:original)if(!m.id.empty())ids.insert(m.id);
    std::vector<ModelEntry> edited;
    for(size_t i=0;i<rows.size();++i) {
        const auto& row=rows[i];if(!r.object(row,"editor object",true))continue;
        const int source=r.integer(row,"source_index",-1);
        const auto copy=r.text(row,"copy_id","");
        if(source<0 || size_t(source)>=original.size() ||
           (i<original.size() && (size_t(source)!=i || !copy.empty())) ||
           (i>=original.size() && (copy.empty() || copy.size()>120 || !ids.insert(copy).second))) {
            r.fail("Invalid editor source or duplicate model id");continue;
        }
        auto m=original[size_t(source)];
        m.editorBaseTransform=m.modelTransform;m.editorSourceIndex=source;m.editorCopyId=copy;m.editorSourceId=m.id;
        m.editorHidden=!r.boolean(row,"visible",true);
        const auto& timing=member(row,"timing");
        if(!timing.is_null() && r.object(timing,"Editor model timing",true)) {
            m.visibleFrom=r.number(timing,"from",m.visibleFrom);m.visibleUntil=r.number(timing,"until",m.visibleUntil);
            m.animationStart=r.number(timing,"animation_start",m.animationStart);
            if(m.visibleFrom<0 || m.visibleUntil<=m.visibleFrom || m.animationStart<0 || m.visibleUntil>7200)
                r.fail("Invalid editor model timing");
        }
        const auto& transform=member(row,"transform");
        if(!transform.is_null() && !transform.is_object())r.fail("Editor transform must be an object");
        const auto scale=r.vec3(transform,"scale",glm::vec3(1));
        if(glm::any(glm::lessThan(scale,glm::vec3(.001f))) || glm::any(glm::greaterThan(scale,glm::vec3(1000))))
            r.fail("Editor scale must be from 0.001 to 1000");
        const glm::vec3 pivot(m.modelTransform[3]);
        // Keep the editor delta directly: unrelated flat/singular source models
        // need no inverse. Rigid-body/node-proxy handoff validates its own source.
        m.editorDelta=glm::translate(glm::mat4(1),pivot)*r.transform(row)*glm::translate(glm::mat4(1),-pivot);
        m.modelTransform=m.editorDelta*m.modelTransform;
        if(!copy.empty()) {
            const auto old=m.id;m.id=copy;
            if(!cfg.editorPhysicsLinked && !old.empty())for(auto c:colliders)if(c.modelId==old){c.modelId=copy;c.editorGeneratedCopy=true;cfg.staticColliders.push_back(c);}
        }
        edited.push_back(std::move(m));
    }
    if(cfg.staticColliders.size()>256)r.fail("Editor duplicates exceed static collider limit");
    const auto& links=member(doc,"physics_links");
    if(!links.is_null()) {
        if(!links.is_array() || links.size()>512)r.fail("Invalid editor physics links");
        else {std::unordered_set<std::string> seen;for(const auto& link:links) {
            const auto kind=r.text(link,"kind"),key=r.text(link,"model_key");const int index=r.integer(link,"index",-1);
            bool found=false;for(const auto& m:edited)if(key==("source:"+std::to_string(m.editorSourceIndex)) || (!m.editorCopyId.empty() && key=="copy:"+m.editorCopyId))found=true;
            if(!found || !seen.insert(kind+":"+std::to_string(index)).second){r.fail("Missing/duplicate physics link target");continue;}
            if(kind=="body" && index>=0 && size_t(index)<cfg.rigidBodies.size()) {
                auto& body=cfg.rigidBodies[index];
                const bool environment=r.boolean(link,"environment",body.editorLinkEnvironment),motion=r.boolean(link,"motion",body.editorLinkMotion);
                if(cfg.editorPhysicsLinked){body.editorModelKey=key;body.editorLinkEnvironment=environment;body.editorLinkMotion=motion;}
            }
            else if(kind=="collider" && index>=0 && size_t(index)<colliders.size()) {if(cfg.editorPhysicsLinked)cfg.staticColliders[index].editorModelKey=key;}
            else r.fail("Physics link index is outside source configuration");
        }}
    }
    StudioReader studio{r,cfg,edited};studio.read(doc);
    const auto& lighting=member(doc,"lighting");
    if(!lighting.is_null()) {
        if(r.object(lighting,"Editor lighting",true)) {
            json environment=json::object();
            for(const char* key:{"sun_direction","sun_color","sun_intensity","exposure","shadows_enabled","shadow_softness","shadow_bias","shadow_slope_bias","local_lights"}) {
                if(member(lighting,key).is_null())r.fail(std::string("Missing editor lighting field: ")+key);
                else environment[key]=lighting[key];
            }
            auto next=cfg;next.lights.clear();readEnvironment(r,environment,next);
            if(next.sunIntensity<0 || next.sunIntensity>1e6f || next.exposure<.001f || next.exposure>1e6f ||
                glm::any(glm::lessThan(next.sunColor,glm::vec3(0))) || glm::any(glm::greaterThan(next.sunColor,glm::vec3(1e6f))))r.fail("Invalid editor lighting values");
            for(const auto& light:next.lights)if(light.intensity>1e6f || light.range<.001f || light.range>1e6f ||
                glm::any(glm::greaterThan(glm::abs(light.position),glm::vec3(1e6f))) || glm::any(glm::greaterThan(light.color,glm::vec3(1e6f))))r.fail("Editor light exceeds supported bounds");
            cfg.sunDir=next.sunDir;cfg.sunColor=next.sunColor;cfg.sunIntensity=next.sunIntensity;cfg.exposure=next.exposure;
            cfg.shadowsEnabled=next.shadowsEnabled;cfg.shadowSoftness=next.shadowSoftness;cfg.shadowBias=next.shadowBias;cfg.shadowSlopeBias=next.shadowSlopeBias;
            cfg.lights=std::move(next.lights);cfg.editorLightingEnabled=true;
            studio.lighting(lighting);
        }
    }
    const auto& sequences=member(doc,"clip_sequences");
    if(!sequences.is_null()) {
        if(!sequences.is_array() || sequences.size()>128)r.fail("At most 128 clip sequences are supported");
        else {std::unordered_set<std::string> targets;size_t total=0;for(const auto& row:sequences) {
            if(!r.object(row,"Clip sequence",true))continue;
            const auto key=r.text(row,"model_key");int target=-1;
            for(size_t i=0;i<edited.size();++i){const auto& m=edited[i];if(key==(m.editorCopyId.empty()?"source:"+std::to_string(m.editorSourceIndex):"copy:"+m.editorCopyId))target=int(i);}
            if(target<0 || !targets.insert(key).second){r.fail("Missing/duplicate clip sequence model");continue;}
            auto& m=edited[size_t(target)];m.sequenceEnabled=r.boolean(row,"enabled",true);
            const auto& segments=member(row,"segments");
            if(!segments.is_array() || segments.empty() || segments.size()>32){r.fail("Sequence needs 1-32 segments");continue;}
            total+=segments.size();if(total>2048){r.fail("Too many sequence segments");break;}
            float previousEnd=-1;std::unordered_set<std::string> ids;
            for(const auto& value:segments) {
                if(!r.object(value,"Clip segment",true))continue;
                ModelClipSegment s;s.id=r.text(value,"id");auto& c=s.clip;c.overridden=true;
                c.index=r.integer(value,"index",-1);c.speed=r.number(value,"speed",1);c.loop=r.boolean(value,"loop",false);
                c.from=r.number(value,"from",0);c.until=r.number(value,"until",-1);c.start=r.number(value,"start",-1);
                s.end=r.number(value,"end",-1);s.fade=r.number(value,"fade",0);
                if(s.id.empty() || s.id.size()>120 || !ids.insert(s.id).second || c.index<0 || c.index>=256 || c.speed<.01f || c.speed>100 ||
                    c.from<0 || c.from>7200 || (c.until!=-1 && (c.until<=c.from || c.until>7200)) || c.start<0 || c.start<previousEnd ||
                    s.end<=c.start || s.end>cfg.durationSec || s.fade<0 || s.fade>s.end-c.start || (m.sequence.empty() && s.fade!=0))r.fail("Invalid/overlapping clip sequence segment");
                previousEnd=s.end;m.sequence.push_back(std::move(s));
            }
        }}
    }
    const auto& clips=member(doc,"animation_clips");
    if(!clips.is_null()) {
        if(!clips.is_array() || clips.size()>1024)r.fail("Invalid animation clip overrides");
        else {std::unordered_set<std::string> seen;for(const auto& row:clips) {
            if(!r.object(row,"Model animation clip",true))continue;
            const auto key=r.text(row,"model_key");int target=-1;
            for(size_t i=0;i<edited.size();++i){const auto& m=edited[i];if(key==(m.editorCopyId.empty()?"source:"+std::to_string(m.editorSourceIndex):"copy:"+m.editorCopyId))target=int(i);}
            if(target<0 || !seen.insert(key).second){r.fail("Missing or duplicate animation clip model");continue;}
            auto& c=edited[size_t(target)].clip;c.overridden=true;c.index=r.integer(row,"index",0);
            c.speed=r.number(row,"speed",1);c.from=r.number(row,"from",0);c.until=r.number(row,"until",-1);
            c.start=r.number(row,"start",0);c.offset=r.number(row,"offset",0);
            c.loop=r.boolean(row,"loop",false);c.playing=r.boolean(row,"playing",true);
            if(c.index<0 || c.index>=256 || c.speed<.01f || c.speed>100 || c.from<0 || c.from>7200 ||
                (c.until!=-1 && (c.until<=c.from || c.until>7200)) || c.start<0 || c.start>cfg.durationSec || c.offset<0 || c.offset>7200)
                r.fail("Invalid clip index, speed, trim, start or playhead");
        }}
    }
    const auto& tracks=member(doc,"model_tracks");
    if(!tracks.is_null()) {
        if(!tracks.is_array() || tracks.size()>128)r.fail("Editor supports at most 128 model tracks");
        else {std::unordered_set<std::string> seen;size_t total=0;for(const auto& row:tracks) {
            if(!r.object(row,"Editor model track",true))continue;
            const auto key=r.text(row,"model_key");EditorModelTrack track;
            for(size_t i=0;i<edited.size();++i) {
                const auto& m=edited[i];const auto identity=m.editorCopyId.empty()?"source:"+std::to_string(m.editorSourceIndex):"copy:"+m.editorCopyId;
                if(identity==key)track.model=int(i);
            }
            if(track.model<0 || !seen.insert(key).second){r.fail("Missing or duplicate model track target");continue;}
            track.enabled=r.boolean(row,"enabled",true);const auto& keys=member(row,"keys");
            if(!keys.is_array() || keys.empty() || keys.size()>512){r.fail("Model track needs 1-512 keys");continue;}
            total+=keys.size();if(total>4096){r.fail("Model animation exceeds 4096 total keys");break;}
            float previous=-1;
            for(const auto& item:keys) {
                if(!r.object(item,"Editor transform key",true))continue;
                EditorTransformKey k;k.time=r.number(item,"time",-1);k.easing=r.text(item,"easing","smooth");
                k.translation=r.vec3(item,"translation",{0,0,0});k.rotationDegrees=r.vec3(item,"rotation_deg",{0,0,0});k.scale=r.vec3(item,"scale",{1,1,1});
                for(const char* field:{"translation","rotation_deg","scale"})if(member(item,field).is_null())r.fail("Missing model key transform");
                if(k.time<0 || k.time>cfg.durationSec || k.time-previous<=.0001f ||
                    glm::any(glm::greaterThan(glm::abs(k.translation),glm::vec3(1e6f))) || glm::any(glm::greaterThan(glm::abs(k.rotationDegrees),glm::vec3(1e6f))) ||
                    glm::any(glm::lessThan(k.scale,glm::vec3(.001f))) || glm::any(glm::greaterThan(k.scale,glm::vec3(1000))) ||
                    (k.easing!="linear" && k.easing!="smooth" && k.easing!="cut" && k.easing!="bezier"))r.fail("Invalid model animation key");
                const auto& curve=member(item,"bezier");
                if(k.easing=="bezier" || !curve.is_null()) {
                    float values[4]={.25f,.1f,.25f,1};
                    if(r.values(curve,"model key Bezier",values,4)) {
                        k.bezier={values[0],values[1],values[2],values[3]};
                        for(float v:values)if(v<0 || v>1)r.fail("Bezier controls must be 0-1");
                    }
                }
                previous=k.time;track.keys.push_back(k);
            }
            cfg.editorModelTracks.push_back(std::move(track));
        }}
    }
    const auto& camera=member(doc,"camera");
    if(!camera.is_null()) {cfg.editorCamera=readEditorCamera(r,camera);cfg.editorCameraEnabled=true;}
    const auto& keys=member(doc,"camera_track");
    if(!keys.is_null()) {
        if(!keys.is_array() || keys.size()>512)r.fail("Editor camera track needs up to 512 keys");
        else for(const auto& item:keys) {
            auto c=readEditorCamera(r,item);c.time=r.number(item,"time",-1);
            const bool legacyCut=r.boolean(item,"cut",false);
            const auto easing=r.text(item,"easing",legacyCut?"cut":"smooth");
            if(easing!="smooth" && easing!="linear" && easing!="cut")r.fail("Camera easing must be smooth, linear or cut");
            c.cut=legacyCut || easing=="cut";c.linear=!c.cut && easing=="linear";
            if(c.time<0 || c.time>cfg.durationSec)r.fail("Camera key outside duration");
            if(!cfg.editorCameraKeys.empty() && c.time<=cfg.editorCameraKeys.back().time)r.fail("Camera keys must be unique and sorted");
            cfg.editorCameraKeys.push_back(c);
        }
        if(!cfg.editorCameraKeys.empty())cfg.editorCameraEnabled=true;
    }
    const auto& follow=member(doc,"follow");
    if(!follow.is_null() && r.object(follow,"Editor tracking",true)) {
        cfg.editorFollowModel=r.integer(follow,"model",-1);cfg.editorFollowNode=r.integer(follow,"node",-1);
        if(cfg.editorFollowModel<0 || size_t(cfg.editorFollowModel)>=edited.size() || cfg.editorFollowNode< -1)
            r.fail("Invalid camera follow target");
    }
    const auto& nodes=member(doc,"nodes");
    if(!nodes.is_null()) {
        if(!nodes.is_array() || nodes.size()>4096)r.fail("Editor node limit exceeded");
        else {std::unordered_set<std::string> nodeIds;for(const auto& row:nodes) {
            if(!r.object(row,"Editor node",true))continue;
            EditorNodeEdit n;n.model=r.integer(row,"model",-1);n.node=r.integer(row,"node",-1);
            if(!nodeIds.insert(std::to_string(n.model)+":"+std::to_string(n.node)).second)r.fail("Duplicate editor node");
            const auto& transform=member(row,"transform");
            if(!r.object(transform,"Editor node transform",true))continue;
            for(const char* key:{"translation","rotation_deg","scale"})if(member(transform,key).is_null())r.fail("Missing editor node transform vector");
            const auto position=r.vec3(transform,"translation",{0,0,0}),rotation=r.vec3(transform,"rotation_deg",{0,0,0});
            if(glm::any(glm::greaterThan(glm::abs(position),glm::vec3(1e6))) || glm::any(glm::greaterThan(glm::abs(rotation),glm::vec3(1e6))))r.fail("Editor node offset is too large");
            n.name=r.text(row,"name");n.visible=r.boolean(row,"visible",true);n.transform=r.transform(row);
            const auto scale=r.vec3(member(row,"transform"),"scale",{1,1,1});
            if(n.model<0 || size_t(n.model)>=edited.size() || n.node<0 || n.node>1000000 || n.name.size()>4096 ||
                glm::any(glm::lessThan(scale,glm::vec3(.001f))) || glm::any(glm::greaterThan(scale,glm::vec3(1000))))r.fail("Invalid editor node");
            cfg.editorNodes.push_back(n);
        }}
    }
    const auto& effects=member(doc,"effects");
    if(!effects.is_null()) {
        if(!effects.is_array() || effects.size()>256)r.fail("Invalid editor effects");
        else for(const auto& row:effects) {
            const int i=r.integer(row,"index",-1);
            if(i<0 || size_t(i)>=cfg.particleEmitters.size()){r.fail("Invalid editor effect index");continue;}
            auto& effect=cfg.particleEmitters[i];effect.startTime=r.number(row,"from",effect.startTime);
            effect.endTime=r.number(row,"until",effect.endTime);
            if(effect.startTime<0 || effect.endTime<=effect.startTime || effect.endTime>cfg.durationSec)r.fail("Invalid editor effect window");
            effect.editorConfiguredCount=effect.count;effect.editorEnabled=r.boolean(row,"enabled",true);if(!effect.editorEnabled)effect.count=0;
        }
    }
    const auto& vfx=member(doc,"vfx");
    if(!vfx.is_null() && r.object(vfx,"Editor VFX",true)) {
        if(!member(vfx,"ambient_pollen").is_null()) {
            cfg.ambientPollenCount=r.integer(vfx,"ambient_pollen",cfg.ambientPollenCount);
            if(cfg.ambientPollenCount<0 || cfg.ambientPollenCount>256)r.fail("Ambient pollen must be 0-256");
        }
        const auto& emitters=member(vfx,"emitters");
        if(!emitters.is_null()) {
            if(!emitters.is_array() || emitters.size()>256)r.fail("At most 256 VFX editor entries");
            else {std::unordered_set<std::string> seen;std::unordered_map<std::string,size_t> sources;
                for(size_t i=0;i<cfg.authoredParticleEmitters.size();++i)sources.emplace("source:"+std::to_string(i),i);
                for(const auto& row:emitters) {
                    if(!r.object(row,"VFX emitter",true))continue;
                    const auto key=r.text(row,"key");const auto source=sources.find(key);const bool copy=key.rfind("copy:",0)==0;
                    if(key.empty() || key.size()>125 || (source==sources.end() && (!copy || key.size()<=5)) || !seen.insert(key).second){r.fail("Invalid/duplicate VFX emitter identity");continue;}
                    const bool removed=r.boolean(row,"removed",false);
                    if(removed) {
                        if(source==sources.end()){r.fail("Only source VFX supports removal tombstones");continue;}
                        auto& emitter=cfg.particleEmitters[source->second];emitter.editorRemoved=true;emitter.editorEnabled=false;continue;
                    }
                    for(const char* field:{"type","position","emitter_velocity","velocity","start_time","end_time","count","spread","gravity","drag","floor_y","color","size","lifetime","enabled"})
                        if(member(row,field).is_null())r.fail(std::string("Missing VFX field: ")+field);
                    auto c=readParticleEmitter(r,row);c.editorKey=key;c.editorEnabled=r.boolean(row,"enabled",true);
                    if(c.editorName.size()>120 || (c.type!="smoke" && c.type!="dust" && c.type!="sparks" && c.type!="embers" && c.type!="pollen" && c.type!="fire") ||
                        c.startTime<0 || c.endTime<=c.startTime || c.endTime>cfg.durationSec || c.count<0 || c.count>640 ||
                        c.spread<0 || c.spread>10000 || std::fabs(c.gravity)>1000 || c.drag<0 || c.drag>100 || std::fabs(c.floorY)>1e6f ||
                        c.size<.001f || c.size>1000 || c.lifetime<.1f || c.lifetime>7200 ||
                        glm::any(glm::greaterThan(glm::abs(c.position),glm::vec3(1e6f))) || glm::any(glm::greaterThan(glm::abs(c.velocity),glm::vec3(10000))) ||
                        glm::any(glm::greaterThan(glm::abs(c.emitterVelocity),glm::vec3(10000))) ||
                        glm::any(glm::lessThan(c.color,glm::vec4(0))) || glm::any(glm::greaterThan(glm::vec3(c.color),glm::vec3(1e6f))) || c.color.a>1)
                        r.fail("Invalid VFX emitter parameters");
                    if(!member(row,"color").is_array() || member(row,"color").size()!=4)r.fail("Editor VFX color must be RGBA");
                    const auto& link=member(row,"attachment");
                    if(!link.is_null() && r.object(link,"VFX attachment",true)) {
                        for(const char* field:{"model_key","node","name","offset","rotation_deg"})if(member(link,field).is_null())r.fail("Incomplete VFX attachment");
                        c.modelKey=r.text(link,"model_key");c.node=r.integer(link,"node",-1);c.nodeName=r.text(link,"name");
                        bool found=false;for(const auto& m:edited)if(c.modelKey==(m.editorCopyId.empty()?"source:"+std::to_string(m.editorSourceIndex):"copy:"+m.editorCopyId))found=true;
                        c.localOffset=r.vec3(link,"offset",glm::vec3(0));c.localRotation=r.vec3(link,"rotation_deg",glm::vec3(0));
                        if(!found || c.node< -1 || c.node>1000000 || c.nodeName.size()>16384 ||
                            glm::any(glm::greaterThan(glm::abs(c.localOffset),glm::vec3(1e6f))) || glm::any(glm::greaterThan(glm::abs(c.localRotation),glm::vec3(1e6f))))r.fail("Invalid VFX attachment");
                    }
                    studio.particles(row,c);
                    const auto& keys=member(row,"keys");
                    if(!keys.is_null()) {
                        if(!keys.is_array() || keys.size()>128)r.fail("At most 128 VFX keys per emitter");
                        else {float previous=-1;for(const auto& key:keys) {
                            if(!r.object(key,"VFX key",true))continue;
                            for(const char* field:{"time","size","intensity","color","velocity"})if(member(key,field).is_null())r.fail("Incomplete VFX key");
                            VfxKey k;k.time=r.number(key,"time",0);k.size=r.number(key,"size",c.size);k.intensity=r.number(key,"intensity",1);k.velocity=r.vec3(key,"velocity",c.velocity);
                            float color[4];if(r.values(member(key,"color"),"VFX key color",color,4))k.color={color[0],color[1],color[2],color[3]};
                            if(k.time<=previous || k.time<0 || k.time>cfg.durationSec || k.size<.001f || k.size>1000 || k.intensity<0 || k.intensity>1 ||
                                glm::any(glm::greaterThan(glm::abs(k.velocity),glm::vec3(10000))) || glm::any(glm::lessThan(k.color,glm::vec4(0))) ||
                                glm::any(glm::greaterThan(glm::vec3(k.color),glm::vec3(1e6f))) || k.color.a>1)r.fail("Invalid VFX animation key");
                            previous=k.time;c.keys.push_back(k);
                        }}
                    }
                    if(r.boolean(row,"use_authored_timing",false)) {
                        if(source==sources.end()){r.fail("Created VFX has no authored timing");continue;}
                        const auto& original=cfg.authoredParticleEmitters[source->second];c.startTime=original.startTime;c.endTime=original.endTime;c.editorEnabled=original.count>0;
                    }
                    cfg.hasTrail|=c.worldTrail && c.editorEnabled && c.count>0;
                    if(source!=sources.end())cfg.particleEmitters[source->second]=std::move(c);
                    else {
                        c.editorStableSeed=true;c.editorSeed=2166136261u;for(unsigned char ch:key){c.editorSeed^=ch;c.editorSeed*=16777619u;}
                        cfg.particleEmitters.push_back(std::move(c));
                    }
                }
            }
        }
    }
    if(cfg.editorCameraEnabled)cfg.useEmbeddedCamera=false;
    if(r.ok())cfg.models=std::move(edited);
}

void readKeys(Reader& r, const json& timeline, ProjectConfig& cfg, bool cameras) {
    const auto& camera = member(timeline, "camera_keyframes");
    if (cameras && !camera.is_null()) {
        if (!camera.is_array()) r.fail("camera_keyframes must be an array");
        else for (const auto& k : camera) {
            if (!r.object(k, "camera keyframe", true)) continue;
            CameraKeyframe key;
            key.time = r.number(k, "time", 0);
            key.position = r.vec3(k, "position", key.position);
            key.target = r.vec3(k, "target", key.target);
            key.fovDeg = r.number(k, "fov_deg", key.fovDeg);
            key.orthoHeight = r.number(k,"ortho_height",0.0f);
            key.cut = r.boolean(k,"cut",false);
            key.focusDistance = r.number(k, "focus_distance", 0.0f);
            key.aperture = r.number(k, "aperture", -1.0f);
            if(key.orthoHeight<0 || key.focusDistance<0) r.fail("ortho_height and focus_distance cannot be negative");
            if (key.time < 0 || key.fovDeg <= 1 || key.fovDeg >= 179 || glm::length(key.position - key.target) < 1e-6f) r.fail("Invalid camera keyframe time, direction or field of view");
            cfg.cameraKeys.push_back(key);
        }
    }
    const auto& cinema = member(timeline, "cinema_keyframes");
    if (!cinema.is_null()) {
        if (!cinema.is_array()) r.fail("cinema_keyframes must be an array");
        else for (const auto& k : cinema) {
            if (!r.object(k, "cinema keyframe", true)) continue;
            CinemaKeyframe key;
            key.time = r.number(k, "time", 0);
            key.focusDistance = r.number(k, "focus_distance", -1.0f);
            key.aperture = r.number(k, "aperture", -1.0f);
            key.bloomIntensity = r.number(k, "bloom_intensity", -1.0f);
            key.clayProgress = r.number(k, "clay_progress", -1.0f);
            key.cut = r.boolean(k, "cut", false);
            if (key.time < 0) r.fail("Cinema keyframe time must be non-negative");
            if (key.clayProgress > 1.0f) r.fail("Cinema clay_progress must be <= 1.0");
            cfg.cinemaKeys.push_back(key);
        }
    }
    const auto& emitter = member(timeline, "emitter_keyframes");
    if (!emitter.is_null()) {
        if (!emitter.is_array()) r.fail("emitter_keyframes must be an array");
        else for (const auto& k : emitter) {
            if (!r.object(k, "emitter keyframe", true)) continue;
            EmitterKeyframe key;
            key.time = r.number(k, "time", 0);
            key.active = r.boolean(k, "active", true);
            key.flowScale = r.number(k, "flow_scale", 1);
            if (key.time < 0 || key.flowScale < 0) r.fail("Emitter times and flow_scale must be non-negative");
            cfg.emitterKeys.push_back(key);
        }
    }
    std::stable_sort(cfg.cameraKeys.begin(), cfg.cameraKeys.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    std::stable_sort(cfg.cinemaKeys.begin(), cfg.cinemaKeys.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    std::stable_sort(cfg.emitterKeys.begin(), cfg.emitterKeys.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
}

void readOutput(Reader& r, const json& o, ProjectConfig& cfg, bool legacy) {
    if (!r.object(o, legacy ? "output" : "output_defaults")) return;
    cfg.defaultWidth = r.integer(o, "width", cfg.defaultWidth);
    int portraitHeight = static_cast<int>(std::lround(cfg.defaultWidth * 16.0 / 9.0));
    if (portraitHeight % 2) ++portraitHeight;
    cfg.defaultHeight = r.integer(o, "height", legacy ? portraitHeight : cfg.defaultHeight);
    cfg.defaultFps = r.integer(o, "fps", cfg.defaultFps);
    const char* secondsKey = legacy ? "seconds" : "duration_seconds";
    cfg.durationSec = r.number(o, secondsKey, cfg.durationSec);
    if (member(o, secondsKey).is_null() && !member(o, "total_frames").is_null()) {
        int frames = r.integer(o, "total_frames", cfg.totalFrames);
        if (cfg.defaultFps > 0) cfg.durationSec = float(frames) / cfg.defaultFps;
    }
}

void readPreset(Reader& r, const json& p, QualityPreset& preset) {
    if (!r.object(p, "quality preset")) return;
    int primary = r.integer(p, "primary_particles", static_cast<int>(preset.primaryParticles));
    int splash = r.integer(p, "splash_particles", r.integer(p, "secondary_splash_particles", static_cast<int>(preset.splashParticles)));
    if (primary < 1 || primary > 200000 || splash < 0 || splash > 100000) r.fail("Particle count exceeds supported preset limits");
    else { preset.primaryParticles = static_cast<uint32_t>(primary); preset.splashParticles = static_cast<uint32_t>(splash); }
    preset.fluidBufferScale = r.number(p, "fluid_buffer_scale", preset.fluidBufferScale);
    preset.solverIterations = r.integer(p, "solver_iterations", preset.solverIterations);
    preset.substepsPerFrame = r.integer(p, "substeps_per_frame", preset.substepsPerFrame);
    if (preset.fluidBufferScale < .125f || preset.fluidBufferScale > 1 || preset.solverIterations < 1 || preset.solverIterations > 32 || preset.substepsPerFrame < 1 || preset.substepsPerFrame > 32) r.fail("Invalid fluid quality preset");
}

std::string entry(Reader& r, const json& entries, const char* name, const std::string& fallback) {
    // Real Water ZIPs use conventional names; entry_files may override them.
    auto value = member(entries, name);
    if (value.is_null()) value = member(entries, (std::string(name) + "_json").c_str());
    if (value.is_null()) return fallback;
    if (!value.is_string()) { r.fail(std::string("entry_files.") + name + " must be text"); return fallback; }
    return value.get<std::string>();
}
void validateFileMap(Reader& r, const json& map, const char* name) {
    if (!r.object(map, name)) return;
    for (auto it = map.begin(); it != map.end(); ++it) {
        if (!it.value().is_string()) r.fail(std::string(name) + "." + it.key() + " must be a relative file path");
        else r.path(it.value().get<std::string>());
    }
}
}

std::string ProjectConfig::shaderPath(const std::string& filename) const {
    return rootDir + "/shaders/" + filename;
}

bool ProjectConfig::loadFromDirectory(const std::string& projectDir, int style,const std::string& editorLayer) {
    *this = ProjectConfig{};
    look = style;
    // Apply profile defaults before parsing so a project's explicit choices still win.
    if (look != 2) {
        sunColor = glm::vec3(1);
        exposure = 1;
        fogColor = glm::vec3(0.78f, 0.82f, 0.88f);
        fogDensity = canopyDappleStrength = godRaysIntensity = colorGradeWarmth = 0;
        foliageSssStrength = 0.15f;
        ambientPollenCount = 0;
    }
    rootDir = projectDir;
    Reader r{rootDir, ""};
    const bool legacy = exists(rootDir + "/project.json");
    json manifest, scene, timeline, water, entries;
    if (legacy) {
        if (!r.load("project.json", manifest, true)) { lastError_ = r.error; return false; }
        if (r.integer(manifest, "version", 1) != 1) r.fail("Unsupported project.json version (expected 1)");
        projectName = r.text(manifest, "name", r.text(manifest, "project_name", "Animated GLB Project"));
        fluidEnabled = false;
        useEmbeddedCamera = r.boolean(manifest, "use_embedded_camera", true);
        animationIndex = r.integer(manifest, "animation_index", 0);
        loopAnimation = r.boolean(manifest, "loop_animation", false);
        readOutput(r, member(manifest, "output"), *this, true);
        readEnvironment(r, member(manifest, "environment"), *this);
        readCinema(r, member(manifest, "cinema"), *this);
        readPhysics(r, member(manifest, "physics"), *this);
        ModelEntry model;
        model.id = "animated_scene";
        model.path = r.file(manifest, "renderAsset", "", true);
        model.modelTransform = r.transform(manifest);
        model.disabledNodeNames = r.names(manifest, "disabled_node_names");
        models.push_back(std::move(model));
        water = member(manifest, "water");
        if (r.object(water, "water")) {
            fluidEnabled = r.boolean(water, "enabled", false);
            if (fluidEnabled) {
                auto disabled = r.names(water, "disable_baked_nodes");
                models[0].disabledNodeNames.insert(models[0].disabledNodeNames.end(), disabled.begin(), disabled.end());
                models[0].wetTerrainNodeNames = r.names(water, "terrain_nodes");
                models[0].wetMudAlbedo = r.file(water, "wet_mud_albedo");
                entries = member(water, "files");
                validateFileMap(r, entries, "water.files");
            }
        }
        readKeys(r, manifest, *this, true);
        const auto explicitTimeline = r.text(manifest, "timeline");
        if (!explicitTimeline.empty() && r.load(explicitTimeline, timeline, true)) {
            readCinema(r, member(timeline, "cinema"), *this);
            readPhysics(r, member(timeline, "physics"), *this);
            readKeys(r, timeline, *this, true);
        }
        readModels(r, member(manifest, "models"), *this);
    } else {
        if (!r.load("manifest.json", manifest, true)) { lastError_ = r.error; return false; }
        projectName = r.text(manifest, "project_name", "GPU Water Project");
        fluidEnabled = r.boolean(manifest, "fluid_enabled", true);
        useEmbeddedCamera = r.boolean(manifest, "use_embedded_camera", false);
        animationIndex = r.integer(manifest, "animation_index", 0);
        loopAnimation = r.boolean(manifest, "loop_animation", false);
        readOutput(r, member(manifest, "output_defaults"), *this, false);
        readCinema(r, member(manifest, "cinema"), *this);
        readPhysics(r, member(manifest, "physics"), *this);
        entries = member(manifest, "entry_files");
        validateFileMap(r, entries, "entry_files");
        validateFileMap(r, member(manifest, "shaders"), "shaders");
        if (r.load(entry(r, entries, "scene", "scene.json"), scene, true)) {
            readEnvironment(r, member(scene, "environment"), *this);
            readCinema(r, member(scene, "cinema"), *this);
            readPhysics(r, member(scene, "physics"), *this);
            readModels(r, member(scene, "models"), *this);
            useEmbeddedCamera = r.boolean(scene, "use_embedded_camera", useEmbeddedCamera);
        }
        if (r.load(entry(r, entries, "timeline", "timeline.json"), timeline, false)) {
            readOutput(r, timeline, *this, false);
            readCinema(r, member(timeline, "cinema"), *this);
            readPhysics(r, member(timeline, "physics"), *this);
            readKeys(r, timeline, *this, true);
        }
        water = member(manifest, "water");
    }
    fluidStartSec = r.number(water, "start_seconds", 0.0f);
    fluidTimeOffsetSec = r.number(water, "time_offset_seconds", r.number(water, "timeOffsetSec", fluidStartSec));
    fluidEndSec = r.number(water, "end_seconds", durationSec);
    if (animationIndex < 0) r.fail("animation_index cannot be negative");
    if (defaultWidth < 16 || defaultWidth > 8192 || defaultHeight < 16 || defaultHeight > 8192 || defaultWidth % 2 || defaultHeight % 2) r.fail("Output width/height must be even values from 16 to 8192");
    if (defaultFps < 1 || defaultFps > 120 || durationSec <= 0 || durationSec > 7200) r.fail("Output requires fps 1–120 and duration greater than 0, at most 7200 seconds");
    if (fluidStartSec < 0 || fluidTimeOffsetSec < 0 || fluidTimeOffsetSec > fluidStartSec || fluidEndSec < fluidStartSec || fluidEndSec > durationSec) r.fail("Invalid water start/end/time offset");
    if (sunIntensity < 0 || exposure <= 0 || glm::any(glm::lessThan(sunColor, glm::vec3(0)))) r.fail("Invalid environment lighting values");
    if (r.ok()) totalFrames = std::max(1, static_cast<int>(std::lround(double(durationSec) * defaultFps)));

    if (fluidEnabled) {
        std::string dir = r.text(water, "config_dir", "fluid");
        // Validate the directory lexically via a child filename, then resolve
        // each individual file. Assets referenced by these files remain root-relative.
        r.path(dir + "/emitter.json", false);
        json emitter, sim, col, wmat, wet;
        r.load(entry(r, entries, "emitter", dir + "/emitter.json"), emitter, true);
        r.load(entry(r, entries, "simulation", dir + "/simulation.json"), sim, true);
        r.load(entry(r, entries, "collision", dir + "/collision.json"), col, true);
        r.load(entry(r, entries, "water_material", dir + "/water_material.json"), wmat, false);
        r.load(entry(r, entries, "wetness", dir + "/wetness.json"), wet, false);
        const auto waterTimeline = r.text(water, "timeline");
        if (!waterTimeline.empty()) {
            emitterKeys.clear();
            json keys;
            if (r.load(waterTimeline, keys, true)) readKeys(r, keys, *this, false);
        }
        emitterPos = r.vec3(emitter, "position", emitterPos);
        emitterDir = r.direction(emitter, "direction", emitterDir);
        emitterRight = r.direction(emitter, "right_axis", emitterRight);
        pipeInnerRadius = r.number(emitter, "inner_radius_m", pipeInnerRadius);
        dischargeVelocity = r.number(emitter, "discharge_velocity_ms", dischargeVelocity);
        emitRate = r.number(emitter, "particle_emission_rate_per_sec", emitRate);
        turbulence = r.number(emitter, "turbulence_intensity", turbulence);
        particleLifetime = r.number(emitter, "particle_lifetime_sec", particleLifetime);
        gravity = r.vec3(sim, "gravity", gravity);
        domainMin = r.vec3(sim, "domain_min", domainMin);
        domainMax = r.vec3(sim, "domain_max", domainMax);
        particleRadius = r.number(sim, "particle_radius_m", particleRadius);
        smoothingH = r.number(sim, "smoothing_radius_h_m", smoothingH);
        cellSize = r.number(sim, "grid_cell_size_m", cellSize);
        maxParticlesPerCell = r.integer(sim, "max_particles_per_cell", maxParticlesPerCell);
        restDensity = r.number(sim, "rest_density_kg_m3", restDensity);
        vorticityEps = r.number(sim, "vorticity_epsilon", vorticityEps);
        xsphViscosity = r.number(sim, "xsph_viscosity", xsphViscosity);
        scorrK = r.number(sim, "surface_tension_scorr_k", scorrK);
        scorrDqRatio = r.number(sim, "surface_tension_dq_ratio", scorrDqRatio);
        scorrN = r.number(sim, "surface_tension_n", scorrN);
        cfmEpsilon = r.number(sim, "cfm_epsilon", cfmEpsilon);
        const auto& presets = member(sim, "quality_presets");
        readPreset(r, member(presets, "LOW"), presetLow);
        readPreset(r, member(presets, "MEDIUM"), presetMedium);
        readPreset(r, member(presets, "HIGH"), presetHigh);
        readPreset(r, member(presets, "low"), presetLow);
        readPreset(r, member(presets, "medium"), presetMedium);
        readPreset(r, member(presets, "high"), presetHigh);
        const auto& pc = member(col, "pipe_collider");
        if (r.object(pc, "pipe_collider")) {
            pipeStart = r.vec3(pc, "start_center", pipeStart);
            pipeEnd = r.vec3(pc, "end_center", pipeEnd);
            pipeOuterRadius = r.number(pc, "outer_radius_m", pipeOuterRadius);
            pipeWallThickness = r.number(pc, "wall_thickness_m", pipeWallThickness);
        }
        const auto& th = member(col, "terrain_heightfield");
        if (r.object(th, "terrain_heightfield")) {
            terrainHeightfieldPath = r.file(th, "texture", "", true);
            const auto& b = member(th, "bounds");
            if (r.object(b, "terrain bounds")) terrainBounds = glm::vec4(r.number(b, "minX", -3), r.number(b, "minZ", -3), r.number(b, "sizeX", 6), r.number(b, "sizeZ", 6));
            const auto& hr = member(th, "height_range");
            if (r.object(hr, "height_range")) terrainHeightRange = glm::vec2(r.number(hr, "minY", -.3f), r.number(hr, "maxY", .3f));
            splashThresholdSpeed = r.number(th, "splash_threshold_speed_ms", splashThresholdSpeed);
        }
        const auto& stoneList = member(col, "stone_colliders");
        if (!stoneList.is_null()) {
            if (!stoneList.is_array() || stoneList.size() > 8) r.fail("At most 8 stone_colliders are supported");
            else for (const auto& s : stoneList) {
                if (!r.object(s, "stone collider", true)) continue;
                StoneCollider stone;
                stone.center = r.vec3(s, "center", stone.center);
                stone.radius = r.number(s, "radius", .06f);
                if (stone.radius <= 0) r.fail("Stone radius must be positive");
                stones.push_back(stone);
            }
        }
        ior = r.number(wmat, "ior", ior);
        absorptionRgb = r.vec3(wmat, "absorption_rgb", absorptionRgb);
        refractionScale = r.number(wmat, "refraction_scale", refractionScale);
        specularStrength = r.number(wmat, "specular_strength", specularStrength);
        foamThreshold = r.number(wmat, "foam_threshold", foamThreshold);
        const auto& nf = member(wmat, "narrow_range_filter");
        if (r.object(nf, "narrow_range_filter")) {
            filterMaxPx = r.integer(nf, "max_filter_size_px", filterMaxPx);
            filterScale = r.number(nf, "filter_scale", filterScale);
            filterThresholdRatio = r.number(nf, "threshold_ratio", filterThresholdRatio);
            filterPasses = r.integer(nf, "passes", filterPasses);
        }
        wetnessRate = r.number(wet, "wetness_accumulation_rate", wetnessRate);
        if (member(wet, "resolution").is_array()) {
            float size[2];
            if (r.values(member(wet, "resolution"), "wetness resolution", size, 2)) {
                if (size[0] != size[1] || size[0] != std::floor(size[0]) || size[0] < 16 || size[0] > 2048) r.fail("Wetness resolution must be a square integer size from 16 to 2048");
                else wetnessRes = static_cast<int>(size[0]);
            }
        } else wetnessRes = r.integer(wet, "resolution", wetnessRes);
        if (pipeInnerRadius <= 0 || dischargeVelocity < 0 || emitRate < 0 || particleLifetime <= 0 || turbulence < 0) r.fail("Invalid fluid emitter values");
        if (particleRadius <= 0 || smoothingH <= 0 || cellSize <= 0 || restDensity <= 0 || cfmEpsilon <= 0 || maxParticlesPerCell < 1 || maxParticlesPerCell > 256 || glm::any(glm::lessThanEqual(domainMax, domainMin))) r.fail("Invalid fluid domain, particle or solver values");
        if (terrainBounds.z <= 0 || terrainBounds.w <= 0 || terrainHeightRange.y < terrainHeightRange.x || pipeOuterRadius <= 0 || pipeWallThickness < 0 || wetnessRate < 0 || wetnessRes < 16 || wetnessRes > 2048) r.fail("Invalid collision or wetness settings");
        if (ior < 1 || ior > 3 || glm::any(glm::lessThan(absorptionRgb, glm::vec3(0))) || refractionScale < 0 || specularStrength < 0 || filterMaxPx < 1 || filterMaxPx > 64 || filterScale <= 0 || filterThresholdRatio <= 0 || filterPasses < 0 || filterPasses > 16) r.fail("Invalid water optical/filter settings");
        if (r.ok()) {
            glm::vec3 extent = (domainMax - domainMin) / cellSize;
            double cells = std::max(8.0, std::ceil(double(extent.x))) * std::max(8.0, std::ceil(double(extent.y))) * std::max(8.0, std::ceil(double(extent.z)));
            if (cells * maxParticlesPerCell * sizeof(uint32_t) > 512.0 * 1024 * 1024) r.fail("Fluid grid requires over 512 MiB; increase grid_cell_size_m or reduce domain bounds");
        }
    }
    for(size_t i=0;i<particleEmitters.size();++i){auto& e=particleEmitters[i];e.editorKey="source:"+std::to_string(i);e.editorEnabled=e.count>0;if(e.editorName.empty())e.editorName=e.type+" "+std::to_string(i+1);}
    authoredParticleEmitters=particleEmitters;authoredAmbientPollenCount=ambientPollenCount;
    authoredLighting=currentLighting();
    if(r.ok())readSceneEdits(r,*this,editorLayer);
    for(const auto& body:rigidBodies)if(!body.modelId.empty() && body.editorModelKey.empty()) {
        bool found=false;for(const auto& m:models)if(m.id==body.modelId || (editorPhysicsLinked && m.editorSourceId==body.modelId))found=true;
        if(!found)r.fail("Rigid body model_id not found: "+body.modelId);
    }
    lastError_ = r.error;
    return r.ok();
}

namespace {
float editorCurve(const EditorTransformKey& destination,float value) {
    value=glm::clamp(value,0.f,1.f);
    if(destination.easing=="cut")return 0;
    if(value<=0)return 0;
    if(value>=1)return 1;
    if(destination.easing=="linear")return value;
    if(destination.easing!="bezier")return value*value*(3-2*value);
    const auto p=destination.bezier;
    const auto cubic=[](float t,float a,float b){const float u=1-t;return 3*u*u*t*a+3*u*t*t*b+t*t*t;};
    float lo=0,hi=1;for(int i=0;i<24;i++){const float mid=(lo+hi)*.5f;if(cubic(mid,p.x,p.z)<value)lo=mid;else hi=mid;}
    return cubic((lo+hi)*.5f,p.y,p.w);
}
}
SceneLighting ProjectConfig::currentLighting() const {
    SceneLighting value;value.direction=sunDir;value.color=sunColor;value.intensity=sunIntensity;value.exposure=exposure;
    value.shadows=shadowsEnabled;value.softness=shadowSoftness;value.bias=shadowBias;value.slopeBias=shadowSlopeBias;value.lights=lights;return value;
}
float ProjectConfig::modelClipTime(size_t model,float seconds,float clipDuration) const {
    if(model>=models.size())return std::max(0.f,seconds);
    const auto& m=models[model];const auto& c=m.clip;
    if(!c.overridden)return std::max(0.f,seconds-m.animationStart);
    const double end=c.until<0?clipDuration:c.until,span=std::max(0.0,end-c.from);
    double elapsed=c.offset+(c.playing?std::max(0.0,double(seconds)-c.start)*c.speed:0.0);
    if(c.loop && span>0)elapsed=std::fmod(elapsed,span);else elapsed=std::min(elapsed,span);
    return float(c.from+elapsed);
}
glm::mat4 ProjectConfig::editorModelDelta(size_t model,float seconds) const {
    if(model>=models.size())return glm::mat4(1);
    const auto& m=models[model];
    const auto found=std::find_if(editorModelTracks.begin(),editorModelTracks.end(),[&](const auto& t){return t.model==int(model) && t.enabled && !t.keys.empty();});
    if(found==editorModelTracks.end())return m.editorDelta;
    const auto& keys=found->keys;
    auto next=std::upper_bound(keys.begin(),keys.end(),seconds,[](float time,const auto& key){return time<key.time;});
    const auto& a=next==keys.begin()?keys.front():*(next-1);
    const auto& b=next==keys.end()?a:*next;
    const float t=next==keys.begin() || next==keys.end()?0:editorCurve(b,(seconds-a.time)/(b.time-a.time));
    auto qa=glm::quat(glm::radians(a.rotationDegrees)),qb=glm::quat(glm::radians(b.rotationDegrees));
    const auto rotation=glm::normalize(glm::slerp(qa,qb,t));
    const glm::vec3 pivot(m.editorBaseTransform[3]);
    return glm::translate(glm::mat4(1),pivot)*glm::translate(glm::mat4(1),glm::mix(a.translation,b.translation,t))*
        glm::mat4_cast(rotation)*glm::scale(glm::mat4(1),glm::mix(a.scale,b.scale,t))*glm::translate(glm::mat4(1),-pivot);
}
glm::mat4 ProjectConfig::editorModelTransform(size_t model,float seconds) const {
    if(model>=models.size())return glm::mat4(1);
    const auto& m=models[model];
    // No sidecar means editorBaseTransform is unset; preserve the authored root.
    if(m.editorSourceIndex<0)return m.modelTransform;
    return editorModelDelta(model,seconds)*m.editorBaseTransform;
}
CameraKeyframe ProjectConfig::editorShot(float time) const {
    if(editorCameraKeys.empty())return editorCamera;
    auto next=std::upper_bound(editorCameraKeys.begin(),editorCameraKeys.end(),time,[](float t,const CameraKeyframe& c){return t<c.time;});
    if(next==editorCameraKeys.begin())return *next;
    const auto& a=*(next-1);if(next==editorCameraKeys.end() || next->cut)return a;
    const auto& b=*next;float t=(time-a.time)/(b.time-a.time);if(!b.linear)t=t*t*(3-2*t);
    auto c=a;c.position=glm::mix(a.position,b.position,t);c.target=glm::mix(a.target,b.target,t);
    c.up=glm::mix(a.up,b.up,t);c.fovDeg=glm::mix(a.fovDeg,b.fovDeg,t);
    // Projection mode changes are cuts to avoid a singular transition through ortho height 0.
    c.orthoHeight=(a.orthoHeight>0)==(b.orthoHeight>0)?glm::mix(a.orthoHeight,b.orthoHeight,t):a.orthoHeight;
    return c;
}
void ProjectConfig::evaluateCamera(float timeSec, glm::vec3& outPos, glm::vec3& outTarget, float& outFov, float* orthoHeight) const {
    if(orthoHeight)*orthoHeight=0.0f;
    if(editorCameraEnabled) {
        const auto shot=editorShot(timeSec);
        outPos=shot.position;outTarget=shot.target;outFov=shot.fovDeg;
        if(orthoHeight)*orthoHeight=shot.orthoHeight;
        return;
    }
    if (cameraKeys.empty()) { outPos = {0.6f, 0.9f, 1.5f}; outTarget = {0.3f, 0.4f, 0}; outFov = 42; return; }
    auto next = std::upper_bound(cameraKeys.begin(), cameraKeys.end(), timeSec, [](float t, const CameraKeyframe& k) { return t < k.time; });
    if (next == cameraKeys.begin()) { outPos = next->position; outTarget = next->target; outFov = next->fovDeg; if(orthoHeight)*orthoHeight=next->orthoHeight; return; }
    auto prev = next - 1;
    if (next == cameraKeys.end()) { outPos = prev->position; outTarget = prev->target; outFov = prev->fovDeg; if(orthoHeight)*orthoHeight=prev->orthoHeight; return; }
    float t = (timeSec - prev->time) / std::max(1e-5f, next->time - prev->time);
    float s = next->cut?0.0f:t*t*(3-2*t);
    outPos = glm::mix(prev->position, next->position, s);
    outTarget = glm::mix(prev->target, next->target, s);
    outFov = glm::mix(prev->fovDeg, next->fovDeg, s);
    if(orthoHeight)*orthoHeight=glm::mix(prev->orthoHeight,next->orthoHeight,s);
}

void ProjectConfig::evaluateCinema(float timeSec, float autoFocusDistance,
                                   float& outFocusDistance, float& outAperture,
                                   float& outBloomIntensity, float& outClayProgress) const {
    const float baseFocus = dofFocusDistance > 0.0f ? dofFocusDistance : std::max(0.1f, autoFocusDistance);
    outFocusDistance = baseFocus;
    outAperture = dofEnabled ? dofAperture : 0.0f;
    outBloomIntensity = bloomEnabled ? bloomIntensity : 0.0f;
    outClayProgress = clayRevealEnabled ? clayProgress : 1.0f;

    // Optional camera-keyframe DoF focus pulls
    if (dofEnabled && !cameraKeys.empty()) {
        auto next = std::upper_bound(cameraKeys.begin(), cameraKeys.end(), timeSec, [](float t, const CameraKeyframe& k) { return t < k.time; });
        auto resolveFocus = [&](const CameraKeyframe& k) { return k.focusDistance > 0.0f ? k.focusDistance : baseFocus; };
        auto resolveAp = [&](const CameraKeyframe& k) { return k.aperture >= 0.0f ? k.aperture : outAperture; };
        if (next == cameraKeys.begin()) {
            outFocusDistance = resolveFocus(*next);
            outAperture = resolveAp(*next);
        } else {
            auto prev = next - 1;
            if (next == cameraKeys.end()) {
                outFocusDistance = resolveFocus(*prev);
                outAperture = resolveAp(*prev);
            } else {
                float t = (timeSec - prev->time) / std::max(1e-5f, next->time - prev->time);
                float s = next->cut ? 0.0f : t * t * (3.0f - 2.0f * t);
                outFocusDistance = glm::mix(resolveFocus(*prev), resolveFocus(*next), s);
                outAperture = glm::mix(resolveAp(*prev), resolveAp(*next), s);
            }
        }
    }

    // Dedicated cinema_keyframes override (focus pulls, bloom swells, clay-to-code reveal)
    if (!cinemaKeys.empty()) {
        auto next = std::upper_bound(cinemaKeys.begin(), cinemaKeys.end(), timeSec, [](float t, const CinemaKeyframe& k) { return t < k.time; });
        auto pick = [](float v, float fallback) { return v >= 0.0f ? v : fallback; };
        if (next == cinemaKeys.begin()) {
            if (dofEnabled) { outFocusDistance = pick(next->focusDistance, outFocusDistance); outAperture = pick(next->aperture, outAperture); }
            if (bloomEnabled) outBloomIntensity = pick(next->bloomIntensity, outBloomIntensity);
            if (clayRevealEnabled) outClayProgress = std::clamp(pick(next->clayProgress, outClayProgress), 0.0f, 1.0f);
        } else {
            auto prev = next - 1;
            if (next == cinemaKeys.end()) {
                if (dofEnabled) { outFocusDistance = pick(prev->focusDistance, outFocusDistance); outAperture = pick(prev->aperture, outAperture); }
                if (bloomEnabled) outBloomIntensity = pick(prev->bloomIntensity, outBloomIntensity);
                if (clayRevealEnabled) outClayProgress = std::clamp(pick(prev->clayProgress, outClayProgress), 0.0f, 1.0f);
            } else {
                float t = (timeSec - prev->time) / std::max(1e-5f, next->time - prev->time);
                float s = next->cut ? 0.0f : t * t * (3.0f - 2.0f * t);
                if (dofEnabled) {
                    outFocusDistance = glm::mix(pick(prev->focusDistance, outFocusDistance), pick(next->focusDistance, outFocusDistance), s);
                    outAperture = glm::mix(pick(prev->aperture, outAperture), pick(next->aperture, outAperture), s);
                }
                if (bloomEnabled) {
                    outBloomIntensity = glm::mix(pick(prev->bloomIntensity, outBloomIntensity), pick(next->bloomIntensity, outBloomIntensity), s);
                }
                if (clayRevealEnabled) {
                    outClayProgress = std::clamp(glm::mix(pick(prev->clayProgress, outClayProgress), pick(next->clayProgress, outClayProgress), s), 0.0f, 1.0f);
                }
            }
        }
    }
}

void ProjectConfig::evaluateEmitter(float localTimeSec, bool& outActive, float& outFlowScale) const {
    const float sceneTime = localTimeSec + fluidTimeOffsetSec;
    if (!fluidEnabled || sceneTime < fluidStartSec || sceneTime >= fluidEndSec) { outActive = false; outFlowScale = 0; return; }
    if (emitterKeys.empty()) { outActive = true; outFlowScale = 1; return; }
    auto next = std::upper_bound(emitterKeys.begin(), emitterKeys.end(), localTimeSec, [](float t, const EmitterKeyframe& k) { return t < k.time; });
    if (next == emitterKeys.begin()) { outActive = next->active; outFlowScale = next->flowScale; return; }
    auto prev = next - 1;
    outActive = prev->active; // Boolean states change AT a keyframe, never half-way.
    if (next == emitterKeys.end()) outFlowScale = prev->flowScale;
    else {
        float t = (localTimeSec - prev->time) / std::max(1e-5f, next->time - prev->time);
        outFlowScale = glm::mix(prev->flowScale, next->flowScale, t);
    }
    if (!outActive) outFlowScale = 0;
}
