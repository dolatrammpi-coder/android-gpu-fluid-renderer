#include "EditorPickState.h"
#include <set>
#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "tiny_gltf.h"
#undef TINYGLTF_IMPLEMENTATION
#undef STB_IMAGE_IMPLEMENTATION
#undef STB_IMAGE_WRITE_IMPLEMENTATION
#include "GltfSceneRenderer.h"
#include "json.hpp"
#include "GltfRuntime.h"
#include "GltfEnvironment.h"
#include "PrismLighting.h"
#include "ScenePhysics.h"
#include "StudioAnimation.h"
#include "ShaderUtils.h"
#include "ShorelineGrid.h"
#include "WaterSplashMotion.h"
#include "WaterWaves.h"
#include "SurfaceWaveGrid.h"
#include "CoupledWaterClock.h"
#include "WaterSurfaceMesh.h"
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <android/log.h>
#include <array>
#include <cstddef>
#include <fstream>
#include <numeric>
#include <unordered_set>
#include <unordered_map>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "GltfScene", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "GltfScene", __VA_ARGS__)

namespace {
struct Vertex {
    glm::vec3 position{0}, normal{0, 1, 0};
    glm::vec2 uv0{0};
    glm::vec4 tangent{1, 0, 0, 1}, color{1};
    glm::vec2 uv1{0};
};
struct MorphDelta { glm::vec4 position{0}, normal{0}, tangent{0}; };
struct Influence { glm::uvec4 joints{0}; glm::vec4 weights{0}; };
static_assert(sizeof(MorphDelta) == 48 && sizeof(Influence) == 32, "std430 layout mismatch");

struct TextureBinding {
    GLuint texture = 0;
    glm::mat3 uvTransform{1};
    int uvSet = 0;
};
struct Material {
    TextureBinding base, normal, metallicRoughness, occlusion, emissive;
    glm::vec4 baseColor{1};
    glm::vec3 emissiveFactor{0};
    float metallic = 1, roughness = 1, normalScale = 1, occlusionStrength = 1, alphaCutoff = 0.5f;
    glm::vec4 layer{0,0,0,1}; // coat, roughness, transmission, coat normal scale
    glm::vec4 sheen{0};
    std::array<TextureBinding,6> maps{};
    int decoded = 0, surface = 0;
    int alphaMode = 0; // 0 OPAQUE, 1 MASK, 2 BLEND
    bool doubleSided = false, unlit = false;
};
struct Primitive {
    GLuint vao = 0, vbo = 0, ebo = 0, morphBuffer = 0, influenceBuffer = 0;
    GLsizei count = 0;
    GLenum mode = GL_TRIANGLES;
    int vertexCount = 0, targetCount = 0, influenceSets = 0;
    uint32_t maximumJoint = 0;
    bool hasNormals = false, displacedWater = false;
    glm::vec3 center{0}, minBounds{0}, maxBounds{0};
    Material material;
    int slot=-1, originalAlpha=0;
    std::string materialName;
    glm::vec4 originalColor{1};
    glm::vec3 originalEmission{0};
    float originalMetallic=1,originalRoughness=1;
    std::vector<float> shorelinePositions;
    std::vector<uint32_t> shorelineIndices;
};
struct ClipInfo {std::string name;float duration=0;bool valid=true;};
struct SequenceClip {std::vector<gltfruntime::Channel> channels;float duration=0;};
struct Asset {
    std::unordered_map<int,SequenceClip> sequenceClips;
    bool hasAnimation() const {
        return !timeline.channels.empty() || std::any_of(sequenceClips.begin(),sequenceClips.end(),[](const auto& item){return !item.second.channels.empty();});
    }
    std::vector<ClipInfo> clips;
    bool glass = false;
    bool shorelineTerrain = false;
    bool fitShoreline = false;
    gltfruntime::SceneAnimation timeline;
    std::vector<std::vector<Primitive>> meshes;
    std::unordered_map<int,studio::ParticleMesh> collisions;
    std::vector<bool> terrainNodes;
    std::vector<bool> windNodes;
    std::vector<bool> waterNodes;
    GLuint wetMud = 0;
    size_t modelIndex = 0;
    std::vector<bool> originalActive;
    bool editorHadNodes=false;
    std::vector<GLuint> ownedTextures;

    void release() {
        for(auto& mesh:meshes)for(auto& primitive:mesh) {
            if(primitive.vao)glDeleteVertexArrays(1,&primitive.vao);
            const std::array<GLuint,4> objects={primitive.vbo,primitive.ebo,primitive.morphBuffer,primitive.influenceBuffer};
            glDeleteBuffers(GLsizei(objects.size()),objects.data());
        }
        if(!ownedTextures.empty())glDeleteTextures(GLsizei(ownedTextures.size()),ownedTextures.data());
    }
};
struct Draw {
    Asset* asset = nullptr;
    Primitive* primitive = nullptr;
    int node = 0;
    float distance = 0;
};

bool fileExists(const std::string& path) { return std::ifstream(path).good(); }
std::string bundledPbrPath(const ProjectConfig& cfg, const std::string& extension) {
    const std::string custom = cfg.rootDir + "/shaders/custom_pbr_scene." + extension;
    if (fileExists(custom)) return custom;
    const std::string bundled = cfg.rootDir + "/shaders/_engine_pbr_scene." + extension;
    return fileExists(bundled) ? bundled : cfg.shaderPath("pbr_scene." + extension);
}
bool endsWith(const std::string& value, const char* suffix) {
    const size_t n = std::strlen(suffix);
    return value.size() >= n && value.compare(value.size() - n, n, suffix) == 0;
}

static constexpr const char* kShadowVertSrc = R"GLSL(#version 310 es
precision highp float;
precision highp int;

layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec2 aUv;
layout(location = 5) in vec2 aUv1;
layout(location = 4) in vec4 aColor;
uniform mat3 maskTransform;
uniform int maskSet;
out vec3 maskUVAlpha;

struct MorphDelta { vec4 position; vec4 normal; vec4 tangent; };
struct Influence { uvec4 joints; vec4 weights; };
layout(std430, binding = 4) readonly buffer MorphTargets { MorphDelta morphTargets[]; };
layout(std430, binding = 5) readonly buffer MorphWeights { float morphWeights[]; };
layout(std430, binding = 6) readonly buffer JointMatrices { mat4 jointMatrices[]; };
layout(std430, binding = 7) readonly buffer SkinInfluences { Influence influences[]; };

uniform int uVertexCount;
uniform int uMorphCount;
uniform int uInfluenceSets;
uniform mat4 uModel;
uniform mat4 uLightSpaceMatrix;
uniform vec4 uWindParams;
uniform float uWindTime;

void main() {
    maskUVAlpha = vec3((maskTransform * vec3(maskSet == 1 ? aUv1 : aUv, 1.0)).xy, aColor.a);
    vec3 position = aPosition;
    for (int target = 0; target < uMorphCount; ++target) {
        float weight = morphWeights[target];
        if (abs(weight) < 1e-8) continue;
        position += weight * morphTargets[target * uVertexCount + gl_VertexID].position.xyz;
    }
    if (uInfluenceSets > 0) {
        mat4 skin = mat4(0.0);
        float totalWeight = 0.0;
        for (int set = 0; set < uInfluenceSets; ++set) {
            Influence influence = influences[gl_VertexID * uInfluenceSets + set];
            for (int joint = 0; joint < 4; ++joint) {
                float weight = influence.weights[joint];
                if (weight > 0.0) {
                    skin += weight * jointMatrices[influence.joints[joint]];
                    totalWeight += weight;
                }
            }
        }
        if (totalWeight > 1e-8) {
            skin /= totalWeight;
            position = (skin * vec4(position, 1.0)).xyz;
        }
    }
    vec4 wp = uModel * vec4(position, 1.0);
    if (uWindParams.w > 0.0001) {
        float heightMask = clamp(aPosition.y, 0.0, 2.5);
        float phase = wp.x * 1.4 + wp.z * 1.1 + uWindTime;
        float gust = sin(phase) + 0.45 * sin(phase * 2.3 + 1.1);
        wp.xyz += uWindParams.xyz * (gust * uWindParams.w * heightMask);
    }
    gl_Position = uLightSpaceMatrix * wp;
}
)GLSL";

static constexpr const char* kShadowFragSrc = R"GLSL(#version 310 es
precision highp float;
in vec3 maskUVAlpha;
uniform sampler2D maskBase;
uniform vec2 maskFactors;
void main() {
    if (maskFactors.y > 0.0 && texture(maskBase, maskUVAlpha.xy).a * maskUVAlpha.z * maskFactors.x < maskFactors.y) discard;
}
)GLSL";

