#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include "ProjectConfig.h"
#include "GpuCapabilities.h"
#include "FluidEngine.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

static std::vector<float> readBuffer(GLuint id, size_t floatCount) {
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, id);
    const auto* data = static_cast<const float*>(glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0,
                                 floatCount * sizeof(float), GL_MAP_READ_BIT));
    if (!data) return {};
    std::vector<float> result(data, data + floatCount);
    glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
    return result;
}

static std::vector<float> readWetness(GLuint texture, int resolution) {
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return {};
    std::vector<float> pixels(size_t(resolution) * resolution * 4);
    glReadPixels(0, 0, resolution, resolution, GL_RGBA, GL_FLOAT, pixels.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    return pixels;
}

static bool allZero(const std::vector<float>& values) {
    return !values.empty() && std::all_of(values.begin(), values.end(), [](float f) { return f == 0.0f; });
}
static bool close(const std::vector<float>& a, const std::vector<float>& b, float tolerance) {
    if (a.empty() || a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (!std::isfinite(a[i]) || !std::isfinite(b[i]) || std::fabs(a[i] - b[i]) > tolerance) {
            std::cerr << "State mismatch at " << i << ": " << a[i] << " versus " << b[i] << '\n';
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: water_state_gles SHADER_DIRECTORY_PARENT\n"; return 2; }
    auto getDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay display = getDisplay ? getDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                                    : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major, minor;
    if (!eglInitialize(display, &major, &minor)) return 3;
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    EGLConfig config; EGLint count;
    if (!eglChooseConfig(display, attrs, &config, 1, &count) || !count) return 4;
    const EGLint contextAttrs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    const EGLint surfaceAttrs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttrs);
    EGLSurface surface = eglCreatePbufferSurface(display, config, surfaceAttrs);
    if (!eglMakeCurrent(display, surface, surface, context)) return 5;
    std::cout << glGetString(GL_RENDERER) << '\n';
    GpuCapabilities caps; caps.probe();
    ProjectConfig cfg;
    cfg.rootDir = argv[1];
    cfg.fluidEnabled = true;
    cfg.fluidStartSec = 0;
    cfg.fluidEndSec = 10;
    cfg.fluidTimeOffsetSec = 0;
    cfg.durationSec = 10;
    cfg.domainMin = glm::vec3(-0.5f, -0.1f, -0.5f);
    cfg.domainMax = glm::vec3(0.5f, 0.6f, 0.5f);
    cfg.cellSize = cfg.smoothingH = 0.05f;
    cfg.maxParticlesPerCell = 8;
    // One primary particle deliberately removes atomic workgroup ordering and neighbour
    // races from this regression. It still exercises emitter, collision, splash and wetness.
    cfg.presetLow = {1, 32, 0.5f, 2, 2};
    cfg.wetnessRes = 16;
    cfg.terrainBounds = glm::vec4(-0.5f, -0.5f, 1.0f, 1.0f);
    cfg.terrainHeightRange = glm::vec2(0.0f);
    cfg.emitterPos = glm::vec3(0.0f, 0.14f, 0.0f);
    cfg.emitterDir = glm::vec3(0.0f, -1.0f, 0.0f);
    cfg.emitterRight = glm::vec3(1.0f, 0.0f, 0.0f);
    cfg.pipeStart = glm::vec3(0.0f, 0.4f, 0.0f);
    cfg.pipeEnd = cfg.emitterPos;
    cfg.emitRate = 30;
    cfg.dischargeVelocity = 2;
    cfg.turbulence = 0;
    cfg.splashThresholdSpeed = 0.5f;
    FluidEngine fluid;
    if (!fluid.init(cfg, caps, 0)) { std::cerr << fluid.getLastError() << '\n'; return 6; }
    constexpr float dt = 1.0f / 30;
    for (int f = 0; f < 12; ++f) fluid.stepFrame(cfg, f, dt);
    glFinish();
    const auto primary = readBuffer(fluid.getParticleSSBO(), 16);
    const auto splashes = readBuffer(fluid.getSplashSSBO(), 32 * 8);
    const auto wetness = readWetness(fluid.getWetnessTexture(), cfg.wetnessRes);
    if (primary.empty() || primary[14] < 0.5f || allZero(wetness)) {
        std::cerr << "Fixture did not emit/contact the terrain\n"; return 7;
    }
    fluid.reset(); glFinish();
    if (!allZero(readBuffer(fluid.getParticleSSBO(), 16)) ||
        !allZero(readBuffer(fluid.getSplashSSBO(), 32 * 8)) ||
        !allZero(readWetness(fluid.getWetnessTexture(), cfg.wetnessRes))) return 8;
    GLint counterBuffer = 0;
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, 4, &counterBuffer);
    // Reset must clear the persistent splash ring cursor too, not just particle lifetimes.
    if (!counterBuffer || !allZero(readBuffer(GLuint(counterBuffer), 4))) return 9;
    for (int f = 0; f < 12; ++f) fluid.stepFrame(cfg, f, dt);
    glFinish();
    if (!close(primary, readBuffer(fluid.getParticleSSBO(), 16), 1e-5f) ||
        !close(splashes, readBuffer(fluid.getSplashSSBO(), 32 * 8), 1e-5f) ||
        !close(wetness, readWetness(fluid.getWetnessTexture(), cfg.wetnessRes), 1e-4f)) return 10;
    // Same elapsed time at 24, 30, 60 and 120 FPS must run the identical GPU ticks,
    // including emission RNG, splash state and the persistent wetness atlas.
    auto runHalfSecond = [&](int fps) {
        fluid.reset();
        for (int frame = 0; frame < fps / 2; ++frame)
            fluid.stepFrame(cfg, frame, 1.0f / float(fps));
        glFinish();
        return std::vector<std::vector<float>>{
            readBuffer(fluid.getParticleSSBO(), 16),
            readBuffer(fluid.getSplashSSBO(), 32 * 8),
            readWetness(fluid.getWetnessTexture(), cfg.wetnessRes)
        };
    };
    const auto state30 = runHalfSecond(30);
    for (int fps : {24, 60, 120}) {
        const auto state = runHalfSecond(fps);
        for (size_t channel = 0; channel < state30.size(); ++channel) {
            if (!close(state30[channel], state[channel], 1e-5f)) {
                std::cerr << "FPS-dependent water state at " << fps << " FPS\n";
                return 14;
            }
        }
    }
    // A zero authored flow must not force one new particle per solver substep.
    fluid.reset();
    cfg.emitRate = 0;
    for (int frame = 0; frame < 30; ++frame) fluid.stepFrame(cfg, frame, 1.0f / 60);
    if (!allZero(readBuffer(fluid.getParticleSSBO(), 16))) return 15;
    cfg.emitRate = 30;
    fluid.reset();
    cfg.fluidStartSec = cfg.fluidTimeOffsetSec = 1.0f;
    for (int f = 0; f < 30; ++f) fluid.stepFrame(cfg, f, dt);
    if (!allZero(readBuffer(fluid.getParticleSSBO(), 16)) ||
        !allZero(readWetness(fluid.getWetnessTexture(), cfg.wetnessRes))) return 11;
    for (int f = 30; f < 42; ++f) fluid.stepFrame(cfg, f, dt);
    glFinish();
    // Floating time rebasing can change least-significant bits, so compare physical state
    // with bounded tolerance instead of demanding arbitrary bit-identical GPU arithmetic.
    if (!close(primary, readBuffer(fluid.getParticleSSBO(), 16), 0.003f) ||
        !close(wetness, readWetness(fluid.getWetnessTexture(), cfg.wetnessRes), 0.002f)) return 12;
    if (glGetError() != GL_NO_ERROR) return 13;
    fluid.release();
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(display, surface); eglDestroyContext(display, context); eglTerminate(display);
    std::cout << "PASS: GPU reset, replay, splash counters, wetness, zero emission and 24/30/60/120 FPS clock\n";
    return 0;
}
