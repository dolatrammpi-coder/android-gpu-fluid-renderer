#include <metal_stdlib>
using namespace metal;

struct Vertex {
    float4 position, normal, color, uv;
    uint4 joints;
    float4 weights;
};

struct MorphDelta { float4 position, normal; };

struct Uniforms {
    float4x4 viewProjection, model, normalMatrix;
    float4 color, emissionRoughness, sunMetallic, eyeExposure, flags;
    uint4 counts;
    float4 morphWeights[2];
};

struct Varyings {
    float4 position [[position]];
    float3 world, normal;
    float4 color;
    float2 uv;
};

vertex Varyings prismVertex(uint id [[vertex_id]], device const Vertex* vertices [[buffer(0)]],
    constant Uniforms& u [[buffer(1)]], device const MorphDelta* morph [[buffer(2)]],
    device const float4x4* joints [[buffer(3)]]) {
    const Vertex v = vertices[id];
    float4 position = v.position, normal = v.normal;
    for (uint i = 0; i < u.counts.y; ++i) {
        const MorphDelta delta = morph[i * u.counts.x + id];
        const float weight = u.morphWeights[i/4][i%4];
        position += delta.position * weight;
        normal += delta.normal * weight;
    }
    float4 world;
    float3 n;
    if (u.counts.z) {
        float4x4 skin = joints[v.joints.x] * v.weights.x + joints[v.joints.y] * v.weights.y +
            joints[v.joints.z] * v.weights.z + joints[v.joints.w] * v.weights.w;
        world = skin * position;
        n = (skin * normal).xyz;
    } else {
        world = u.model * position;
        n = (u.normalMatrix * normal).xyz;
    }
    return {u.viewProjection * world, world.xyz, n, v.color, v.uv.xy};
}

float3 unit(float3 v) { return v * rsqrt(max(dot(v, v), 1e-12f)); }

fragment float4 prismFragment(Varyings in [[stage_in]], bool front [[front_facing]],
    constant Uniforms& u [[buffer(1)]], texture2d<float> tex [[texture(0)]]) {
    constexpr sampler filter(address::repeat, min_filter::linear, mag_filter::linear);
    const float4 base = max(float4(0), tex.sample(filter, in.uv) * in.color * u.color);
    if (u.flags.x == 1 && base.a < u.flags.y) discard_fragment();
    float3 linear = base.rgb;
    if (u.flags.z < .5f) {
        const float3 n = unit(front ? in.normal : -in.normal);
        const float3 l = unit(u.sunMetallic.xyz);
        const float3 view = unit(u.eyeExposure.xyz - in.world);
        const float rough = clamp(u.emissionRoughness.w, .06f, 1.f);
        const float metal = saturate(u.sunMetallic.w);
        const float direct = saturate(dot(n, l)) * min(u.flags.w, 6.f) * .25f;
        const float highlight = pow(saturate(dot(n, unit(l + view))), mix(96.f, 8.f, rough)) * direct;
        linear = (base.rgb * (.34f + direct * (1.f - .5f * metal)) +
            mix(float3(.04f), base.rgb, metal) * highlight + u.emissionRoughness.rgb) * u.eyeExposure.w;
    }
    linear = clamp(linear, 0.f, 1.f);
    const float3 rgb = select(1.055f * pow(linear, float3(1.f/2.4f)) - .055f,
                              12.92f * linear, linear <= .0031308f);
    return float4(rgb, u.flags.x == 2 ? saturate(base.a) : 1.f);
}
