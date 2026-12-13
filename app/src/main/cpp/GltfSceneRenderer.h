#pragma once
#include <GLES3/gl32.h>
#include <glm/glm.hpp>
#include <vector>
#include <string>
#include "ProjectConfig.h"

struct GpuMeshPrimitive {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLsizei indexCount = 0;
    GLenum indexType = GL_UNSIGNED_SHORT;
    GLuint albedoTex = 0;
    GLuint normalTex = 0;
    GLuint roughnessTex = 0;
    GLuint metallicTex = 0;
    GLuint aoTex = 0;
    glm::vec4 baseColorFactor{1.0f};
    float metallicFactor = 0.0f;
    float roughnessFactor = 0.8f;
    bool isTerrain = false;
};

class GltfSceneRenderer {
public:
    bool init(const ProjectConfig& cfg);
    void renderOpaque(const ProjectConfig& cfg, const glm::mat4& view, const glm::mat4& proj,
                      const glm::vec3& camPos, GLuint wetnessTex);
    GLuint getHdriTexture() const { return hdriTex_; }
    void release();

private:
    bool loadGlb(const ModelEntry& entry);
    GLuint createTexture2D(const unsigned char* data, int w, int h, int comp);
    GLuint loadTextureFile(const std::string& path);
    GLuint loadHdriFile(const std::string& path);

    GLuint progPbr_ = 0;
    GLuint defaultWhiteTex_ = 0;
    GLuint defaultNormalTex_ = 0;
    GLuint hdriTex_ = 0;
    GLuint wetMudAlbedoTex_ = 0;
    std::vector<GpuMeshPrimitive> primitives_;
    std::vector<GLuint> ownedTextures_;
};