GLuint compileInlineShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        LOGE("Inline shader compile error: %s", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint linkInlineProgram(const char* vertexSource, const char* fragmentSource) {
    GLuint vs = compileInlineShader(GL_VERTEX_SHADER, vertexSource);
    GLuint fs = compileInlineShader(GL_FRAGMENT_SHADER, fragmentSource);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024]{};
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        LOGE("Inline program link error: %s", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

float number(const tinygltf::Value& value, const char* key, float fallback) {
    if (!value.IsObject()) return fallback;
    const auto& field = value.Get(key);
    return field.IsNumber() ? float(field.GetNumberAsDouble()) : fallback;
}
}

struct GltfSceneRenderer::Impl {
    GLuint pickProgram=0,pickFbo=0,pickTexture=0,pickDepth=0;
    int pickWidth=0,pickHeight=0;
    bool picking=false,pickOpaqueOnly=false;
    float pickAlpha=.05f;
    std::set<std::pair<int,int>> pickExcluded;
    std::vector<std::pair<Asset*,int>> pickTargets;
    GLuint program = 0, white = 0, flatNormal = 0, dry = 0, hdri = 0, ibl = 0;
    GLuint shadowProgram = 0, shadowFbo = 0, shadowTex = 0;
    static constexpr GLsizei kShadowSize = 2048;
    glm::mat4 lightSpaceMatrix{1.0f};
    bool shadowsReady = false,shadowFrameValid=false;
    float lastTimeSec = 0.0f;
    int editorSelection=-1,editorNode=-1;
    scenephysics::CoupledWaterClock coupledClock;
    bool shorelineDirty = true;
    GLuint shorelineTexture = 0, shorelineVao = 0, shorelineVbo = 0;
    GLsizei shorelineVertexCount=0;
    size_t shorelineModel = 0, shorelineNode = 0;
    glm::vec4 shorelineBounds{0.0f};
    glm::ivec2 shorelineSize{0};
    std::vector<float> shorelineDepth;
    struct WaterImpact {
        size_t model, node;
        glm::vec4 wave; // world XZ origin, radius, strength
        float time;
        prism::SplashImpact splash;
    };
    std::vector<WaterImpact> waterImpacts;
    struct BodyWaterImpact {
        size_t model, node;
        scenephysics::WaterDisturbance event;
        prism::SplashImpact splash;
    };
    std::vector<BodyWaterImpact> bodyWaterImpacts;
    GLuint splashProgram = 0, splashVao = 0, splashMeshVbo = 0, splashInstanceVbo = 0;
    GLsizei splashVertexCount = 0;
    std::vector<prism::SplashDroplet> splashDroplets;
    std::unordered_map<uint64_t, glm::vec3> previousContactPositions;
    GLint shadowModelLoc = -1, shadowLightMatLoc = -1, shadowVertLoc = -1, shadowMorphLoc = -1, shadowInfLoc = -1;
    GLint shadowWindParamsLoc = -1, shadowWindTimeLoc = -1;
    scenephysics::ScenePhysicsSystem physics;
    GLuint morphWeights = 0, jointMatrices = 0, dummyBuffer = 0;
    float iblMaxLod = 0;
    GLint maxTexture = 0;
    GLint64 maxSsbo = 0;
    size_t waterVertexBudget=8192;
    bool embeddedCamera = true, natural = false;
    float anisotropy = 1;
    std::vector<unsigned> roles;
    GLuint brdf = 0;
    std::array<glm::vec3,9> irradiance{};
    bool prefiltered = false;
    std::string error;
    std::vector<GLuint> textures;
    std::vector<Asset> assets;
    std::unordered_map<std::string, GLint> uniformLocations;

    bool fail(const std::string& message) { error = message; LOGE("%s", error.c_str()); return false; }
    bool checkGl(const char* operation) {
        const GLenum status = glGetError();
        if (status == GL_NO_ERROR) return true;
        return fail(std::string(operation) + " failed (GL error " + std::to_string(status) + ")");
    }
    GLuint texture8(const unsigned char* bytes, int width, int height, int components,
                    const tinygltf::Sampler* sampler = nullptr, bool srgb = false) {
        if (!bytes || width <= 0 || height <= 0 || width > maxTexture || height > maxTexture || components < 1 || components > 4) {
            fail("Invalid texture dimensions or unsupported device texture size"); return 0;
        }
        std::vector<unsigned char> rgba;
        const unsigned char* pixels = bytes;
        if (components != 4) {
            rgba.resize(size_t(width) * size_t(height) * 4);
            for (size_t i = 0; i < size_t(width) * size_t(height); ++i) {
                rgba[i * 4] = bytes[i * size_t(components)];
                rgba[i * 4 + 1] = components <= 2 ? bytes[i * size_t(components)] : bytes[i * size_t(components) + 1];
                rgba[i * 4 + 2] = components <= 2 ? bytes[i * size_t(components)] : bytes[i * size_t(components) + 2];
                rgba[i * 4 + 3] = components == 2 ? bytes[i * 2 + 1] : 255;
            }
            pixels = rgba.data();
        }
        GLuint texture = 0;
        glGenTextures(1, &texture); glBindTexture(GL_TEXTURE_2D, texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, sampler && sampler->minFilter >= 0 ? sampler->minFilter : GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, sampler && sampler->magFilter >= 0 ? sampler->magFilter : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, sampler ? sampler->wrapS : GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, sampler ? sampler->wrapT : GL_REPEAT);
        // Constant fallback maps have no footprint. Some GLES drivers return
        // NaN for anisotropic filtering with a zero UV gradient on a 1x1 map.
        if (width>1 && height>1 && anisotropy > 1 && (!sampler || (sampler->magFilter != GL_NEAREST && sampler->minFilter != GL_NEAREST)))
            glTexParameterf(GL_TEXTURE_2D, 0x84FE, anisotropy);
        textures.push_back(texture);
        return checkGl("Texture upload") ? texture : 0;
    }
    GLuint textureFile(const std::string& path) {
        int w = 0, h = 0, c = 0;
        unsigned char* pixels = stbi_load(path.c_str(), &w, &h, &c, 4);
        if (!pixels) { fail("Could not load texture: " + path); return 0; }
        const GLuint texture = texture8(pixels, w, h, 4);
        stbi_image_free(pixels);
        return texture;
    }
    GLuint environment(const std::string& path, float& maxLod) {
        std::vector<gltfenvironment::Level> levels;
        if (!path.empty() && (endsWith(path, ".ktx") || endsWith(path, ".KTX"))) {
            if (!gltfenvironment::loadKtxCube(path, levels, error)) { LOGE("%s", error.c_str()); return 0; }
        } else if (!path.empty()) {
            int w = 0, h = 0, c = 0;
            float* pixels = stbi_loadf(path.c_str(), &w, &h, &c, 3);
            if (!pixels) { fail("Could not load HDR environment: " + path); return 0; }
            gltfenvironment::Level level; level.width = w; level.height = h;
            level.rgb.assign(pixels, pixels + size_t(w) * size_t(h) * 3u);
            stbi_image_free(pixels);
            levels.push_back(std::move(level));
        } else {
            gltfenvironment::Level level; level.width = level.height = 1; level.rgb = {0.55f, 0.72f, 0.92f};
            if (natural) level.rgb = {0.36f,0.36f,0.36f};
            levels.push_back(std::move(level));
        }
        GLuint texture = 0;
        glGenTextures(1, &texture); glBindTexture(GL_TEXTURE_2D, texture);
        textures.push_back(texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (size_t i = 0; i < levels.size(); ++i) {
            const auto& level = levels[i];
            if (level.width > maxTexture || level.height > maxTexture) { fail("Environment exceeds GPU texture limit"); return 0; }
            glTexImage2D(GL_TEXTURE_2D, GLint(i), GL_RGB16F, level.width, level.height, 0, GL_RGB, GL_FLOAT, level.rgb.data());
        }
        if (natural) {
            irradiance = prism::diffuse(levels.front());
            prefiltered = levels.size() > 1;
        }
        if (levels.size() == 1) {
            glGenerateMipmap(GL_TEXTURE_2D);
            maxLod = std::floor(std::log2(float(std::max(levels[0].width, levels[0].height))));
        } else {
            maxLod = float(levels.size() - 1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, GLint(levels.size() - 1));
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return checkGl("HDR environment upload") ? texture : 0;
    }
    template<typename Info> bool binding(const Info& info, const std::vector<GLuint>& images, GLuint fallback, TextureBinding& out) {
        out.texture = fallback;
        if (info.index < 0) return true;
        if (size_t(info.index) >= images.size()) return fail("glTF material references a missing texture");
        out.texture = images[size_t(info.index)]; out.uvSet = info.texCoord;
        const auto it = info.extensions.find("KHR_texture_transform");
        if (it != info.extensions.end()) {
            const auto& extension = it->second;
            if (!extension.IsObject()) return fail("Invalid KHR_texture_transform object");
            glm::vec2 offset(0), scale(1);
            const auto& offsets = extension.Get("offset");
            const auto& scales = extension.Get("scale");
            if (offsets.IsArray() && offsets.ArrayLen() == 2)
                offset = glm::vec2(offsets.Get(0).GetNumberAsDouble(), offsets.Get(1).GetNumberAsDouble());
            if (scales.IsArray() && scales.ArrayLen() == 2)
                scale = glm::vec2(scales.Get(0).GetNumberAsDouble(), scales.Get(1).GetNumberAsDouble());
            const float angle = number(extension, "rotation", 0);
            out.uvSet = int(number(extension, "texCoord", float(out.uvSet)));
            const float c = std::cos(angle), s = std::sin(angle);
            out.uvTransform = glm::mat3(glm::vec3(c * scale.x, s * scale.x, 0),
                                       glm::vec3(-s * scale.y, c * scale.y, 0),
                                       glm::vec3(offset.x, offset.y, 1));
        }
        if (out.uvSet < 0 || out.uvSet > 1) return fail("This renderer supports material TEXCOORD_0 and TEXCOORD_1");
        return true;
    }
    // Standard glTF material layers. Share the normal texture binding logic
    // so transforms and TEXCOORD_1 also work for extension maps.
    static constexpr const char* layerNames[6] = {"clearcoat","clearcoat","sheen","transmission","clearcoat","sheen"};
    static constexpr const char* mapNames[6] = {"clearcoatTexture","clearcoatRoughnessTexture","sheenColorTexture","transmissionTexture","clearcoatNormalTexture","sheenRoughnessTexture"};
    static const tinygltf::Value& layerOf(const tinygltf::Material& mat,int i) {
        static const tinygltf::Value empty;
        auto it=mat.extensions.find(std::string("KHR_materials_")+layerNames[i]);
        return it==mat.extensions.end()?empty:it->second;
    }
    static const tinygltf::Value& mapOf(const tinygltf::Material& mat,int i) {
        const auto& ext=layerOf(mat,i);
        return ext.IsObject()?ext.Get(mapNames[i]):ext;
    }
    bool material(const tinygltf::Model& model, int index, const std::vector<GLuint>& images, Material& out) {
        out.base.texture = out.metallicRoughness.texture = out.occlusion.texture = out.emissive.texture = white;
        out.normal.texture = flatNormal;
        for(int i=0;i<6;++i) out.maps[i].texture=i==4 ? flatNormal : white;
        if (index < 0) return true;
        if (size_t(index) >= model.materials.size()) return fail("Invalid glTF material index");
        const auto& m = model.materials[size_t(index)]; const auto& p = m.pbrMetallicRoughness;
        auto decoded = [&](int i) { return i >= 0 && size_t(i) < roles.size() && roles[size_t(i)] == 1; };
        out.decoded = (decoded(p.baseColorTexture.index) ? 1 : 0) | (decoded(m.emissiveTexture.index) ? 2 : 0);
        if (natural) {
            if (m.name.find("[skin]") != std::string::npos) out.surface = 1;
            else if (m.name.find("[cloth]") != std::string::npos) out.surface = 2;
            else if (m.name.find("[coat]") != std::string::npos) out.surface = 3;
            else if (m.name.find("[brushed]") != std::string::npos) out.surface = 4;
        }
        if (natural) {
            const auto& coat=layerOf(m,0);
            const auto& fabric=layerOf(m,2);
            const auto& glass=layerOf(m,3);
            if(coat.IsObject() && out.surface==3) out.surface=0;
            if(fabric.IsObject() && out.surface==2) out.surface=0;
            out.layer=glm::vec4(number(coat,"clearcoatFactor",0),number(coat,"clearcoatRoughnessFactor",0),
                                number(glass,"transmissionFactor",0),number(mapOf(m,4),"scale",1));
            if(fabric.IsObject()) {
                out.sheen.w=number(fabric,"sheenRoughnessFactor",0);
                const auto& rgb=fabric.Get("sheenColorFactor");
                if(rgb.IsArray() && rgb.ArrayLen()==3)
                    for(int k=0;k<3;k++) if(rgb.Get(k).IsNumber()) out.sheen[k]=float(rgb.Get(k).GetNumberAsDouble());
            }
            for(int i=0;i<6;i++) {
                const auto& map=mapOf(m,i);
                if(!map.IsObject()) continue;
                const auto& idx=map.Get("index");
                if(!idx.IsInt() || idx.GetNumberAsInt()<0) return fail(std::string("Invalid ")+mapNames[i]);
                tinygltf::TextureInfo info;
                info.index=idx.GetNumberAsInt();
                info.texCoord=int(number(map,"texCoord",0));
                const auto& ext=map.Get("extensions");
                if(ext.IsObject() && ext.Has("KHR_texture_transform"))
                    info.extensions["KHR_texture_transform"]=ext.Get("KHR_texture_transform");
                if(!binding(info,images,white,out.maps[i])) return false;
                if(i==2 && decoded(info.index)) out.decoded|=4;
                if(i==4) out.decoded|=8;
            }
        }
        if (p.baseColorFactor.size() == 4) out.baseColor = glm::vec4(p.baseColorFactor[0], p.baseColorFactor[1], p.baseColorFactor[2], p.baseColorFactor[3]);
        if (m.emissiveFactor.size() == 3) out.emissiveFactor = glm::vec3(m.emissiveFactor[0], m.emissiveFactor[1], m.emissiveFactor[2]);
        out.metallic = float(p.metallicFactor); out.roughness = float(p.roughnessFactor);
        out.normalScale = float(m.normalTexture.scale); out.occlusionStrength = float(m.occlusionTexture.strength);
        out.alphaMode = m.alphaMode == "BLEND" ? 2 : m.alphaMode == "MASK" ? 1 : 0;
        out.alphaCutoff = float(m.alphaCutoff); out.doubleSided = m.doubleSided;
        out.unlit = m.extensions.count("KHR_materials_unlit") != 0;
        const auto emissiveStrength = m.extensions.find("KHR_materials_emissive_strength");
        if (emissiveStrength != m.extensions.end()) out.emissiveFactor *= number(emissiveStrength->second, "emissiveStrength", 1);
        return binding(p.baseColorTexture, images, white, out.base) &&
               binding(p.metallicRoughnessTexture, images, white, out.metallicRoughness) &&
               binding(m.normalTexture, images, flatNormal, out.normal) &&
               binding(m.occlusionTexture, images, white, out.occlusion) &&
               binding(m.emissiveTexture, images, white, out.emissive);
    }
    bool attribute(const tinygltf::Model& model, const std::map<std::string, int>& attributes,
                   const char* name, int components, size_t count, std::vector<float>& values,
                   bool required = false) {
        const auto found = attributes.find(name);
        if (found == attributes.end()) { values.clear(); return !required || fail(std::string("Missing glTF attribute: ") + name); }
        if (!gltfruntime::decode(model, found->second, values, error)) return false;
        const auto& a = model.accessors[size_t(found->second)];
        if (gltfruntime::componentCount(a.type) != components || a.count != count)
            return fail(std::string("Invalid glTF attribute dimensions: ") + name);
        return true;
    }
    bool storage(GLuint& buffer, const void* data, size_t bytes, const char* label) {
        if (bytes > size_t(maxSsbo)) return fail(std::string(label) + " exceeds this GPU's storage buffer limit");
        glGenBuffers(1, &buffer); glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(bytes), data, GL_STATIC_DRAW);
        return checkGl(label);
    }
    bool primitive(const tinygltf::Model& model, const tinygltf::Primitive& source,
                   const std::vector<GLuint>& images, Primitive& p, bool retainShorelineMesh,bool refineWater,size_t waterBudget) {
        const auto position = source.attributes.find("POSITION");
        if (position == source.attributes.end()) return fail("glTF primitive has no POSITION attribute");
        std::vector<float> positions;
        if (!gltfruntime::decode(model, position->second, positions, error)) return false;
        const auto& a = model.accessors[size_t(position->second)];
        if (a.type != TINYGLTF_TYPE_VEC3 || a.count == 0 || a.count > size_t(std::numeric_limits<GLsizei>::max()))
            return fail("Invalid glTF POSITION accessor");
        const size_t count = a.count; p.vertexCount = int(count);
        std::vector<Vertex> vertices(count);
        glm::vec3 minimum(std::numeric_limits<float>::max()), maximum(-std::numeric_limits<float>::max());
        for (size_t i = 0; i < count; ++i) {
            vertices[i].position = glm::make_vec3(positions.data() + i * 3);
            minimum = glm::min(minimum, vertices[i].position); maximum = glm::max(maximum, vertices[i].position);
        }
        p.minBounds = minimum; p.maxBounds = maximum;
        p.center = (minimum + maximum) * 0.5f;
        std::vector<float> values;
        if (!attribute(model, source.attributes, "NORMAL", 3, count, values)) return false;
        p.hasNormals = !values.empty();
        if (p.hasNormals) for (size_t i = 0; i < count; ++i) vertices[i].normal = glm::make_vec3(values.data() + i * 3);
        if (!attribute(model, source.attributes, "TEXCOORD_0", 2, count, values)) return false;
        if (!values.empty()) for (size_t i = 0; i < count; ++i) vertices[i].uv0 = glm::make_vec2(values.data() + i * 2);
        if (!attribute(model, source.attributes, "TEXCOORD_1", 2, count, values)) return false;
        if (!values.empty()) for (size_t i = 0; i < count; ++i) vertices[i].uv1 = glm::make_vec2(values.data() + i * 2);
        if (!attribute(model, source.attributes, "TANGENT", 4, count, values)) return false;
        if (!values.empty()) for (size_t i = 0; i < count; ++i) vertices[i].tangent = glm::make_vec4(values.data() + i * 4);
        const auto color = source.attributes.find("COLOR_0");
        if (color != source.attributes.end()) {
            if (!gltfruntime::decode(model, color->second, values, error)) return false;
            const auto& accessor = model.accessors[size_t(color->second)];
            const int components = gltfruntime::componentCount(accessor.type);
            if (accessor.count != count || (components != 3 && components != 4)) return fail("Invalid vertex color accessor");
            for (size_t i = 0; i < count; ++i) vertices[i].color = glm::vec4(values[i * size_t(components)], values[i * size_t(components) + 1], values[i * size_t(components) + 2], components == 4 ? values[i * 4 + 3] : 1.0f);
        }
        std::vector<uint32_t> indices;
        if (source.indices >= 0) {
            if (!gltfruntime::indices(model, source.indices, indices, error)) return false;
        } else {
            indices.resize(count); std::iota(indices.begin(), indices.end(), 0u);
        }
        if (indices.size() > size_t(std::numeric_limits<GLsizei>::max())) return fail("glTF primitive has too many indices");
        for (uint32_t index : indices) if (index >= count) return fail("glTF index exceeds vertex count");
        p.count = GLsizei(indices.size());
        p.mode = source.mode < 0 ? GL_TRIANGLES : GLenum(source.mode);
        if (p.mode > GL_TRIANGLE_FAN) return fail("Unsupported glTF primitive mode");
        if (!material(model, source.material, images, p.material)) return false;
        p.slot=source.material;
        if(p.slot>=0)p.materialName=model.materials[p.slot].name;
        p.originalColor=p.material.baseColor;p.originalEmission=p.material.emissiveFactor;
        p.originalAlpha=p.material.alphaMode;p.originalMetallic=p.material.metallic;p.originalRoughness=p.material.roughness;
        // Every glTF morph target is kept; no hidden four-target truncation.
        p.targetCount = int(source.targets.size());
        if (count && source.targets.size() > size_t(maxSsbo) / count / sizeof(MorphDelta))
            return fail("Morph targets exceed this GPU's storage buffer limit");
        if (p.targetCount) {
            std::vector<MorphDelta> deltas(count * source.targets.size());
            for (size_t t = 0; t < source.targets.size(); ++t) {
                const auto& target = source.targets[t];
                for (const auto& name : {"POSITION", "NORMAL", "TANGENT"}) {
                    if (!attribute(model, target, name, 3, count, values)) return false;
                    if (values.empty()) continue;
                    for (size_t i = 0; i < count; ++i) {
                        const glm::vec4 value(glm::make_vec3(values.data() + i * 3), 0);
                        auto& delta = deltas[t * count + i];
                        if (std::strcmp(name, "POSITION") == 0) delta.position = value;
                        else if (std::strcmp(name, "NORMAL") == 0) delta.normal = value;
                        else delta.tangent = value;
                    }
                }
            }
            if (!storage(p.morphBuffer, deltas.data(), deltas.size() * sizeof(MorphDelta), "Morph target upload")) return false;
        }
        // JOINTS_n/WEIGHTS_n sets are packed into one SSBO so a skin is not
        // silently reduced to four influences or a fixed uniform bone limit.
        while (source.attributes.count("JOINTS_" + std::to_string(p.influenceSets))) ++p.influenceSets;
        for (const auto& attr : source.attributes) {
            if (attr.first.compare(0, 7, "JOINTS_") == 0 || attr.first.compare(0, 8, "WEIGHTS_") == 0) {
                bool known = false;
                for (int set = 0; set < p.influenceSets; ++set)
                    known = known || attr.first == "JOINTS_" + std::to_string(set) || attr.first == "WEIGHTS_" + std::to_string(set);
                if (!known) return fail("glTF joint/weight attribute sets must be paired and consecutive");
            }
        }
        if (p.influenceSets) {
            if (size_t(p.influenceSets) > size_t(maxSsbo) / count / sizeof(Influence)) return fail("Skin influences exceed GPU buffer limit");
            std::vector<Influence> influences(count * size_t(p.influenceSets));
            for (int set = 0; set < p.influenceSets; ++set) {
                const auto jointsName = "JOINTS_" + std::to_string(set), weightsName = "WEIGHTS_" + std::to_string(set);
                std::vector<float> joints, weights;
                if (!attribute(model, source.attributes, jointsName.c_str(), 4, count, joints, true) ||
                    !attribute(model, source.attributes, weightsName.c_str(), 4, count, weights, true)) return false;
                for (size_t i = 0; i < count; ++i) {
                    auto& influence = influences[i * size_t(p.influenceSets) + size_t(set)];
                    for (int c = 0; c < 4; ++c) {
                        const float j = joints[i * 4 + size_t(c)];
                        if (j < 0 || j > 65535 || std::floor(j) != j) return fail("Invalid skin joint index");
                        influence.joints[c] = uint32_t(j); influence.weights[c] = std::max(0.0f, weights[i * 4 + size_t(c)]);
                        if (influence.weights[c] > 0) p.maximumJoint = std::max(p.maximumJoint, uint32_t(j));
                    }
                }
            }
            if (!storage(p.influenceBuffer, influences.data(), influences.size() * sizeof(Influence), "Skin influence upload")) return false;
        }
        if(retainShorelineMesh && p.mode==GL_TRIANGLES && !p.targetCount && !p.influenceSets) {
            p.shorelinePositions=positions;p.shorelineIndices=indices;
        }
        if(refineWater && p.mode==GL_TRIANGLES && !p.targetCount && !p.influenceSets) {
            prism::subdivideWater(vertices,indices,waterBudget);
            p.vertexCount=int(vertices.size());p.count=GLsizei(indices.size());
            p.displacedWater=maximum.y-minimum.y<=.002f;
        }
        glGenVertexArrays(1, &p.vao); glBindVertexArray(p.vao);
        glGenBuffers(1, &p.vbo); glBindBuffer(GL_ARRAY_BUFFER, p.vbo);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &p.ebo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, p.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(indices.size() * sizeof(uint32_t)), indices.data(), GL_STATIC_DRAW);
        const std::array<int, 6> sizes = {3, 3, 2, 4, 4, 2};
        const std::array<size_t, 6> offsets = {offsetof(Vertex, position), offsetof(Vertex, normal), offsetof(Vertex, uv0), offsetof(Vertex, tangent), offsetof(Vertex, color), offsetof(Vertex, uv1)};
        for (GLuint i = 0; i < sizes.size(); ++i) {
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(offsets[i]));
        }
        glBindVertexArray(0);
        return checkGl("glTF geometry upload");
    }
    bool load(const ModelEntry& entry, const ProjectConfig& cfg,size_t modelIndex) {
        tinygltf::Model model; tinygltf::TinyGLTF loader; std::string warning, problem;
        const bool success = endsWith(entry.path, ".gltf") ? loader.LoadASCIIFromFile(&model, &problem, &warning, entry.path) : loader.LoadBinaryFromFile(&model, &problem, &warning, entry.path);
        if (!success) return fail("Could not load " + entry.path + ": " + problem);
        if (!warning.empty()) LOGI("%s", warning.c_str());
        const std::unordered_set<std::string> supported = {"KHR_texture_transform", "KHR_mesh_quantization", "KHR_materials_unlit", "KHR_materials_emissive_strength","KHR_materials_clearcoat","KHR_materials_sheen","KHR_materials_transmission"};
        for (const auto& extension : model.extensionsRequired)
            if (!supported.count(extension)) return fail("Required glTF extension is not supported: " + extension);
        assets.emplace_back();
        Asset& asset = assets.back();
        const bool sequenced=entry.sequenceEnabled && !entry.sequence.empty();
        const int clipIndex=sequenced?entry.sequence.front().clip.index:(entry.clip.overridden?entry.clip.index:cfg.animationIndex);
        if((sequenced || entry.clip.overridden) && (model.animations.empty() || size_t(clipIndex)>=model.animations.size()))return fail("Selected model has no such animation clip");
        if (!asset.timeline.load(model, clipIndex, (sequenced || entry.clip.overridden)?false:cfg.loopAnimation, entry.modelTransform, entry.disabledNodeNames, error)) return false;
        if(sequenced)for(const auto& segment:entry.sequence) {
            const auto& c=segment.clip;
            if(!asset.sequenceClips.count(c.index)) {
                gltfruntime::SceneAnimation clip;
                if(!clip.load(model,c.index,false,entry.modelTransform,entry.disabledNodeNames,error))return false;
                asset.sequenceClips.emplace(c.index,SequenceClip{std::move(clip.channels),clip.duration});
            }
            const float duration=asset.sequenceClips.at(c.index).duration,end=c.until<0?duration:c.until;
            if(end>7200 || c.from>duration || end>duration || end<c.from || (end==c.from && duration>0))return fail("Sequence trim exceeds clip duration");
        }
        if(entry.clip.overridden && !sequenced) {
            const auto& c=entry.clip;const float end=c.until<0?asset.timeline.duration:c.until;
            if(end>7200 || c.from>asset.timeline.duration || end>asset.timeline.duration || end<c.from || (end==c.from && asset.timeline.duration>0))return fail("Clip trim exceeds selected animation duration");
        }
        for(size_t i=0;i<std::min(size_t(256),model.animations.size());++i) {
            const auto& animation=model.animations[i];ClipInfo info;info.name=animation.name.empty()?"Clip "+std::to_string(i):animation.name;
            std::unordered_set<int> used;
            for(const auto& channel:animation.channels)used.insert(channel.sampler);
            for(int index:used) {
                if(index<0 || size_t(index)>=animation.samplers.size()){info.valid=false;continue;}
                const auto& sampler=animation.samplers[size_t(index)];std::vector<float> times;std::string issue;
                if(!gltfruntime::decode(model,sampler.input,times,issue) || times.empty()){info.valid=false;continue;}
                const auto& accessor=model.accessors[size_t(sampler.input)];
                if(accessor.type!=TINYGLTF_TYPE_SCALAR || accessor.componentType!=TINYGLTF_COMPONENT_TYPE_FLOAT)info.valid=false;
                for(size_t j=0;j<times.size();++j)if(!std::isfinite(times[j]) || times[j]<0 || (j && times[j]<=times[j-1]))info.valid=false;
                info.duration=std::max(info.duration,times.back());
            }
            if(info.duration>7200)info.valid=false;
            asset.clips.push_back(std::move(info));
        }
        asset.shorelineTerrain = natural && entry.shorelineTerrain;
        asset.fitShoreline = natural && entry.fitShoreline;
        asset.terrainNodes.assign(asset.timeline.nodes.size(), entry.isTerrain);
        asset.windNodes.assign(asset.timeline.nodes.size(), false);
        asset.waterNodes.assign(asset.timeline.nodes.size(), false);
        auto isWaterName = [this](const std::string& raw) -> bool {
            std::string s = raw;
            for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            if (natural) {
                const auto dot = s.find_last_of('.');
                if (dot != std::string::npos && s.find_first_not_of("0123456789",dot+1) == std::string::npos) s.resize(dot);
                return s == "water" || s == "river" || s == "pond" || s == "lake" || s == "stream" ||
                       s.find("river_surface") != std::string::npos || s.find("water_surface") != std::string::npos;
            }
            auto hasWord = [&](const char* token) -> bool {
                size_t pos = s.find(token);
                const size_t len = std::strlen(token);
                while (pos != std::string::npos) {
                    const bool leftOk = (pos == 0) || !std::isalpha(static_cast<unsigned char>(s[pos - 1]));
                    const bool rightOk = (pos + len >= s.size()) || !std::isalpha(static_cast<unsigned char>(s[pos + len]));
                    if (leftOk && rightOk) return true;
                    pos = s.find(token, pos + 1);
                }
                return false;
            };
            return hasWord("river") || hasWord("water") || hasWord("stream") || hasWord("pond") || hasWord("lake") ||
                   s.find("river_surface") != std::string::npos || s.find("water_surface") != std::string::npos;
        };
        const bool entryIsWater = asset.fitShoreline || (!natural && (isWaterName(entry.id) || isWaterName(entry.path)));
        for (int index : asset.timeline.order) {
            const auto& node = asset.timeline.nodes[size_t(index)];
            if (entryIsWater || isWaterName(node.name) ||
                (!natural && node.parent >= 0 && asset.waterNodes[size_t(node.parent)])) {
                asset.waterNodes[size_t(index)] = true;
            }
            if (!asset.waterNodes[size_t(index)] &&
                (scenephysics::isFoliageNodeName(node.name, cfg.windNodeNames) ||
                (node.parent >= 0 && asset.windNodes[size_t(node.parent)]))) {
                asset.windNodes[size_t(index)] = true;
            }
        }
        const std::unordered_set<std::string> terrainNames(entry.wetTerrainNodeNames.begin(), entry.wetTerrainNodeNames.end());
        for (int index : asset.timeline.order) {
            auto& terrain = asset.terrainNodes;
            const auto& node = asset.timeline.nodes[size_t(index)];
            if (terrainNames.count(node.name) || (node.parent >= 0 && terrain[size_t(node.parent)])) terrain[size_t(index)] = true;
        }
        asset.wetMud = entry.wetMudAlbedo.empty() ? white : textureFile(entry.wetMudAlbedo);
        if (!asset.wetMud) return false;
        // Shared color/data textures stay linear and decode only on color reads.
        roles.assign(model.textures.size(), 0);
        auto tag = [&](int index, unsigned bit) {
            if (index >= 0 && size_t(index) < roles.size()) roles[size_t(index)] |= bit;
        };
        if (natural) for (const auto& mat : model.materials) {
            tag(mat.pbrMetallicRoughness.baseColorTexture.index, 1);
            tag(mat.emissiveTexture.index, 1);
            tag(mat.pbrMetallicRoughness.metallicRoughnessTexture.index, 2);
            for(int i=0;i<6;i++) {
                const auto& map=mapOf(mat,i);
                if(map.IsObject() && map.Get("index").IsInt()) tag(map.Get("index").GetNumberAsInt(),i==2 ? 1 : 2);
            }
            tag(mat.normalTexture.index, 2);
            tag(mat.occlusionTexture.index, 2);
        }
        std::vector<GLuint> modelTextures(model.textures.size(), white);
        std::vector<size_t> remainingImageUses(model.images.size(), 0);
        for (const auto& texture : model.textures)
            if (texture.source >= 0 && size_t(texture.source) < remainingImageUses.size())
                ++remainingImageUses[size_t(texture.source)];
        for (size_t i = 0; i < model.images.size(); ++i)
            if (!remainingImageUses[i]) std::vector<unsigned char>().swap(model.images[i].image);
        for (size_t i = 0; i < model.textures.size(); ++i) {
            const auto& texture = model.textures[i];
            if (texture.source < 0 || size_t(texture.source) >= model.images.size()) return fail("Invalid glTF texture source");
            if (texture.sampler >= 0 && size_t(texture.sampler) >= model.samplers.size()) return fail("Invalid glTF sampler index");
            auto& image = model.images[size_t(texture.source)];
            if (image.image.empty()) return fail("glTF image could not be decoded");
            const auto* sampler = texture.sampler >= 0 ? &model.samplers[size_t(texture.sampler)] : nullptr;
            if (image.bits == 16) {
                const size_t pixels = size_t(image.width) * size_t(image.height) * size_t(image.component);
                if (pixels > image.image.size() / 2) return fail("Truncated 16-bit glTF image");
                std::vector<unsigned char> converted(pixels);
                for (size_t k = 0; k < pixels; ++k) converted[k] = uint8_t(gltfruntime::loadNumber<uint16_t>(image.image.data() + k * 2) >> 8u);
                modelTextures[i] = texture8(converted.data(), image.width, image.height, image.component, sampler, roles[i] == 1);
            } else {
                if (image.bits != 8 || size_t(image.width) * size_t(image.height) * size_t(image.component) > image.image.size()) return fail("Unsupported/truncated glTF image pixels");
                modelTextures[i] = texture8(image.image.data(), image.width, image.height, image.component, sampler, roles[i] == 1);
            }
            if (!modelTextures[i]) return false;
            // The full borewell package has 336 MiB of decoded source images.
            // Release each after its final texture upload to avoid holding the
            // entire CPU image set alongside the 448 MiB mipmapped GPU set.
            if (--remainingImageUses[size_t(texture.source)] == 0)
                std::vector<unsigned char>().swap(image.image);
        }
        asset.meshes.resize(model.meshes.size());
        // Upload only meshes reachable from the selected scene. Unreferenced
        // repair leftovers must never appear as a second motor at the origin.
        std::vector<bool> needed(model.meshes.size(), false);
        for (const auto& node : asset.timeline.nodes) if (node.active && node.mesh >= 0) needed[size_t(node.mesh)] = true;
        std::vector<bool> waterMesh(model.meshes.size(),true);
        for(size_t i=0;i<asset.timeline.nodes.size();++i) {
            const auto& node=asset.timeline.nodes[i];
            if(node.active && node.mesh>=0 && (!asset.waterNodes[i] || node.skin>=0))waterMesh[node.mesh]=false;
        }
        for (size_t i = 0; i < model.meshes.size(); ++i) if (needed[i]) {
            bool collider=false;
            for(const auto& e:cfg.particleEmitters)if(e.collisionModel==int(modelIndex) &&
                    size_t(e.collisionNode)<asset.timeline.nodes.size()) {
                const auto& node=asset.timeline.nodes[e.collisionNode];
                if(node.name==e.collisionName && node.mesh==int(i) && node.skin<0)collider=true;
            }
            auto& primitives = asset.meshes[i];
            primitives.resize(model.meshes[i].primitives.size());
            for (size_t j = 0; j < primitives.size(); ++j)
                if (!primitive(model, model.meshes[i].primitives[j], modelTextures, primitives[j],
                               collider || asset.shorelineTerrain || asset.fitShoreline, natural && cfg.waterWaves.geometryEnabled && waterMesh[i], cfg.offline?32768:8192)) return false;
            if(collider) {
                auto& mesh=asset.collisions[int(i)];
                for(auto& p:primitives) {
                    if(!p.displacedWater)mesh.add(p.shorelinePositions,p.shorelineIndices);
                    if(!asset.shorelineTerrain && !asset.fitShoreline) {
                        std::vector<float>().swap(p.shorelinePositions);
                        std::vector<uint32_t>().swap(p.shorelineIndices);
                    }
                }
                mesh.finish();
            }
        }
        for (const auto& node : asset.timeline.nodes) if (node.active && node.mesh >= 0 && node.skin >= 0) {
            const auto& skin = asset.timeline.skins[size_t(node.skin)];
            if (skin.joints.empty() || skin.joints.size() > size_t(maxSsbo) / sizeof(glm::mat4)) return fail("Invalid or oversized glTF skin");
            for (const auto& p : asset.meshes[size_t(node.mesh)])
                if (!p.influenceSets || p.maximumJoint >= skin.joints.size()) return fail("Skin joint attributes do not match the node's skin");
        }
        for(const auto& mesh:asset.meshes) for(const auto& prim:mesh)
            if(prim.material.layer.z>0) asset.glass=true;
        LOGI("Loaded %s: %zu nodes, %zu meshes, %zu animation channels", entry.path.c_str(), asset.timeline.nodes.size(), asset.meshes.size(), asset.timeline.channels.size());
        return true;
    }
    bool syncAssets(const ProjectConfig& cfg,float seconds) {
        const auto at=[&](size_t i){
            if(i>=cfg.models.size())return false;
            const auto& m=cfg.models[i];
            return !m.editorHidden && seconds+1e-5f>=m.visibleFrom && seconds+1e-5f<m.visibleUntil;
        };
        // Free ended shots before loading the next GLB so memory is bounded
        // by concurrent models, not the duration of the reel.
        if(std::any_of(assets.begin(),assets.end(),[&](const Asset& a){return !at(a.modelIndex);})) {
            // Only at a shot boundary: retire the previous frame's GPU references
            // before allocating the next shot's textures.
            glFinish();
        }
        for(auto i=assets.begin();i!=assets.end();) {
            if(!at(i->modelIndex)) {shorelineDirty = true; i->release();i=assets.erase(i);}
            else ++i;
        }
        for(size_t i=0;i<cfg.models.size();++i) {
            if(!at(i)||std::any_of(assets.begin(),assets.end(),[&](const Asset& a){return a.modelIndex==i;}))continue;
            shorelineDirty = true;
            size_t first=textures.size(), count=assets.size();
            bool ok=load(cfg.models[i],cfg,i);
            if(assets.size()==count) return false;
            auto& asset=assets.back();
            asset.modelIndex=i;
            for(const auto& n:asset.timeline.nodes)asset.originalActive.push_back(n.active);
            asset.ownedTextures.assign(textures.begin()+first,textures.end());
            textures.resize(first);
            if(!ok){asset.release();assets.pop_back();return false;}
            if(cfg.editorPhysicsLinked) {
                std::unordered_set<std::string> assigned;
                for(const auto& body:cfg.rigidBodies)if(editorphysics::matches(cfg,i,body.editorModelKey,body.modelId)) {
                    const auto count=std::count_if(asset.timeline.order.begin(),asset.timeline.order.end(),[&](int n){return asset.timeline.nodes[n].name==body.nodeName;});
                    if(count>1)return fail("Linked rigid body node name is ambiguous: "+body.nodeName);
                    if(count==0 && (!body.editorModelKey.empty() || !body.modelId.empty()))return fail("Linked rigid body node not found: "+body.nodeName);
                    if(count && !assigned.insert(body.nodeName).second)return fail("Multiple rigid bodies target one linked node: "+body.nodeName);
                }
            }
        }
        for(auto& a:assets){
            const auto transform=cfg.editorModelTransform(a.modelIndex,seconds);
            if(a.timeline.rootTransform!=transform && (a.fitShoreline || a.shorelineTerrain))shorelineDirty=true;
            a.timeline.rootTransform=transform;
        }
        return true;
    }
#include "ParticleBirths.inc"
    bool attachment(int model,int index,const std::string& name,glm::mat4& out) const {
        for(const auto& a:assets)if(int(a.modelIndex)==model) {
            if(index<0){out=a.timeline.rootTransform;return true;}
            if(size_t(index)>=a.timeline.nodes.size())return false;
            const auto& node=a.timeline.nodes[index];
            if(!node.active || node.name!=name)return false;
            out=node.world;return true;
        }
        return false;
    }
    void applyMaterials(const ProjectConfig& cfg) {
        for(auto& a:assets)for(auto& mesh:a.meshes)for(auto& p:mesh) {
            auto& m=p.material;
            m.baseColor=p.originalColor;m.emissiveFactor=p.originalEmission;m.alphaMode=p.originalAlpha;
            m.metallic=p.originalMetallic;m.roughness=p.originalRoughness;
            for(const auto& e:cfg.surfaces)if(e.model==int(a.modelIndex) && e.slot==p.slot && e.name==p.materialName) {
                m.baseColor={e.color,e.opacity};m.emissiveFactor=e.emissive;
                m.metallic=e.metallic;m.roughness=e.roughness;
                if(e.opacity<1)m.alphaMode=2;
                break;
            }
        }
    }
    bool sampleTimeline(const ProjectConfig& cfg,const Asset& asset,gltfruntime::SceneAnimation& timeline,float seconds) {
        const auto& model=cfg.models[asset.modelIndex];
        if(!model.sequenceEnabled || model.sequence.empty()){timeline.sample(cfg.modelClipTime(asset.modelIndex,seconds,timeline.duration));return true;}
        const auto& sequence=model.sequence;
        auto next=std::upper_bound(sequence.begin(),sequence.end(),seconds,[](float t,const auto& s){return t<s.clip.start;});
        const size_t index=next==sequence.begin()?0:size_t(next-sequence.begin()-1);const auto& segment=sequence[index];
        const auto sample=[&](const ModelClipSegment& s,float t) {
            const auto found=asset.sequenceClips.find(s.clip.index);if(found==asset.sequenceClips.end())return false;
            const auto& clip=found->second;const auto& c=s.clip;const double end=c.until<0?clip.duration:c.until,span=std::max(0.0,end-c.from);
            double elapsed=std::max(0.0,double(std::min(t,s.end))-c.start)*c.speed;
            elapsed=c.loop && span>0?std::fmod(elapsed,span):std::min(elapsed,span);
            timeline.sampleChannels(clip.channels,clip.duration,false,float(c.from+elapsed));return true;
        };
        const bool fading=index>0 && segment.fade>0 && seconds>=segment.clip.start && seconds<segment.clip.start+segment.fade;
        std::vector<gltfruntime::Pose> previous;
        if(fading){if(!sample(sequence[index-1],sequence[index-1].end))return fail("Sequence clip cache missing");for(const auto& n:timeline.nodes)previous.push_back(n.pose);}
        if(!sample(segment,seconds))return fail("Sequence clip cache missing");
        if(fading){float a=glm::clamp((seconds-segment.clip.start)/segment.fade,0.f,1.f);a=a*a*(3-2*a);if(!timeline.blendPrevious(previous,a))return fail("Clip poses cannot be blended");}
        return true;
    }
    bool sampleEdits(const ProjectConfig& cfg,Asset& a,float seconds,const Asset* source=nullptr) {
        if(!sampleTimeline(cfg,source?*source:a,a.timeline,seconds))return false;
        for(const auto& e:cfg.jointEdits)if(e.model==int(a.modelIndex) && e.lag>0 && e.lagStrength>0 &&
                size_t(e.node)<a.timeline.nodes.size() && a.timeline.nodes[e.node].name==e.name) {
            auto delayed=a.timeline;
            if(!sampleTimeline(cfg,source?*source:a,delayed,std::max(0.f,seconds-e.lag)))return false;
            auto& pose=a.timeline.nodes[e.node].pose;
            if(!pose.hasMatrix)pose.rotation=glm::slerp(pose.rotation,delayed.nodes[e.node].pose.rotation,e.lagStrength);
        }
        studio::pose(cfg,int(a.modelIndex),a.timeline,seconds);
        auto& nodes=a.timeline.nodes;
        const bool any=std::any_of(cfg.editorNodes.begin(),cfg.editorNodes.end(),[&](const EditorNodeEdit& n){return n.model==int(a.modelIndex);});
        if(!any) {
            if(a.editorHadNodes)for(size_t i=0;i<nodes.size();++i)nodes[i].active=a.originalActive[i];
            a.editorHadNodes=false;return true;
        }
        a.editorHadNodes=true;
        std::vector<glm::mat4> delta(nodes.size(),glm::mat4(1));
        for(int i:a.timeline.order) {
            auto& n=nodes[i];n.active=a.originalActive[i] && (n.parent<0 || nodes[n.parent].active);
            const auto inherited=n.parent<0?glm::mat4(1):delta[n.parent];
            const auto original=n.world;n.world=inherited*original;
            for(const auto& e:cfg.editorNodes)if(e.model==int(a.modelIndex) && e.node==i) {
                if(e.name!=n.name || n.skin>=0)return fail("Editor node identity changed or skinned mesh selected; use model mode for skinned meshes");
                const glm::vec3 pivot(n.world[3]);
                const auto edit=glm::translate(glm::mat4(1),pivot)*e.transform*glm::translate(glm::mat4(1),-pivot);
                n.world=edit*n.world;n.active=n.active && e.visible;
            }
            if(std::fabs(glm::determinant(original))>1e-12f)delta[i]=n.world*glm::inverse(original);
            else delta[i]=inherited;
        }
        for(const auto& e:cfg.editorNodes)if(e.model==int(a.modelIndex) && size_t(e.node)>=nodes.size())return fail("Editor node is missing from GLB");
        return true;
    }
    bool prepareEditorBody(const ProjectConfig& cfg,const Asset& asset,int node,float seconds,glm::mat4& world,RigidBodyConfig& body) {
        const bool animated=std::any_of(cfg.editorModelTracks.begin(),cfg.editorModelTracks.end(),[&](const auto& track){return track.model==int(asset.modelIndex) && track.enabled;});
        if(!cfg.editorPhysicsLinked && !animated && !cfg.models[asset.modelIndex].clip.overridden && !cfg.models[asset.modelIndex].sequenceEnabled)return true;
        const auto& entry=cfg.models[asset.modelIndex];
        auto baseline=asset.timeline;baseline.rootTransform=entry.editorBaseTransform;
        if(!sampleTimeline(cfg,asset,baseline,seconds))return false;
        Asset edited;edited.modelIndex=asset.modelIndex;edited.timeline=asset.timeline;edited.originalActive=asset.originalActive;
        for(size_t i=0;i<edited.timeline.nodes.size();++i)edited.timeline.nodes[i].active=asset.originalActive[i];
        edited.timeline.rootTransform=cfg.editorModelTransform(asset.modelIndex,seconds);
        if(!sampleEdits(cfg,edited,seconds,&asset))return false;
        world=edited.timeline.nodes[size_t(node)].world;
        if(!cfg.editorPhysicsLinked)return true;
        if(!editorphysics::body(body,baseline.nodes[size_t(node)].world,world))return fail("Linked rigid body transform is singular, mirrored, sheared or outside proxy limits (collision radius >= 0.001 m): "+body.nodeName);
        return true;
    }
    void releaseShoreline() {
        if (shorelineTexture) glDeleteTextures(1, &shorelineTexture);
        if (shorelineVao) glDeleteVertexArrays(1, &shorelineVao);
        if (shorelineVbo) glDeleteBuffers(1, &shorelineVbo);
        shorelineTexture = shorelineVao = shorelineVbo = 0;
        shorelineDepth.clear();
        shorelineSize = glm::ivec2(0);
    }

    bool updateShoreline() {
        if (!shorelineDirty) return true;
        shorelineDirty = false;
        releaseShoreline();
        const Asset* river = nullptr;
        size_t riverNode = 0;
        for (const auto& asset : assets) {
            if (!asset.fitShoreline) continue;
            for (size_t i = 0; i < asset.timeline.nodes.size(); ++i) {
                const auto& node = asset.timeline.nodes[i];
                if (!node.active || node.mesh < 0) continue;
                if (river || node.skin >= 0 || asset.meshes[size_t(node.mesh)].size() != 1) {
                    LOGI("Shoreline fitting requires one static, horizontal water primitive");
                    return true;
                }
                river = &asset;
                riverNode = i;
            }
        }
        if (!river) return true;
        const auto& node = river->timeline.nodes[riverNode];
        if (river->hasAnimation()) {
            LOGI("Shoreline fitting requires a static water model");
            return true;
        }
        const auto& water = river->meshes[size_t(node.mesh)][0];
        if (water.shorelineIndices.empty()) return true;
        const float determinant = glm::determinant(glm::mat3(node.world));
        if (!std::isfinite(determinant) || std::fabs(determinant) < 1e-12f) return true;

        auto worldPositions = [](const Primitive& primitive, const glm::mat4& world) {
            std::vector<glm::vec3> result;
            result.reserve(primitive.shorelinePositions.size() / 3);
            for (size_t i = 0; i < primitive.shorelinePositions.size(); i += 3) {
                const glm::vec3 local = glm::make_vec3(primitive.shorelinePositions.data() + i);
                result.push_back(glm::vec3(world * glm::vec4(local, 1.0f)));
            }
            return result;
        };
        const auto waterVertices = worldPositions(water, node.world);
        glm::vec3 lower = waterVertices.front(), upper = lower;
        for (const auto& point : waterVertices) {
            if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) return true;
            lower = glm::min(lower, point);
            upper = glm::max(upper, point);
        }
        if (upper.y - lower.y > 0.025f || upper.x <= lower.x || upper.z <= lower.z) {
            LOGI("Shoreline fitting skipped for non-horizontal or empty water");
            return true;
        }
        constexpr float expansion = 3.0f;
        const float waterY = (lower.y + upper.y) * 0.5f;
        const glm::vec2 first = glm::vec2(lower.x, lower.z) - expansion;
        const glm::vec2 last = glm::vec2(upper.x, upper.z) + expansion;
        const glm::vec2 extent = last - first;
        if (!std::isfinite(extent.x) || !std::isfinite(extent.y) || extent.x <= 0 || extent.y <= 0) return true;
        prism::ShorelineGrid grid(first, extent);
        auto rasterize = [&](const Primitive& source, const std::vector<glm::vec3>& vertices, bool terrain) {
            const auto& indices = source.shorelineIndices;
            for (size_t i = 0; i + 2 < indices.size(); i += 3)
                grid.rasterize(vertices[indices[i]], vertices[indices[i + 1]], vertices[indices[i + 2]], terrain);
        };
        rasterize(water, waterVertices, false);
        for (const auto& asset : assets) {
            if (!asset.shorelineTerrain || asset.hasAnimation()) continue;
            for (const auto& groundNode : asset.timeline.nodes) {
                if (!groundNode.active || groundNode.mesh < 0 || groundNode.skin >= 0) continue;
                for (const auto& primitive : asset.meshes[size_t(groundNode.mesh)]) {
                    if (primitive.shorelineIndices.empty()) continue;
                    rasterize(primitive, worldPositions(primitive, groundNode.world), true);
                }
            }
        }
        auto depth = grid.depth(waterY, expansion);
        if (depth.empty()) {
            LOGI("Shoreline fitting skipped: no overlapping, submerged terrain");
            return true;
        }

        // ES 3 supports linear filtering for half-float textures. Reuse the
        // wetness sampler on the water draw to stay within 16 texture units.
        glGenTextures(1, &shorelineTexture);
        glBindTexture(GL_TEXTURE_2D, shorelineTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, grid.size.x, grid.size.y, 0, GL_RED, GL_FLOAT, depth.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        const glm::mat4 inverse = glm::inverse(node.world);
        const glm::vec3 normal = glm::normalize(glm::transpose(glm::mat3(node.world)) * glm::vec3(0, 1, 0));
        const std::array<glm::vec2, 6> corners = {
            glm::vec2(0, 0), glm::vec2(0, 1), glm::vec2(1, 0),
            glm::vec2(1, 0), glm::vec2(0, 1), glm::vec2(1, 1)
        };
        std::vector<Vertex> vertices(6);
        for (size_t i = 0; i < corners.size(); ++i) {
            const auto point = first + extent * corners[i];
            vertices[i].position = glm::vec3(inverse * glm::vec4(point.x, waterY, point.y, 1));
            vertices[i].normal = normal;
            vertices[i].uv0 = vertices[i].uv1 = corners[i];
        }
        std::vector<uint32_t> shoreIndices={0,1,2,3,4,5};
        // Flat fitted surfaces use a bounded non-indexed triangle list here.
        prism::subdivideWater(vertices,shoreIndices,waterVertexBudget);
        std::vector<Vertex> shoreTriangles;shoreTriangles.reserve(shoreIndices.size());
        for(auto index:shoreIndices)shoreTriangles.push_back(vertices[index]);
        shorelineVertexCount=GLsizei(shoreTriangles.size());
        glGenVertexArrays(1, &shorelineVao);
        glBindVertexArray(shorelineVao);
        glGenBuffers(1, &shorelineVbo);
        glBindBuffer(GL_ARRAY_BUFFER, shorelineVbo);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(shoreTriangles.size()*sizeof(Vertex)), shoreTriangles.data(), GL_STATIC_DRAW);
        const std::array<int, 6> sizes = {3, 3, 2, 4, 4, 2};
        const std::array<size_t, 6> offsets = {offsetof(Vertex, position), offsetof(Vertex, normal),
            offsetof(Vertex, uv0), offsetof(Vertex, tangent), offsetof(Vertex, color), offsetof(Vertex, uv1)};
        for (GLuint i = 0; i < sizes.size(); ++i) {
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(offsets[i]));
        }
        glBindVertexArray(0);
        shorelineModel = river->modelIndex;
        shorelineNode = riverNode;
        shorelineBounds = glm::vec4(first, extent);
        shorelineSize = grid.size;
        shorelineDepth = std::move(depth);
        LOGI("Terrain shoreline: %d x %d, water height %.3f", grid.size.x, grid.size.y, waterY);
        return checkGl("Terrain shoreline upload");
    }

    bool wetAt(size_t model, size_t node, glm::vec2 point) const {
        if (!shorelineTexture || model != shorelineModel || node != shorelineNode) return true;
        const glm::vec2 uv = (point - glm::vec2(shorelineBounds)) / glm::vec2(shorelineBounds.z, shorelineBounds.w);
        if (uv.x < 0.0f || uv.y < 0.0f || uv.x >= 1.0f || uv.y >= 1.0f) return false;
        const auto cell = glm::ivec2(uv * glm::vec2(shorelineSize));
        return shorelineDepth[size_t(cell.y) * size_t(shorelineSize.x) + size_t(cell.x)] > 0.0f;
    }

    struct Surface {
        size_t model, node;
        float level;
        glm::vec2 lower, upper;
    };

    std::vector<Surface> waterSurfaces() const {
        std::vector<Surface> surfaces;
        for (const auto& asset : assets) for (size_t i = 0; i < asset.timeline.nodes.size(); ++i) {
            const auto& node = asset.timeline.nodes[i];
            if (!node.active || node.mesh < 0 || !asset.waterNodes[i]) continue;
            const auto& mesh = asset.meshes[size_t(node.mesh)];
            if (mesh.empty()) continue;
            const float level = (node.world * glm::vec4(mesh.front().center, 1)).y;
            glm::vec2 lower(std::numeric_limits<float>::max()), upper(-std::numeric_limits<float>::max());
            for (const auto& p : mesh) for (int corner = 0; corner < 8; ++corner) {
                const glm::vec3 local((corner & 1) ? p.maxBounds.x : p.minBounds.x,
                                      (corner & 2) ? p.maxBounds.y : p.minBounds.y,
                                      (corner & 4) ? p.maxBounds.z : p.minBounds.z);
                const glm::vec4 world = node.world * glm::vec4(local, 1);
                const glm::vec2 xz(world.x, world.z);
                lower = glm::min(lower, xz);
                upper = glm::max(upper, xz);
            }
            if (shorelineTexture && shorelineModel == asset.modelIndex && shorelineNode == i) {
                lower = glm::vec2(shorelineBounds);
                upper = lower + glm::vec2(shorelineBounds.z, shorelineBounds.w);
            }
            surfaces.push_back({asset.modelIndex, i, level, lower, upper});
        }
        return surfaces;
    }

    struct EditorCollider {size_t source,model;scenephysics::StaticCollider proxy;};
    std::vector<EditorCollider> editorColliders;
    bool collectStaticColliders(const ProjectConfig& cfg, float seconds,
                               std::vector<scenephysics::StaticCollider>& result) {
        result.clear();result.reserve(cfg.staticColliders.size());editorColliders.clear();
        for(size_t sourceIndex=0;sourceIndex<cfg.staticColliders.size();++sourceIndex) {
            const auto& source=cfg.staticColliders[sourceIndex];
            const auto append=[&](const scenephysics::StaticCollider& collider,size_t model) {
                result.push_back(collider);if(cfg.editorInspect)editorColliders.push_back({sourceIndex,model,collider});
            };
            if(source.modelId.empty() && source.editorModelKey.empty()) {append(scenephysics::manualCollider(source),cfg.models.size());continue;}
            std::vector<size_t> matching;
            for(size_t i=0;i<cfg.models.size();++i)if(editorphysics::matches(cfg,i,source.editorModelKey,source.modelId))matching.push_back(i);
            if(matching.empty())return fail("Static collider linked model not found: "+source.modelId);
            if(!cfg.editorPhysicsLinked && matching.size()>1)return fail("Static collider model_id is ambiguous");
            for(const auto index:matching) {
            auto collider=scenephysics::manualCollider(source);
            const auto& entry=cfg.models[index];
            if(entry.editorHidden || seconds<entry.visibleFrom || seconds>=entry.visibleUntil) continue;
            const auto asset=std::find_if(assets.begin(),assets.end(),[index](const Asset& a){return a.modelIndex==index;});
            if(asset==assets.end()) return fail("Visible static collider model was not loaded");
            if(!source.fromNodeBounds) {
                glm::mat4 delta=cfg.editorPhysicsLinked?cfg.editorModelDelta(index,seconds):glm::mat4(1);
                if(cfg.editorPhysicsLinked && !source.nodeName.empty()) {
                    const auto target=std::find_if(asset->timeline.nodes.begin(),asset->timeline.nodes.end(),[&](const auto& n){return n.name==source.nodeName;});
                    if(target==asset->timeline.nodes.end())return fail("Manual linked collider node not found");
                    if(std::count_if(asset->timeline.nodes.begin(),asset->timeline.nodes.end(),[&](const auto& n){return n.name==source.nodeName;})!=1)return fail("Ambiguous manual collider node");
                    if(!target->active)continue;
                    for(const auto& rb:cfg.rigidBodies)if(rb.nodeName==target->name && editorphysics::matches(cfg,index,rb.editorModelKey,rb.modelId))return fail("Static collider cannot follow a dynamic body; use its collision proxy");
                    auto baseline=asset->timeline;baseline.rootTransform=entry.editorBaseTransform;if(!sampleTimeline(cfg,*asset,baseline,seconds))return false;
                    const auto base=baseline.nodes[size_t(target-asset->timeline.nodes.begin())].world;
                    if(std::fabs(glm::determinant(base))<1e-12f)return fail("Singular manual collider source");
                    delta=target->world*glm::inverse(base);
                }
                if(!editorphysics::finite(delta))return fail("Invalid linked collider transform");
                collider.center=glm::vec3(delta*glm::vec4(collider.center,1));
                const glm::mat3 l(delta);collider.halfExtents=glm::abs(l[0])*collider.halfExtents.x+glm::abs(l[1])*collider.halfExtents.y+glm::abs(l[2])*collider.halfExtents.z;
                collider.radius*=editorphysics::stretch(l);
                if(!editorphysics::finite(collider.center) || !editorphysics::finite(collider.halfExtents) || !std::isfinite(collider.radius) || collider.radius>1e6f || glm::any(glm::greaterThan(glm::abs(collider.center),glm::vec3(1e6f))) || glm::any(glm::greaterThan(collider.halfExtents,glm::vec3(1e6f))))return fail("Linked collider exceeds world limits");
                append(collider,index);continue;
            }
            if(asset->hasAnimation()) return fail("Node-derived colliders need a static GLB: "+source.modelId);
            const gltfruntime::Node* target=nullptr;
            for(const auto& node:asset->timeline.nodes) if(node.name==source.nodeName) {
                if(target) return fail("Static collider node name is ambiguous: "+source.nodeName);
                target=&node;
            }
            if(!target || target->mesh<0 || target->skin>=0) return fail("Static collider needs an unskinned mesh node: "+source.nodeName);
            if(!target->active) continue;
            for(const auto& body:cfg.rigidBodies) if(body.nodeName==target->name && editorphysics::matches(cfg,index,body.editorModelKey,body.modelId))
                return fail("Static collider cannot reference a dynamic rigid body node: "+target->name);
            const auto& mesh=asset->meshes[size_t(target->mesh)];
            if(mesh.empty()) return fail("Static collider node has no geometry");
            glm::vec3 lower(std::numeric_limits<float>::max()), upper(-std::numeric_limits<float>::max());
            for(const auto& primitive:mesh) {
                if(primitive.targetCount) return fail("Node-derived colliders cannot use morph meshes");
                for(int corner=0;corner<8;++corner) {
                    const glm::vec3 p((corner&1)?primitive.maxBounds.x:primitive.minBounds.x,
                                      (corner&2)?primitive.maxBounds.y:primitive.minBounds.y,
                                      (corner&4)?primitive.maxBounds.z:primitive.minBounds.z);
                    const auto world=glm::vec3(target->world*glm::vec4(p,1));
                    lower=glm::min(lower,world);upper=glm::max(upper,world);
                }
            }
            collider.center=(lower+upper)*.5f;
            float padding=source.padding;
            if(cfg.editorPhysicsLinked) {
                auto baseline=asset->timeline;baseline.rootTransform=entry.editorBaseTransform;if(!sampleTimeline(cfg,*asset,baseline,seconds))return false;
                const size_t nodeIndex=size_t(target-asset->timeline.nodes.data());const auto base=baseline.nodes[nodeIndex].world;
                if(std::fabs(glm::determinant(base))<1e-12f)return fail("Singular linked collider source");
                padding*=editorphysics::stretch(glm::mat3(target->world*glm::inverse(base)));
            }
            collider.halfExtents=glm::max((upper-lower)*.5f,glm::vec3(.001f))+padding;
            collider.radius=cfg.editorPhysicsLinked && source.shape=="sphere"?glm::length(collider.halfExtents):std::max({collider.halfExtents.x,collider.halfExtents.y,collider.halfExtents.z});
            for(int axis=0;axis<3;++axis) if(!std::isfinite(collider.center[axis]) || !std::isfinite(collider.halfExtents[axis]) || std::fabs(collider.center[axis])>1e6f || collider.halfExtents[axis]>1e6f)
                return fail("Static collider bounds are not finite or exceed world limits");
            append(collider,index);
            }
            if(result.size()>256)return fail("Expanded linked colliders exceed 256");
        }
        if(result.size()>256)return fail("Expanded linked colliders exceed 256");
        return true;
    }

    scenephysics::WaterBodySample sampleBodyWater(const ProjectConfig& cfg, const std::vector<Surface>& surfaces,
                                                 const glm::vec3& position, float seconds) const {
        scenephysics::WaterBodySample result;
        const Surface* selected = nullptr;
        const glm::vec2 point(position.x, position.z);
        for (const auto& water : surfaces) {
            if (glm::any(glm::lessThan(point, water.lower)) || glm::any(glm::greaterThan(point, water.upper)) ||
                !wetAt(water.model, water.node, point)) continue;
            if (!selected || water.level > selected->level) selected = &water;
        }
        if (!selected) return result;
        result.wet = true;
        float coverage = 1;
        if (shorelineTexture && selected->model == shorelineModel && selected->node == shorelineNode) {
            const glm::vec2 uv = (point - glm::vec2(shorelineBounds)) / glm::vec2(shorelineBounds.z, shorelineBounds.w);
            const auto cell = glm::ivec2(uv * glm::vec2(shorelineSize));
            coverage = glm::smoothstep(0.015f, 0.20f, shorelineDepth[size_t(cell.y) * size_t(shorelineSize.x) + size_t(cell.x)]);
        }
        const auto velocity = cfg.waterCurrent.velocity();
        const glm::vec2 current(velocity.x, velocity.z);
        auto wave = scenephysics::ambientWaterWave(cfg.waterWaves, point, seconds, current);
        glm::vec2 impactSlope(0);
        const WavePatch* patch=nullptr;
        for(const auto& p:patches)if(p.surface.model==selected->model && p.surface.node==selected->node)patch=&p;
        if(patch) {
            if(!patch->field.contains(point))return {};
            const auto field=patch->field.sample(point);
            wave.height+=field.x;
            impactSlope+=glm::vec2(field.y,field.z);
            wave.verticalVelocity+=patch->field.verticalVelocity(point);
        }
        glm::vec2 orbital(0);
        if(patch)orbital=patch->field.horizontalVelocity(point);
        int count = 0;
        for (auto hit = waterImpacts.rbegin(); hit != waterImpacts.rend() && count < 4 && !patch; ++hit) {
            if (hit->model != selected->model || hit->node != selected->node || seconds < hit->time) continue;
            ++count;
            const float age = seconds - hit->time;
            const auto impact = scenephysics::impactWaterWave(hit->wave, age, point, current);
            wave.height += impact.height;
            impactSlope += impact.slope;
            constexpr float dt = 0.001f;
            // Material derivative: follow a parcel transported by the current,
            // rather than mistaking horizontal advection for vertical water speed.
            wave.verticalVelocity += (scenephysics::impactWaterWave(hit->wave, age + dt, point + current * dt, current).height -
                scenephysics::impactWaterWave(hit->wave, age - dt, point - current * dt, current).height) / (2 * dt);
        }
        wave.slope += impactSlope / std::max(1.0f, glm::length(impactSlope) * 1.5f);
        result.displacement = wave.height * coverage;
        result.level = selected->level + result.displacement;
        result.waveVelocity=glm::vec3(orbital.x,wave.verticalVelocity,orbital.y)*coverage;
        result.velocity=velocity+result.waveVelocity;
        result.normal = glm::normalize(glm::vec3(-wave.slope.x * coverage, 1, -wave.slope.y * coverage));
        return result;
    }

    void updateWaterImpacts(const ProjectConfig& cfg, float seconds, float previousTime) {
        const float dt = seconds - previousTime;
        if (dt < 0.0f) {
            previousContactPositions.clear();
            waterImpacts.clear();
        }
        if (dt == 0.0f && !previousContactPositions.empty()) return;
        waterImpacts.erase(std::remove_if(waterImpacts.begin(), waterImpacts.end(),
            [seconds](const WaterImpact& hit) { return seconds - hit.time >= 2.8f; }), waterImpacts.end());
        const auto surfaces = waterSurfaces();

        std::unordered_map<uint64_t, glm::vec3> nextPositions;
        for (const auto& asset : assets) for (size_t i = 0; i < asset.timeline.nodes.size(); ++i) {
            const auto& node = asset.timeline.nodes[i];
            if (!node.active || node.name.find("[water_interactor]")==std::string::npos) continue;
            const auto body = std::find_if(cfg.rigidBodies.begin(), cfg.rigidBodies.end(),
                [&](const RigidBodyConfig& rb) { return rb.buoyancyEnabled && rb.nodeName == node.name && editorphysics::matches(cfg,asset.modelIndex,rb.editorModelKey,rb.modelId); });
            // Buoyant rigid bodies use fixed-tick entry/wake/collision events below.
            // Do not also create a render-FPS-dependent entry event for them.
            if (body != cfg.rigidBodies.end()) continue;
            if (node.name.find("[water_interactor]") == std::string::npos && body == cfg.rigidBodies.end()) continue;
            const uint64_t key = (uint64_t(asset.modelIndex) << 32) | uint64_t(i);
            glm::vec3 center(node.world[3]);
            float radius = 0.35f;
            if (node.mesh >= 0 && !asset.meshes[size_t(node.mesh)].empty()) {
                const auto& primitive = asset.meshes[size_t(node.mesh)][0];
                const float scale = std::max({glm::length(glm::vec3(node.world[0])),
                                              glm::length(glm::vec3(node.world[1])),
                                              glm::length(glm::vec3(node.world[2]))});
                center = glm::vec3(node.world * glm::vec4(primitive.center, 1));
                radius = std::max(0.05f, glm::length(primitive.maxBounds - primitive.minBounds) * scale * 0.25f);
            }
            nextPositions.emplace(key, center);
            const auto previous = previousContactPositions.find(key);
            if (dt <= 0.0f || dt > 0.5f || previous == previousContactPositions.end()) continue;
            const glm::vec3 travel = center - previous->second;
            const float speed = -travel.y / dt;
            if (speed < 0.10f) continue;
            const Surface* first = nullptr;
            float contact = 1.0f;
            glm::vec2 origin(0);
            for (const auto& water : surfaces) {
                const float gap = previous->second.y - radius - water.level;
                if (gap <= 0.0f || gap + travel.y > 0.0f) continue;
                const float u = gap / -travel.y;
                if (first && u >= contact) continue;
                const auto position = previous->second + travel * u;
                const glm::vec2 point(position.x, position.z);
                if (glm::any(glm::lessThan(point, water.lower)) || glm::any(glm::greaterThan(point, water.upper))
                    || !wetAt(water.model, water.node, point)) continue;
                first = &water;
                contact = u;
                origin = point;
            }
            if (first) {
                const float strength = glm::clamp(speed / 6.0f, 0.12f, 1.0f);
                if (waterImpacts.size() == 8) waterImpacts.erase(waterImpacts.begin());
                const float impactTime = previousTime + contact * dt;
                const prism::SplashImpact splash{
                    {origin.x, first->level, origin.y},
                    {travel.x / dt, travel.y / dt, travel.z / dt},
                    radius, impactTime, uint32_t(key) ^ uint32_t(key >> 32) * 1664525u
                };
                waterImpacts.push_back({first->model, first->node,
                    glm::vec4(origin, radius, strength), impactTime, splash});
            }
        }
        previousContactPositions.swap(nextPositions);
    }

    void updateRigidWaterEffects(const std::vector<Surface>& surfaces) {
        bodyWaterImpacts.clear();
        for (const auto& event : physics.waterEvents()) {
            const auto source = std::find_if(assets.begin(), assets.end(),
                [&](const Asset& a) { return a.modelIndex == size_t(event.body >> 32); });
            if (source == assets.end()) continue;
            const glm::vec2 point(event.origin.x,event.origin.z);
            const Surface* selected = nullptr;
            for (const auto& water : surfaces) {
                if (glm::any(glm::lessThan(point,water.lower)) || glm::any(glm::greaterThan(point,water.upper)) ||
                    !wetAt(water.model,water.node,point)) continue;
                if (!selected || std::fabs(water.level-event.origin.y) < std::fabs(selected->level-event.origin.y))
                    selected = &water;
            }
            if (!selected || std::fabs(selected->level-event.origin.y) > event.radius + .3f) continue;
            const auto seed = uint32_t(event.body) ^ uint32_t(event.body >> 32) * 1664525u ^
                uint32_t(std::lround(event.time * 120)) * 747796405u;
            prism::SplashImpact splash{{event.origin.x,event.origin.y,event.origin.z},
                {event.velocity.x,event.velocity.y,event.velocity.z},event.radius,event.time,seed};
            if (event.kind == scenephysics::WaterDisturbanceKind::Collision) {
                splash.surfaceImpulse = event.impulseSpeed;
                splash.velocity[1] = 0; // horizontal hit, not a fictitious downward entry
            } else if (event.kind == scenephysics::WaterDisturbanceKind::Wake) {
                splash.velocity = {0,0,0}; // smooth wakes never throw droplets
            }
            bodyWaterImpacts.push_back({selected->model,selected->node,event,splash});
        }
    }

    struct WavePatch {
        Surface surface;
        scenephysics::SurfaceWaveGrid field;
        GLuint texture=0;
    };
    std::vector<WavePatch> patches;
    std::vector<glm::vec4> wavePixels;
    std::vector<scenephysics::SurfaceWaveGrid::Source> waveSources;
    std::vector<scenephysics::StaticCollider> waveObstacles;
    std::unordered_map<uint64_t,glm::vec2> materialWaterlines;

    void clearWaves() {
        for(auto& p:patches)if(p.texture)glDeleteTextures(1,&p.texture);
        patches.clear();
        waveObstacles.clear();
        materialWaterlines.clear();
    }
    static uint64_t surfaceKey(size_t model,size_t node) {
        return (uint64_t(model)<<32)|uint64_t(node);
    }

    void updateWaterlines(const ProjectConfig& cfg,const std::vector<Surface>& surfaces) {
        materialWaterlines.clear();
        if(surfaces.empty() || !natural)return;
        for(const auto& asset:assets)for(int id:asset.timeline.order) {
            const auto& n=asset.timeline.nodes[id];
            if(!n.active || n.mesh<0)continue;
            const auto key=surfaceKey(asset.modelIndex,id);
            for(size_t i=0;i<cfg.rigidBodies.size();++i) {
                const auto& b=cfg.rigidBodies[i];
                if(b.buoyancyEnabled && b.nodeName==n.name && editorphysics::matches(cfg,asset.modelIndex,b.editorModelKey,b.modelId))
                    materialWaterlines[key]=physics.wetMaterial(asset.modelIndex,id,i);
            }
            for(const auto& c:cfg.staticColliders) {
                if(c.nodeName.empty() || c.nodeName!=n.name || !editorphysics::matches(cfg,asset.modelIndex,c.editorModelKey,c.modelId))continue;
                for(const auto& p:asset.meshes[n.mesh]) {
                    const auto center=glm::vec3(n.world*glm::vec4((p.minBounds+p.maxBounds)*.5f,1));
                    const auto half=(p.maxBounds-p.minBounds)*.5f;
                    const auto ext=glm::abs(glm::vec3(n.world[0]))*half.x+
                                   glm::abs(glm::vec3(n.world[1]))*half.y+
                                   glm::abs(glm::vec3(n.world[2]))*half.z;
                    for(const auto& surface:surfaces) {
                        if(std::fabs(surface.level-center.y)>ext.y)continue;
                        const glm::vec2 point(center.x,center.z);
                        if(glm::any(glm::lessThan(point,surface.lower)) || glm::any(glm::greaterThan(point,surface.upper))
                           || !wetAt(surface.model,surface.node,point))continue;
                        materialWaterlines[key]={surface.level,1};
                    }
                }
            }
        }
    }

    bool updateWaveFields(const ProjectConfig& cfg,const std::vector<Surface>& surfaces,
                          const std::vector<scenephysics::StaticCollider>& obstacles,bool reset,bool upload=true,bool simulate=true) {
        if(upload)updateWaterlines(cfg,surfaces);
        if(!natural || (cfg.rigidBodies.empty() && cfg.staticColliders.empty() && !shorelineTexture))return true;
        // Water draws reuse texture unit 7. Other materials keep their own maps.
        const size_t count=std::min<size_t>(4,surfaces.size());
        reset=reset || patches.size()!=count || obstacles.size()!=waveObstacles.size();
        for(size_t i=0;!reset && i<count;++i) {
            const auto& a=patches[i].surface;const auto& b=surfaces[i];
            reset=a.model!=b.model || a.node!=b.node || a.lower!=b.lower || a.upper!=b.upper || a.level!=b.level;
        }
        for(size_t i=0;!reset && i<obstacles.size();++i) {
            const auto& a=waveObstacles[i];const auto& b=obstacles[i];
            reset=a.sphere!=b.sphere || a.center!=b.center || a.halfExtents!=b.halfExtents || a.radius!=b.radius;
        }
        if(reset) {
            for(auto& p:patches)if(p.texture)glDeleteTextures(1,&p.texture);
            patches.clear();waveObstacles=obstacles;
            const auto flow=cfg.waterCurrent.velocity();
            for(size_t i=0;i<count;++i) {
                const auto& water=surfaces[i];
                patches.push_back({water,{},0});
                auto& patch=patches.back();
                if(glm::any(glm::lessThanEqual(water.upper-water.lower,glm::vec2(.001f))))continue;
                patch.field.initialize(water.lower,water.upper,water.level,{flow.x,flow.z},obstacles,
                    160,[&](glm::vec2 point) {
                        if(!shorelineTexture || water.model!=shorelineModel || water.node!=shorelineNode)return 2.f;
                        if(!wetAt(water.model,water.node,point))return 0.f;
                        const auto uv=(point-water.lower)/(water.upper-water.lower);
                        const auto cell=glm::clamp(glm::ivec2(uv*glm::vec2(shorelineSize)),glm::ivec2(0),shorelineSize-1);
                        return shorelineDepth[cell.y*shorelineSize.x+cell.x];
                    });
                glGenTextures(1,&patch.texture);
                glBindTexture(GL_TEXTURE_2D,patch.texture);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
                glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA16F,patch.field.size.x,patch.field.size.y);
            }
        }
        if(!simulate)return true;
        auto& sources=waveSources;
        for(auto& p:patches) {
            if(!p.texture)continue;
            sources.clear();
            const auto& s=p.surface;
            for(const auto& hit:bodyWaterImpacts)if(hit.model==s.model && hit.node==s.node) {
                const auto& e=hit.event;
                sources.push_back({{e.origin.x,e.origin.z},e.direction,e.radius,e.strength,e.time,
                    e.kind==scenephysics::WaterDisturbanceKind::Wake});
            }
            for(const auto& hit:waterImpacts)if(hit.model==s.model && hit.node==s.node)
                sources.push_back({glm::vec2(hit.wave),{},hit.wave.z,hit.wave.w,hit.time,false});
            std::stable_sort(sources.begin(),sources.end(),[](const auto& a,const auto& b){return a.time<b.time;});
            p.field.advance(lastTimeSec,sources);
            if(!upload)continue;
            const auto dim=p.field.size;
            wavePixels.resize(dim.x*dim.y);
            for(int i=0;i<dim.x*dim.y;++i)wavePixels[i]=p.field.sample(i);
            glBindTexture(GL_TEXTURE_2D,p.texture);
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,dim.x,dim.y,GL_RGBA,GL_FLOAT,wavePixels.data());
        }
        return checkGl("Water response grid");
    }

    GLuint bindWaveField(size_t model,size_t node) {
        for(auto& p:patches)if(p.texture && p.surface.model==model && p.surface.node==node) {
            const auto range=p.surface.upper-p.surface.lower;
            glUniform4f(uniform("uWaveBounds"),p.surface.lower.x,p.surface.lower.y,range.x,range.y);
            glUniform1i(uniform("uWaterImpactCount"),0);
            glUniform1i(uniform("uBodyWaterCount"),0);
            return p.texture;
        }
        glUniform4f(uniform("uWaveBounds"),0,0,0,0);
        uploadWaterImpacts(model,node);
        return 0;
    }
    bool initWaterSplashes() {
        static constexpr const char* vertexSource = R"GLSL(#version 310 es
precision highp float;
layout(location = 0) in vec3 aSphere;
layout(location = 1) in vec4 aPositionRadius;
layout(location = 2) in vec4 aVelocityOpacity;
uniform mat4 uView;
uniform mat4 uProjection;
out vec3 vPosition;
out vec3 vNormal;
out float vOpacity;
void main() {
    float speed = length(aVelocityOpacity.xyz);
    vec3 axis = speed > 0.001 ? aVelocityOpacity.xyz / speed : vec3(0.0, 1.0, 0.0);
    vec3 reference = abs(axis.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(axis, reference));
    vec3 bitangent = cross(axis, tangent);
    float stretch = 1.0 + min(speed * 0.08, 0.65);
    vec3 shape = tangent * aSphere.x + axis * aSphere.y * stretch + bitangent * aSphere.z;
    vPosition = aPositionRadius.xyz + shape * aPositionRadius.w;
    vNormal = normalize(tangent * aSphere.x + axis * aSphere.y / stretch + bitangent * aSphere.z);
    vOpacity = aVelocityOpacity.w;
    gl_Position = uProjection * uView * vec4(vPosition, 1.0);
}
)GLSL";
        static constexpr const char* fragmentSource = R"GLSL(#version 310 es
