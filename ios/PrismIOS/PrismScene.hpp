#pragma once
#include "GltfRuntime.h"
#include "ProjectConfig.h"
#include <filesystem>
#include <unordered_map>

namespace prismios {

struct Vertex {
    glm::vec4 position{0, 0, 0, 1}, normal{0}, color{1}, uv{0};
    glm::uvec4 joints{0};
    glm::vec4 weights{0};
};

struct MorphDelta { glm::vec4 position{0}, normal{0}; };

struct Material {
    glm::vec4 color{1};
    glm::vec3 emissive{0};
    float roughness = 1, metallic = 1, cutoff = .5f;
    int alphaMode = 0; // opaque, mask, blend
    int texture = -1;
    int texCoord = 0;
    bool unlit = false, doubleSided = false;
};

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<MorphDelta> morphs;
    Material material;
    glm::vec3 center{0}, low{0}, high{0};
    unsigned targetCount = 0;
    bool hasSkin = false;
};

struct Image {
    unsigned width = 0, height = 0;
    std::vector<unsigned char> rgba;
};

struct Asset {
    gltfruntime::SceneAnimation animation;
    std::vector<std::vector<Mesh>> meshes;
    std::vector<Image> images;
    float visibleFrom = 0, visibleUntil = 1e9f, animationStart = 0;
};

struct Camera {
    glm::mat4 view{1}, projection{1};
    glm::vec3 position{0};
};

struct Scene {
    ProjectConfig config;
    std::vector<Asset> assets;
    glm::vec3 center{0};
    float radius = 1;
    bool project = false;
    std::string note;

    bool load(const std::filesystem::path& path, std::string& error);
    void sample(float seconds);
    Camera camera(float seconds, float aspect) const;
};

} // namespace prismios
