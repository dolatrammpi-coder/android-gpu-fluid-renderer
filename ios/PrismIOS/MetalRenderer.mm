#import "MetalRenderer.h"
#include "PrismScene.hpp"
#include <mutex>

namespace {
using namespace prismios;

struct Uniforms {
    glm::mat4 viewProjection, model, normalMatrix;
    glm::vec4 color, emissionRoughness, sunMetallic, eyeExposure, flags;
    glm::uvec4 counts;
    glm::vec4 morphWeights[2];
};

static_assert(sizeof(Vertex) == 96 && sizeof(MorphDelta) == 32 && sizeof(Uniforms) == 320,
              "Metal and C++ data must have matching layouts");

struct GPUMesh {
    id<MTLBuffer> vertices = nil, indices = nil, morphs = nil;
    id<MTLTexture> texture = nil;
    size_t indexCount = 0;
    unsigned vertexCount = 0, targetCount = 0;
    Material material;
    glm::vec3 center{0};
};

struct Draw {
    const GPUMesh* mesh;
    const gltfruntime::Node* node;
    const gltfruntime::SceneAnimation* animation;
    float depth;
};

NSString *message(const std::string& error) {
    return [NSString stringWithUTF8String:error.c_str()] ?: @"Cannot open this scene.";
}

MTLRenderPipelineDescriptor *pipelineDescriptor(id<MTLLibrary> library, bool blend) {
    auto desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [library newFunctionWithName:@"prismVertex"];
    desc.fragmentFunction = [library newFunctionWithName:@"prismFragment"];
    desc.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    auto color = desc.colorAttachments[0];
    color.pixelFormat = MTLPixelFormatBGRA8Unorm;
    color.blendingEnabled = blend;
    if (blend) {
        color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        color.sourceAlphaBlendFactor = MTLBlendFactorOne;
        color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }
    return desc;
}

id<MTLTexture> makeTexture(id<MTLDevice> device, const Image& image) {
    const auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB
        width:image.width height:image.height mipmapped:NO];
    desc.usage = MTLTextureUsageShaderRead;
    desc.storageMode = MTLStorageModeShared;
    const auto texture = [device newTextureWithDescriptor:desc];
    [texture replaceRegion:MTLRegionMake2D(0, 0, image.width, image.height) mipmapLevel:0
        withBytes:image.rgba.data() bytesPerRow:size_t(image.width) * 4];
    return texture;
}
} // namespace

@implementation PrismMetalRenderer {
    id<MTLCommandQueue> _queue;
    id<MTLRenderPipelineState> _opaque, _blend;
    id<MTLDepthStencilState> _depthWrite, _depthRead;
    id<MTLBuffer> _zeroMorph, _identityJoint;
    id<MTLTexture> _white, _exportDepth;
    CVMetalTextureCacheRef _textureCache;
    Scene _scene;
    std::vector<std::vector<std::vector<GPUMesh>>> _assets;
    std::mutex _lock;
}

- (instancetype)init {
    if ((self = [super init])) {
        _device = MTLCreateSystemDefaultDevice();
        if (!_device) { _startupError = @"Metal is unavailable on this device."; return self; }
        _queue = [_device newCommandQueue];
        auto library = [_device newDefaultLibrary];
        if (!library || !_queue) { _startupError = @"Cannot initialize Prism’s Metal renderer."; return self; }
        NSError *error = nil;
        _opaque = [_device newRenderPipelineStateWithDescriptor:pipelineDescriptor(library, false) error:&error];
        if (!_opaque) { _startupError = error.localizedDescription ?: @"Cannot create Metal pipeline."; return self; }
        _blend = [_device newRenderPipelineStateWithDescriptor:pipelineDescriptor(library, true) error:&error];
        if (!_blend) { _startupError = error.localizedDescription ?: @"Cannot create blend pipeline."; return self; }
        auto depth = [MTLDepthStencilDescriptor new];
        depth.depthCompareFunction = MTLCompareFunctionLessEqual;
        depth.depthWriteEnabled = YES;
        _depthWrite = [_device newDepthStencilStateWithDescriptor:depth];
        depth.depthWriteEnabled = NO;
        _depthRead = [_device newDepthStencilStateWithDescriptor:depth];
        const MorphDelta zero;
        const glm::mat4 identity(1);
        _zeroMorph = [_device newBufferWithBytes:&zero length:sizeof(zero) options:MTLResourceStorageModeShared];
        _identityJoint = [_device newBufferWithBytes:&identity length:sizeof(identity) options:MTLResourceStorageModeShared];
        _white = makeTexture(_device, Image{1, 1, {255,255,255,255}});
        if (!_depthWrite || !_depthRead || !_zeroMorph || !_identityJoint || !_white ||
            CVMetalTextureCacheCreate(kCFAllocatorDefault, nullptr, _device, nullptr, &_textureCache) != kCVReturnSuccess)
            _startupError = @"Cannot allocate Metal drawing resources.";
    }
    return self;
}