precision highp float;
uniform sampler2D uSky;
uniform vec3 uCamera;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
in vec3 vPosition;
in vec3 vNormal;
in float vOpacity;
layout(location = 0) out vec4 outColor;
void main() {
    vec3 normal = normalize(vNormal);
    vec3 viewDirection = normalize(uCamera - vPosition);
    vec3 reflected = reflect(-viewDirection, normal);
    vec2 uv = vec2(atan(reflected.z, reflected.x) * 0.159154943 + 0.5,
                   0.5 - asin(clamp(reflected.y, -1.0, 1.0)) * 0.318309886);
    vec3 sky = textureLod(uSky, uv, 0.0).rgb;
    float fresnel = 0.0204 + 0.9796 * pow(1.0 - max(dot(normal, viewDirection), 0.0), 5.0);
    float light = max(dot(normal, uSunDirection), 0.0);
    float glint = pow(max(dot(reflect(-uSunDirection, normal), viewDirection), 0.0), 96.0);
    vec3 body = vec3(0.025, 0.13, 0.16) * (0.45 + light * 0.55);
    vec3 color = mix(body + sky * 0.32, sky, fresnel) + uSunColor * glint * 1.4;
    outColor = vec4(color, vOpacity);
}
)GLSL";
        splashProgram = linkInlineProgram(vertexSource, fragmentSource);
        if (!splashProgram) return fail("3D water splash shader initialization failed");

        // A subdivided octahedron gives smooth, rounded, actual 3D droplets.
        const std::array<glm::vec3, 6> points = {
            glm::vec3(0, 1, 0), glm::vec3(1, 0, 0), glm::vec3(0, 0, 1),
            glm::vec3(-1, 0, 0), glm::vec3(0, 0, -1), glm::vec3(0, -1, 0)
        };
        const std::array<unsigned, 24> indices = {
            0, 2, 1, 0, 3, 2, 0, 4, 3, 0, 1, 4,
            5, 1, 2, 5, 2, 3, 5, 3, 4, 5, 4, 1
        };
        std::vector<glm::vec3> vertices;
        auto triangle = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c) {
            vertices.insert(vertices.end(), {a, b, c});
        };
        for (size_t i = 0; i < indices.size(); i += 3) {
            const auto a = points[indices[i]], b = points[indices[i + 1]], c = points[indices[i + 2]];
            const auto ab = glm::normalize(a + b), bc = glm::normalize(b + c), ca = glm::normalize(c + a);
            triangle(a, ab, ca);
            triangle(ab, b, bc);
            triangle(ca, bc, c);
            triangle(ab, bc, ca);
        }
        splashVertexCount = GLsizei(vertices.size());
        glGenVertexArrays(1, &splashVao);
        glBindVertexArray(splashVao);
        glGenBuffers(1, &splashMeshVbo);
        glBindBuffer(GL_ARRAY_BUFFER, splashMeshVbo);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size() * sizeof(glm::vec3)), vertices.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);

        glGenBuffers(1, &splashInstanceVbo);
        glBindBuffer(GL_ARRAY_BUFFER, splashInstanceVbo);
        glBufferData(GL_ARRAY_BUFFER, 8 * 96 * sizeof(prism::SplashDroplet), nullptr, GL_STREAM_DRAW);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(prism::SplashDroplet), nullptr);
        glVertexAttribDivisor(1, 1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(prism::SplashDroplet),
                              reinterpret_cast<const void*>(offsetof(prism::SplashDroplet, velocity)));
        glVertexAttribDivisor(2, 1);
        glBindVertexArray(0);
        splashDroplets.reserve(8 * 96);
        return checkGl("3D water splash initialization");
    }

    void renderWaterSplashes(const ProjectConfig& cfg, const glm::mat4& view,
                             const glm::mat4& projection, const glm::vec3& camera) {
        if (!splashProgram || (waterImpacts.empty() && bodyWaterImpacts.empty())) return;
        splashDroplets.clear();
        auto append = [&](const auto& hit) {
            const auto water = std::find_if(assets.begin(), assets.end(),
                [&](const Asset& asset) { return asset.modelIndex == hit.model; });
            if (water == assets.end() || hit.node >= water->timeline.nodes.size() ||
                !water->timeline.nodes[hit.node].active) return;
            for (int i = 0; i < prism::splashDropletCount(hit.splash) && splashDroplets.size() < 8 * 96; ++i) {
                prism::SplashDroplet drop;
                if (prism::sampleSplashDroplet(hit.splash, i, lastTimeSec, drop))
                    splashDroplets.push_back(drop);
            }
        };
        // Authored water entries and physical collisions share the same bounded draw.
        for (const auto& hit : waterImpacts) append(hit);
        for (auto hit = bodyWaterImpacts.rbegin(); hit != bodyWaterImpacts.rend(); ++hit) append(*hit);
        if (splashDroplets.empty()) return;
        std::sort(splashDroplets.begin(), splashDroplets.end(),
            [&](const prism::SplashDroplet& a, const prism::SplashDroplet& b) {
                const auto da = glm::make_vec3(a.position.data()) - camera;
                const auto db = glm::make_vec3(b.position.data()) - camera;
                return glm::dot(da, da) > glm::dot(db, db);
            });

        glUseProgram(splashProgram);
        glUniformMatrix4fv(glGetUniformLocation(splashProgram, "uView"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(splashProgram, "uProjection"), 1, GL_FALSE, glm::value_ptr(projection));
        glUniform3fv(glGetUniformLocation(splashProgram, "uCamera"), 1, glm::value_ptr(camera));
        const auto sunDirection = glm::dot(cfg.sunDir, cfg.sunDir) > 1e-8f
            ? glm::normalize(cfg.sunDir) : glm::vec3(0, 1, 0);
        const auto sunColor = cfg.sunColor * cfg.sunIntensity;
        glUniform3fv(glGetUniformLocation(splashProgram, "uSunDirection"), 1, glm::value_ptr(sunDirection));
        glUniform3fv(glGetUniformLocation(splashProgram, "uSunColor"), 1, glm::value_ptr(sunColor));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, hdri);
        glUniform1i(glGetUniformLocation(splashProgram, "uSky"), 0);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glBindVertexArray(splashVao);
        glBindBuffer(GL_ARRAY_BUFFER, splashInstanceVbo);
        glBufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(splashDroplets.size() * sizeof(prism::SplashDroplet)),
                        splashDroplets.data());
        glDrawArraysInstanced(GL_TRIANGLES, 0, splashVertexCount, GLsizei(splashDroplets.size()));
        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    void releaseWaterSplashes() {
        if (splashProgram) glDeleteProgram(splashProgram);
        if (splashVao) glDeleteVertexArrays(1, &splashVao);
        const GLuint buffers[] = {splashMeshVbo, splashInstanceVbo};
        glDeleteBuffers(2, buffers);
        splashProgram = splashVao = splashMeshVbo = splashInstanceVbo = 0;
        splashVertexCount = 0;
        splashDroplets.clear();
    }

    void uploadWaterImpacts(size_t model, size_t node) {
        std::array<glm::vec4, 4> waves;
        std::array<float, 4> ages;
        GLsizei count = 0;
        for (auto hit = waterImpacts.rbegin(); hit != waterImpacts.rend() && count < 4; ++hit) {
            if (hit->model != model || hit->node != node) continue;
            waves[count] = hit->wave;
            ages[count++] = std::max(0.0f, lastTimeSec - hit->time);
        }
        glUniform1i(uniform("uWaterImpactCount"), count);
        if (count > 0) {
            glUniform4fv(uniform("uWaterContacts[0]"), count, glm::value_ptr(waves[0]));
            glUniform1fv(uniform("uWaterContactAges[0]"), count, ages.data());
        }

        std::array<glm::vec4,16> packets{}, motion{};
        GLsizei bodyCount = 0, wakeCount = 0, hitCount = 0;
        std::unordered_map<uint64_t,int> perBody;
        for (auto hit = bodyWaterImpacts.rbegin(); hit != bodyWaterImpacts.rend() && bodyCount < 16; ++hit) {
            if (hit->model != model || hit->node != node) continue;
            const auto& e = hit->event;
            const bool wake = e.kind == scenephysics::WaterDisturbanceKind::Wake;
            const float age = lastTimeSec - e.time;
            if (age < 0 || age >= (wake ? .8f : 2.8f)) continue;
            if (wake && (wakeCount >= 12 || perBody[e.body] >= 4)) continue;
            if (!wake && hitCount >= 4) continue;
            if (wake) { ++wakeCount; ++perBody[e.body]; } else ++hitCount;
            packets[bodyCount] = {e.origin.x,e.origin.z,e.radius,e.strength};
            motion[bodyCount++] = {e.direction.x,e.direction.y,age,wake ? 0.f : 1.f};
        }
        glUniform1i(uniform("uBodyWaterCount"),bodyCount);
        if (bodyCount) {
            glUniform4fv(uniform("uBodyWaterPackets[0]"),bodyCount,glm::value_ptr(packets[0]));
            glUniform4fv(uniform("uBodyWaterMotion[0]"),bodyCount,glm::value_ptr(motion[0]));
        }
    }

    GLint uniform(const char* name) {
        const auto found = uniformLocations.find(name);
        if (found != uniformLocations.end()) return found->second;
        const GLint location = glGetUniformLocation(program, name);
        uniformLocations.emplace(name, location);
        return location;
    }
    void bindTexture(const char* sampler, const char* transform, const char* uvSet, int unit, const TextureBinding& binding) {
        glActiveTexture(GL_TEXTURE0 + GLenum(unit)); glBindTexture(GL_TEXTURE_2D, binding.texture);
        glUniform1i(uniform(sampler), unit);
        glUniformMatrix3fv(uniform(transform), 1, GL_FALSE, glm::value_ptr(binding.uvTransform));
        glUniform1i(uniform(uvSet), binding.uvSet);
    }
    bool initShadowMap() {
        shadowProgram = linkInlineProgram(kShadowVertSrc, kShadowFragSrc);
        if (!shadowProgram) return false;
        shadowModelLoc = glGetUniformLocation(shadowProgram, "uModel");
        shadowLightMatLoc = glGetUniformLocation(shadowProgram, "uLightSpaceMatrix");
        shadowVertLoc = glGetUniformLocation(shadowProgram, "uVertexCount");
        shadowMorphLoc = glGetUniformLocation(shadowProgram, "uMorphCount");
        shadowInfLoc = glGetUniformLocation(shadowProgram, "uInfluenceSets");
        shadowWindParamsLoc = glGetUniformLocation(shadowProgram, "uWindParams");
        shadowWindTimeLoc = glGetUniformLocation(shadowProgram, "uWindTime");

        glGenFramebuffers(1, &shadowFbo);
        glGenTextures(1, &shadowTex);
        glBindTexture(GL_TEXTURE_2D, shadowTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0,
                     GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        GLint prevFbo = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex, 0);
        const GLenum none = GL_NONE;
        glDrawBuffers(1, &none);
        glReadBuffer(GL_NONE);
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            LOGE("Shadow FBO incomplete with DEPTH24 (0x%x), retrying DEPTH16", status);
            glBindTexture(GL_TEXTURE_2D, shadowTex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT16, kShadowSize, kShadowSize, 0,
                         GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, nullptr);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex, 0);
            status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(prevFbo));
        shadowsReady = (status == GL_FRAMEBUFFER_COMPLETE);
        if (shadowsReady) {
            LOGI("Real-time soft shadow map initialized (%dx%d)", kShadowSize, kShadowSize);
        } else {
            LOGE("Shadow FBO failed (0x%x); continuing without shadows", status);
        }
        return shadowsReady;
    }
    void renderShadowPass(const ProjectConfig& cfg, const std::vector<Draw>& draws) {
        shadowFrameValid=false;
        if (!cfg.shadowsEnabled || !shadowsReady || draws.empty()) return;

        glm::vec3 boxMin(std::numeric_limits<float>::max());
        glm::vec3 boxMax(-std::numeric_limits<float>::max());
        bool hasCasterBounds = false;
        auto expandBox = [&](const Draw& d) {
            const auto& node = d.asset->timeline.nodes[size_t(d.node)];
            const auto& p = *d.primitive;
            // An animated hand or IK target can leave the bind-pose box.
            if(node.skin>=0)for(int joint:d.asset->timeline.skins[node.skin].joints) {
                const glm::vec3 pos(d.asset->timeline.nodes[joint].world[3]);
                if(!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z))continue;
                boxMin=glm::min(boxMin,pos);boxMax=glm::max(boxMax,pos);
            }
            for (int c = 0; c < 8; ++c) {
                glm::vec3 corner(
                    (c & 1) ? p.maxBounds.x : p.minBounds.x,
                    (c & 2) ? p.maxBounds.y : p.minBounds.y,
                    (c & 4) ? p.maxBounds.z : p.minBounds.z);
                glm::vec3 wp = glm::vec3(node.world * glm::vec4(corner, 1.0f));
                if (std::isfinite(wp.x) && std::isfinite(wp.y) && std::isfinite(wp.z)) {
                    boxMin = glm::min(boxMin, wp);
                    boxMax = glm::max(boxMax, wp);
                    hasCasterBounds = true;
                }
            }
        };
        for (const auto& d : draws) {
            if (!d.asset->terrainNodes[size_t(d.node)]) expandBox(d);
        }
        if (!hasCasterBounds) {
            for (const auto& d : draws) expandBox(d);
        }
        if (!hasCasterBounds) return;

        glm::vec3 center = (boxMin + boxMax) * 0.5f;
        glm::vec3 halfExt = glm::min((boxMax - boxMin) * 0.5f + glm::vec3(1.5f), glm::vec3(cfg.shadowExtent));
        glm::vec3 sunDir = cfg.sunDir;
        if (glm::dot(sunDir, sunDir) < 1e-6f) sunDir = glm::vec3(0.35f, 0.85f, 0.40f);
        sunDir = glm::normalize(sunDir);
        const glm::vec3 up = std::fabs(sunDir.y) > 0.98f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
        const float dist = std::max(glm::length(halfExt) * 2.0f, 12.0f);
        const glm::mat4 lightView = glm::lookAt(center + sunDir * dist, center, up);

        glm::vec3 lsMin(std::numeric_limits<float>::max());
        glm::vec3 lsMax(-std::numeric_limits<float>::max());
        for (int c = 0; c < 8; ++c) {
            glm::vec3 corner(
                center.x + ((c & 1) ? halfExt.x : -halfExt.x),
                center.y + ((c & 2) ? halfExt.y : -halfExt.y),
                center.z + ((c & 4) ? halfExt.z : -halfExt.z));
            glm::vec3 lp = glm::vec3(lightView * glm::vec4(corner, 1.0f));
            lsMin = glm::min(lsMin, lp);
            lsMax = glm::max(lsMax, lp);
        }
        const float padZ = 20.0f;
        const glm::mat4 lightProj = glm::ortho(lsMin.x, lsMax.x, lsMin.y, lsMax.y,
                                               std::max(0.1f, -lsMax.z - padZ),
                                               std::max(1.0f, -lsMin.z + padZ));
        lightSpaceMatrix = lightProj * lightView;
        // Anchor the projection to texels so subpixel translations don't
        // continually move the filter pattern across the ground.
        const auto origin=lightSpaceMatrix*glm::vec4(0,0,0,1);
        const glm::vec2 pixels=glm::vec2(origin)*(.5f*kShadowSize);
        const auto shift=(glm::round(pixels)-pixels)*(2.f/kShadowSize);
        lightSpaceMatrix[3].x+=shift.x;lightSpaceMatrix[3].y+=shift.y;

        GLint prevFbo = 0;
        GLint prevViewport[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
        glGetIntegerv(GL_VIEWPORT, prevViewport);

        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo);
        glViewport(0, 0, kShadowSize, kShadowSize);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glClearDepthf(1.0f);
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_BLEND);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);

        glUseProgram(shadowProgram);
        glUniformMatrix4fv(shadowLightMatLoc, 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));
        glUniform1f(shadowWindTimeLoc, lastTimeSec * cfg.windSpeed);
        const glm::vec3 shadowWindDir = glm::dot(cfg.windDirection, cfg.windDirection) > 1e-6f ? glm::normalize(cfg.windDirection) : glm::vec3(0.85f, 0.0f, 0.52f);
        for (const auto& draw : draws) {
            auto& asset = *draw.asset;
            const auto& p = *draw.primitive;
            const auto& node = asset.timeline.nodes[size_t(draw.node)];
            const auto& m = p.material;
            const float det = glm::determinant(glm::mat3(node.world));
            if (!std::isfinite(det) || std::fabs(det) < 1e-16f) continue;
            if (m.unlit || (natural && asset.waterNodes[size_t(draw.node)])) continue;
            glUniform2f(glGetUniformLocation(shadowProgram, "maskFactors"), m.baseColor.a, m.alphaMode == 1 ? m.alphaCutoff : 0.0f);
            if (m.alphaMode == 1) {
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, m.base.texture);
                glUniform1i(glGetUniformLocation(shadowProgram, "maskBase"), 0);
                glUniform1i(glGetUniformLocation(shadowProgram, "maskSet"), m.base.uvSet);
                glUniformMatrix3fv(glGetUniformLocation(shadowProgram, "maskTransform"), 1, GL_FALSE, glm::value_ptr(m.base.uvTransform));
            }
            glUniformMatrix4fv(shadowModelLoc, 1, GL_FALSE, glm::value_ptr(node.world));
            const float nodeWind = (!asset.terrainNodes[size_t(draw.node)] && asset.windNodes[size_t(draw.node)]) ? cfg.windStrength : 0.0f;
            glUniform4f(shadowWindParamsLoc, shadowWindDir.x, shadowWindDir.y, shadowWindDir.z, nodeWind);
            glFrontFace(det < 0 ? GL_CW : GL_CCW);
            if (m.doubleSided) glDisable(GL_CULL_FACE); else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
            glUniform1i(shadowVertLoc, p.vertexCount);
            glUniform1i(shadowMorphLoc, p.targetCount);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, p.morphBuffer ? p.morphBuffer : dummyBuffer);
            glBindBuffer(GL_SHADER_STORAGE_BUFFER, morphWeights);
            if (p.targetCount) glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(node.pose.weights.size() * sizeof(float)), node.pose.weights.data(), GL_STREAM_DRAW);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, morphWeights);
            const bool skinned = node.skin >= 0 && p.influenceSets > 0;
            glUniform1i(shadowInfLoc, skinned ? p.influenceSets : 0);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, p.influenceBuffer ? p.influenceBuffer : dummyBuffer);
            if (skinned) {
                const auto& skin = asset.timeline.skins[size_t(node.skin)];
                const glm::mat4 inverseMesh = glm::inverse(node.world);
                std::vector<glm::mat4> joints(skin.joints.size());
                for (size_t i = 0; i < joints.size(); ++i) joints[i] = inverseMesh * asset.timeline.nodes[size_t(skin.joints[i])].world * skin.inverseBind[i];
                glBindBuffer(GL_SHADER_STORAGE_BUFFER, jointMatrices);
                glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(joints.size() * sizeof(glm::mat4)), joints.data(), GL_STREAM_DRAW);
            }
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, jointMatrices);
            glBindVertexArray(p.vao);
            glDrawElements(p.mode, p.count, GL_UNSIGNED_INT, nullptr);
        }
        glBindVertexArray(0);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisable(GL_CULL_FACE);
        glFrontFace(GL_CCW);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(prevFbo));
        glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
        shadowFrameValid=true;
    }
    void render(bool transparent, const ProjectConfig& cfg, const glm::mat4& view,
                const glm::mat4& projection, const glm::vec3& camera, GLuint wetness, float clayProgress,
                GLuint riverColor = 0, GLuint riverDepth = 0) {
        if (!program) return;
        std::vector<Draw> draws;
        for (auto& asset : assets) for (size_t i = 0; i < asset.timeline.nodes.size(); ++i) {
            const auto& node = asset.timeline.nodes[i];
            if (!node.active || node.mesh < 0) continue;
            for (auto& primitive : asset.meshes[size_t(node.mesh)]) {
                const bool river = natural && asset.waterNodes[i];
                const bool refracting=river || primitive.material.layer.z>0;
                if(picking) {
                    if(pickOpaqueOnly && (refracting || primitive.material.alphaMode==2))continue;
                    if(pickExcluded.count({int(asset.modelIndex),int(i)}) || pickExcluded.count({int(asset.modelIndex),-1}))continue;
                } else {
                    if(refracting != (riverColor != 0)) continue;
                    if(!refracting && (primitive.material.alphaMode == 2) != transparent) continue;
                }
                const glm::vec3 center = glm::vec3(node.world * glm::vec4(primitive.center, 1));
                const glm::vec3 delta = center - camera;
                draws.push_back(Draw{&asset, &primitive, int(i), glm::dot(delta, delta)});
            }
        }
        if (transparent) std::stable_sort(draws.begin(), draws.end(), [](const Draw& a, const Draw& b) { return a.distance > b.distance; });
        else if (!riverColor && !picking) renderShadowPass(cfg, draws);
        glUseProgram(program);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
        glDepthMask(transparent ? GL_FALSE : GL_TRUE);
        if (transparent) { glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glBlendEquation(GL_FUNC_ADD); }
        else glDisable(GL_BLEND);
        glUniformMatrix4fv(uniform("uView"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(uniform("uProjection"), 1, GL_FALSE, glm::value_ptr(projection));
        if (riverColor) {
            glActiveTexture(GL_TEXTURE10); glBindTexture(GL_TEXTURE_2D,riverColor);
            glActiveTexture(GL_TEXTURE11); glBindTexture(GL_TEXTURE_2D,riverDepth);
            glUniform1i(uniform("uBankColor"),10);
            glUniform1i(uniform("uBankDepth"),11);
            glUniformMatrix4fv(uniform("uInvProj"),1,GL_FALSE,glm::value_ptr(glm::inverse(projection)));
        }
        glUniform3fv(uniform("uCameraPos"), 1, glm::value_ptr(camera));
        glUniform3fv(uniform("uSunDir"), 1, glm::value_ptr(cfg.sunDir));
        const glm::vec3 sun = cfg.sunColor * cfg.sunIntensity;
        glUniform3fv(uniform("uSunColor"), 1, glm::value_ptr(sun));
        glUniform4fv(uniform("uTerrainBounds"), 1, glm::value_ptr(cfg.terrainBounds));
        glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, ibl); glUniform1i(uniform("uHdriTex"), 5);
        glUniform1i(uniform("uNatural"), natural ? 1 : 0);
        glUniform1i(uniform("uPro"), cfg.look == 1 ? 1 : 0);
        glUniform4f(uniform("uWaterWaveParams"), cfg.waterWaves.amplitude, cfg.waterWaves.wavelength, cfg.waterWaves.speed, 0);
        glUniform2f(uniform("uWaterWaveDirection"), cfg.waterWaves.direction.x, cfg.waterWaves.direction.z);
        const auto current = cfg.waterCurrent.velocity();
        glUniform2f(uniform("uWaterCurrentVelocity"), current.x, current.z);
        if (natural) {
            glActiveTexture(GL_TEXTURE9);
            glBindTexture(GL_TEXTURE_2D, brdf);
            glUniform1i(uniform("uBrdf"),9);
            glUniform3fv(uniform("uSH[0]"),9,glm::value_ptr(irradiance[0]));
            glUniform1i(uniform("uFiltered"),prefiltered ? 1 : 0);
        }
        glUniform1i(uniform("uLightCount"),int(cfg.lights.size()));
        for (size_t i=0;i<cfg.lights.size();++i) {
            const auto& l=cfg.lights[i];
            const auto index="["+std::to_string(i)+"]";
            glUniform4f(uniform(("uLamp"+index).c_str()),l.position.x,l.position.y,l.position.z,l.range);
            glUniform4f(uniform(("uPower"+index).c_str()),l.color.x*l.intensity,l.color.y*l.intensity,l.color.z*l.intensity,l.outerCos);
            glUniform4f(uniform(("uCone"+index).c_str()),l.direction.x,l.direction.y,l.direction.z,l.innerCos);
        }
        glUniform1f(uniform("uEnvironmentMaxLod"), iblMaxLod);
        glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D, wetness ? wetness : dry); glUniform1i(uniform("uWetnessTex"), 6);
        glUniform1i(uniform("uWetMudAlbedoTex"), 7);
        glUniformMatrix4fv(uniform("uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));
        glActiveTexture(GL_TEXTURE8); glBindTexture(GL_TEXTURE_2D, shadowsReady ? shadowTex : white);
        glUniform1i(uniform("uShadowMap"), 8);
        glUniform1i(uniform("uShadowsEnabled"), cfg.shadowsEnabled && shadowsReady && shadowFrameValid ? 1 : 0);
        glUniform1f(uniform("uShadowSoftness"),cfg.shadowSoftness);
        glUniform1f(uniform("uShadowBias"),cfg.shadowBias);
        glUniform1f(uniform("uShadowSlopeBias"),cfg.shadowSlopeBias);
        glUniform4f(uniform("uFogParams"), cfg.fogColor.r, cfg.fogColor.g, cfg.fogColor.b, cfg.fogDensity);
        glUniform1f(uniform("uFogStart"), cfg.fogStart);
        glUniform1f(uniform("uFogHeightFalloff"), cfg.fogHeightFalloff);
        glUniform1f(uniform("uFoliageSss"), cfg.foliageSssStrength);
        glUniform1f(uniform("uCanopyDapple"), cfg.canopyDappleStrength);
        glUniform1f(uniform("uSceneTime"), lastTimeSec);

        glUniform1f(uniform("uWindTime"), lastTimeSec * cfg.windSpeed);
        const glm::vec3 mainWindDir = glm::dot(cfg.windDirection, cfg.windDirection) > 1e-6f ? glm::normalize(cfg.windDirection) : glm::vec3(0.85f, 0.0f, 0.52f);
        glUniform1f(uniform("uClayRevealEnabled"), cfg.clayRevealEnabled ? 1.0f : 0.0f);
        glUniform1f(uniform("uClayProgress"), clayProgress);
        glUniform3fv(uniform("uClayColor"), 1, glm::value_ptr(cfg.clayColor));
        glUniform1f(uniform("uClayRoughness"), cfg.clayRoughness);
        glUniform3fv(uniform("uRevealAxis"), 1, glm::value_ptr(cfg.revealAxis));
        glUniform2fv(uniform("uRevealRange"), 1, glm::value_ptr(cfg.revealRange));
        glUniform3fv(uniform("uRevealEdgeColor"), 1, glm::value_ptr(cfg.revealEdgeColor));
        glUniform1f(uniform("uRevealEdgeWidth"), cfg.revealEdgeWidth);
        for (const auto& draw : draws) {
            auto& asset = *draw.asset; const auto& p = *draw.primitive;
            const auto& node = asset.timeline.nodes[size_t(draw.node)]; const auto& m = p.material;
            const float determinant = glm::determinant(glm::mat3(node.world));
            // Zero scale is the glTF package's visibility switch. Never invert a
            // singular normal matrix or send NaNs into a full screen render.
            if (!std::isfinite(determinant) || std::fabs(determinant) < 1e-16f) continue;
            if(picking) {
                if(pickTargets.size()>=0xfffffffeu)continue;
                pickTargets.emplace_back(&asset,draw.node);
                const uint32_t id=uint32_t(pickTargets.size());
                glUniform4f(uniform("uPrismEditorPickColor"),float(id&255)/255.f,float((id>>8)&255)/255.f,float((id>>16)&255)/255.f,float((id>>24)&255)/255.f);
                glUniform1f(uniform("uPrismEditorPickAlpha"),pickAlpha);
            }
            const glm::mat3 normal = glm::transpose(glm::inverse(glm::mat3(node.world)));
            glUniformMatrix4fv(uniform("uModel"), 1, GL_FALSE, glm::value_ptr(node.world));
            const bool isWater = asset.waterNodes[size_t(draw.node)];
            const bool isFoliage = !isWater && !asset.terrainNodes[size_t(draw.node)] && asset.windNodes[size_t(draw.node)];
            const float nodeWind = isFoliage ? cfg.windStrength : 0.0f;
            glUniform4f(uniform("uWindParams"), mainWindDir.x, mainWindDir.y, mainWindDir.z, nodeWind);
            glUniform1i(uniform("uIsFoliage"), isFoliage ? 1 : 0);
            glUniform1i(uniform("uIsWater"), isWater ? 1 : 0);
            glUniform1i(uniform("uEditorSelected"),int(asset.modelIndex)==editorSelection && (editorNode<0 || draw.node==editorNode));
            const GLuint waveTexture=isWater ? bindWaveField(asset.modelIndex,draw.node) : 0;
            const auto line=materialWaterlines.find(surfaceKey(asset.modelIndex,draw.node));
            const auto wetLine=line==materialWaterlines.end()?glm::vec2(0):line->second;
            glUniform2f(uniform("uObjectWetLine"),wetLine.x,wetLine.y);
            const bool fitted = isWater && shorelineTexture && asset.modelIndex == shorelineModel
                                && size_t(draw.node) == shorelineNode;
            glUniform1i(uniform("uFitShoreline"), fitted);
            // Vertical or authored sculpted water keeps its existing geometry.
            const bool horizontal=std::fabs(node.world[0].y)+std::fabs(node.world[2].y)<.002f;
            glUniform1i(uniform("uDisplaceWater"),isWater && natural && cfg.waterWaves.geometryEnabled &&
                waveTexture && horizontal && (fitted || p.displacedWater));
            if (fitted) glUniform4fv(uniform("uShorelineBounds"), 1, glm::value_ptr(shorelineBounds));
            glUniformMatrix3fv(uniform("uNormalMatrix"), 1, GL_FALSE, glm::value_ptr(normal));
            glUniform1f(uniform("uHandedness"), determinant < 0 ? -1.0f : 1.0f);
            glFrontFace(determinant < 0 ? GL_CW : GL_CCW);
            if (m.doubleSided || fitted) glDisable(GL_CULL_FACE); else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
            glUniform1i(uniform("uVertexCount"), p.vertexCount);
            glUniform1i(uniform("uMorphCount"), p.targetCount);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, p.morphBuffer ? p.morphBuffer : dummyBuffer);
            glBindBuffer(GL_SHADER_STORAGE_BUFFER, morphWeights);
            if (p.targetCount) glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(node.pose.weights.size() * sizeof(float)), node.pose.weights.data(), GL_STREAM_DRAW);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, morphWeights);
            const bool skinned = node.skin >= 0 && p.influenceSets > 0;
            glUniform1i(uniform("uInfluenceSets"), skinned ? p.influenceSets : 0);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, p.influenceBuffer ? p.influenceBuffer : dummyBuffer);
            if (skinned) {
                const auto& skin = asset.timeline.skins[size_t(node.skin)];
                const glm::mat4 inverseMesh = glm::inverse(node.world);
                std::vector<glm::mat4> joints(skin.joints.size());
                for (size_t i = 0; i < joints.size(); ++i) joints[i] = inverseMesh * asset.timeline.nodes[size_t(skin.joints[i])].world * skin.inverseBind[i];
                glBindBuffer(GL_SHADER_STORAGE_BUFFER, jointMatrices);
                glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(joints.size() * sizeof(glm::mat4)), joints.data(), GL_STREAM_DRAW);
            }
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, jointMatrices);
            bindTexture("uAlbedoTex", "uBaseUvTransform", "uBaseUvSet", 0, m.base);
            bindTexture("uNormalTex", "uNormalUvTransform", "uNormalUvSet", 1, m.normal);
            bindTexture("uMetallicRoughnessTex", "uMrUvTransform", "uMrUvSet", 2, m.metallicRoughness);
            bindTexture("uAoTex", "uAoUvTransform", "uAoUvSet", 3, m.occlusion);
            bindTexture("uEmissiveTex", "uEmissiveUvTransform", "uEmissiveUvSet", 4, m.emissive);
            // Keep the shader within the 16 fragment units guaranteed by GLES.
            // Terrain uses units 6 and 7 for wetness instead of the two detail maps.
            const bool terrain=asset.terrainNodes[size_t(draw.node)];
            glActiveTexture(GL_TEXTURE6);
            glBindTexture(GL_TEXTURE_2D, fitted ? shorelineTexture :
                          terrain ? (wetness ? wetness : dry) : m.maps[4].texture);
            glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, waveTexture ? waveTexture : (terrain ? asset.wetMud : m.maps[5].texture));
            if(natural) {
                glUniform4fv(uniform("uLayer"),1,glm::value_ptr(m.layer));
                glUniform4fv(uniform("uSheen"),1,glm::value_ptr(m.sheen));
                if(m.layer.x>0 || m.layer.z>0 || glm::length(glm::vec3(m.sheen))>0) {
                    for(int i=0;i<6;++i) {
                        const auto suffix="["+std::to_string(i)+"]";
                        if(i<4) {
                            glActiveTexture(GL_TEXTURE12+i); glBindTexture(GL_TEXTURE_2D,m.maps[i].texture);
                            glUniform1i(uniform(("uMap"+std::to_string(i)).c_str()),12+i);
                        }
                        glUniformMatrix3fv(uniform(("uMapUV"+suffix).c_str()),1,GL_FALSE,glm::value_ptr(m.maps[i].uvTransform));
                        glUniform1i(uniform(("uMapSet"+suffix).c_str()),m.maps[i].uvSet);
                    }
                }
            }
            glUniform1i(uniform("uHasWetMudTexture"), asset.wetMud != white);
            glUniform1i(uniform("uDecoded"), m.decoded);
            glUniform1i(uniform("uSurface"), m.surface);
            glUniform4fv(uniform("uBaseColorFactor"), 1, glm::value_ptr(m.baseColor));
            glUniform3fv(uniform("uEmissiveFactor"), 1, glm::value_ptr(m.emissiveFactor));
            const glm::vec4 factors(m.metallic, m.roughness, m.normalScale, asset.terrainNodes[size_t(draw.node)] ? 1.0f : 0.0f);
            glUniform4fv(uniform("uMaterialFactors"), 1, glm::value_ptr(factors));
            glUniform1f(uniform("uOcclusionStrength"), m.occlusionStrength);
            glUniform1f(uniform("uAlphaCutoff"), m.alphaCutoff);
            glUniform1i(uniform("uAlphaMode"), m.alphaMode);
            glUniform1i(uniform("uUnlit"), m.unlit);
            glUniform1i(uniform("uHasNormals"), p.hasNormals);
            glBindVertexArray(fitted ? shorelineVao : p.vao);
            if (fitted) glDrawArrays(GL_TRIANGLES, 0, shorelineVertexCount);
            else glDrawElements(p.mode, p.count, GL_UNSIGNED_INT, nullptr);
        }
        glBindVertexArray(0);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glFrontFace(GL_CCW);
        if (transparent) {
            physics.renderParticles(cfg,lastTimeSec,view,projection,camera,
                [&](size_t e,int i,glm::mat4& frame){return particleFrame(cfg,e,i,frame);},
                [&](const auto& e,auto& inverse){return collisionTarget(e,inverse);});
            renderWaterSplashes(cfg, view, projection, camera);
        }
    }
};

