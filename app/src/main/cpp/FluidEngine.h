#pragma once
#include <GLES3/gl32.h>
#include <glm/glm.hpp>
#include "ProjectConfig.h"
#include "GpuCapabilities.h"

struct alignas(16) SimulationParamsUBO {
    float dt;
    float time;
    uint32_t numParticles;
    uint32_t maxSplashParticles;

    glm::vec4 gravity;
    glm::vec4 minBoundary;
    glm::vec4 maxBoundary;

    glm::ivec4 gridDim;
    glm::vec4 solverParams;
    glm::vec4 tensionParams;

    glm::vec4 emitterPosRadius;
    glm::vec4 emitterDirSpeed;
    glm::vec4 emitterRightUp;
    glm::vec4 emitterFlow;

    glm::vec4 pipeStartRadius;
    glm::vec4 pipeEndLength;

    glm::vec4 terrainBounds;
    glm::vec4 terrainHeightScale;

    glm::vec4 stoneColliders[8];
    glm::ivec4 colliderCounts;
};

class FluidEngine {
public:
    bool init(const ProjectConfig& cfg, const GpuCapabilities& caps, int qualityPresetIdx);
    void reset();
    void stepFrame(const ProjectConfig& cfg, int frameIdx, float frameDt);
    void release();

    GLuint getParticleSSBO() const { return ssboParticles_; }
    GLuint getSplashSSBO() const { return ssboSplashes_; }
    GLuint getWetnessTexture() const { return wetnessTex_[wetnessReadIdx_]; }
    uint32_t getNumParticles() const { return preset_.primaryParticles; }
    uint32_t getMaxSplashParticles() const { return preset_.splashParticles; }
    // CPU submission duration (does not stall the GPU).
    float getLastSimMs() const { return lastSimMs_; }
    const std::string& getLastError() const { return lastError_; }

private:
    void stepTick(const ProjectConfig& cfg, int tickIndex);
    int nextSimulationTick_ = -1;
    double emissionRemainder_ = 0.0;
    void uploadUbo(const SimulationParamsUBO& ubo);
    bool loadTerrainHeightfield(const std::string& path);

    QualityPreset preset_;
    glm::ivec3 gridDim_{64, 32, 64};

    GLuint progEmit_ = 0;
    GLuint progSpatialHash_ = 0;
    GLuint progDensity_ = 0;
    GLuint progConstraints_ = 0;
    GLuint progCollision_ = 0;
    GLuint progIntegrate_ = 0;
    GLuint progWetness_ = 0;

    GLuint uboParams_ = 0;
    GLuint ssboParticles_ = 0;
    GLuint ssboCellCounts_ = 0;
    GLuint ssboCellParticles_ = 0;
    GLuint ssboCounters_ = 0;
    GLuint ssboSplashes_ = 0;

    GLuint terrainHeightTex_ = 0;
    GLuint wetnessTex_[2] = {0, 0};
    int wetnessReadIdx_ = 0;
    int wetnessRes_ = 256;
    float simTime_ = 0.0f;
    float lastSimMs_ = 0.0f;
    std::string lastError_;
};
