#pragma once

// CPU-side glTF decoding and timeline evaluation. The renderer uploads the
// resulting transforms/weights; vertex deformation remains on the GPU.
#include "tiny_gltf.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

namespace gltfruntime {

inline bool fail(std::string& error, const std::string& message) {
    error = message;
    return false;
}

inline int componentBytes(int type) {
    switch (type) {
        case TINYGLTF_COMPONENT_TYPE_BYTE:
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: return 1;
        case TINYGLTF_COMPONENT_TYPE_SHORT:
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: return 2;
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
        case TINYGLTF_COMPONENT_TYPE_FLOAT: return 4;
        default: return 0;
    }
}

inline int componentCount(int type) {
    switch (type) {
        case TINYGLTF_TYPE_SCALAR: return 1;
        case TINYGLTF_TYPE_VEC2: return 2;
        case TINYGLTF_TYPE_VEC3: return 3;
        case TINYGLTF_TYPE_VEC4: return 4;
        case TINYGLTF_TYPE_MAT2: return 4;
        case TINYGLTF_TYPE_MAT3: return 9;
        case TINYGLTF_TYPE_MAT4: return 16;
        default: return 0;
    }
}

inline int matrixRows(int type) {
    return type == TINYGLTF_TYPE_MAT2 ? 2 : type == TINYGLTF_TYPE_MAT3 ? 3 :
           type == TINYGLTF_TYPE_MAT4 ? 4 : 0;
}

inline size_t elementBytes(int type, int bytes) {
    const int rows = matrixRows(type);
    // glTF aligns each matrix column to four bytes, including byte/short MAT2/3.
    return rows ? size_t(rows) * ((size_t(rows * bytes) + 3u) & ~size_t(3u))
                : size_t(componentCount(type) * bytes);
}

inline size_t componentOffset(int type, int bytes, int component) {
    const int rows = matrixRows(type);
    return rows ? size_t(component / rows) * ((size_t(rows * bytes) + 3u) & ~size_t(3u)) +
                      size_t(component % rows * bytes)
                : size_t(component * bytes);
}

template<typename T> inline T loadNumber(const unsigned char* p) {
    T value;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

inline double readNumber(const unsigned char* p, int type, bool normalized) {
    switch (type) {
        case TINYGLTF_COMPONENT_TYPE_BYTE: {
            const auto n = loadNumber<int8_t>(p);
            return normalized ? std::max(-1.0, double(n) / 127.0) : double(n);
        }
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: {
            const auto n = loadNumber<uint8_t>(p);
            return normalized ? double(n) / 255.0 : double(n);
        }
        case TINYGLTF_COMPONENT_TYPE_SHORT: {
            const auto n = loadNumber<int16_t>(p);
            return normalized ? std::max(-1.0, double(n) / 32767.0) : double(n);
        }
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: {
            const auto n = loadNumber<uint16_t>(p);
            return normalized ? double(n) / 65535.0 : double(n);
        }
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
            return double(loadNumber<uint32_t>(p));
        case TINYGLTF_COMPONENT_TYPE_FLOAT:
            return double(loadNumber<float>(p));
        default: return 0.0;
    }
}

inline bool viewRange(const tinygltf::Model& model, int viewIndex, size_t offset,
                      size_t stride, size_t count, size_t elementSize,
                      const unsigned char*& out, std::string& error) {
    if (viewIndex < 0 || size_t(viewIndex) >= model.bufferViews.size())
        return fail(error, "Invalid glTF bufferView index");
    const auto& view = model.bufferViews[size_t(viewIndex)];
    if (view.buffer < 0 || size_t(view.buffer) >= model.buffers.size())
        return fail(error, "Invalid glTF buffer index");
    const auto& bytes = model.buffers[size_t(view.buffer)].data;
    if (view.byteOffset > bytes.size() || view.byteLength > bytes.size() - view.byteOffset)
        return fail(error, "glTF bufferView exceeds its buffer");
    if (offset > view.byteLength || stride < elementSize)
        return fail(error, "Invalid glTF accessor offset/stride");
    const size_t available = view.byteLength - offset;
    if (count && (elementSize > available || (count - 1) > (available - elementSize) / stride))
        return fail(error, "glTF accessor exceeds its bufferView");
    out = bytes.data() + view.byteOffset + offset;
    return true;
}

// Shared validation covers interleaving, sparse accessors, normalized integer
// attributes and matrix-column padding. Indices are decoded directly to uint32
// instead of passing through float (which loses precision above 2^24).
template<typename T>
inline bool decode(const tinygltf::Model& model, int accessorIndex, std::vector<T>& out,
                   std::string& error) {
    if (accessorIndex < 0 || size_t(accessorIndex) >= model.accessors.size())
        return fail(error, "Invalid glTF accessor index");
    const auto& a = model.accessors[size_t(accessorIndex)];
    const int n = componentCount(a.type), bytes = componentBytes(a.componentType);
    if (!n || !bytes || a.count > std::numeric_limits<size_t>::max() / size_t(n) / sizeof(T) ||
        a.count * size_t(n) > (256u * 1024u * 1024u) / sizeof(T))
        return fail(error, "Invalid glTF accessor shape");
    const size_t element = elementBytes(a.type, bytes);
    out.assign(a.count * size_t(n), T(0));
    if (a.bufferView >= 0) {
        if (size_t(a.bufferView) >= model.bufferViews.size())
            return fail(error, "Invalid glTF accessor bufferView");
        const size_t stride = model.bufferViews[size_t(a.bufferView)].byteStride ?
                              model.bufferViews[size_t(a.bufferView)].byteStride : element;
        if (stride % size_t(bytes)) return fail(error, "Misaligned glTF accessor stride");
        const unsigned char* data = nullptr;
        if (!viewRange(model, a.bufferView, a.byteOffset, stride, a.count, element, data, error)) return false;
        for (size_t i = 0; i < a.count; ++i) for (int j = 0; j < n; ++j) {
            const double value = readNumber(data + i * stride + componentOffset(a.type, bytes, j),
                                            a.componentType, a.normalized);
            if (!std::isfinite(value)) return fail(error, "Non-finite glTF accessor value");
            out[i * size_t(n) + size_t(j)] = T(value);
        }
    } else if (a.byteOffset != 0) {
        return fail(error, "glTF accessor without a bufferView has a byteOffset");
    }
    if (a.sparse.isSparse && a.sparse.count) {
        if (a.sparse.count < 0 || size_t(a.sparse.count) > a.count)
            return fail(error, "Invalid sparse glTF accessor count");
        const int indexType = a.sparse.indices.componentType;
        if (indexType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE &&
            indexType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT &&
            indexType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT)
            return fail(error, "Invalid sparse glTF index type");
        const size_t ib = size_t(componentBytes(indexType));
        const unsigned char *indices = nullptr, *values = nullptr;
        const size_t count = size_t(a.sparse.count);
        if (!viewRange(model, a.sparse.indices.bufferView, a.sparse.indices.byteOffset,
                       ib, count, ib, indices, error) ||
            !viewRange(model, a.sparse.values.bufferView, a.sparse.values.byteOffset,
                       element, count, element, values, error)) return false;
        uint32_t previous = 0;
        for (size_t i = 0; i < count; ++i) {
            const auto index = uint32_t(readNumber(indices + i * ib, indexType, false));
            if (index >= a.count || (i && index <= previous))
                return fail(error, "Sparse glTF indices must be in range and increasing");
            previous = index;
            for (int j = 0; j < n; ++j) {
                const double value = readNumber(values + i * element + componentOffset(a.type, bytes, j),
                                                a.componentType, a.normalized);
                if (!std::isfinite(value)) return fail(error, "Non-finite sparse glTF accessor value");
                out[size_t(index) * size_t(n) + size_t(j)] = T(value);
            }
        }
    }
    return true;
}

inline bool indices(const tinygltf::Model& model, int accessorIndex,
                    std::vector<uint32_t>& out, std::string& error) {
    if (accessorIndex < 0 || size_t(accessorIndex) >= model.accessors.size())
        return fail(error, "Invalid index accessor");
    const auto& a = model.accessors[size_t(accessorIndex)];
    if (a.type != TINYGLTF_TYPE_SCALAR || a.normalized ||
        (a.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE &&
         a.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT &&
         a.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT))
        return fail(error, "Invalid glTF index accessor type");
    return decode(model, accessorIndex, out, error);
}

struct Pose {
    glm::vec3 translation{0.0f}, scale{1.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::mat4 matrix{1.0f};
    bool hasMatrix = false;
    std::vector<float> weights;
};

struct Node {
    std::string name;
    int parent = -1, mesh = -1, camera = -1, skin = -1;
    std::vector<int> children;
    bool active = false;
    Pose bindPose, pose;
    glm::mat4 world{1.0f};
};

struct Skin {
    std::vector<int> joints;
    std::vector<glm::mat4> inverseBind;
};

struct Channel {
    enum class Path { Translation, Rotation, Scale, Weights };
    int node = -1, components = 0;
    Path path = Path::Translation;
    std::string interpolation;
    std::vector<float> times, values;
};

inline glm::quat normalizedQuaternion(const glm::quat& q) {
    const float len = glm::dot(q, q);
    return len > 1e-16f ? q / std::sqrt(len) : glm::quat(1, 0, 0, 0);
}

class SceneAnimation {
public:
    std::vector<Node> nodes;
    std::vector<Skin> skins;
    std::vector<tinygltf::Camera> cameras;
    std::vector<Channel> channels;
    std::vector<int> order;
    glm::mat4 rootTransform{1.0f};
    float duration = 0.0f;
    bool loop = false;

    bool load(const tinygltf::Model& model, int animationIndex, bool loopAnimation,
              const glm::mat4& transform, const std::vector<std::string>& disabled,
              std::string& error) {
        *this = SceneAnimation{};
        rootTransform = transform;
        loop = loopAnimation;
        nodes.resize(model.nodes.size());
        cameras = model.cameras;
        for (size_t i = 0; i < model.nodes.size(); ++i) {
            const auto& src = model.nodes[i];
            auto& node = nodes[i];
            node.name = src.name; node.mesh = src.mesh; node.camera = src.camera; node.skin = src.skin;
            node.children = src.children;
            if (src.mesh < -1 || (src.mesh >= 0 && size_t(src.mesh) >= model.meshes.size()) ||
                src.camera < -1 || (src.camera >= 0 && size_t(src.camera) >= model.cameras.size()) ||
                src.skin < -1 || (src.skin >= 0 && size_t(src.skin) >= model.skins.size()))
                return fail(error, "glTF node references a missing mesh/camera/skin");
            if ((!src.translation.empty() && src.translation.size() != 3) ||
                (!src.rotation.empty() && src.rotation.size() != 4) ||
                (!src.scale.empty() && src.scale.size() != 3) ||
                (!src.matrix.empty() && src.matrix.size() != 16))
                return fail(error, "Invalid glTF node transform");
            auto& p = node.bindPose;
            if (src.translation.size() == 3) p.translation = glm::vec3(src.translation[0], src.translation[1], src.translation[2]);
            if (src.rotation.size() == 4) p.rotation = normalizedQuaternion(glm::quat(src.rotation[3], src.rotation[0], src.rotation[1], src.rotation[2]));
            if (src.scale.size() == 3) p.scale = glm::vec3(src.scale[0], src.scale[1], src.scale[2]);
            if (src.matrix.size() == 16) {
                p.hasMatrix = true;
                for (int j = 0; j < 16; ++j) glm::value_ptr(p.matrix)[j] = float(src.matrix[size_t(j)]);
            }
            if (src.mesh >= 0) {
                const auto& mesh = model.meshes[size_t(src.mesh)];
                size_t targets = mesh.primitives.empty() ? 0 : mesh.primitives[0].targets.size();
                for (const auto& primitive : mesh.primitives) if (primitive.targets.size() != targets)
                    return fail(error, "glTF mesh primitives have different morph target counts");
                p.weights.assign(targets, 0.0f);
                const auto& weights = src.weights.empty() ? mesh.weights : src.weights;
                if (!weights.empty() && weights.size() != targets)
                    return fail(error, "glTF morph weight count does not match targets");
                for (size_t j = 0; j < weights.size(); ++j) p.weights[j] = float(weights[j]);
            }
            for (int child : src.children) {
                if (child < 0 || size_t(child) >= nodes.size() || child == int(i))
                    return fail(error, "Invalid glTF child node");
                if (nodes[size_t(child)].parent != -1)
                    return fail(error, "glTF node has multiple parents");
                nodes[size_t(child)].parent = int(i);
            }
        }
        // Topological traversal also catches a cycle even in an inactive scene.
        order.reserve(nodes.size());
        for (size_t i = 0; i < nodes.size(); ++i) if (nodes[i].parent < 0) order.push_back(int(i));
        for (size_t cursor = 0; cursor < order.size(); ++cursor) {
            const auto& children = nodes[size_t(order[cursor])].children;
            for (int child : children) {
                if (order.size() >= nodes.size()) return fail(error, "Cycle or duplicate glTF node edge");
                order.push_back(child);
            }
        }
        if (order.size() != nodes.size()) return fail(error, "Cycle in glTF node hierarchy");
        std::vector<int> roots;
        if (!model.scenes.empty()) {
            const int scene = model.defaultScene < 0 ? 0 : model.defaultScene;
            if (size_t(scene) >= model.scenes.size()) return fail(error, "Invalid default glTF scene");
            roots = model.scenes[size_t(scene)].nodes;
        } else {
            for (int i : order) if (nodes[size_t(i)].parent < 0) roots.push_back(i);
        }
        const std::unordered_set<std::string> excluded(disabled.begin(), disabled.end());
        for (int root : roots) {
            if (root < 0 || size_t(root) >= nodes.size() || nodes[size_t(root)].parent >= 0)
                return fail(error, "Invalid glTF scene root");
            nodes[size_t(root)].active = true;
        }
        for (int i : order) {
            auto& node = nodes[size_t(i)];
            if (excluded.count(node.name)) node.active = false;
            if (node.active) for (int child : node.children) nodes[size_t(child)].active = true;
        }
        for (const auto& src : model.skins) {
            Skin skin;
            skin.joints = src.joints;
            for (int joint : skin.joints) if (joint < 0 || size_t(joint) >= nodes.size())
                return fail(error, "Invalid skin joint node");
            skin.inverseBind.assign(skin.joints.size(), glm::mat4(1.0f));
            if (src.inverseBindMatrices >= 0) {
                std::vector<float> values;
                if (!decode(model, src.inverseBindMatrices, values, error)) return false;
                const auto& a = model.accessors[size_t(src.inverseBindMatrices)];
                if (a.type != TINYGLTF_TYPE_MAT4 || a.count < skin.joints.size())
                    return fail(error, "Invalid inverse bind matrix accessor");
                for (size_t i = 0; i < skin.joints.size(); ++i)
                    skin.inverseBind[i] = glm::make_mat4(values.data() + i * 16);
            }
            skins.push_back(std::move(skin));
        }
        if (!model.animations.empty() && animationIndex >= 0) {
            if (size_t(animationIndex) >= model.animations.size())
                return fail(error, "Selected glTF animation does not exist");
            const auto& animation = model.animations[size_t(animationIndex)];
            for (const auto& source : animation.channels) {
                if (source.target_node < 0 || size_t(source.target_node) >= nodes.size() ||
                    source.sampler < 0 || size_t(source.sampler) >= animation.samplers.size())
                    return fail(error, "Invalid glTF animation target/sampler");
                const auto& sampler = animation.samplers[size_t(source.sampler)];
                Channel channel;
                channel.node = source.target_node;
                const auto& pose = nodes[size_t(channel.node)].bindPose;
                if (source.target_path == "translation") { channel.path = Channel::Path::Translation; channel.components = 3; }
                else if (source.target_path == "rotation") { channel.path = Channel::Path::Rotation; channel.components = 4; }
                else if (source.target_path == "scale") { channel.path = Channel::Path::Scale; channel.components = 3; }
                else if (source.target_path == "weights") { channel.path = Channel::Path::Weights; channel.components = int(pose.weights.size()); }
                else return fail(error, "Unsupported glTF animation path: " + source.target_path);
                if (channel.components <= 0 || (pose.hasMatrix && channel.path != Channel::Path::Weights))
                    return fail(error, "Invalid glTF animation target transform");
                channel.interpolation = sampler.interpolation.empty() ? "LINEAR" : sampler.interpolation;
                if (channel.interpolation != "LINEAR" && channel.interpolation != "STEP" && channel.interpolation != "CUBICSPLINE")
                    return fail(error, "Unsupported glTF interpolation: " + channel.interpolation);
                if (!decode(model, sampler.input, channel.times, error) || !decode(model, sampler.output, channel.values, error)) return false;
                const auto& timeAccessor = model.accessors[size_t(sampler.input)];
                if (timeAccessor.type != TINYGLTF_TYPE_SCALAR || timeAccessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT || channel.times.empty())
                    return fail(error, "Invalid glTF keyframe times");
                for (size_t i = 0; i < channel.times.size(); ++i)
                    if (channel.times[i] < 0 || (i && channel.times[i] <= channel.times[i - 1]))
                        return fail(error, "glTF keyframe times must increase");
                const size_t multiplier = channel.interpolation == "CUBICSPLINE" ? 3u : 1u;
                if (channel.values.size() != channel.times.size() * size_t(channel.components) * multiplier)
                    return fail(error, "glTF animation output does not match keyframes");
                duration = std::max(duration, channel.times.back());
                channels.push_back(std::move(channel));
            }
        }
        sample(0.0f);
        return true;
    }

    void sample(float seconds) {sampleChannels(channels,duration,loop,seconds);}
    void sampleChannels(const std::vector<Channel>& input,float clipDuration,bool repeat,float seconds) {
        float time = std::isfinite(seconds) ? std::max(0.0f, seconds) : 0.0f;
        if (repeat && clipDuration > 0.0f) time = std::fmod(time, clipDuration);
        for (auto& node : nodes) node.pose = node.bindPose;
        for (const auto& channel : input) {
            const size_t last = channel.times.size() - 1;
            size_t left = 0, right = 0;
            if (time >= channel.times.back()) left = right = last;
            else if (time > channel.times.front()) {
                right = size_t(std::upper_bound(channel.times.begin(), channel.times.end(), time) - channel.times.begin());
                left = right - 1;
            }
            const int n = channel.components;
            const bool cubic = channel.interpolation == "CUBICSPLINE";
            const size_t stride = size_t(n) * (cubic ? 3u : 1u);
            const float* a = channel.values.data() + left * stride + (cubic ? size_t(n) : 0u);
            const float* b = channel.values.data() + right * stride + (cubic ? size_t(n) : 0u);
            const float delta = channel.times[right] - channel.times[left];
            const float u = delta > 0 ? (time - channel.times[left]) / delta : 0.0f;
            std::vector<float> result(size_t(n), 0.0f);
            if (channel.path == Channel::Path::Rotation && !cubic && channel.interpolation != "STEP" && left != right) {
                const glm::quat qa = normalizedQuaternion(glm::quat(a[3], a[0], a[1], a[2]));
                const glm::quat qb = normalizedQuaternion(glm::quat(b[3], b[0], b[1], b[2]));
                const glm::quat q = normalizedQuaternion(glm::slerp(qa, qb, u));
                result = {q.x, q.y, q.z, q.w};
            } else {
                for (int j = 0; j < n; ++j) {
                    if (left == right || channel.interpolation == "STEP") result[size_t(j)] = a[j];
                    else if (cubic) {
                        const float u2 = u * u, u3 = u2 * u;
                        const float outTangent = a[n + j], inTangent = b[j - n];
                        result[size_t(j)] = (2 * u3 - 3 * u2 + 1) * a[j] + (u3 - 2 * u2 + u) * delta * outTangent +
                                             (-2 * u3 + 3 * u2) * b[j] + (u3 - u2) * delta * inTangent;
                    } else result[size_t(j)] = a[j] * (1.0f - u) + b[j] * u;
                }
            }
            auto& pose = nodes[size_t(channel.node)].pose;
            switch (channel.path) {
                case Channel::Path::Translation: pose.translation = glm::make_vec3(result.data()); break;
                case Channel::Path::Scale: pose.scale = glm::make_vec3(result.data()); break;
                case Channel::Path::Rotation: pose.rotation = normalizedQuaternion(glm::quat(result[3], result[0], result[1], result[2])); break;
                case Channel::Path::Weights: pose.weights = std::move(result); break;
            }
        }
        updateWorld();
    }
    bool blendPrevious(const std::vector<Pose>& previous,float alpha) {
        if(previous.size()!=nodes.size())return false;
        for(size_t i=0;i<nodes.size();++i) {
            auto& p=nodes[i].pose;const auto& old=previous[i];
            if(p.weights.size()!=old.weights.size() || p.hasMatrix!=old.hasMatrix)return false;
            p.translation=glm::mix(old.translation,p.translation,alpha);p.scale=glm::mix(old.scale,p.scale,alpha);
            p.rotation=normalizedQuaternion(glm::slerp(old.rotation,p.rotation,alpha));
            for(size_t j=0;j<p.weights.size();++j)p.weights[j]=glm::mix(old.weights[j],p.weights[j],alpha);
        }
        updateWorld();return true;
    }
    void updateWorld() {
        for (int index : order) {
            auto& node = nodes[size_t(index)];
            const auto& pose = node.pose;
            const glm::mat4 local = pose.hasMatrix ? pose.matrix :
                glm::translate(glm::mat4(1), pose.translation) * glm::mat4_cast(pose.rotation) * glm::scale(glm::mat4(1), pose.scale);
            node.world = (node.parent >= 0 ? nodes[size_t(node.parent)].world : rootTransform) * local;
        }
    }
};

} // namespace gltfruntime
