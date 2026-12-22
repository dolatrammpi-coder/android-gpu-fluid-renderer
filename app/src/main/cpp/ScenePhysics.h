#pragma once
#include "ParticleMesh.h"

#include "GltfRuntime.h"
#include "ProjectConfig.h"
#include "EditorPhysics.h"
#include "WaterBodyPhysics.h"
#include "RigidWaterEffects.h"
#include <GLES3/gl32.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace scenephysics {

inline std::string toLowerAscii(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline bool isFoliageNodeName(const std::string& name, const std::vector<std::string>& explicitNodes) {
    if (name.empty()) return false;
    for (const auto& target : explicitNodes) {
        if (target == name) return true;
    }
    const std::string low = toLowerAscii(name);
    static const char* kKeywords[] = {
        "grass", "fern", "bush", "leaf", "leaves", "foliage",
        "canopy", "plant", "shrub", "vine", "flower", "weed", "twig"
    };
    for (const char* kw : kKeywords) {
        if (low.find(kw) != std::string::npos) return true;
    }
    return false;
}

struct SpringState {
    glm::vec3 tipPos{0.0f};
    glm::vec3 velocity{0.0f};
    bool initialized = false;
    glm::vec3 previousTarget{0};
    float sampleTime = 0;
};

struct RigidState {
    RigidBodyConfig linkedConfig;
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::quat restRotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 angularVelocity{0.0f};
    glm::vec3 scale{1.0f};
    bool detached = false;
    RigidWaterEffectState waterEffects;
    float wetLine = -1e6f, lastWet = -1e6f;
};

struct ParticleVertex {
    glm::vec3 position;
    float size;
    glm::vec4 color;
    glm::vec2 style{0};
};

inline float hash01(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return float(x & 0x00FFFFFFu) / float(0x01000000u);
}

inline uint32_t birthSeed(const ParticleEmitterConfig& e,size_t index,int i) {
    return (e.editorStableSeed?e.editorSeed:uint32_t(index*997u))+uint32_t(i)*131u+17u;
}
inline float birthTime(const ParticleEmitterConfig& e,size_t index,int i) {
    const float jitter=hash01(birthSeed(e,index,i));
    const float fraction=(e.type=="smoke" || e.type=="fire")?
        (float(i)+jitter*.85f)/float(std::clamp(e.count,1,640)):jitter;
    return e.startTime+fraction*std::max(e.endTime-e.startTime,1e-6f);
}
class ScenePhysicsSystem {
public:
    void resetSimulation() {
        springs_.clear();
        rigids_.clear();
        clocks_.clear();
        waterEvents_.clear();
        lastFrameTime_ = -1.0f;
    }

    // Called once before any asset is stepped. A rewind resets the whole scene
    // once; another asset at the same timestamp must never consume/reset its dt.
    void beginFrame(float seconds) {
        if (lastFrameTime_ >= 0 && seconds < lastFrameTime_) resetSimulation();
        lastFrameTime_ = seconds;
        waterEvents_.erase(std::remove_if(waterEvents_.begin(), waterEvents_.end(),
            [seconds](const WaterDisturbance& e) { return seconds - e.time >= 2.8f; }), waterEvents_.end());
    }

    const std::vector<WaterDisturbance>& waterEvents() const { return waterEvents_; }

    // Store the waterline relative to the body, so a raised log dries above
    // the river instead of leaving its wet band fixed at world height.
    glm::vec2 wetMaterial(size_t model, size_t node, size_t body) const {
        const auto it=rigids_.find((uint64_t(model)<<32)|(uint64_t(node)<<16)|(body&0xffffu));
        if(it==rigids_.end() || !it->second.detached)return {0,0};
        const auto& st=it->second;
        const float age=lastFrameTime_-st.lastWet;
        return {st.position.y+st.wetLine,1-glm::smoothstep(0.f,4.f,age)};
    }

    bool effectiveBody(size_t model,size_t node,size_t body,RigidBodyConfig& out) const {
        const auto it=rigids_.find((uint64_t(model)<<32)|(uint64_t(node)<<16)|(body&0xffffu));
        if(it==rigids_.end() || !it->second.detached)return false;
        out=it->second.linkedConfig;return true;
    }

    using WaterSampler = std::function<WaterBodySample(const glm::vec3&, float)>;

    using BodyPrepare = std::function<bool(int,float,glm::mat4&,RigidBodyConfig&)>;

    // Apply deterministic Rigid-Body Drop/Bounce & Spring-Bone Secondary Physics
    // right after glTF keyframe sampling.
    bool stepAsset(const ProjectConfig& cfg, size_t modelIndex, gltfruntime::SceneAnimation& timeline,
                   float timeSec, const WaterSampler& sampleWater = {},
                   const std::vector<StaticCollider>& obstacles = {},const BodyPrepare& prepare = {}) {
        if (cfg.springBones.empty() && cfg.rigidBodies.empty()) return true;
        const float visibleFrom = modelIndex < cfg.models.size() ? cfg.models[modelIndex].visibleFrom : 0;
        const float animationStart = modelIndex < cfg.models.size() ? cfg.models[modelIndex].animationStart : 0;
        const auto ticks = clocks_[modelIndex].advance(timeSec, visibleFrom);

        bool anyNodeModified = false;

        // 1. Rigid-Body Drop & Bounce Physics
        for (size_t rbIdx = 0; rbIdx < cfg.rigidBodies.size(); ++rbIdx) {
            const auto& sourceCfg = cfg.rigidBodies[rbIdx];
            if (sourceCfg.nodeName.empty() || !editorphysics::matches(cfg,modelIndex,sourceCfg.editorModelKey,sourceCfg.modelId)) continue;
            for (int nodeIdx : timeline.order) {
                auto& node = timeline.nodes[size_t(nodeIdx)];
                if (!node.active || node.name != sourceCfg.nodeName) continue;
                const uint64_t key = (uint64_t(modelIndex) << 32) | (uint64_t(nodeIdx) << 16) | uint64_t(rbIdx & 0xFFFFu);
                auto& st = rigids_[key];
                auto rbCfg=st.detached?st.linkedConfig:sourceCfg;

                if (timeSec < rbCfg.detachAt) {
                    st.detached = false;
                    continue;
                }
                if (!st.detached) {
                    st.detached = true;
                    st.waterEffects = {};
                    // Sample the actual handoff instant once. Taking the last
                    // render frame's pose makes a moving body's release position
                    // depend on whether it was exported at 24, 30, 60 or 120 FPS.
                    auto authored = timeline;
                    authored.sample(std::max(0.0f, std::max(rbCfg.detachAt, visibleFrom) - animationStart));
                    glm::mat4 m = authored.nodes[size_t(nodeIdx)].world;
                    if(prepare && !prepare(nodeIdx,std::max(rbCfg.detachAt,visibleFrom),m,rbCfg))return false;
                    st.linkedConfig=rbCfg;
                    st.position = glm::vec3(m[3]);
                    glm::vec3 sx(glm::length(glm::vec3(m[0])), glm::length(glm::vec3(m[1])), glm::length(glm::vec3(m[2])));
                    st.scale = cfg.editorPhysicsLinked?sx:glm::max(sx, glm::vec3(1e-4f));
                    glm::mat3 rotM(glm::vec3(m[0]) / st.scale.x, glm::vec3(m[1]) / st.scale.y, glm::vec3(m[2]) / st.scale.z);
                    st.rotation = glm::normalize(glm::quat_cast(rotM));
                    st.restRotation = st.rotation;
                    st.velocity = rbCfg.initialVelocity;
                    st.angularVelocity = rbCfg.angularVelocity;
                }

                // Fixed substep integration for stable bounce & settling
                for (int s = 0; s < ticks.count; ++s) {
                    const double end = ticks.first + s * PhysicsTicks::step;
                    const float h = float(end - std::max(end - PhysicsTicks::step, double(rbCfg.detachAt)));
                    if (h <= 0) continue;
                    auto water=rbCfg.buoyancyEnabled && sampleWater
                        ?sampleWaterFootprint(rbCfg,st.position,st.rotation,float(end),sampleWater):WaterBodySample{};
                    const auto surfaceBefore = water;
                    if (!rbCfg.waveFollow) {
                        water.level -= water.displacement;
                        water.normal = glm::vec3(0, 1, 0);
                        water.velocity-=water.waveVelocity;
                        water.velocity.y = 0;
                    }
                    const auto previousPosition = st.position;
                    const auto incomingVelocity = st.velocity;
                    StaticImpact collision;
                    integrateWaterVelocity(rbCfg, water, st.position.y, h, st.velocity, st.angularVelocity);
                    integrateWaveTilt(rbCfg, water, st.position.y, h, st.rotation, st.restRotation, st.angularVelocity);
                    moveAgainstStatics(rbCfg,st.rotation,st.position,st.velocity,st.angularVelocity,h,obstacles,&collision);

                    // Optional container floor (e.g., tub/bucket catching falling honeycomb)
                    const auto support = proxyExtent(rbCfg,st.rotation);
                    float activeFloor = rbCfg.floorY + support.y;
                    if (rbCfg.hasContainer &&
                        st.position.x >= rbCfg.containerMin.x && st.position.x <= rbCfg.containerMax.x &&
                        st.position.z >= rbCfg.containerMin.z && st.position.z <= rbCfg.containerMax.z) {
                        activeFloor = std::max(activeFloor, rbCfg.containerMin.y + support.y);
                        // Keep inside container walls once below rim
                        if (st.position.y < rbCfg.containerMax.y) {
                            if (st.position.x - support.x < rbCfg.containerMin.x) {
                                st.position.x = rbCfg.containerMin.x + support.x;
                                st.velocity.x = std::fabs(st.velocity.x) * rbCfg.restitution;
                            } else if (st.position.x + support.x > rbCfg.containerMax.x) {
                                st.position.x = rbCfg.containerMax.x - support.x;
                                st.velocity.x = -std::fabs(st.velocity.x) * rbCfg.restitution;
                            }
                            if (st.position.z - support.z < rbCfg.containerMin.z) {
                                st.position.z = rbCfg.containerMin.z + support.z;
                                st.velocity.z = std::fabs(st.velocity.z) * rbCfg.restitution;
                            } else if (st.position.z + support.z > rbCfg.containerMax.z) {
                                st.position.z = rbCfg.containerMax.z - support.z;
                                st.velocity.z = -std::fabs(st.velocity.z) * rbCfg.restitution;
                            }
                        }
                    }

                    if (st.position.y < activeFloor) {
                        st.position.y = activeFloor;
                        if (st.velocity.y < -0.15f) {
                            st.velocity.y = -st.velocity.y * rbCfg.restitution;
                        } else {
                            st.velocity.y = 0.0f;
                        }
                        const float damp = std::max(0.0f, 1.0f - rbCfg.friction * h * 8.0f);
                        st.velocity.x *= damp;
                        st.velocity.z *= damp;
                        st.angularVelocity *= damp;
                    }

                    const float angSpeed = glm::length(st.angularVelocity);
                    if (angSpeed > 1e-4f) {
                        const glm::quat dq = glm::angleAxis(angSpeed * h, st.angularVelocity / angSpeed);
                        st.rotation = glm::normalize(dq * st.rotation);
                    }
                    // Rotation may bring a capsule tip into contact after the
                    // translation sweep; correct that overlap before rendering.
                    separateStatics(rbCfg,st.rotation,st.position,st.velocity,st.angularVelocity,obstacles,&collision);
                    st.position.y = std::max(st.position.y,rbCfg.floorY+proxyExtent(rbCfg,st.rotation).y);
                    const auto afterWater = rbCfg.buoyancyEnabled && sampleWater
                        ? sampleWater(st.position, float(end)) : WaterBodySample{};
                    if(afterWater.wet && afterWater.level >= st.position.y-proxyExtent(rbCfg,st.rotation).y) {
                        const float depth=afterWater.level-st.position.y;
                        if(float(end)-st.lastWet>4.f)st.wetLine=depth;
                        else st.wetLine=std::max(depth,st.wetLine-h*.08f);
                        st.lastWet=float(end);
                    }
                    emitRigidWaterEffects(rbCfg, key, st.waterEffects, float(end), previousPosition,
                        st.position, st.rotation, st.velocity, st.angularVelocity, incomingVelocity,
                        surfaceBefore, afterWater, collision, [&](const WaterDisturbance& event) { recordWaterEvent(event); });
                }

                const glm::mat4 newWorld =
                    glm::translate(glm::mat4(1.0f), st.position) *
                    glm::mat4_cast(st.rotation) *
                    glm::scale(glm::mat4(1.0f), st.scale);
                const glm::mat4 delta = newWorld * glm::inverse(node.world);
                propagateSubtree(timeline, nodeIdx, delta);
                anyNodeModified = true;
            }
        }

        // 2. Spring-Bone Secondary Physics (Hair, Kurta, Veil, Hanging Props)
        for (size_t spIdx = 0; spIdx < cfg.springBones.size(); ++spIdx) {
            const auto& spCfg = cfg.springBones[spIdx];
            if (spCfg.nodeName.empty()) continue;
            for (int nodeIdx : timeline.order) {
                auto& node = timeline.nodes[size_t(nodeIdx)];
                if (!node.active || node.name != spCfg.nodeName) continue;
                const uint64_t key = (uint64_t(modelIndex) << 32) | (uint64_t(nodeIdx) << 16) | uint64_t(spIdx & 0xFFFFu);
                auto& st = springs_[key];
                const glm::vec3 targetPos = glm::vec3(node.world[3]);

                if (!st.initialized) {
                    st.tipPos = targetPos;
                    st.velocity = glm::vec3(0.0f);
                    st.initialized = true;
                    st.previousTarget = targetPos;
                    st.sampleTime = timeSec;
                }

                const float h = float(PhysicsTicks::step);
                for (int s = 0; s < ticks.count; ++s) {
                    const double end = ticks.first + s * PhysicsTicks::step;
                    const float alpha = timeSec > st.sampleTime
                        ? glm::clamp(float((end - st.sampleTime) / (timeSec - st.sampleTime)), 0.0f, 1.0f) : 1.0f;
                    const glm::vec3 target = glm::mix(st.previousTarget, targetPos, alpha);
                    const glm::vec3 disp = target - st.tipPos;
                    const glm::vec3 force = disp * spCfg.stiffness - st.velocity * spCfg.damping + glm::vec3(0.0f, -spCfg.gravity, 0.0f);
                    st.velocity += force * h;
                    st.tipPos += st.velocity * h;
                    const auto delta = st.tipPos - target;
                    const float length = glm::length(delta);
                    if (length > spCfg.maxOffset && length > 1e-5f)
                        st.tipPos = target + delta * (spCfg.maxOffset / length);
                }
                st.previousTarget = targetPos;
                st.sampleTime = timeSec;

                glm::vec3 offset = st.tipPos - targetPos;
                const float len = glm::length(offset);
                if (len > spCfg.maxOffset && len > 1e-5f) {
                    offset = offset * (spCfg.maxOffset / len);
                    st.tipPos = targetPos + offset;
                }
                if (glm::length(offset) > 1e-5f) {
                    const glm::mat4 delta = glm::translate(glm::mat4(1.0f), offset);
                    propagateSubtree(timeline, nodeIdx, delta);
                    anyNodeModified = true;
                }
            }
        }
        (void)anyNodeModified;
        return true;
    }

    // Initialize lightweight GPU point-sprite particle renderer (inline GLSL ES 3.10)
    bool initParticles() {
        static constexpr const char* kParticleVert = R"GLSL(#version 310 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in float aSize;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec2 aStyle;
out vec2 vStyle;
uniform mat4 uView;
uniform mat4 uProjection;
uniform float uViewportHeight;
out vec4 vColor;
void main() {
    vec4 viewPos = uView * vec4(aPos, 1.0);
    gl_Position = uProjection * viewPos;
    float dist = max(-viewPos.z, 0.25);
    gl_PointSize = clamp(aSize * uViewportHeight / dist, 1.5, 240.0);
    vColor = aColor;vStyle=aStyle;
}
)GLSL";

        static constexpr const char* kParticleFrag = R"GLSL(#version 310 es
precision highp float;
in vec4 vColor;
in vec2 vStyle;
layout(location = 0) out vec4 outColor;
void main() {
    vec2 p = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(p, p);
    if (r2 > 1.0) discard;
    // Soft volumetric puff shading: bright sunlit top-left, cool slate-blue underside
    float r = sqrt(r2);
    float billow = 0.85 + 0.15 * sin(p.x * 5.2 + p.y * 3.7) * cos(p.y * 4.8 - p.x * 3.1);
    float soft = pow(max(1.0 - r, 0.0), 1.45) * exp(-r2 * 1.15) * billow;
    float sunLit = clamp(0.55 - p.y * 0.45 - p.x * 0.20, 0.0, 1.0);
    vec3 shadowCol = vColor.rgb * vec3(0.68, 0.76, 0.92);
    vec3 litCol = vColor.rgb * vec3(1.12, 1.10, 1.06);
    vec3 col = mix(shadowCol, litCol, sunLit);
    if(vStyle.x>0.5) {
        float t=vStyle.y;
        float eddy=sin(6.0*p.x+3.0*p.y+t)*cos(7.0*p.y-1.3*t)
                  +0.4*sin(14.0*p.x-9.0*p.y+2.0*t);
        if(vStyle.x>1.5) {
            float width=1.4-0.55*p.y;
            vec2 flame=vec2((p.x+0.1*eddy)*width,p.y-0.16);
            float heat=clamp(1.0-length(flame)+0.10*eddy,0.0,1.0);
            col=vColor.rgb*mix(vec3(1.4,0.18,0.04),vec3(3.0,3.5,4.0),heat*heat);
            soft=heat*(1.0-smoothstep(0.7,1.0,r));
        } else {
            soft*=clamp(1.4+eddy*0.52,0.3,2.0);
            col*=1.0+0.2*eddy;
        }
    }
    outColor = vec4(col, clamp(vColor.a * soft * 1.35, 0.0, 1.0));
}
)GLSL";

        auto compile = [](GLenum type, const char* src) -> GLuint {
            GLuint s = glCreateShader(type);
            glShaderSource(s, 1, &src, nullptr);
            glCompileShader(s);
            GLint ok = 0;
            glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
            if (!ok) { glDeleteShader(s); return 0; }
            return s;
        };
        GLuint vs = compile(GL_VERTEX_SHADER, kParticleVert);
        GLuint fs = compile(GL_FRAGMENT_SHADER, kParticleFrag);
        if (!vs || !fs) {
            if (vs) glDeleteShader(vs);
            if (fs) glDeleteShader(fs);
            return false;
        }
        particleProg_ = glCreateProgram();
        glAttachShader(particleProg_, vs);
        glAttachShader(particleProg_, fs);
        glLinkProgram(particleProg_);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint ok = 0;
        glGetProgramiv(particleProg_, GL_LINK_STATUS, &ok);
        if (!ok) { glDeleteProgram(particleProg_); particleProg_ = 0; return false; }

        glGenVertexArrays(1, &particleVao_);
        glGenBuffers(1, &particleVbo_);
        glBindVertexArray(particleVao_);
        glBindBuffer(GL_ARRAY_BUFFER, particleVbo_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), reinterpret_cast<const void*>(offsetof(ParticleVertex, position)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), reinterpret_cast<const void*>(offsetof(ParticleVertex, size)));
        glEnableVertexAttribArray(2);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3,2,GL_FLOAT,GL_FALSE,sizeof(ParticleVertex),reinterpret_cast<const void*>(offsetof(ParticleVertex,style)));
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(ParticleVertex), reinterpret_cast<const void*>(offsetof(ParticleVertex, color)));
        glBindVertexArray(0);
        return true;
    }

    // Deterministic particle evaluation & rendering (ambient forest pollen + project VFX emitters)
    void renderParticles(const ProjectConfig& cfg, float timeSec, const glm::mat4& view,
                         const glm::mat4& projection, const glm::vec3& cameraPos,
                         const std::function<bool(size_t,int,glm::mat4&)>& attachment = {},
                         const std::function<const studio::ParticleMesh*(const ParticleEmitterConfig&,glm::mat4&)>& collider = {}) {
        if (!particleProg_ || !particleVao_) return;
        const int pollenN = std::clamp(cfg.ambientPollenCount, 0, 256);
        if (pollenN == 0 && cfg.particleEmitters.empty()) return;

        particles_.clear();
        particles_.reserve(size_t(pollenN) + cfg.particleEmitters.size() * 48u);

        // 1. Ambient sunlit forest pollen / floating dust motes near camera
        if (pollenN > 0) {
            const glm::vec3 wind = glm::length(cfg.windDirection) > 1e-4f
                ? glm::normalize(cfg.windDirection) : glm::vec3(0.85f, 0.0f, 0.52f);
            const glm::vec3 forward = -glm::vec3(view[0][2], view[1][2], view[2][2]);
            const glm::vec3 boxCenter = cameraPos + forward * 3.8f;
            for (int i = 0; i < pollenN; ++i) {
                const uint32_t seed = uint32_t(i + 1) * 747796405u + 2891336453u;
                const float rx = hash01(seed) * 2.0f - 1.0f;
                const float ry = hash01(seed + 11u) * 2.0f - 1.0f;
                const float rz = hash01(seed + 23u) * 2.0f - 1.0f;
                const float phase = hash01(seed + 37u) * 6.28318f;
                const float drift = timeSec * (0.22f + 0.18f * hash01(seed + 53u));
                glm::vec3 local(
                    std::fmod(rx * 3.5f + wind.x * drift + 10.5f, 7.0f) - 3.5f,
                    ry * 2.2f + std::sin(timeSec * 0.9f + phase) * 0.25f,
                    std::fmod(rz * 3.5f + wind.z * drift + 10.5f, 7.0f) - 3.5f
                );
                const float twinkle = 0.55f + 0.45f * std::sin(timeSec * 2.1f + phase);
                const float size = 0.022f + 0.024f * hash01(seed + 71u);
                const glm::vec3 warmGold = glm::mix(glm::vec3(1.0f, 0.92f, 0.68f), cfg.sunColor, 0.4f);
                particles_.push_back(ParticleVertex{
                    boxCenter + local,
                    size,
                    glm::vec4(warmGold * 1.4f, 0.34f * twinkle)
                });
            }
        }

        // 2. Custom deterministic VFX emitters (dust puffs, smoke, fire embers, sparks)
        for (size_t eIdx = 0; eIdx < cfg.particleEmitters.size(); ++eIdx) {
            const auto& em = cfg.particleEmitters[eIdx];
            if(em.count<=0 || !em.editorEnabled || em.editorRemoved)continue; // Retain source slots and stable copy seeds.
            glm::mat4 frame(1);
            if(!em.worldTrail && !em.modelKey.empty() && (!attachment || !attachment(eIdx,-1,frame)))continue;
            glm::mat4 inverse(1);
            const auto* mesh=em.collisionModel>=0 && collider?collider(em,inverse):nullptr;
            const glm::mat4 rotation=glm::mat4_cast(glm::quat(glm::radians(em.localRotation)));
            const glm::mat4 offset=glm::translate(glm::mat4(1),em.localOffset)*rotation;
            const auto animate=[&](float t) {
                VfxKey value;value.size=em.size;value.color=em.color;value.velocity=em.velocity;
                if(em.keys.empty())return value;
                if(t<=em.keys.front().time)return em.keys.front();
                for(size_t k=1;k<em.keys.size();++k)if(t<em.keys[k].time) {
                    const auto& a=em.keys[k-1];const auto& b=em.keys[k];const float f=(t-a.time)/(b.time-a.time);
                    value.size=glm::mix(a.size,b.size,f);value.color=glm::mix(a.color,b.color,f);value.velocity=glm::mix(a.velocity,b.velocity,f);value.intensity=glm::mix(a.intensity,b.intensity,f);return value;
                }
                return em.keys.back();
            };
            const auto visual=animate(timeSec);
            const float life = std::max(em.lifetime, 0.1f);
            if (timeSec < em.startTime || timeSec > em.endTime + life) continue;
            const int count = std::clamp(em.count, 1, 640);
            const bool isSmoke=em.type=="smoke",fire=em.type=="fire";
            for (int i=0;i<count;++i) {
                const auto seed=birthSeed(em,eIdx,i);
                const float spawnT=birthTime(em,eIdx,i);
                const float age = timeSec - spawnT;
                if (age < 0.0f || age > life) continue;
                const float normAge = age / life;

                glm::vec3 randDir(
                    hash01(seed + 5u) * 2.0f - 1.0f,
                    hash01(seed + 13u) * 2.0f - 1.0f,
                    hash01(seed + 29u) * 2.0f - 1.0f
                );
                const auto birth=animate(spawnT);
                if(birth.intensity<=0 || (birth.intensity<1 && hash01(seed+101u)>=birth.intensity))continue;
                if(em.worldTrail && (!attachment || !attachment(eIdx,i,frame)))continue;
                const auto local=frame*offset;
                const glm::vec3 v0 = glm::vec3(local*glm::vec4(birth.velocity + randDir * em.spread,0));
                const float drag = std::max(em.drag, 0.0f);
                const glm::vec3 origin(local*glm::vec4((em.modelKey.empty()?em.position:glm::vec3(0))+em.emitterVelocity*(spawnT-em.startTime),1));
                const auto flight=[&](float t) {
                    const float f=drag>1e-3f?(1-std::exp(-drag*t))/drag:t;
                    auto p=origin+v0*f;
                    if(isSmoke || fire) {
                        const float phase=float(seed&255u)*.13f+t*(fire?6.f:1.4f);
                        const float curl=(fire?.15f:1.f)*t/life;
                        p.x+=std::sin(phase)*.35f*curl;
                        p.z+=std::cos(phase*.85f)*.55f*curl;
                    }
                    p.y+=.5f*em.gravity*t*t;
                    return p;
                };
                auto pos=flight(age);
                if(mesh) {
                    // Replay the same bounded arc segments at every output FPS.
                    const float step=std::max(1.f/60,life/64);
                    glm::vec3 from=origin;
                    for(int j=1;j<=64;++j) {
                        const float t=std::min(age,j*step);
                        const auto to=flight(t);float k;glm::vec3 n;
                        if(mesh->hit(inverse,from,to,k,n)) {
                            const auto point=glm::mix(from,to,k);
                            const float contact=glm::mix((j-1)*step,t,k);
                            const auto rest=pos-point;
                            pos=point+n*.0001f;
                            if(em.bounce>0) {
                                const auto v=v0*std::exp(-drag*contact)+glm::vec3(0,em.gravity*contact,0);
                                const float dt=age-contact;
                                const float rebound=glm::dot(glm::reflect(v,n),n)*em.bounce*dt+.5f*em.gravity*n.y*dt*dt;
                                pos+=rest-n*glm::dot(rest,n)+n*std::max(0.f,rebound);
                            }
                            break;
                        }
                        if(t>=age)break;
                        from=to;
                    }
                }
                pos.y=std::max(pos.y,em.floorY);

                const float fadeIn = std::clamp(normAge * (isSmoke ? 7.0f : 5.0f), 0.0f, 1.0f);
                const float fadeOut = 1.0f - normAge;
                const float alpha = visual.color.a * fadeIn * (isSmoke ? std::pow(fadeOut, 1.25f) : (fadeOut * fadeOut));
                const float size = isSmoke
                    ? visual.size * (0.55f + 1.95f * std::pow(normAge, 0.75f))
                    : visual.size * (0.7f + 0.9f * normAge);
                ParticleLifeKey curve;
                if(!em.lifeCurve.empty()) {
                    auto it=std::upper_bound(em.lifeCurve.begin(),em.lifeCurve.end(),normAge,
                        [](float a,const auto& k){return a<k.age;});
                    if(it==em.lifeCurve.begin())curve=*it;
                    else if(it==em.lifeCurve.end())curve=em.lifeCurve.back();
                    else {
                        const auto& a=*(it-1);const float f=(normAge-a.age)/(it->age-a.age);
                        curve.size=glm::mix(a.size,it->size,f);curve.opacity=glm::mix(a.opacity,it->opacity,f);
                        curve.tint=glm::mix(a.tint,it->tint,f);
                    }
                }
                if(curve.size<=0 || curve.opacity<=0)continue;
                const auto tint=fire?glm::mix(glm::vec3(1.4f,1.3f,1),glm::vec3(.7f,.12f,.02f),normAge):glm::vec3(1);
                particles_.push_back(ParticleVertex{pos,size*curve.size,
                    glm::vec4(glm::vec3(visual.color)*curve.tint*tint,alpha*curve.opacity),
                    glm::vec2(fire?2.f:isSmoke?1.f:0.f,float(seed&255u)+age*(fire?8.f:2.f))});
            }
        }

        if (particles_.empty()) return;

        GLint vp[4] = {0, 0, 720, 1280};
        glGetIntegerv(GL_VIEWPORT, vp);

        glUseProgram(particleProg_);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUniformMatrix4fv(glGetUniformLocation(particleProg_, "uView"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(particleProg_, "uProjection"), 1, GL_FALSE, glm::value_ptr(projection));
        glUniform1f(glGetUniformLocation(particleProg_, "uViewportHeight"), float(std::max(vp[3], 1)));

        glBindVertexArray(particleVao_);
        glBindBuffer(GL_ARRAY_BUFFER, particleVbo_);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(particles_.size() * sizeof(ParticleVertex)),
                     particles_.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_POINTS, 0, GLsizei(particles_.size()));
        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    void release() {
        if (particleProg_) glDeleteProgram(particleProg_);
        if (particleVbo_) glDeleteBuffers(1, &particleVbo_);
        if (particleVao_) glDeleteVertexArrays(1, &particleVao_);
        particleProg_ = particleVbo_ = particleVao_ = 0;
        resetSimulation();
    }

private:
    void recordWaterEvent(const WaterDisturbance& event) {
        if (lastFrameTime_ - event.time >= 2.8f) return;
        // Sort by tick, body and kind so model stepping order cannot starve a
        // source or change the packet selection. Bounded even during seeking.
        const auto less = [](const WaterDisturbance& a, const WaterDisturbance& b) {
            if (a.time != b.time) return a.time < b.time;
            if (a.body != b.body) return a.body < b.body;
            return int(a.kind) < int(b.kind);
        };
        waterEvents_.insert(std::upper_bound(waterEvents_.begin(), waterEvents_.end(), event, less), event);
        if (waterEvents_.size() > 512) waterEvents_.erase(waterEvents_.begin());
    }
    std::vector<WaterDisturbance> waterEvents_;
    static void propagateSubtree(gltfruntime::SceneAnimation& timeline, int rootIdx, const glm::mat4& delta) {
        std::vector<bool> affected(timeline.nodes.size(), false);
        affected[size_t(rootIdx)] = true;
        for (int idx : timeline.order) {
            auto& n = timeline.nodes[size_t(idx)];
            if (idx == rootIdx || (n.parent >= 0 && affected[size_t(n.parent)])) {
                affected[size_t(idx)] = true;
                n.world = delta * n.world;
            }
        }
    }

    float lastFrameTime_ = -1.0f;
    std::unordered_map<size_t, AssetPhysicsClock> clocks_;
    std::unordered_map<uint64_t, SpringState> springs_;
    std::unordered_map<uint64_t, RigidState> rigids_;
    GLuint particleProg_ = 0, particleVao_ = 0, particleVbo_ = 0;
    std::vector<ParticleVertex> particles_;
};

} // namespace scenephysics
