#include "GltfRuntime.h"
#include "GltfEnvironment.h"
#include <cassert>
#include <cmath>
#include <iostream>

namespace {
void near(float a, float b, float epsilon = 1e-5f) { assert(std::fabs(a - b) < epsilon); }
int rawView(tinygltf::Model& m, const void* bytes, size_t length, size_t stride = 0) {
    if (m.buffers.empty()) m.buffers.emplace_back();
    auto& data = m.buffers[0].data;
    while (data.size() % 4) data.push_back(0);
    tinygltf::BufferView v; v.buffer = 0; v.byteOffset = data.size(); v.byteLength = length; v.byteStride = stride;
    const auto* first = static_cast<const unsigned char*>(bytes);
    data.insert(data.end(), first, first + length);
    m.bufferViews.push_back(v); return int(m.bufferViews.size() - 1);
}
int floats(tinygltf::Model& m, std::initializer_list<float> values, int type, size_t count) {
    tinygltf::Accessor a; a.bufferView = rawView(m, values.begin(), values.size() * sizeof(float));
    a.componentType = TINYGLTF_COMPONENT_TYPE_FLOAT; a.type = type; a.count = count;
    m.accessors.push_back(a); return int(m.accessors.size() - 1);
}
void channel(tinygltf::Model& m, int node, const char* path, int input, int output, const char* interpolation) {
    if (m.animations.empty()) m.animations.emplace_back();
    tinygltf::AnimationSampler sampler; sampler.input = input; sampler.output = output; sampler.interpolation = interpolation;
    auto& animation = m.animations[0]; animation.samplers.push_back(sampler);
    tinygltf::AnimationChannel c; c.target_node = node; c.target_path = path; c.sampler = int(animation.samplers.size() - 1);
    animation.channels.push_back(c);
}
void accessorTests() {
    tinygltf::Model m; std::string error; std::vector<float> values;
    const float interleaved[] = {1, 2, 3, 99, 4, 5, 6, 88};
    tinygltf::Accessor a; a.bufferView = rawView(m, interleaved, sizeof(interleaved), 16);
    a.count = 2; a.type = TINYGLTF_TYPE_VEC3; a.componentType = TINYGLTF_COMPONENT_TYPE_FLOAT;
    m.accessors.push_back(a);
    assert(gltfruntime::decode(m, 0, values, error)); assert(values == std::vector<float>({1, 2, 3, 4, 5, 6}));
    const int16_t normals[] = {-32768, 0, 32767};
    a.bufferView = rawView(m, normals, sizeof(normals)); a.count = 1; a.componentType = TINYGLTF_COMPONENT_TYPE_SHORT; a.normalized = true;
    m.accessors.push_back(a);
    assert(gltfruntime::decode(m, 1, values, error)); near(values[0], -1); near(values[1], 0); near(values[2], 1);
    const uint8_t sparseIndices[] = {1, 3}; const float sparseValues[] = {2, 4, 6, 8};
    a = tinygltf::Accessor{}; a.count = 4; a.type = TINYGLTF_TYPE_VEC2; a.componentType = TINYGLTF_COMPONENT_TYPE_FLOAT;
    a.sparse.isSparse = true; a.sparse.count = 2;
    a.sparse.indices.bufferView = rawView(m, sparseIndices, sizeof(sparseIndices)); a.sparse.indices.componentType = TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE;
    a.sparse.values.bufferView = rawView(m, sparseValues, sizeof(sparseValues));
    m.accessors.push_back(a);
    assert(gltfruntime::decode(m, 2, values, error)); assert(values == std::vector<float>({0, 0, 2, 4, 0, 0, 6, 8}));
    const uint16_t matrix[] = {1, 2, 3, 999, 4, 5, 6, 999, 7, 8, 9, 999};
    a = tinygltf::Accessor{}; a.bufferView = rawView(m, matrix, sizeof(matrix)); a.count = 1;
    a.type = TINYGLTF_TYPE_MAT3; a.componentType = TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT;
    m.accessors.push_back(a);
    assert(gltfruntime::decode(m, 3, values, error)); assert(values == std::vector<float>({1,2,3,4,5,6,7,8,9}));
    const uint8_t indices[] = {2, 1, 0};
    a = tinygltf::Accessor{}; a.bufferView = rawView(m, indices, sizeof(indices)); a.count = 3;
    a.type = TINYGLTF_TYPE_SCALAR; a.componentType = TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE; m.accessors.push_back(a);
    std::vector<uint32_t> decodedIndices;
    assert(gltfruntime::indices(m, 4, decodedIndices, error)); assert(decodedIndices == std::vector<uint32_t>({2, 1, 0}));
    const uint32_t exactIndex[] = {16777217};
    a.bufferView = rawView(m, exactIndex, sizeof(exactIndex)); a.count = 1; a.componentType = TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT; m.accessors.push_back(a);
    assert(gltfruntime::indices(m, 5, decodedIndices, error)); assert(decodedIndices[0] == 16777217u);
    m.accessors[0].count = 20;
    assert(!gltfruntime::decode(m, 0, values, error));
    m.accessors[0].count = 2;
    m.buffers[0].data[m.bufferViews[size_t(m.accessors[2].sparse.indices.bufferView)].byteOffset + 1] = 1;
    assert(!gltfruntime::decode(m, 2, values, error)); // duplicate sparse index
}
void animationTests() {
    tinygltf::Model m; m.nodes.resize(3); m.scenes.resize(1); m.scenes[0].nodes = {0}; m.defaultScene = 0;
    m.nodes[0].name = "parent"; m.nodes[0].children = {1}; m.nodes[0].translation = {10, 0, 0};
    m.nodes[1].name = "child"; m.nodes[1].translation = {2, 0, 0}; m.nodes[1].mesh = 0;
    m.nodes[2].name = "orphan"; m.nodes[2].mesh = 0;
    m.meshes.resize(1); m.meshes[0].primitives.resize(1); m.meshes[0].primitives[0].targets.resize(5); m.meshes[0].weights = {0,0,0,0,0};
    const int input = floats(m, {0, 2}, TINYGLTF_TYPE_SCALAR, 2);
    channel(m, 1, "translation", input, floats(m, {2,0,0, 6,0,0}, TINYGLTF_TYPE_VEC3, 2), "LINEAR");
    channel(m, 1, "rotation", input, floats(m, {0,0,0,1, 0,0,1,0}, TINYGLTF_TYPE_VEC4, 2), "LINEAR");
    channel(m, 1, "weights", input, floats(m, {0,0,0,0,0, 1,2,3,4,5}, TINYGLTF_TYPE_SCALAR, 10), "LINEAR");
    channel(m, 0, "scale", input, floats(m, {1,1,1, 2,2,2}, TINYGLTF_TYPE_VEC3, 2), "STEP");
    gltfruntime::SceneAnimation scene; std::string error;
    assert(scene.load(m, 0, false, glm::translate(glm::mat4(1), glm::vec3(5,0,0)), {}, error));
    assert(scene.nodes[0].active && scene.nodes[1].active && !scene.nodes[2].active);
    scene.sample(1);
    near(scene.nodes[1].world[3].x, 19);
    const glm::vec3 rotated = scene.nodes[1].pose.rotation * glm::vec3(1, 0, 0);
    near(rotated.x, 0, 1e-4f); near(rotated.y, 1, 1e-4f);
    near(scene.nodes[1].pose.weights[4], 2.5f); near(scene.nodes[0].pose.scale.x, 1);
    scene.sample(9); near(scene.nodes[1].pose.translation.x, 6); near(scene.nodes[0].pose.scale.x, 2);
    scene.sample(0); near(scene.nodes[1].pose.translation.x, 2); // random access does not accumulate
    assert(scene.load(m, 0, true, glm::mat4(1), {}, error)); scene.sample(3); near(scene.nodes[1].pose.translation.x, 4);
    assert(scene.load(m, 0, false, glm::mat4(1), {"parent"}, error)); assert(!scene.nodes[0].active && !scene.nodes[1].active);
    assert(!scene.load(m, 3, false, glm::mat4(1), {}, error));
    m.nodes[1].children = {0};
    assert(!scene.load(m, 0, false, glm::mat4(1), {}, error));
}
void cubicTests() {
    tinygltf::Model m; m.nodes.resize(1); m.scenes.resize(1); m.scenes[0].nodes = {0};
    const int times = floats(m, {0, 2}, TINYGLTF_TYPE_SCALAR, 2);
    // (in,value,out) for each key. Tangents are derivatives per second.
    const int output = floats(m, {0,0,0, 0,0,0, 2,0,0,
                                  0,0,0, 2,0,0, 0,0,0}, TINYGLTF_TYPE_VEC3, 6);
    channel(m, 0, "translation", times, output, "CUBICSPLINE");
    gltfruntime::SceneAnimation scene; std::string error;
    assert(scene.load(m, 0, false, glm::mat4(1), {}, error));
    scene.sample(1); near(scene.nodes[0].pose.translation.x, 1.5f);
    scene.sample(0); near(scene.nodes[0].pose.translation.x, 0);
    scene.sample(2); near(scene.nodes[0].pose.translation.x, 2);
}
void environmentTests() {
    near(gltfenvironment::unsignedMiniFloat(15u << 6u, 6), 1);
    near(gltfenvironment::unsignedMiniFloat(1u, 6), std::ldexp(1.0f, -20));
    near(gltfenvironment::halfFloat(0x3c00), 1); near(gltfenvironment::halfFloat(0xbc00), -1);
    std::array<std::vector<float>, 6> faces;
    for (size_t i = 0; i < 6; ++i) faces[i] = {float(i + 1), 0, 0};
    near(gltfenvironment::sampleCube(faces,1,1,0,0)[0],1); near(gltfenvironment::sampleCube(faces,1,-1,0,0)[0],2);
    near(gltfenvironment::sampleCube(faces,1,0,1,0)[0],3); near(gltfenvironment::sampleCube(faces,1,0,-1,0)[0],4);
    near(gltfenvironment::sampleCube(faces,1,0,0,1)[0],5); near(gltfenvironment::sampleCube(faces,1,0,0,-1)[0],6);
}
}
int main(int argc, char** argv) {
    accessorTests(); animationTests(); cubicTests(); environmentTests();
    if (argc > 1) {
        std::vector<gltfenvironment::Level> levels; std::string error;
        assert(gltfenvironment::loadKtxCube(argv[1], levels, error));
        assert(!levels.empty());
        for (const auto& level : levels) for (float value : level.rgb) assert(std::isfinite(value));
        std::cout << "KTX levels: " << levels.size() << ", first " << levels[0].width << "x" << levels[0].height << "\n";
    }
    std::cout << "glTF accessor, hierarchy, animation, morph-weight and environment tests passed\n";
}
