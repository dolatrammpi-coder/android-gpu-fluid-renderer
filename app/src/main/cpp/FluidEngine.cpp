#include "FluidEngine.h"
#include "ShaderUtils.h"
#include "stb_image.h"
#include <vector>
#include <cmath>
#include <chrono>
#include <android/log.h>
#include <algorithm>
#include <limits>
#include <cstddef>

static_assert(sizeof(SimulationParamsUBO) == 384, "V7 SimulationParams std140 ABI changed");
static_assert(offsetof(SimulationParamsUBO, colliderCounts) == 368, "V7 UBO member layout changed");

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "FluidEngine", __VA_ARGS__)

bool FluidEngine::init(const ProjectConfig& cfg, const GpuCapabilities& caps, int qualityPresetIdx) {
    release();
    lastError_.clear();
    if (!cfg.fluidEnabled) return true;
    if (!caps.supportsCompute || !caps.supportsColorBufferHalfFloat || caps.maxSSBOBindings < 6) {
        lastError_ = "GPU fluid requires GLES 3.1 compute, six SSBO bindings and floating-point color buffers";
        return false;
    }

    preset_ = (qualityPresetIdx == 0) ? cfg.presetLow
            : (qualityPresetIdx == 2) ? cfg.presetHigh : cfg.presetMedium;

    progEmit_        = ShaderUtils::linkComputeProgram(cfg.shaderPath("emit.comp"));
    progSpatialHash_ = ShaderUtils::linkComputeProgram(cfg.shaderPath("spatial_hash.comp"));
    progDensity_     = ShaderUtils::linkComputeProgram(cfg.shaderPath("density.comp"));
    progConstraints_ = ShaderUtils::linkComputeProgram(cfg.shaderPath("constraints.comp"));
    progCollision_   = ShaderUtils::linkComputeProgram(cfg.shaderPath("collision.comp"));
    progIntegrate_   = ShaderUtils::linkComputeProgram(cfg.shaderPath("integrate.comp"));
    progWetness_     = ShaderUtils::linkComputeProgram(cfg.shaderPath("wetness.comp"));

    if (!progEmit_ || !progSpatialHash_ || !progDensity_ || !progConstraints_ ||
        !progCollision_ || !progIntegrate_ || !progWetness_) {
        lastError_ = "A fluid compute shader failed to compile or link; see FluidShader in logcat";
        release();
        return false;
    }

    glm::vec3 ext = cfg.domainMax - cfg.domainMin;
    for (int i = 0; i < 3; ++i) {
        const double n = std::ceil(double(ext[i]) / double(cfg.cellSize));
        if (!(n > 0.0 && n < 2147483647.0) || cfg.cellSize <= 0.0f) {
            lastError_ = "Invalid fluid domain or cell size";
            release();
            return false;
        }
        gridDim_[i] = std::max(8, int(n));
    }
    GLint64 maxBlockBytes = 0;
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &maxBlockBytes);
    const double cellCount = double(gridDim_.x) * double(gridDim_.y) * double(gridDim_.z);
    if (cellCount > double(std::numeric_limits<int>::max()) || maxBlockBytes <= 0) {
        lastError_ = "Fluid grid exceeds this GPU's storage-buffer limit";
        release();
        return false;
    }
    const uint64_t cells64 = uint64_t(cellCount);
    if (cfg.maxParticlesPerCell <= 0 || cells64 > uint64_t(std::numeric_limits<int>::max()) ||
        cells64 * uint64_t(cfg.maxParticlesPerCell) * sizeof(uint32_t) > uint64_t(maxBlockBytes) ||
        uint64_t(preset_.primaryParticles) * 64 > uint64_t(maxBlockBytes) ||
        uint64_t(preset_.splashParticles) * 32 > uint64_t(maxBlockBytes)) {
        lastError_ = "Fluid grid/particle buffers exceed this GPU's storage-buffer limit";
        release();
        return false;
    }
    const uint32_t totalCells = uint32_t(cells64);

    glGenBuffers(1, &uboParams_);
    glBindBuffer(GL_UNIFORM_BUFFER, uboParams_);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(SimulationParamsUBO), nullptr, GL_DYNAMIC_DRAW);

    // Particle SSBO (64 bytes per particle)
    glGenBuffers(1, &ssboParticles_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboParticles_);
    std::vector<float> zeros(preset_.primaryParticles * 16, 0.0f);
    glBufferData(GL_SHADER_STORAGE_BUFFER, zeros.size() * sizeof(float), zeros.data(), GL_DYNAMIC_DRAW);

    // Uniform grid SSBOs
    glGenBuffers(1, &ssboCellCounts_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboCellCounts_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, totalCells * sizeof(uint32_t), nullptr, GL_DYNAMIC_DRAW);

    glGenBuffers(1, &ssboCellParticles_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboCellParticles_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, size_t(totalCells) * cfg.maxParticlesPerCell * sizeof(uint32_t), nullptr, GL_DYNAMIC_DRAW);

    // Atomic counters SSBO
    glGenBuffers(1, &ssboCounters_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboCounters_);
    uint32_t zeroCounters[4] = {0, 0, 0, 0};
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(zeroCounters), zeroCounters, GL_DYNAMIC_DRAW);

    // Secondary splash particle SSBO (32 bytes per splash droplet)
    glGenBuffers(1, &ssboSplashes_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboSplashes_);
    std::vector<float> splashZeros(preset_.splashParticles * 8, 0.0f);
    glBufferData(GL_SHADER_STORAGE_BUFFER, splashZeros.size() * sizeof(float), splashZeros.data(), GL_DYNAMIC_DRAW);

    // Terrain heightfield texture
    if (!loadTerrainHeightfield(cfg.terrainHeightfieldPath)) { release(); return false; }

    // Persistent GPU wetness + shallow-water ping-pong textures
    wetnessRes_ = cfg.wetnessRes;
    if (wetnessRes_ < 1 || wetnessRes_ > caps.maxTextureSize) {
        lastError_ = "Wetness map resolution exceeds the GPU texture limit";
        release();
        return false;
    }
    glGenTextures(2, wetnessTex_);
    for (int i = 0; i < 2; ++i) {
        glBindTexture(GL_TEXTURE_2D, wetnessTex_[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, caps.wetnessInternalFormat, wetnessRes_, wetnessRes_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    reset();
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        lastError_ = "GPU fluid allocation failed (OpenGL error " + std::to_string(error) + ")";
        release();
        return false;
    }
    LOGI("FluidEngine initialized: %u fluid + %u splash particles, grid %dx%dx%d",
         preset_.primaryParticles, preset_.splashParticles, gridDim_.x, gridDim_.y, gridDim_.z);
    return true;
}

bool FluidEngine::loadTerrainHeightfield(const std::string& path) {
    int w = 0, h = 0, ch = 0;
    unsigned char* data = path.empty() ? nullptr : stbi_load(path.c_str(), &w, &h, &ch, 1);
    if (!path.empty() && !data) {
        lastError_ = "Could not decode terrain heightfield: " + path;
        return false;
    }
    glGenTextures(1, &terrainHeightTex_);
    glBindTexture(GL_TEXTURE_2D, terrainHeightTex_);
    if (data) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, data);
        stbi_image_free(data);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    } else {
        unsigned char flat = 128;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &flat);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