GltfSceneRenderer::GltfSceneRenderer() : impl_(new Impl) {}
GltfSceneRenderer::~GltfSceneRenderer() = default;
void GltfSceneRenderer::selectEditorModel(int index,int node) {impl_->editorSelection=index;impl_->editorNode=node;}
void GltfSceneRenderer::editorGeometryChanged() {impl_->shorelineDirty=true;}
bool GltfSceneRenderer::editorTarget(int model,int node,glm::vec3& out) const {
    for(const auto& a:impl_->assets)if(int(a.modelIndex)==model) {
        if(node<0){out=glm::vec3(a.timeline.rootTransform[3]);return true;}
        if(size_t(node)<a.timeline.nodes.size() && a.timeline.nodes[node].active) {
            const auto& n=a.timeline.nodes[node];out=glm::vec3(n.world[3]);
            if(n.mesh>=0) {
                glm::vec3 lo(1e30f),hi(-1e30f);
                for(const auto& p:a.meshes[n.mesh])for(int c=0;c<8;c++) {
                    auto world=glm::vec3(n.world*glm::vec4(c&1?p.maxBounds.x:p.minBounds.x,c&2?p.maxBounds.y:p.minBounds.y,c&4?p.maxBounds.z:p.minBounds.z,1));
                    lo=glm::min(lo,world);hi=glm::max(hi,world);
                }
                if(!a.meshes[n.mesh].empty())out=(lo+hi)*.5f;
            }
            return true;
        }
    }
    return false;
}
std::string GltfSceneRenderer::editorLightingStatus() const {
    using json=nlohmann::json;
    return json({{"shadow_map_ready",impl_->shadowsReady},{"shadow_frame_valid",impl_->shadowFrameValid},
        {"sun_supported",impl_->uniform("uSunDir")>=0 && impl_->uniform("uSunColor")>=0},
        {"local_lights_supported",impl_->uniform("uLightCount")>=0},
        {"shadow_controls_supported",impl_->uniform("uShadowsEnabled")>=0 && impl_->uniform("uShadowSoftness")>=0 && impl_->uniform("uShadowBias")>=0 && impl_->uniform("uShadowSlopeBias")>=0}}).dump();
}
std::string GltfSceneRenderer::editorClipCatalog(const ProjectConfig& cfg,float seconds) const {
    using json=nlohmann::json;json result=json::array();
    for(const auto& a:impl_->assets) {
        json clips=json::array();for(size_t i=0;i<a.clips.size();++i){const auto& c=a.clips[i];clips.push_back({{"index",i},{"name",c.name},{"duration",c.duration},{"valid",c.valid}});}
        const auto& m=cfg.models[a.modelIndex];const auto& c=m.clip;
        float time=cfg.modelClipTime(a.modelIndex,seconds,a.timeline.duration);
        if(!c.overridden && a.timeline.loop && a.timeline.duration>0)time=std::fmod(time,a.timeline.duration);
        else time=std::min(time,a.timeline.duration);
        const auto key=m.editorCopyId.empty()?"source:"+std::to_string(m.editorSourceIndex<0?int(a.modelIndex):m.editorSourceIndex):"copy:"+m.editorCopyId;
        result.push_back({{"model",a.modelIndex},{"model_key",key},{"sequence_active",m.sequenceEnabled},{"clips",clips},{"index",c.overridden?c.index:cfg.animationIndex},{"speed",c.speed},
            {"loop",c.overridden?c.loop:cfg.loopAnimation},{"playing",c.playing},{"from",c.from},{"until",c.overridden?c.until:-1},
            {"start",c.overridden?c.start:m.animationStart},{"offset",c.offset},{"sample_seconds",m.sequenceEnabled?-1.f:time},{"overridden",c.overridden}});
    }
    return result.dump();
}
std::string GltfSceneRenderer::editorPhysicsCatalog(const ProjectConfig& cfg) const {
    using json=nlohmann::json;json items=json::array();size_t bodyBudget=256;
    for(size_t index=0;index<cfg.rigidBodies.size();++index) {
        const auto& b=cfg.rigidBodies[index];json instances=json::array();
        const auto scope=!b.editorModelKey.empty()?b.editorModelKey:(b.modelId.empty()?"matching node names":b.modelId);
        std::string label="Body "+std::to_string(index)+" • "+b.nodeName+" • "+scope+" • source radius="+std::to_string(b.radius);
        for(const auto& a:impl_->assets)if(editorphysics::matches(cfg,a.modelIndex,b.editorModelKey,b.modelId))
            for(size_t n=0;n<a.timeline.nodes.size();++n)if(bodyBudget && a.originalActive[n] && a.timeline.nodes[n].name==b.nodeName) {
                --bodyBudget;
                auto effective=b;const bool detached=impl_->physics.effectiveBody(a.modelIndex,n,index,effective);
                instances.push_back({{"model",a.modelIndex},{"node",n},{"detached",detached},{"radius",effective.radius},
                    {"collision_radius",effective.collisionRadius>0?effective.collisionRadius:effective.radius},{"half_length",effective.collisionHalfLength}});
                if(detached)label+=" / m"+std::to_string(a.modelIndex)+" effective="+std::to_string(effective.collisionRadius>0?effective.collisionRadius:effective.radius)+", half="+std::to_string(effective.collisionHalfLength);
            }
        items.push_back({{"kind","body"},{"index",index},{"label",label},{"environment",b.editorLinkEnvironment},{"motion",b.editorLinkMotion},{"instances",instances}});
    }
    for(size_t index=0;index<cfg.staticColliders.size();++index) {
        const auto& c=cfg.staticColliders[index];if(c.editorGeneratedCopy)continue;const auto scope=!c.editorModelKey.empty()?c.editorModelKey:(c.modelId.empty()?"world (bind to follow)":c.modelId);
        json instances=json::array();std::string label="Collider "+std::to_string(index)+" • "+c.shape+" • "+scope+(c.nodeName.empty()?"":" / "+c.nodeName)+(c.fromNodeBounds?" • mesh bounds":" • manual dimensions");
        for(const auto& resolved:impl_->editorColliders)if(resolved.source==index) {
            const auto& p=resolved.proxy;auto v=[](glm::vec3 value){return json::array({value.x,value.y,value.z});};
            instances.push_back({{"model",resolved.model<cfg.models.size()?int(resolved.model):-1},{"center",v(p.center)},{"half_extents",v(p.halfExtents)},{"radius",p.radius}});
            label+=" / "+(resolved.model<cfg.models.size()?"m"+std::to_string(resolved.model):"world")+" center=("+std::to_string(p.center.x)+","+std::to_string(p.center.y)+","+std::to_string(p.center.z)+")";
            label+=p.sphere?" radius="+std::to_string(p.radius):" half=("+std::to_string(p.halfExtents.x)+","+std::to_string(p.halfExtents.y)+","+std::to_string(p.halfExtents.z)+")";
        }
        items.push_back({{"kind","collider"},{"index",index},{"label",label},{"instances",instances}});
    }
    return json({{"linked",cfg.editorPhysicsLinked},{"body_instance_limit",256},{"items",items}}).dump();
}
std::string GltfSceneRenderer::editorCatalog(const glm::mat4& view,const glm::mat4& projection) const {
    using json=nlohmann::json;json result=json::array();const auto vp=projection*view;
    auto screen=[&](glm::vec3 p){const auto clip=vp*glm::vec4(p,1);if(std::fabs(clip.w)<1e-6f)return glm::vec3(0,0,2);return glm::vec3(clip)/clip.w;};
    for(const auto& a:impl_->assets)for(size_t i=0;i<a.timeline.nodes.size();++i) {
        const auto& n=a.timeline.nodes[i];if(!a.originalActive[i] || n.mesh<0 || a.meshes[n.mesh].empty())continue;
        glm::vec3 lower(1e30f),upper(-1e30f);
        for(const auto& primitive:a.meshes[n.mesh])for(int corner=0;corner<8;corner++) {
            const auto local=glm::vec3(corner&1?primitive.maxBounds.x:primitive.minBounds.x,
                corner&2?primitive.maxBounds.y:primitive.minBounds.y,corner&4?primitive.maxBounds.z:primitive.minBounds.z);
            const auto world=glm::vec3(n.world*glm::vec4(local,1));lower=glm::min(lower,world);upper=glm::max(upper,world);
        }
        const auto center=(lower+upper)*.5f;const auto point=screen(center);
        if(!std::isfinite(point.x))continue;
        glm::vec2 lo(1e20),hi(-1e20);
        for(int corner=0;corner<8;corner++) {
            auto p=screen({corner&1?upper.x:lower.x,corner&2?upper.y:lower.y,corner&4?upper.z:lower.z});
            if(std::isfinite(p.x)&&std::isfinite(p.y)){lo=glm::min(lo,glm::vec2(p));hi=glm::max(hi,glm::vec2(p));}
        }
        auto vector=[](glm::vec3 v){return json::array({v.x,v.y,v.z});};
        json axes=json::array();for(int axis=0;axis<3;axis++){glm::vec3 offset(0);offset[axis]=1;axes.push_back(vector(screen(center+offset)));}
        auto handles=[&](glm::vec3 pivot) {
            json values=json::array();for(int axis=0;axis<3;axis++){glm::vec3 offset(0);offset[axis]=1;values.push_back(vector(screen(pivot+offset)));}return values;
        };
        const auto nodePivot=glm::vec3(n.world[3]),modelPivot=glm::vec3(a.timeline.rootTransform[3]);
        json ancestors=json::array();for(int parent=n.parent;parent>=0;parent=a.timeline.nodes[size_t(parent)].parent)ancestors.push_back(parent);
        auto matrix=[](const glm::mat4& m){json values=json::array();for(int c=0;c<4;++c)for(int r=0;r<4;++r)values.push_back(m[c][r]);return values;};
        glm::vec3 localLower(1e30f),localUpper(-1e30f);
        bool deformed=n.skin>=0;
        for(const auto& p:a.meshes[n.mesh]){localLower=glm::min(localLower,p.minBounds);localUpper=glm::max(localUpper,p.maxBounds);deformed=deformed || p.targetCount>0 || p.displacedWater;}
        const bool invertible=std::isfinite(glm::determinant(n.world)) && std::fabs(glm::determinant(n.world))>1e-12f;
        if(result.size()>=4096)return result.dump();
        result.push_back({{"model",a.modelIndex},{"node",i},{"name",n.name},{"editable",n.skin<0},{"visible",n.active && point.z>=-1 && point.z<=1},
            {"center",vector(center)},{"screen",vector(point)},{"axes",axes},
            {"ancestors",ancestors},{"active",n.active},{"pickable",invertible},{"deformed",deformed},{"particle_collider",n.skin<0 && !deformed && std::all_of(a.meshes[n.mesh].begin(),a.meshes[n.mesh].end(),[](const auto& p){return p.mode==GL_TRIANGLES && !p.influenceSets;})},
            {"local_min",vector(localLower)},{"local_max",vector(localUpper)},
            {"world_min",vector(lower)},{"world_max",vector(upper)},
            {"world_matrix",matrix(n.world)},{"model_matrix",matrix(a.timeline.rootTransform)},
            {"inverse_world",invertible?matrix(glm::inverse(n.world)):json::array()},
            {"handle_screen",vector(screen(nodePivot))},{"handle_axes",handles(nodePivot)},
            {"model_screen",vector(screen(modelPivot))},{"model_axes",handles(modelPivot)},{"bounds",{lo.x,lo.y,hi.x,hi.y}}});
    }
    return result.dump();
}

