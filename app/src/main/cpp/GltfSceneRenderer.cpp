#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "tiny_gltf.h"
#include "GltfSceneRenderer.h"
#include "ShaderUtils.h"
#include <glm/gtc/type_ptr.hpp>
#include <android/log.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "GltfScene", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "GltfScene", __VA_ARGS__)

struct VertexPNUT {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float tx, ty, tz, tw;
};

bool GltfSceneRenderer::init(const ProjectConfig& cfg) {
    release();
    progPbr_ = ShaderUtils::linkGraphicsProgram(cfg.shaderPath("pbr_scene.vert"), cfg.shaderPath("pbr_scene.frag"));
    if (!progPbr_) return false;

    unsigned char white[4] = {255, 255, 255, 255};
    defaultWhiteTex_ = createTexture2D(white, 1, 1, 4);
    unsigned char flatN[4] = {128, 128, 255, 255};
    defaultNormalTex_ = createTexture2D(flatN, 1, 1, 4);

    hdriTex_ = loadHdriFile(cfg.hdriPath);

    for (const auto& m : cfg.models) {
        if (m.isTerrain && !m.wetMudAlbedo.empty()) {
            wetMudAlbedoTex_ = loadTextureFile(m.wetMudAlbedo);
        }
        loadGlb(m);
    }
    if (!wetMudAlbedoTex_) wetMudAlbedoTex_ = defaultWhiteTex_;
    LOGI("Loaded %zu GLB mesh primitives", primitives_.size());
    return true;
}

GLuint GltfSceneRenderer::createTexture2D(const unsigned char* data, int w, int h, int comp) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    GLenum fmt = (comp == 4) ? GL_RGBA : (comp == 3 ? GL_RGB : GL_RED);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, fmt, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    ownedTextures_.push_back(tex);
    return tex;
}

GLuint GltfSceneRenderer::loadTextureFile(const std::string& path) {
    int w = 0, h = 0, c = 0;
    unsigned char* px = stbi_load(path.c_str(), &w, &h, &c, 4);
    if (!px) return 0;
    GLuint tex = createTexture2D(px, w, h, 4);
    stbi_image_free(px);
    return tex;
}

GLuint GltfSceneRenderer::loadHdriFile(const std::string& path) {
    int w = 0, h = 0, c = 0;
    float* hdr = stbi_loadf(path.c_str(), &w, &h, &c, 3);
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    if (hdr) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, w, h, 0, GL_RGB, GL_FLOAT, hdr);
        glGenerateMipmap(GL_TEXTURE_2D);
        stbi_image_free(hdr);
    } else {
        float sky[3] = {0.55f, 0.72f, 0.92f};
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, 1, 1, 0, GL_RGB, GL_FLOAT, sky);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    ownedTextures_.push_back(tex);
    return tex;
}

