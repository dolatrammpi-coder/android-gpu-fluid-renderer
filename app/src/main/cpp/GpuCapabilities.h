#pragma once
#include <GLES3/gl32.h>
#include <string>

struct GpuCapabilities {
    std::string renderer;
    std::string vendor;
    std::string glVersion;
    bool supportsCompute = false;
    bool supportsColorBufferFloat = false;
    bool supportsColorBufferHalfFloat = false;
    bool supportsFloatLinear = false;
    GLint maxComputeWorkGroupInvocations = 128;
    GLint maxSSBOBindings = 4;
    GLint maxTextureSize = 4096;

    GLenum fluidDepthInternalFormat = GL_RG16F;
    GLenum fluidThicknessInternalFormat = GL_RG16F;
    GLenum sceneColorInternalFormat = GL_RGBA16F;
    GLenum wetnessInternalFormat = GL_RGBA16F;

    void probe();
};
