#pragma once
#include <GLES3/gl32.h>
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include "ProjectConfig.h"

// One scene renderer shared by preview and offline MediaCodec rendering.
// Only release() deletes GL objects; destruction without release is intentional
// when Android has already destroyed the owning EGL context.
class GltfSceneRenderer {
public:
    GltfSceneRenderer();
    ~GltfSceneRenderer();
    GltfSceneRenderer(const GltfSceneRenderer&) = delete;
    GltfSceneRenderer& operator=(const GltfSceneRenderer&) = delete;

    bool init(const ProjectConfig& cfg);
    bool updateAnimation(const ProjectConfig& cfg, float timeSec);
    void selectEditorModel(int index,int node=-1);
    std::string editorLightingStatus() const;
    std::string editorClipCatalog(const ProjectConfig&,float seconds) const;
    std::string editorPhysicsCatalog(const ProjectConfig&) const;
    std::string editorCatalog(const glm::mat4& view,const glm::mat4& projection) const;
    bool editorTarget(int model,int node,glm::vec3& out) const;
    void editorGeometryChanged();
    void evaluateLights(ProjectConfig&,float) const;
    std::string studioCatalog(const ProjectConfig&) const;
    bool prepareDraft(const ProjectConfig& old,const ProjectConfig& next);
    bool getCamera(float aspect, glm::mat4& view, glm::mat4& projection,
                   glm::vec3& cameraPosition) const;
    void renderOpaque(const ProjectConfig&, const glm::mat4& view,
                      const glm::mat4& projection, const glm::vec3& cameraPosition,
                      GLuint wetnessTexture, float clayProgress = 1.0f);
    void renderTransparent(const ProjectConfig&, const glm::mat4& view,
                           const glm::mat4& projection, const glm::vec3& cameraPosition,
                           GLuint wetnessTexture, float clayProgress = 1.0f);
    std::string pickSurface(const ProjectConfig&,const glm::mat4&,const glm::mat4&,const glm::vec3&,
                            GLuint wetness,float clay,GLuint bankColor,GLuint bankDepth,
                            int width,int height,float x,float y,const std::string& excluded,float alpha,bool opaqueOnly);
    bool hasRiver() const;
    void renderRiver(const ProjectConfig&, const glm::mat4&, const glm::mat4&, const glm::vec3&,
                     GLuint wetness, float clayProgress, GLuint color, GLuint depth);
    GLuint getHdriTexture() const;
    const std::string& getLastError() const;
    void release();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