bool GltfSceneRenderer::loadGlb(const ModelEntry& entry) {
    tinygltf::Model model;
    tinygltf::TinyGLTF loader;
    std::string err, warn;
    if (!loader.LoadBinaryFromFile(&model, &err, &warn, entry.path)) {
        LOGE("GLB load failed (%s): %s", entry.path.c_str(), err.c_str());
        return false;
    }

    std::vector<GLuint> modelTex(model.textures.size(), defaultWhiteTex_);
    for (size_t i = 0; i < model.textures.size(); ++i) {
        int src = model.textures[i].source;
        if (src >= 0 && src < (int)model.images.size()) {
            const auto& img = model.images[src];
            if (!img.image.empty()) {
                modelTex[i] = createTexture2D(img.image.data(), img.width, img.height, img.component);
            }
        }
    }

    for (const auto& mesh : model.meshes) {
        for (const auto& prim : mesh.primitives) {
            auto itPos = prim.attributes.find("POSITION");
            if (itPos == prim.attributes.end() || prim.indices < 0) continue;

            const auto& accPos = model.accessors[itPos->second];
            const auto& bvPos = model.bufferViews[accPos.bufferView];
            const float* posPtr = reinterpret_cast<const float*>(model.buffers[bvPos.buffer].data.data() + bvPos.byteOffset + accPos.byteOffset);

            const float* normPtr = nullptr;
            if (prim.attributes.count("NORMAL")) {
                const auto& a = model.accessors[prim.attributes.at("NORMAL")];
                const auto& bv = model.bufferViews[a.bufferView];
                normPtr = reinterpret_cast<const float*>(model.buffers[bv.buffer].data.data() + bv.byteOffset + a.byteOffset);
            }
            const float* uvPtr = nullptr;
            if (prim.attributes.count("TEXCOORD_0")) {
                const auto& a = model.accessors[prim.attributes.at("TEXCOORD_0")];
                const auto& bv = model.bufferViews[a.bufferView];
                uvPtr = reinterpret_cast<const float*>(model.buffers[bv.buffer].data.data() + bv.byteOffset + a.byteOffset);
            }
            const float* tanPtr = nullptr;
            if (prim.attributes.count("TANGENT")) {
                const auto& a = model.accessors[prim.attributes.at("TANGENT")];
                const auto& bv = model.bufferViews[a.bufferView];
                tanPtr = reinterpret_cast<const float*>(model.buffers[bv.buffer].data.data() + bv.byteOffset + a.byteOffset);
            }

            std::vector<VertexPNUT> verts(accPos.count);
            for (size_t v = 0; v < accPos.count; ++v) {
                verts[v].px = posPtr[v * 3 + 0];
                verts[v].py = posPtr[v * 3 + 1];
                verts[v].pz = posPtr[v * 3 + 2];
                verts[v].nx = normPtr ? normPtr[v * 3 + 0] : 0.0f;
                verts[v].ny = normPtr ? normPtr[v * 3 + 1] : 1.0f;
                verts[v].nz = normPtr ? normPtr[v * 3 + 2] : 0.0f;
                verts[v].u  = uvPtr ? uvPtr[v * 2 + 0] : 0.0f;
                verts[v].v  = uvPtr ? uvPtr[v * 2 + 1] : 0.0f;
                verts[v].tx = tanPtr ? tanPtr[v * 4 + 0] : 1.0f;
                verts[v].ty = tanPtr ? tanPtr[v * 4 + 1] : 0.0f;
                verts[v].tz = tanPtr ? tanPtr[v * 4 + 2] : 0.0f;
                verts[v].tw = tanPtr ? tanPtr[v * 4 + 3] : 1.0f;
            }

            const auto& accIdx = model.accessors[prim.indices];
            const auto& bvIdx = model.bufferViews[accIdx.bufferView];
            const unsigned char* idxData = model.buffers[bvIdx.buffer].data.data() + bvIdx.byteOffset + accIdx.byteOffset;
            size_t idxElemSize = (accIdx.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) ? 4 : 2;

            GpuMeshPrimitive gp{};
            gp.isTerrain = entry.isTerrain;
            gp.indexCount = (GLsizei)accIdx.count;
            gp.indexType = (accIdx.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
            gp.albedoTex = defaultWhiteTex_;
            gp.normalTex = defaultNormalTex_;
            gp.roughnessTex = defaultWhiteTex_;
            gp.metallicTex = defaultWhiteTex_;
            gp.aoTex = defaultWhiteTex_;

            if (prim.material >= 0 && prim.material < (int)model.materials.size()) {
                const auto& mat = model.materials[prim.material];
                const auto& pbr = mat.pbrMetallicRoughness;
                if (pbr.baseColorFactor.size() == 4) {
                    gp.baseColorFactor = glm::vec4(pbr.baseColorFactor[0], pbr.baseColorFactor[1],
                                                   pbr.baseColorFactor[2], pbr.baseColorFactor[3]);
                }
                gp.metallicFactor = (float)pbr.metallicFactor;
                gp.roughnessFactor = (float)pbr.roughnessFactor;
                if (pbr.baseColorTexture.index >= 0) gp.albedoTex = modelTex[pbr.baseColorTexture.index];
                if (pbr.metallicRoughnessTexture.index >= 0) {
                    gp.roughnessTex = modelTex[pbr.metallicRoughnessTexture.index];
                    gp.metallicTex = modelTex[pbr.metallicRoughnessTexture.index];
                }
                if (mat.normalTexture.index >= 0) gp.normalTex = modelTex[mat.normalTexture.index];
                if (mat.occlusionTexture.index >= 0) gp.aoTex = modelTex[mat.occlusionTexture.index];
            }

            glGenVertexArrays(1, &gp.vao);
            glBindVertexArray(gp.vao);
            glGenBuffers(1, &gp.vbo);
            glBindBuffer(GL_ARRAY_BUFFER, gp.vbo);
            glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(VertexPNUT), verts.data(), GL_STATIC_DRAW);

            glGenBuffers(1, &gp.ebo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gp.ebo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, accIdx.count * idxElemSize, idxData, GL_STATIC_DRAW);

            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(VertexPNUT), (void*)0);
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(VertexPNUT), (void*)(3 * sizeof(float)));
            glEnableVertexAttribArray(2);
            glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(VertexPNUT), (void*)(6 * sizeof(float)));
            glEnableVertexAttribArray(3);
            glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(VertexPNUT), (void*)(8 * sizeof(float)));
            glBindVertexArray(0);

            primitives_.push_back(gp);
        }
    }
    return true;
}

