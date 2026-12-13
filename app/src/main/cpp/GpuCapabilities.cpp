#include "GpuCapabilities.h"
#include <android/log.h>
#include <cstring>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "FluidGPU", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "FluidGPU", __VA_ARGS__)

static bool hasExt(const char* extName) {
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; ++i) {
        const char* e = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, i));
        if (e && std::strcmp(e, extName) == 0) return true;
    }
    return false;
}

void GpuCapabilities::probe() {
    const char* r = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const char* v = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    renderer = r ? r : "Unknown";
    vendor = v ? v : "Unknown";
    glVersion = ver ? ver : "Unknown";

    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    supportsCompute = (major > 3) || (major == 3 && minor >= 1);

    supportsColorBufferFloat = hasExt("GL_EXT_color_buffer_float");
    supportsColorBufferHalfFloat = hasExt("GL_EXT_color_buffer_half_float") || supportsColorBufferFloat;
    supportsFloatLinear = hasExt("GL_OES_texture_float_linear");

    glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, &maxComputeWorkGroupInvocations);
    glGetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, &maxSSBOBindings);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);

    // Choose optimal Adreno 710 formats with safe fallbacks
    if (supportsColorBufferFloat) {
        fluidDepthInternalFormat = GL_RG32F;
        fluidThicknessInternalFormat = GL_RG16F;
        sceneColorInternalFormat = GL_RGBA16F;
        wetnessInternalFormat = GL_RGBA16F;
    } else if (supportsColorBufferHalfFloat) {
        fluidDepthInternalFormat = GL_RG16F;
        fluidThicknessInternalFormat = GL_RG16F;
        sceneColorInternalFormat = GL_RGBA16F;
        wetnessInternalFormat = GL_RGBA16F;
    } else {
        LOGW("Float FBO extensions unavailable; falling back to RGBA8");
        fluidDepthInternalFormat = GL_RGBA8;
        fluidThicknessInternalFormat = GL_RGBA8;
        sceneColorInternalFormat = GL_RGBA8;
        wetnessInternalFormat = GL_RGBA8;
    }

    LOGI("GPU: %s (%s) | %s | Compute=%d FloatFBO=%d MaxWG=%d MaxSSBO=%d",
         renderer.c_str(), vendor.c_str(), glVersion.c_str(),
         supportsCompute, supportsColorBufferFloat, maxComputeWorkGroupInvocations, maxSSBOBindings);
}