#include "StudioCatalog.inc"

bool GltfSceneRenderer::init(const ProjectConfig& cfg) {
    release();
    auto& state = *impl_;
    state.error.clear(); state.embeddedCamera = cfg.useEmbeddedCamera;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &state.maxTexture);
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &state.maxSsbo);
    GLint vertexBlocks = 0; glGetIntegerv(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, &vertexBlocks);
    if (vertexBlocks < 4) return state.fail("GPU requires four vertex storage buffers for animated GLB morphs and skinning");
    GLint storageBindings = 0; glGetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, &storageBindings);
    if (storageBindings < 8) return state.fail("GPU requires eight shader storage buffer binding points for the combined scene and water pipeline");
    state.waterVertexBudget=cfg.offline?32768:8192;
    state.natural = cfg.look != 2 && !fileExists(cfg.rootDir + "/shaders/custom_pbr_scene.frag");
    state.anisotropy = 1;
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; state.natural && i < count; ++i) {
        const auto* ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, GLuint(i)));
        if (ext && !std::strcmp(ext, "GL_EXT_texture_filter_anisotropic")) {
            GLfloat limit = 1;
            glGetFloatv(0x84FF, &limit);
            state.anisotropy = std::min(limit, cfg.look == 1 ? 8.f : 4.f);
            break;
        }
    }
    state.program = ShaderUtils::linkGraphicsProgram(bundledPbrPath(cfg, "vert"), bundledPbrPath(cfg, "frag"));
    if (!state.program) return state.fail("Animated glTF shader compilation failed");
    const unsigned char white[4] = {255, 255, 255, 255}, normal[4] = {128, 128, 255, 255}, dry[4] = {0, 0, 0, 0};
    state.white = state.texture8(white, 1, 1, 4); state.flatNormal = state.texture8(normal, 1, 1, 4); state.dry = state.texture8(dry, 1, 1, 4);
    if (!state.white || !state.flatNormal || !state.dry) return false;
    float skyMaxLod = 0;
    const std::string sky = !cfg.hdriPath.empty() ? cfg.hdriPath : !cfg.skyPath.empty() ? cfg.skyPath : cfg.iblPath;
    state.hdri = state.environment(sky, skyMaxLod);
    if (!state.hdri) return false;
    state.ibl = state.hdri; state.iblMaxLod = skyMaxLod;
    if (!cfg.iblPath.empty() && cfg.iblPath != sky) {
        state.ibl = state.environment(cfg.iblPath, state.iblMaxLod);
        if (!state.ibl) return false;
    }
    if (state.natural) {
        glGenTextures(1,&state.brdf);
        state.textures.push_back(state.brdf);
        glBindTexture(GL_TEXTURE_2D,state.brdf);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RG16F,64,64,0,GL_RG,GL_FLOAT,prism::brdfLut().data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    const std::array<float, 16> zeros{};
    if (!state.storage(state.dummyBuffer, zeros.data(), sizeof(zeros), "Empty deformation buffer") ||
        !state.storage(state.morphWeights, zeros.data(), sizeof(zeros), "Morph weight buffer") ||
        !state.storage(state.jointMatrices, zeros.data(), sizeof(zeros), "Joint matrix buffer")) return false;
    state.assets.reserve(cfg.models.size());
    if(!state.syncAssets(cfg,0.0f))return false;
    state.initShadowMap();
    if (!state.initWaterSplashes()) return false;
    state.physics.initParticles();
    return state.checkGl("glTF scene initialization");
}

