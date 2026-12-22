#pragma once
#include <GLES3/gl32.h>
#include <glm/glm.hpp>
#include "ProjectConfig.h"
#include "GpuCapabilities.h"
#include "FluidEngine.h"
#include "GltfSceneRenderer.h"

class SSFRRenderer {
public:
    bool init(const ProjectConfig& cfg, const GpuCapabilities& caps, int width, int height, float fluidScale);
    bool renderFrame(const ProjectConfig& cfg, FluidEngine& fluid, GltfSceneRenderer& scene,
                     int frameIdx, float timeSec, GLuint targetFbo = 0);
    void release();
    void invalidateEditorPick() {pickReady_=false;}
    std::string pickSurface(const ProjectConfig&,GltfSceneRenderer&,float x,float y,const std::string& excluded,float alpha,bool opaqueOnly);

    std::string editorSnapshot() const {return editorSnapshot_;}
    // CPU submission duration; this is not a hardware GPU timer query.
    float getLastGpuMs() const { return lastGpuMs_; }
    const std::string& getLastError() const { return lastError_; }

private:
    bool createTargets(const GpuCapabilities& caps);
    void destroyTargets();

    bool pickReady_=false;
    glm::mat4 pickView_{1},pickProjection_{1};glm::vec3 pickCamera_{0};
    GLuint pickWetness_=0;float pickClay_=1;
    int width_ = 720, height_ = 1280;
    int fluidW_ = 360, fluidH_ = 640;

    GLuint progSkybox_ = 0;
    GLuint progDepth_ = 0;
    GLuint progThickness_ = 0;
    GLuint progSmooth_ = 0;
    GLuint progWater_ = 0;
    GLuint progSplash_ = 0;
    GLuint progPostAA_ = 0;
    GLuint emptyVao_ = 0;

    // Pass 1: Opaque scene FBO
    GLuint fboBank_ = 0, texBank_ = 0, texBankDepth_ = 0, fboSample_ = 0;
    GLenum sceneFormat_ = GL_RGBA8;
    bool twoSamples_ = false;
    GLuint fboScene_ = 0, texSceneColor_ = 0, texSceneDepth_ = 0;
    // Pass 2 & 4: Fluid depth ping-pong FBOs
    GLuint fboFluidDepth_[2] = {0, 0}, texFluidDepth_[2] = {0, 0}, rboFluidDepth_ = 0;
    // Pass 3: Fluid thickness FBO
    GLuint fboThickness_ = 0, texThickness_ = 0;
    // Pass 7 & 8: Composite + Splash HDR FBO + Temporal Prev Frame
    GLuint fboComposite_ = 0, texComposite_ = 0, texPrevFrame_ = 0;

    float lastGpuMs_ = 0.0f;
    bool fluidEnabled_ = false;
    std::string lastError_,editorSnapshot_;
};