- (void)dealloc { if (_textureCache) CFRelease(_textureCache); }

- (NSString *)projectName { return message(_scene.config.projectName); }
- (NSString *)summary { return message(_scene.note); }
- (NSInteger)outputWidth { return _scene.config.defaultWidth; }
- (NSInteger)outputHeight { return _scene.config.defaultHeight; }
- (NSInteger)outputFPS { return _scene.config.defaultFps; }
- (double)duration { return _scene.config.durationSec; }

- (NSString *)loadScene:(NSURL *)url {
    if (_startupError) return _startupError;
    try {
        Scene next;
        std::string error;
        const char* path = url.fileSystemRepresentation;
        if (!path) return @"Cannot open this file.";
        if (!next.load(path, error)) return message(error);
        decltype(_assets) resources;
        resources.resize(next.assets.size());
        for (size_t a = 0; a < next.assets.size(); ++a) {
            auto& asset = next.assets[a];
            std::vector<id<MTLTexture>> textures;
            for (auto& image : asset.images) {
                auto texture = makeTexture(_device, image);
                if (!texture) return @"Could not allocate GLB textures on this device.";
                textures.push_back(texture);
            }
            asset.images.clear();
            resources[a].resize(asset.meshes.size());
            for (size_t m = 0; m < asset.meshes.size(); ++m) {
                for (const auto& mesh : asset.meshes[m]) {
                    GPUMesh gpu;
                    gpu.vertices = [_device newBufferWithBytes:mesh.vertices.data()
                        length:mesh.vertices.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
                    gpu.indices = [_device newBufferWithBytes:mesh.indices.data()
                        length:mesh.indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
                    gpu.morphs = mesh.morphs.empty() ? _zeroMorph :
                        [_device newBufferWithBytes:mesh.morphs.data()
                            length:mesh.morphs.size()*sizeof(MorphDelta) options:MTLResourceStorageModeShared];
                    if (!gpu.vertices || !gpu.indices || !gpu.morphs) return @"Could not allocate GLB geometry on this device.";
                    gpu.texture = mesh.material.texture < 0 ? _white : textures[size_t(mesh.material.texture)];
                    gpu.material = mesh.material;
                    gpu.center = mesh.center;
                    gpu.indexCount = mesh.indices.size();
                    gpu.vertexCount = unsigned(mesh.vertices.size());
                    gpu.targetCount = mesh.targetCount;
                    resources[a][m].push_back(std::move(gpu));
                }
            }
            asset.meshes.clear();
        }
        std::lock_guard<std::mutex> lock(_lock);
        _scene = std::move(next);
        _assets = std::move(resources);
        return nil;
    } catch (const std::exception& e) {
        return message(e.what());
    }
}

- (BOOL)encodeScene:(MTLRenderPassDescriptor *)pass command:(id<MTLCommandBuffer>)command
             seconds:(float)seconds aspect:(float)aspect {
    std::lock_guard<std::mutex> lock(_lock);
    auto encoder = [command renderCommandEncoderWithDescriptor:pass];
    if (!encoder) return NO;
    if (!_scene.assets.empty()) {
        _scene.sample(seconds);
        const auto cam = _scene.camera(seconds, aspect);
        std::vector<Draw> draws;
        for (size_t a = 0; a < _scene.assets.size(); ++a) {
            const auto& asset = _scene.assets[a];
            if (seconds < asset.visibleFrom || seconds > asset.visibleUntil) continue;
            for (const auto& node : asset.animation.nodes) {
                if (!node.active || node.mesh < 0) continue;
                for (const auto& mesh : _assets[a][size_t(node.mesh)]) {
                    const auto v = cam.view * node.world * glm::vec4(mesh.center, 1);
                    draws.push_back({&mesh, &node, &asset.animation, v.z});
                }
            }
        }
        std::stable_sort(draws.begin(), draws.end(), [](const Draw& a, const Draw& b) {
            const bool left = a.mesh->material.alphaMode == 2, right = b.mesh->material.alphaMode == 2;
            if (left != right) return !left;
            return left && a.depth < b.depth;
        });
        for (const auto& draw : draws) {
            const auto& mesh = *draw.mesh;
            const auto& node = *draw.node;
            Uniforms u{};
            u.viewProjection = cam.projection * cam.view;
            u.model = node.world;
            const float determinant = glm::determinant(node.world);
            u.normalMatrix = std::abs(determinant) > 1e-12f ? glm::transpose(glm::inverse(node.world)) : glm::mat4(1);
            u.color = mesh.material.color;
            u.emissionRoughness = glm::vec4(mesh.material.emissive, mesh.material.roughness);
            u.sunMetallic = glm::vec4(_scene.config.sunDir, mesh.material.metallic);
            u.eyeExposure = glm::vec4(cam.position, _scene.config.exposure);
            u.flags = glm::vec4(float(mesh.material.alphaMode), mesh.material.cutoff,
                                mesh.material.unlit ? 1.f : 0.f, _scene.config.sunIntensity);
            u.counts = glm::uvec4(mesh.vertexCount, mesh.targetCount, 0, 0);
            for (unsigned i = 0; i < mesh.targetCount; ++i) u.morphWeights[i/4][i%4] = node.pose.weights[i];

            id<MTLBuffer> joints = _identityJoint;
            if (node.skin >= 0) {
                const auto& skin = draw.animation->skins[size_t(node.skin)];
                std::vector<glm::mat4> matrices;
                matrices.reserve(skin.joints.size());
                for (size_t i = 0; i < skin.joints.size(); ++i)
                    matrices.push_back(draw.animation->nodes[size_t(skin.joints[i])].world * skin.inverseBind[i]);
                joints = [_device newBufferWithBytes:matrices.data()
                    length:matrices.size()*sizeof(glm::mat4) options:MTLResourceStorageModeShared];
                if (!joints) { [encoder endEncoding]; return NO; }
                u.counts.z = 1;
            }

            const bool blend = mesh.material.alphaMode == 2;
            [encoder setRenderPipelineState:blend ? _blend : _opaque];
            [encoder setDepthStencilState:blend ? _depthRead : _depthWrite];
            [encoder setFrontFacingWinding:determinant < 0 ? MTLWindingClockwise : MTLWindingCounterClockwise];
            [encoder setCullMode:mesh.material.doubleSided || node.skin >= 0 ? MTLCullModeNone : MTLCullModeBack];
            [encoder setVertexBuffer:mesh.vertices offset:0 atIndex:0];
            [encoder setVertexBytes:&u length:sizeof(u) atIndex:1];
            [encoder setVertexBuffer:mesh.morphs offset:0 atIndex:2];
            [encoder setVertexBuffer:joints offset:0 atIndex:3];
            [encoder setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [encoder setFragmentTexture:mesh.texture atIndex:0];
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:mesh.indexCount indexType:MTLIndexTypeUInt32
                indexBuffer:mesh.indices indexBufferOffset:0];
        }
    }
    [encoder endEncoding];
    return YES;
}

- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size {}

- (void)drawInMTKView:(MTKView *)view {
    if (_startupError) return;
    const auto drawable = view.currentDrawable;
    const auto pass = view.currentRenderPassDescriptor;
    const auto buffer = [_queue commandBuffer];
    if (!drawable || !pass || !buffer || drawable.texture.height == 0) return;
    if (![self encodeScene:pass command:buffer seconds:float(_previewTime)
                    aspect:float(drawable.texture.width) / float(drawable.texture.height)]) return;
    [buffer presentDrawable:drawable];
    [buffer commit];
}

- (NSString *)renderBuffer:(CVPixelBufferRef)pixelBuffer seconds:(double)seconds {
    if (_startupError) return _startupError;
    const size_t width = CVPixelBufferGetWidth(pixelBuffer), height = CVPixelBufferGetHeight(pixelBuffer);
    CVMetalTextureRef backing = nullptr;
    if (CVMetalTextureCacheCreateTextureFromImage(kCFAllocatorDefault, _textureCache, pixelBuffer, nullptr,
        MTLPixelFormatBGRA8Unorm, width, height, 0, &backing) != kCVReturnSuccess)
        return @"Cannot prepare a Metal video frame.";
    id<MTLTexture> texture = CVMetalTextureGetTexture(backing);
    if (!texture) { CFRelease(backing); return @"Cannot access Metal video frame."; }
    if (_exportDepth.width != width || _exportDepth.height != height) {
        auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
            width:width height:height mipmapped:NO];
        desc.storageMode = MTLStorageModePrivate;
        desc.usage = MTLTextureUsageRenderTarget;
        _exportDepth = [_device newTextureWithDescriptor:desc];
    }
    if (!_exportDepth) { CFRelease(backing); return @"Cannot allocate video depth buffer."; }
    const auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = texture;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(.035, .047, .065, 1);
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.depthAttachment.texture = _exportDepth;
    pass.depthAttachment.clearDepth = 1;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    const auto command = [_queue commandBuffer];
    if (!command || ![self encodeScene:pass command:command seconds:float(seconds) aspect:float(width)/float(height)]) {
        CFRelease(backing);
        return @"Could not encode the video frame on Metal.";
    }
    [command commit];
    [command waitUntilCompleted];
    CFRelease(backing);
    return command.status == MTLCommandBufferStatusCompleted ? nil :
        (command.error.localizedDescription ?: @"Metal video rendering failed.");
}

- (void)resetExportTarget {
    _exportDepth = nil;
    if (_textureCache) CVMetalTextureCacheFlush(_textureCache, 0);
}
@end