void FluidEngine::reset() {
    simTime_ = 0.0f;
    nextSimulationTick_ = -1;
    emissionRemainder_ = 0.0;
    wetnessReadIdx_ = 0;
    lastSimMs_ = 0.0f;
    if (ssboCounters_) {
        const uint32_t counters[4] = {0, 0, 0, 0};
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboCounters_);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(counters), counters);
    }
    if (ssboParticles_) {
        std::vector<float> z(preset_.primaryParticles * 16, 0.0f);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboParticles_);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, z.size() * sizeof(float), z.data());
    }
    if (ssboSplashes_) {
        std::vector<float> z(preset_.splashParticles * 8, 0.0f);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboSplashes_);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, z.size() * sizeof(float), z.data());
    }
    // Clear persistent wetness maps to dry soil (0,0,0,0)
    std::vector<float> dry(wetnessRes_ * wetnessRes_ * 4, 0.0f);
    for (int i = 0; i < 2; ++i) {
        if (wetnessTex_[i]) {
            glBindTexture(GL_TEXTURE_2D, wetnessTex_[i]);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, wetnessRes_, wetnessRes_, GL_RGBA, GL_FLOAT, dry.data());
        }
    }
}

void FluidEngine::uploadUbo(const SimulationParamsUBO& ubo) {
    glBindBuffer(GL_UNIFORM_BUFFER, uboParams_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(SimulationParamsUBO), &ubo);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, uboParams_);
}

