#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STBI_MAX_DIMENSIONS 8192
#include "PrismScene.hpp"
#undef STB_IMAGE_IMPLEMENTATION
#undef TINYGLTF_IMPLEMENTATION
#include <fstream>
#include <memory>

namespace fs = std::filesystem;
namespace prismios {
namespace {
constexpr size_t maxVertices = 2'000'000;
constexpr size_t maxIndices = 12'000'000;
constexpr size_t maxAssetBytes = 400u * 1024 * 1024;
constexpr size_t maxDecodedBytes = 350u * 1024 * 1024;
constexpr unsigned maxMorphs = 8;

bool fail(std::string& message, const std::string& value) {
    message = value;
    return false;
}

struct Limits {
    size_t used = 0;
    bool take(size_t bytes) {
        if (bytes > maxDecodedBytes - used) return false;
        used += bytes;
        return true;
    }
};

bool loadImage(tinygltf::Image* image, int, std::string* error, std::string*,
               int width, int height, const unsigned char* input, int size, void* context) {
    auto& limits = *static_cast<Limits*>(context);
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(input, size, &w, &h, &channels) ||
        w < 1 || h < 1 || w > 8192 || h > 8192 ||
        (width > 0 && width != w) || (height > 0 && height != h) ||
        !limits.take(size_t(w) * size_t(h) * 4)) {
        *error = "Cannot decode image or image exceeds the iOS texture budget";
        return false;
    }
    using Pixels = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>;
    Pixels pixels(stbi_load_from_memory(input, size, &w, &h, &channels, 4), stbi_image_free);
    if (!pixels) {
        *error = "Cannot decode GLB texture";
        return false;
    }
    image->width = w;
    image->height = h;
    image->component = 4;
    image->image.assign(pixels.get(), pixels.get() + size_t(w) * size_t(h) * 4);
    return true;
}

bool floats(const tinygltf::Model& model, int index, size_t count, int components,
            std::vector<float>& out, std::string& error) {
    if (index < 0 || size_t(index) >= model.accessors.size()) return fail(error, "Missing GLB accessor");
    const auto& a = model.accessors[size_t(index)];
    if (a.count != count || gltfruntime::componentCount(a.type) != components)
        return fail(error, "GLB attribute has an unexpected shape");
    return gltfruntime::decode(model, index, out, error);
}

bool readMesh(const tinygltf::Model& model, const tinygltf::Primitive& primitive, Mesh& mesh,
              Limits& limits, std::string& error) {
    const auto attr = [&](const char* name) {
        const auto found = primitive.attributes.find(name);
        return found == primitive.attributes.end() ? -1 : found->second;
    };
    if (primitive.mode != -1 && primitive.mode != TINYGLTF_MODE_TRIANGLES)
        return fail(error, "iOS preview supports triangle GLB meshes");
    const int position = attr("POSITION");
    if (position < 0 || size_t(position) >= model.accessors.size()) return fail(error, "Missing mesh positions");
    const size_t count = model.accessors[size_t(position)].count;
    if (count == 0 || count > maxVertices || primitive.targets.size() > maxMorphs ||
        !limits.take(count * (sizeof(Vertex) + primitive.targets.size() * sizeof(MorphDelta))))
        return fail(error, "GLB mesh exceeds the iOS geometry budget");
    std::vector<float> values;
    if (!floats(model, position, count, 3, values, error)) return false;
    mesh.vertices.resize(count);
    mesh.low = glm::vec3(std::numeric_limits<float>::infinity());
    mesh.high = -mesh.low;
    for (size_t i = 0; i < count; ++i) {
        const auto p = glm::make_vec3(values.data() + 3 * i);
        mesh.vertices[i].position = glm::vec4(p, 1);
        mesh.low = glm::min(mesh.low, p);
        mesh.high = glm::max(mesh.high, p);
    }
    mesh.center = (mesh.low + mesh.high) * .5f;
    if (primitive.indices >= 0) {
        if (size_t(primitive.indices) >= model.accessors.size()) return fail(error, "Missing GLB index accessor");
        const auto length = model.accessors[size_t(primitive.indices)].count;
        if (length > maxIndices || !limits.take(length * sizeof(uint32_t))) return fail(error, "GLB index budget exceeded");
        if (!gltfruntime::indices(model, primitive.indices, mesh.indices, error)) return false;
    } else {
        if (!limits.take(count * sizeof(uint32_t))) return fail(error, "GLB index budget exceeded");
        mesh.indices.resize(count);
        for (size_t i = 0; i < count; ++i) mesh.indices[i] = uint32_t(i);
    }
    if (mesh.indices.empty() || mesh.indices.size() % 3 ||
        std::any_of(mesh.indices.begin(), mesh.indices.end(), [count](uint32_t x) { return x >= count; }))
        return fail(error, "Invalid GLB triangle indices");

    if (attr("NORMAL") >= 0) {
        if (!floats(model, attr("NORMAL"), count, 3, values, error)) return false;
        for (size_t i = 0; i < count; ++i) mesh.vertices[i].normal = glm::vec4(glm::make_vec3(values.data() + 3 * i), 0);
    } else {
        for (size_t i = 0; i < mesh.indices.size(); i += 3) {
            auto& a = mesh.vertices[mesh.indices[i]];
            auto& b = mesh.vertices[mesh.indices[i + 1]];
            auto& c = mesh.vertices[mesh.indices[i + 2]];
            const glm::vec4 n(glm::cross(glm::vec3(b.position - a.position), glm::vec3(c.position - a.position)), 0);
            a.normal += n; b.normal += n; c.normal += n;
        }
    }
    const int color = attr("COLOR_0");
    if (color >= 0) {
        if (size_t(color) >= model.accessors.size()) return fail(error, "Missing GLB color accessor");
        const int n = gltfruntime::componentCount(model.accessors[size_t(color)].type);
        if ((n != 3 && n != 4) || !floats(model, color, count, n, values, error))
            return fail(error, "Invalid GLB vertex colors");
        for (size_t i = 0; i < count; ++i)
            mesh.vertices[i].color = glm::vec4(glm::make_vec3(values.data() + n * i), n == 4 ? values[n * i + 3] : 1);
    }

    if (primitive.material >= 0) {
        if (size_t(primitive.material) >= model.materials.size()) return fail(error, "Missing GLB material");
        const auto& m = model.materials[size_t(primitive.material)];
        const auto& pbr = m.pbrMetallicRoughness;
        if (pbr.baseColorFactor.size() == 4)
            for (int i = 0; i < 4; ++i) mesh.material.color[i] = float(pbr.baseColorFactor[size_t(i)]);
        if (m.emissiveFactor.size() == 3)
            for (int i = 0; i < 3; ++i) mesh.material.emissive[i] = float(m.emissiveFactor[size_t(i)]);
        mesh.material.roughness = float(pbr.roughnessFactor);
        mesh.material.metallic = float(pbr.metallicFactor);
        mesh.material.doubleSided = m.doubleSided;
        mesh.material.unlit = m.extensions.count("KHR_materials_unlit") > 0;
        mesh.material.alphaMode = m.alphaMode == "BLEND" ? 2 : m.alphaMode == "MASK" ? 1 : 0;
        mesh.material.cutoff = float(m.alphaCutoff);
        if (pbr.baseColorTexture.index >= 0) {
            const size_t t = size_t(pbr.baseColorTexture.index);
            if (t >= model.textures.size() || model.textures[t].source < 0 ||
                size_t(model.textures[t].source) >= model.images.size())
                return fail(error, "Missing embedded GLB base color texture");
            mesh.material.texture = model.textures[t].source;
            mesh.material.texCoord = pbr.baseColorTexture.texCoord;
        }
    }
    if (mesh.material.texture >= 0) {
        if (mesh.material.texCoord < 0 || mesh.material.texCoord > 1) return fail(error, "Unsupported GLB texture coordinate");
        const int uv = attr(mesh.material.texCoord == 0 ? "TEXCOORD_0" : "TEXCOORD_1");
        if (!floats(model, uv, count, 2, values, error)) return false;
        for (size_t i = 0; i < count; ++i) mesh.vertices[i].uv = glm::vec4(values[2*i], values[2*i+1], 0, 0);
    }

    const int joints = attr("JOINTS_0"), weights = attr("WEIGHTS_0");
    if (attr("JOINTS_1") >= 0 || attr("WEIGHTS_1") >= 0)
        return fail(error, "iOS preview supports up to four skin influences per vertex");
    if (joints >= 0 || weights >= 0) {
        if (!floats(model, joints, count, 4, values, error)) return false;
        const auto component = model.accessors[size_t(joints)].componentType;
        if (component != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE && component != TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
            return fail(error, "Unsupported GLB joint accessor");
        for (size_t i = 0; i < count; ++i) mesh.vertices[i].joints = glm::uvec4(glm::make_vec4(values.data() + 4*i));
        if (!floats(model, weights, count, 4, values, error)) return false;
        for (size_t i = 0; i < count; ++i) {
            auto w = glm::max(glm::make_vec4(values.data() + 4*i), glm::vec4(0));
            const float sum = glm::dot(w, glm::vec4(1));
            mesh.vertices[i].weights = sum > 1e-8f ? w / sum : glm::vec4(1, 0, 0, 0);
        }
        mesh.hasSkin = true;
    }

    mesh.targetCount = unsigned(primitive.targets.size());
    mesh.morphs.resize(count * mesh.targetCount);
    for (size_t target = 0; target < primitive.targets.size(); ++target) {
        const auto& attributes = primitive.targets[target];
        for (const auto& name : {"POSITION", "NORMAL"}) {
            const auto item = attributes.find(name);
            if (item == attributes.end()) continue;
            if (!floats(model, item->second, count, 3, values, error)) return false;
            for (size_t i = 0; i < count; ++i) {
                auto& delta = mesh.morphs[target * count + i];
                (name[0] == 'P' ? delta.position : delta.normal) = glm::vec4(glm::make_vec3(values.data() + 3*i), 0);
            }
        }
    }
    return true;
}

bool loadAsset(const fs::path& path, const ModelEntry& entry, const ProjectConfig& config,
               Asset& asset, Limits& limits, std::string& error) {
    std::error_code ec;
    const auto length = fs::file_size(path, ec);
    if (ec || length < 20 || length > maxAssetBytes) return fail(error, "GLB is missing or larger than 400 MiB");
    std::ifstream stream(path, std::ios::binary);
    std::vector<unsigned char> data(static_cast<size_t>(length));
    if (!stream.read(reinterpret_cast<char*>(data.data()), std::streamsize(length)))
        return fail(error, "Cannot read GLB");
    tinygltf::TinyGLTF loader;
    loader.SetImageLoader(loadImage, &limits);
    tinygltf::Model model;
    std::string warning;
    if (!loader.LoadBinaryFromMemory(&model, &error, &warning, data.data(), unsigned(data.size())))
        return fail(error, error.empty() ? "Cannot load this GLB" : error);
    std::vector<unsigned char>().swap(data);
    for (const auto& extension : model.extensionsRequired)
        if (extension != "KHR_materials_unlit" && extension != "KHR_mesh_quantization")
            return fail(error, "Required GLB extension is not available on iOS: " + extension);
    if (!asset.animation.load(model, config.animationIndex, config.loopAnimation, entry.modelTransform,
                              entry.disabledNodeNames, error)) return false;
    asset.visibleFrom = entry.visibleFrom;
    asset.visibleUntil = entry.visibleUntil;
    asset.animationStart = entry.animationStart;
    asset.images.reserve(model.images.size());
    for (auto& image : model.images) {
        if (image.width <= 0 || image.height <= 0 || image.image.size() != size_t(image.width) * size_t(image.height) * 4)
            return fail(error, "All textures must be embedded in the GLB");
        asset.images.push_back({unsigned(image.width), unsigned(image.height), std::move(image.image)});
    }
    asset.meshes.resize(model.meshes.size());
    std::vector<bool> used(model.meshes.size());
    for (const auto& node : asset.animation.nodes) if (node.active && node.mesh >= 0) used[size_t(node.mesh)] = true;
    for (size_t m = 0; m < model.meshes.size(); ++m) if (used[m])
        for (const auto& primitive : model.meshes[m].primitives) {
            Mesh mesh;
            if (!readMesh(model, primitive, mesh, limits, error)) return false;
            asset.meshes[m].push_back(std::move(mesh));
        }
    for (const auto& node : asset.animation.nodes) if (node.active && node.skin >= 0 && node.mesh >= 0) {
        const size_t count = asset.animation.skins[size_t(node.skin)].joints.size();
        for (const auto& mesh : asset.meshes[size_t(node.mesh)]) {
            if (!mesh.hasSkin || count == 0 || count > 1024) return fail(error, "Unsupported GLB skin");
            for (const auto& v : mesh.vertices)
                for (int k = 0; k < 4; ++k)
                    if (v.joints[k] >= count) return fail(error, "GLB skin references a missing joint");
        }
    }
    return true;
}

bool contained(const fs::path& root, const fs::path& file) {
    std::error_code ec;
    const auto resolved = fs::canonical(file, ec);
    if (ec) return false;
    const auto relative = resolved.lexically_relative(root);
    return !relative.empty() && *relative.begin() != "..";
}

bool usableView(const glm::vec3& position, const glm::vec3& target, const glm::vec3& up) {
    const auto side = glm::cross(target - position, up);
    return glm::dot(side, side) > 1e-12f;
}
} // namespace

bool Scene::load(const fs::path& path, std::string& error) {
    std::error_code ec;
    project = fs::is_directory(path, ec);
    if (project) {
        const auto root = fs::canonical(path, ec);
        if (ec) return fail(error, "Cannot open project folder");
        for (const auto& name : {"project.json", "manifest.json"}) {
            const auto manifest = root / name;
            if (fs::exists(manifest) && !contained(root, manifest)) return fail(error, "Project manifest must be inside the folder");
        }
        if (!config.loadFromDirectory(root.string())) return fail(error, config.getLastError());
        for (const auto& model : config.models)
            if (!contained(root, model.path)) return fail(error, "Project assets must be inside the folder");
        note = "Base materials and GLB animation supported";
        if (config.fluidEnabled) note += " · GPU water unavailable on iOS";
    } else {
        ModelEntry entry;
        entry.path = path.string();
        config.models.push_back(entry);
        config.animationIndex = 0;
        config.useEmbeddedCamera = true;
        config.defaultWidth = 1080;
        config.defaultHeight = 1920;
        config.defaultFps = 30;
        config.projectName = path.stem().string();
        note = "GLB animation · clip 1";
    }
    Limits limits;
    float duration = 0;
    for (const auto& model : config.models) {
        if (model.editorHidden) continue;
        Asset asset;
        if (!loadAsset(model.path, model, config, asset, limits, error)) return false;
        duration = std::max(duration, asset.animation.duration);
        assets.push_back(std::move(asset));
    }
    if (!project) config.durationSec = duration > 0 ? duration : 5;
    sample(0);
    glm::vec3 low(std::numeric_limits<float>::infinity()), high = -low;
    for (const auto& asset : assets) for (const auto& node : asset.animation.nodes)
        if (node.active && node.mesh >= 0) for (const auto& mesh : asset.meshes[size_t(node.mesh)])
            for (unsigned i = 0; i < 8; ++i) {
                const glm::vec3 p(i & 1 ? mesh.high.x : mesh.low.x,
                                  i & 2 ? mesh.high.y : mesh.low.y,
                                  i & 4 ? mesh.high.z : mesh.low.z);
                const auto world = glm::vec3(node.world * glm::vec4(p, 1));
                low = glm::min(low, world);
                high = glm::max(high, world);
            }
    if (!std::isfinite(low.x) || !std::isfinite(high.x)) return fail(error, "No drawable GLB triangles in this project");
    center = (low + high) * .5f;
    radius = std::max(.001f, glm::length(high - low) * .5f);
    return true;
}

void Scene::sample(float seconds) {
    for (auto& asset : assets) asset.animation.sample(std::max(0.f, seconds - asset.animationStart));
}

Camera Scene::camera(float seconds, float aspect) const {
    if (config.useEmbeddedCamera) {
        for (const auto& asset : assets) for (const auto& node : asset.animation.nodes) {
            if (!node.active || node.camera < 0 || seconds < asset.visibleFrom || seconds > asset.visibleUntil) continue;
            const auto& cam = asset.animation.cameras[size_t(node.camera)];
            const auto position = glm::vec3(node.world[3]);
            const auto target = position - glm::vec3(node.world[2]);
            const auto up = glm::vec3(node.world[1]);
            if (!usableView(position, target, up)) continue;
            const auto view = glm::lookAt(position, target, up);
            if (cam.type == "orthographic") {
                const auto& c = cam.orthographic;
                if (c.xmag > 0 && c.ymag > 0 && c.zfar > c.znear)
                    return {view, glm::ortho(float(-c.xmag), float(c.xmag), float(-c.ymag), float(c.ymag),
                                             float(c.znear), float(c.zfar)), position};
            } else {
                const auto& c = cam.perspective;
                if (c.yfov > 0 && c.yfov < 3.14159 && c.znear > 0 && (c.zfar == 0 || c.zfar > c.znear))
                    return {view, glm::perspective(float(c.yfov), aspect, float(c.znear),
                                                  float(c.zfar > 0 ? c.zfar : c.znear + std::max(1000.f, radius * 50))), position};
            }
        }
    }
    if (project && !config.cameraKeys.empty()) {
        glm::vec3 position, target;
        float fov = 42, ortho = 0;
        config.evaluateCamera(seconds, position, target, fov, &ortho);
        const glm::vec3 up(0, 1, 0);
        if (usableView(position, target, up)) {
            const auto view = glm::lookAt(position, target, up);
            const float far = std::max(200.f, glm::length(position - center) + radius * 10);
            const float h = ortho * .5f;
            return {view, ortho > 0 ? glm::ortho(-h*aspect, h*aspect, -h, h, .01f, far)
                : glm::perspective(glm::radians(glm::clamp(fov, 5.f, 160.f)), aspect, .01f, far), position};
        }
    }
    const float fov = glm::radians(42.f);
    const float verticalAngle = fov * .5f;
    const float horizontalAngle = std::atan(std::tan(verticalAngle) * aspect);
    const float distance = radius * 1.18f / std::sin(std::min(verticalAngle, horizontalAngle));
    const auto position = center + glm::normalize(glm::vec3(1, .65f, 1.5f)) * distance;
    return {glm::lookAt(position, center, glm::vec3(0,1,0)),
        glm::perspective(fov, aspect, radius * .01f, distance + radius * 10), position};
}
} // namespace prismios
