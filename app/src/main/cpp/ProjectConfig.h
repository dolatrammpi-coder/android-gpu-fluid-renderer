#pragma once
#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

struct CameraKeyframe {
    float time = 0.0f;
    glm::vec3 position{0.5f, 1.0f, 1.6f};
    glm::vec3 target{0.2f, 0.5f, 0.0f};
    float fovDeg = 42.0f;
};

struct EmitterKeyframe {
    float time = 0.0f;
    bool active = true;
    float flowScale = 1.0f;
};

struct ModelEntry {
    std::string id;
    std::string path;
    bool isTerrain = false;
    std::string wetMudAlbedo;
    glm::mat4 modelTransform{1.0f};
    std::vector<std::string> disabledNodeNames;
    std::vector<std::string> wetTerrainNodeNames;
};

struct StoneCollider {
    glm::vec3 center{0.0f};
    float radius = 0.05f;
};

struct QualityPreset {
    uint32_t primaryParticles = 12000;
    uint32_t splashParticles = 3000;
    float fluidBufferScale = 0.5f;
    int solverIterations = 4;
    int substepsPerFrame = 4;
};

struct ProjectConfig {
    std::string rootDir;
    std::string projectName;
    int defaultWidth = 720;
    int defaultHeight = 1280;
    int defaultFps = 30;
    float durationSec = 5.0f;
    int totalFrames = 150;
    bool fluidEnabled = true;
    bool useEmbeddedCamera = false;
    int animationIndex = 0;
    bool loopAnimation = false;
    // Scene animation uses absolute seconds. Fluid timeline keys/shader time use
    // seconds relative to fluidTimeOffsetSec, so existing outlet projects retain
    // their timing when embedded in a longer animated GLB project.
    float fluidStartSec = 0.0f;
    float fluidEndSec = 5.0f;
    float fluidTimeOffsetSec = 0.0f;

    // Environment
    std::string hdriPath;
    std::string iblPath;
    std::string skyPath;
    glm::vec3 sunDir{0.52f, 0.74f, 0.42f};
    glm::vec3 sunColor{1.0f, 0.96f, 0.89f};
    float sunIntensity = 3.4f;
    float exposure = 1.05f;
    std::vector<ModelEntry> models;

    // Emitter
    glm::vec3 emitterPos{0.0f, 0.85f, 0.0f};
    glm::vec3 emitterDir{0.94f, -0.34f, 0.0f};
    glm::vec3 emitterRight{0.0f, 0.0f, 1.0f};
    float pipeInnerRadius = 0.05f;
    float dischargeVelocity = 2.35f;
    float emitRate = 7200.0f;
    float turbulence = 0.22f;
    float particleLifetime = 3.4f;

    // Simulation
    glm::vec3 gravity{0.0f, -9.81f, 0.0f};
    glm::vec3 domainMin{-1.2f, -0.6f, -1.6f};
    glm::vec3 domainMax{2.8f, 1.6f, 1.6f};
    float particleRadius = 0.016f;
    float smoothingH = 0.044f;
    float cellSize = 0.044f;
    int maxParticlesPerCell = 48;
    float restDensity = 1000.0f;
    float vorticityEps = 0.025f;
    float xsphViscosity = 0.018f;
    float scorrK = 0.001f;
    float scorrDqRatio = 0.2f;
    float scorrN = 4.0f;
    float cfmEpsilon = 600.0f;

    QualityPreset presetLow{4000, 1000, 0.5f, 2, 2};
    QualityPreset presetMedium{12000, 3000, 0.5f, 4, 4};
    QualityPreset presetHigh{20000, 5000, 0.75f, 5, 4};

    // Collisions
    glm::vec3 pipeStart{-0.73f, 1.11f, 0.0f};
    glm::vec3 pipeEnd{0.0f, 0.85f, 0.0f};
    float pipeOuterRadius = 0.057f;
    float pipeWallThickness = 0.007f;
    std::string terrainHeightfieldPath;
    glm::vec4 terrainBounds{-3.0f, -3.0f, 6.0f, 6.0f};
    glm::vec2 terrainHeightRange{-0.3f, 0.3f};
    float splashThresholdSpeed = 1.65f;
    std::vector<StoneCollider> stones;

    // Optical water material
    float ior = 1.333f;
    glm::vec3 absorptionRgb{0.42f, 0.16f, 0.11f};
    float refractionScale = 0.14f;
    float specularStrength = 1.85f;
    float foamThreshold = 0.42f;
    int filterMaxPx = 18;
    float filterScale = 2.4f;
    float filterThresholdRatio = 1.25f;
    int filterPasses = 2;

    // Wetness
    int wetnessRes = 256;
    float wetnessRate = 0.95f;

    // Timeline
    std::vector<CameraKeyframe> cameraKeys;
    std::vector<EmitterKeyframe> emitterKeys;

    bool loadFromDirectory(const std::string& projectDir);
    void evaluateCamera(float timeSec, glm::vec3& outPos, glm::vec3& outTarget, float& outFov) const;
    void evaluateEmitter(float timeSec, bool& outActive, float& outFlowScale) const;
    std::string shaderPath(const std::string& filename) const;
    const std::string& getLastError() const { return lastError_; }

private:
    std::string lastError_;
};