void FluidEngine::stepFrame(const ProjectConfig& cfg, int frameIdx, float frameDt) {
    lastSimMs_ = 0.0f;
    if (!cfg.fluidEnabled || !uboParams_ || frameIdx < 0 || !std::isfinite(frameDt) || frameDt <= 0) return;
    constexpr double tickRate = 120.0;
    // Recover the integer output rate to avoid accumulated float frameDt error.
    const double fps = std::round(1.0 / double(frameDt));
    if (fps < 1.0 || fps > 240.0) return;
    const double endTime = std::min((double(frameIdx) + 1.0) / fps, double(cfg.fluidEndSec));
    const int firstTick = std::max(0, int(std::floor(double(cfg.fluidStartSec) * tickRate)));
    const int targetTick = std::max(firstTick, int(std::floor(endTime * tickRate + 1e-5)));
    if (nextSimulationTick_ >= 0 && targetTick < nextSimulationTick_) reset();
    if (nextSimulationTick_ < 0) nextSimulationTick_ = firstTick;
    float submissionMs = 0.0f;
    while (nextSimulationTick_ < targetTick) {
        stepTick(cfg, nextSimulationTick_++);
        submissionMs += lastSimMs_;
    }
    lastSimMs_ = submissionMs;
}

void FluidEngine::stepTick(const ProjectConfig& cfg, int frameIdx) {
    constexpr float frameDt = 1.0f / 120.0f;
    // Derive local shader time from the authored global frame clock, including late starts.
    // A frame straddling start_seconds integrates only its active fraction.
    const float globalStart = std::max(float(frameIdx) * frameDt, cfg.fluidStartSec);
    const float globalEnd = std::min(float(frameIdx + 1) * frameDt, cfg.fluidEndSec);
    if (globalEnd <= globalStart) return;
    const float activeDt = globalEnd - globalStart;
    simTime_ = globalStart - cfg.fluidTimeOffsetSec;
    const int localFrameIndex = std::max(0, int(std::floor(simTime_ / frameDt + 1.0e-3f)));
    auto t0 = std::chrono::steady_clock::now();

    // Presets describe substeps per 30 FPS reference frame.
    int substeps = std::max(1, (preset_.substepsPerFrame + 3) / 4);
    float subDt = activeDt / float(substeps);
    uint32_t groupsFluid = (preset_.primaryParticles + 127u) / 128u;
    uint32_t groupsSplash = (preset_.splashParticles + 127u) / 128u;
    uint32_t totalCells = uint32_t(gridDim_.x * gridDim_.y * gridDim_.z);
    uint32_t groupsGrid = std::min(1024u, (totalCells + 127u) / 128u);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, ssboParticles_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, ssboCellCounts_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, ssboCellParticles_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, ssboCounters_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, ssboSplashes_);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, terrainHeightTex_);

    SimulationParamsUBO wetnessUbo{};
    for (int s = 0; s < substeps; ++s) {
        simTime_ += subDt;
        bool emitActive = true;
        float flowScale = 1.0f;
        cfg.evaluateEmitter(simTime_, emitActive, flowScale);

        // Reset per-substep emit & active fluid counters (keep splashWriteCursor persistent!)
        uint32_t zeroEmit = 0;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssboCounters_);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(uint32_t), &zeroEmit);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 8, sizeof(uint32_t), &zeroEmit);

        SimulationParamsUBO ubo{};
        ubo.dt = subDt;
        ubo.time = simTime_;
        ubo.numParticles = preset_.primaryParticles;
        ubo.maxSplashParticles = preset_.splashParticles;
        ubo.gravity = glm::vec4(cfg.gravity, float(substeps));
        ubo.minBoundary = glm::vec4(cfg.domainMin, cfg.particleRadius);
        ubo.maxBoundary = glm::vec4(cfg.domainMax, cfg.smoothingH);
        ubo.gridDim = glm::ivec4(gridDim_, cfg.maxParticlesPerCell);
        ubo.solverParams = glm::vec4(cfg.cellSize, cfg.restDensity, cfg.vorticityEps, cfg.xsphViscosity);
        ubo.tensionParams = glm::vec4(cfg.scorrK, cfg.scorrDqRatio, cfg.scorrN, cfg.cfmEpsilon);
        ubo.emitterPosRadius = glm::vec4(cfg.emitterPos, cfg.pipeInnerRadius);
        ubo.emitterDirSpeed = glm::vec4(cfg.emitterDir, cfg.dischargeVelocity);
        ubo.emitterRightUp = glm::vec4(cfg.emitterRight, cfg.turbulence);
        ubo.emitterFlow = glm::vec4(cfg.emitRate, cfg.particleLifetime, emitActive ? 1.0f : 0.0f, flowScale);
        ubo.pipeStartRadius = glm::vec4(cfg.pipeStart, cfg.pipeOuterRadius);
        ubo.pipeEndLength = glm::vec4(cfg.pipeEnd, cfg.pipeWallThickness);
        ubo.terrainBounds = cfg.terrainBounds;
        ubo.terrainHeightScale = glm::vec4(cfg.terrainHeightRange.x, cfg.terrainHeightRange.y, cfg.wetnessRate, cfg.splashThresholdSpeed);

        int nStones = std::min((int)cfg.stones.size(), 8);
        for (int i = 0; i < nStones; ++i) {
            ubo.stoneColliders[i] = glm::vec4(cfg.stones[i].center, cfg.stones[i].radius);
        }
        if (emitActive && flowScale > 0.0f) {
            emissionRemainder_ += double(cfg.emitRate) * double(flowScale) * double(subDt);
        }
        const double wholeParticles = std::floor(emissionRemainder_ + 1e-7);
        emissionRemainder_ = std::max(0.0, emissionRemainder_ - wholeParticles);
        const int emissionBudget = int(std::min(wholeParticles, double(preset_.primaryParticles)));
        ubo.colliderCounts = glm::ivec4(nStones, 0, localFrameIndex * substeps + s, emissionBudget);

        // 1. Emit & recycle
        uploadUbo(ubo);
        glUseProgram(progEmit_);
        glDispatchCompute(groupsFluid, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

        // 2a. Clear uniform grid
        ubo.colliderCounts.y = 0;
        uploadUbo(ubo);
        glUseProgram(progSpatialHash_);
        glDispatchCompute(groupsGrid, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

        // 2b. External forces + predict + insert into uniform grid
        ubo.colliderCounts.y = 1;
        uploadUbo(ubo);
        glDispatchCompute(groupsFluid, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

        // 3. Iterative PBF density & constraint solver
        for (int iter = 0; iter < preset_.solverIterations; ++iter) {
            glUseProgram(progDensity_);
            glDispatchCompute(groupsFluid, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

            glUseProgram(progConstraints_);
            glDispatchCompute(groupsFluid, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

            glUseProgram(progCollision_);
            glDispatchCompute(groupsFluid, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }

        // 4a. Primary fluid velocity update + vorticity confinement + XSPH viscosity
        ubo.colliderCounts.y = 0;
        uploadUbo(ubo);
        glUseProgram(progIntegrate_);
        glDispatchCompute(groupsFluid, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

        // 4b. Secondary splash droplets ballistic integration
        if (preset_.splashParticles > 0) {
            ubo.colliderCounts.y = 1;
            uploadUbo(ubo);
            glDispatchCompute(groupsSplash, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }
        wetnessUbo = ubo;
    }

    // Wetness advances once per fixed tick, independently of output FPS.
    wetnessUbo.dt = activeDt;
    uploadUbo(wetnessUbo);
    int writeIdx = 1 - wetnessReadIdx_;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, terrainHeightTex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, wetnessTex_[wetnessReadIdx_]);
    glBindImageTexture(0, wetnessTex_[writeIdx], 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glUseProgram(progWetness_);
    glDispatchCompute((wetnessRes_ + 7) / 8, (wetnessRes_ + 7) / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    wetnessReadIdx_ = writeIdx;

    auto t1 = std::chrono::steady_clock::now();
    lastSimMs_ = std::chrono::duration<float, std::milli>(t1 - t0).count();
}

void FluidEngine::release() {
    auto delProg = [](GLuint& p) { if (p) { glDeleteProgram(p); p = 0; } };
    delProg(progEmit_); delProg(progSpatialHash_); delProg(progDensity_);
    delProg(progConstraints_); delProg(progCollision_); delProg(progIntegrate_); delProg(progWetness_);
    auto delBuf = [](GLuint& b) { if (b) { glDeleteBuffers(1, &b); b = 0; } };
    delBuf(uboParams_); delBuf(ssboParticles_); delBuf(ssboCellCounts_);
    delBuf(ssboCellParticles_); delBuf(ssboCounters_); delBuf(ssboSplashes_);
    if (terrainHeightTex_) { glDeleteTextures(1, &terrainHeightTex_); terrainHeightTex_ = 0; }
    if (wetnessTex_[0]) { glDeleteTextures(2, wetnessTex_); wetnessTex_[0] = wetnessTex_[1] = 0; }
}