void GltfSceneRenderer::renderOpaque(const ProjectConfig& cfg, const glm::mat4& view, const glm::mat4& proj,
                                     const glm::vec3& camPos, GLuint wetnessTex) {
    glUseProgram(progPbr_);
    glm::mat4 model(1.0f);
    glm::mat3 normMat(1.0f);
    glUniformMatrix4fv(glGetUniformLocation(progPbr_, "uModel"), 1, GL_FALSE, glm::value_ptr(model));
    glUniformMatrix4fv(glGetUniformLocation(progPbr_, "uView"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(progPbr_, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
    glUniformMatrix3fv(glGetUniformLocation(progPbr_, "uNormalMatrix"), 1, GL_FALSE, glm::value_ptr(normMat));
    glUniform3fv(glGetUniformLocation(progPbr_, "uCameraPos"), 1, glm::value_ptr(camPos));
    glUniform3fv(glGetUniformLocation(progPbr_, "uSunDir"), 1, glm::value_ptr(cfg.sunDir));
    glm::vec3 sunCol = cfg.sunColor * cfg.sunIntensity;
    glUniform3fv(glGetUniformLocation(progPbr_, "uSunColor"), 1, glm::value_ptr(sunCol));
    glUniform4fv(glGetUniformLocation(progPbr_, "uTerrainBounds"), 1, glm::value_ptr(cfg.terrainBounds));

    glUniform1i(glGetUniformLocation(progPbr_, "uAlbedoTex"), 0);
    glUniform1i(glGetUniformLocation(progPbr_, "uNormalTex"), 1);
    glUniform1i(glGetUniformLocation(progPbr_, "uRoughnessTex"), 2);
    glUniform1i(glGetUniformLocation(progPbr_, "uMetallicTex"), 3);
    glUniform1i(glGetUniformLocation(progPbr_, "uAoTex"), 4);
    glUniform1i(glGetUniformLocation(progPbr_, "uHdriTex"), 5);
    glUniform1i(glGetUniformLocation(progPbr_, "uWetnessTex"), 6);
    glUniform1i(glGetUniformLocation(progPbr_, "uWetMudAlbedoTex"), 7);

    glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, hdriTex_);
    glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, wetnessTex);
    glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, wetMudAlbedoTex_);

    for (const auto& p : primitives_) {
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, p.albedoTex);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, p.normalTex);
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, p.roughnessTex);
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, p.metallicTex);
        glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, p.aoTex);

        glUniform4fv(glGetUniformLocation(progPbr_, "uBaseColorFactor"), 1, glm::value_ptr(p.baseColorFactor));
        glm::vec4 mf(p.metallicFactor, p.roughnessFactor, 1.0f, p.isTerrain ? 1.0f : 0.0f);
        glUniform4fv(glGetUniformLocation(progPbr_, "uMaterialFactors"), 1, glm::value_ptr(mf));

        glBindVertexArray(p.vao);
        glDrawElements(GL_TRIANGLES, p.indexCount, p.indexType, 0);
    }
    glBindVertexArray(0);
}

void GltfSceneRenderer::release() {
    for (auto& p : primitives_) {
        if (p.vao) glDeleteVertexArrays(1, &p.vao);
        if (p.vbo) glDeleteBuffers(1, &p.vbo);
        if (p.ebo) glDeleteBuffers(1, &p.ebo);
    }
    primitives_.clear();
    if (!ownedTextures_.empty()) {
        glDeleteTextures((GLsizei)ownedTextures_.size(), ownedTextures_.data());
        ownedTextures_.clear();
    }
    if (progPbr_) { glDeleteProgram(progPbr_); progPbr_ = 0; }
    defaultWhiteTex_ = defaultNormalTex_ = hdriTex_ = wetMudAlbedoTex_ = 0;
}