bool GltfSceneRenderer::prepareDraft(const ProjectConfig& old,const ProjectConfig& next) {
    auto targets=[](const ProjectConfig& cfg) {
        std::set<std::pair<int,int>> result;
        for(const auto& e:cfg.particleEmitters)if(e.collisionModel>=0)result.emplace(e.collisionModel,e.collisionNode);
        return result;
    };
    if(old.hdriPath!=next.hdriPath || old.iblPath!=next.iblPath || targets(old)!=targets(next)) {
        GltfSceneRenderer candidate;
        if(!candidate.init(next)){impl_->error=candidate.getLastError();candidate.release();return false;}
        impl_.swap(candidate.impl_);candidate.release();
    }
    if(old.hasTrail || next.hasTrail || !old.jointEdits.empty() || !next.jointEdits.empty()) {
        impl_->resetBirths();impl_->coupledClock.reset();impl_->physics.resetSimulation();
        impl_->waterImpacts.clear();impl_->bodyWaterImpacts.clear();impl_->previousContactPositions.clear();
        impl_->clearWaves();impl_->lastTimeSec=0;
    }
    return true;
}
bool GltfSceneRenderer::updateAnimation(const ProjectConfig& cfg,float seconds) {
    if(seconds<impl_->lastTimeSec) {
        impl_->waterImpacts.clear();
        impl_->bodyWaterImpacts.clear();
        impl_->previousContactPositions.clear();
        impl_->physics.resetSimulation();
        impl_->clearWaves();
        impl_->coupledClock.reset();impl_->resetBirths();
    }
    impl_->planBirths(cfg);
    // Animated authored contacts also use this fixed clock, so a short entry
    // between export frames cannot be missed or have its impact speed changed.
    const bool coupled=!cfg.editorLive && ((impl_->natural && (!cfg.rigidBodies.empty() || !cfg.staticColliders.empty())) ||
        (cfg.hasTrail && (!cfg.rigidBodies.empty() || !cfg.springBones.empty())));
    if(coupled) {
        if(!impl_->coupledClock.advance(seconds,[&](float time,float previous) {
            impl_->lastTimeSec=time;
            if(!impl_->syncAssets(cfg,time))return false;
            for(auto& asset:impl_->assets)if(!impl_->sampleEdits(cfg,asset,time))return false;
            if(!impl_->updateShoreline())return false;
            const auto surfaces=impl_->waterSurfaces();
            std::vector<scenephysics::StaticCollider> colliders;
            if(!impl_->collectStaticColliders(cfg,time,colliders))return false;
            // Configure the previous field before integrating any body.
            if(!impl_->updateWaveFields(cfg,surfaces,colliders,false,false,false))return false;
            impl_->physics.beginFrame(time);
            for(auto& asset:impl_->assets)
                if(!impl_->physics.stepAsset(cfg,asset.modelIndex,asset.timeline,time,
                    [&](const glm::vec3& p,float t){return impl_->sampleBodyWater(cfg,surfaces,p,t);},colliders,
                    [&](int node,float t,glm::mat4& m,RigidBodyConfig& b){return impl_->prepareEditorBody(cfg,asset,node,t,m,b);}))return false;
            impl_->recordBirths(cfg,scenephysics::SurfaceWaveGrid::ticks(time));
            impl_->updateWaterImpacts(cfg,time,previous);
            impl_->updateRigidWaterEffects(surfaces);
            return impl_->updateWaveFields(cfg,surfaces,colliders,false,false);
        }))return false;
        // Reapply cached body poses on sub-tick/duplicate samples. Animation
        // and the camera can still sample their exact output timestamp.
    }
    // Without a coupled simulation, visit only ticks that contain births.
    if(!coupled && cfg.hasTrail) {
        const int end=scenephysics::SurfaceWaveGrid::ticks(seconds);
        while(impl_->cursor<impl_->births.size() && impl_->births[impl_->cursor].tick<=end) {
            const int tick=impl_->births[impl_->cursor].tick;
            const float time=tick/120.f;
            if(!impl_->syncAssets(cfg,time))return false;
            for(auto& a:impl_->assets)if(!impl_->sampleEdits(cfg,a,time))return false;
            impl_->recordBirths(cfg,tick);
        }
    }
    const float previousTime=impl_->lastTimeSec;
    impl_->lastTimeSec=seconds;
    if(!impl_->syncAssets(cfg,seconds))return false;
    for(auto& asset:impl_->assets)if(!impl_->sampleEdits(cfg,asset,seconds))return false;
    impl_->applyMaterials(cfg);
    const bool rebuildWaves=impl_->shorelineDirty;
    if(!impl_->updateShoreline())return false;
    const auto surfaces=impl_->waterSurfaces();
    std::vector<scenephysics::StaticCollider> colliders;
    if(!impl_->collectStaticColliders(cfg,seconds,colliders))return false;
    // With a coupled scene a fractional frame must not advance an asset's
    // local clock ahead of the common water clock.
    const float physicsTime=coupled?scenephysics::SurfaceWaveGrid::ticks(seconds)/120.f:seconds;
    impl_->physics.beginFrame(physicsTime);
    if(!cfg.editorLive)for(auto& asset:impl_->assets)
        if(!impl_->physics.stepAsset(cfg,asset.modelIndex,asset.timeline,physicsTime,
            [&](const glm::vec3& p,float t){return impl_->sampleBodyWater(cfg,surfaces,p,t);},colliders,
            [&](int node,float t,glm::mat4& m,RigidBodyConfig& b){return impl_->prepareEditorBody(cfg,asset,node,t,m,b);}))return false;
    if(!coupled)impl_->updateWaterImpacts(cfg,seconds,previousTime);
    impl_->updateRigidWaterEffects(surfaces);
    return impl_->updateWaveFields(cfg,surfaces,colliders,rebuildWaves);
}
bool GltfSceneRenderer::getCamera(float aspect, glm::mat4& view, glm::mat4& projection, glm::vec3& position) const {
    if (!impl_->embeddedCamera) return false;
    for (const auto& asset : impl_->assets) for (const auto& node : asset.timeline.nodes) if (node.active && node.camera >= 0) {
        const auto& camera = asset.timeline.cameras[size_t(node.camera)];
        const glm::vec3 candidatePosition(node.world[3]);
        const glm::vec3 forward(node.world[2]), up(node.world[1]);
        if (glm::dot(forward, forward) < 1e-12f || glm::dot(glm::cross(forward, up), glm::cross(forward, up)) < 1e-12f) continue;
        // glTF cameras look along local -Z with +Y up; inherited node scaling
        // must not change focal length.
        const glm::mat4 candidateView = glm::lookAt(candidatePosition, candidatePosition - forward, up);
        glm::mat4 candidateProjection(0);
        if (camera.type == "orthographic") {
            const auto& c = camera.orthographic;
            if (c.xmag <= 0 || c.ymag <= 0 || c.zfar <= c.znear) continue;
            candidateProjection[0][0] = float(1.0 / c.xmag); candidateProjection[1][1] = float(1.0 / c.ymag);
            candidateProjection[2][2] = float(-2.0 / (c.zfar - c.znear));
            candidateProjection[3][2] = float(-(c.zfar + c.znear) / (c.zfar - c.znear)); candidateProjection[3][3] = 1;
        } else {
            const auto& c = camera.perspective;
            const double ratio = c.aspectRatio > 0 ? c.aspectRatio : double(aspect);
            if (c.yfov <= 0 || c.yfov >= 3.141592653589793 || c.znear <= 0 || ratio <= 0 || (c.zfar > 0 && c.zfar <= c.znear)) continue;
            const float f = float(1.0 / std::tan(c.yfov * 0.5));
            candidateProjection[0][0] = f / float(ratio); candidateProjection[1][1] = f; candidateProjection[2][3] = -1;
            candidateProjection[2][2] = c.zfar > 0 ? float(-(c.zfar + c.znear) / (c.zfar - c.znear)) : -1;
            candidateProjection[3][2] = c.zfar > 0 ? float(-2.0 * c.zfar * c.znear / (c.zfar - c.znear)) : float(-2.0 * c.znear);
        }
        position = candidatePosition;
        view = candidateView;
        projection = candidateProjection;
        return true;
    }
    return false;
}
void GltfSceneRenderer::renderOpaque(const ProjectConfig& cfg, const glm::mat4& view, const glm::mat4& projection, const glm::vec3& camera, GLuint wetness, float clayProgress) {
    impl_->render(false, cfg, view, projection, camera, wetness, clayProgress);
}
void GltfSceneRenderer::renderTransparent(const ProjectConfig& cfg, const glm::mat4& view, const glm::mat4& projection, const glm::vec3& camera, GLuint wetness, float clayProgress) {
    impl_->render(true, cfg, view, projection, camera, wetness, clayProgress);
}
std::string GltfSceneRenderer::pickSurface(const ProjectConfig& cfg,const glm::mat4& view,const glm::mat4& projection,
        const glm::vec3& camera,GLuint wetness,float clay,GLuint bankColor,GLuint bankDepth,
        int width,int height,float x,float y,const std::string& excluded,float alpha,bool opaqueOnly) {
    using json=nlohmann::json;
    auto failure=[](const char* message){return json({{"error",message}}).dump();};
    if(!std::isfinite(x) || !std::isfinite(y) || x< -1 || x>1 || y< -1 || y>1 || width<1 || height<1 ||
        !std::isfinite(alpha) || alpha<.001f || alpha>1)return failure("Invalid surface-pick request");
    const auto skip=json::parse(excluded,nullptr,false);
    if(skip.is_discarded() || !skip.is_array() || skip.size()>128)return failure("Invalid surface-cycle list");
    auto& state=*impl_;state.pickExcluded.clear();
    for(const auto& item:skip) {
        if(!item.is_array() || item.size()!=2 || !item[0].is_number_integer() || !item[1].is_number_integer())return failure("Invalid excluded identity");
        const auto m=item[0].get<int64_t>(),n=item[1].get<int64_t>();
        if(m<0 || m>1023 || n< -1 || n>1000000)return failure("Excluded identity outside scene limits");
        state.pickExcluded.emplace(int(m),int(n));
    }
    EditorPickState restore;
    if(!state.pickProgram)state.pickProgram=ShaderUtils::linkPickingProgram(bundledPbrPath(cfg,"vert"),bundledPbrPath(cfg,"frag"));
    if(!state.pickProgram)return failure("Exact-pick shader unavailable. Project fragment shader must expose one vec4 output; use node list or explicit Bounds mode.");
    if(!state.pickFbo || state.pickWidth!=width || state.pickHeight!=height) {
        if(state.pickFbo)glDeleteFramebuffers(1,&state.pickFbo);
        if(state.pickTexture)glDeleteTextures(1,&state.pickTexture);
        if(state.pickDepth)glDeleteRenderbuffers(1,&state.pickDepth);
        state.pickFbo=state.pickTexture=state.pickDepth=0;
        glGenFramebuffers(1,&state.pickFbo);glBindFramebuffer(GL_FRAMEBUFFER,state.pickFbo);
        glGenTextures(1,&state.pickTexture);glBindTexture(GL_TEXTURE_2D,state.pickTexture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,state.pickTexture,0);
        glGenRenderbuffers(1,&state.pickDepth);glBindRenderbuffer(GL_RENDERBUFFER,state.pickDepth);glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,width,height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,state.pickDepth);
        state.pickWidth=width;state.pickHeight=height;
    } else glBindFramebuffer(GL_FRAMEBUFFER,state.pickFbo);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return failure("Surface-pick framebuffer unavailable");
    const int px=std::min(width-1,std::max(0,int((x*.5f+.5f)*width)));
    // Android taps use a top-left origin. Quantize that row before flipping it
    // so integer screen coordinates do not read the neighbouring row.
    const int topRow=std::min(height-1,std::max(0,int((.5-double(y)*.5)*height)));
    const int py=height-1-topRow;
    glViewport(0,0,width,height);glEnable(GL_SCISSOR_TEST);glScissor(px,py,1,1);
    for(GLenum cap:{GL_DITHER,GL_BLEND,GL_STENCIL_TEST,GL_SAMPLE_ALPHA_TO_COVERAGE,GL_SAMPLE_COVERAGE,GL_POLYGON_OFFSET_FILL,GL_RASTERIZER_DISCARD})glDisable(cap);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthMask(GL_TRUE);glClearColor(0,0,0,0);glClearDepthf(1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    const auto visibleProgram=state.program;
    decltype(state.uniformLocations) visibleUniforms;visibleUniforms.swap(state.uniformLocations);
    state.program=state.pickProgram;state.picking=true;state.pickOpaqueOnly=opaqueOnly;state.pickAlpha=alpha;state.pickTargets.clear();
    state.render(false,cfg,view,projection,camera,wetness,clay,bankColor,bankDepth);
    state.program=visibleProgram;state.picking=false;state.uniformLocations.swap(visibleUniforms);
    GLubyte pixel[4]={0,0,0,0};
    glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);glPixelStorei(GL_PACK_SKIP_PIXELS,0);glPixelStorei(GL_PACK_SKIP_ROWS,0);
    glReadPixels(px,py,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
    if(glGetError()!=GL_NO_ERROR)return failure("GPU surface-pick readback failed");
    const uint32_t id=uint32_t(pixel[0])|(uint32_t(pixel[1])<<8)|(uint32_t(pixel[2])<<16)|(uint32_t(pixel[3])<<24);
    if(!id)return json({{"hit",nullptr}}).dump();
    if(id>state.pickTargets.size())return failure("Invalid surface-pick ID");
    const auto selected=state.pickTargets[id-1];const auto& node=selected.first->timeline.nodes[size_t(selected.second)];
    return json({{"hit",{{"model",selected.first->modelIndex},{"node",selected.second},{"name",node.name},{"editable",node.skin<0}}},
                 {"pixel",{px,py}},{"exact",true}}).dump(-1,' ',true);
}

bool GltfSceneRenderer::hasRiver() const {
    if (!impl_->natural) return false;
    for (const auto& asset : impl_->assets)
        if (asset.glass || std::find(asset.waterNodes.begin(),asset.waterNodes.end(),true) != asset.waterNodes.end()) return true;
    return false;
}
void GltfSceneRenderer::renderRiver(const ProjectConfig& cfg, const glm::mat4& view, const glm::mat4& proj,
                                    const glm::vec3& camera, GLuint wet, float clay, GLuint color, GLuint depth) {
    impl_->render(false,cfg,view,proj,camera,wet,clay,color,depth);
}
GLuint GltfSceneRenderer::getHdriTexture() const { return impl_->hdri; }
const std::string& GltfSceneRenderer::getLastError() const { return impl_->error; }
void GltfSceneRenderer::release() {
    auto& state = *impl_;
    for(auto& asset:state.assets)asset.release();
    state.assets.clear();
    state.waterImpacts.clear();
    state.bodyWaterImpacts.clear();
    state.releaseWaterSplashes();
    state.previousContactPositions.clear();
    state.lastTimeSec = 0.0f;
    state.clearWaves();
    state.coupledClock.reset();state.resetBirths();
    state.releaseShoreline();
    state.shorelineDirty = true;
    state.uniformLocations.clear();
    if (!state.textures.empty()) glDeleteTextures(GLsizei(state.textures.size()), state.textures.data());
    state.textures.clear();
    if(state.pickProgram)glDeleteProgram(state.pickProgram);
    if(state.pickFbo)glDeleteFramebuffers(1,&state.pickFbo);
    if(state.pickTexture)glDeleteTextures(1,&state.pickTexture);
    if(state.pickDepth)glDeleteRenderbuffers(1,&state.pickDepth);
    state.pickProgram=state.pickFbo=state.pickTexture=state.pickDepth=0;state.pickWidth=state.pickHeight=0;
    state.picking=false;state.pickTargets.clear();state.pickExcluded.clear();
    if (state.program) glDeleteProgram(state.program);
    if (state.shadowProgram) glDeleteProgram(state.shadowProgram);
    if (state.shadowTex) glDeleteTextures(1, &state.shadowTex);
    if (state.shadowFbo) glDeleteFramebuffers(1, &state.shadowFbo);
    const std::array<GLuint, 3> buffers = {state.morphWeights, state.jointMatrices, state.dummyBuffer};
    glDeleteBuffers(GLsizei(buffers.size()), buffers.data());
    state.program = state.white = state.flatNormal = state.dry = state.hdri = state.ibl = 0;
    state.morphWeights = state.jointMatrices = state.dummyBuffer = 0;
    state.shadowProgram = state.shadowFbo = state.shadowTex = 0;
    state.shadowsReady = false;state.shadowFrameValid=false;
    state.physics.release();
}
