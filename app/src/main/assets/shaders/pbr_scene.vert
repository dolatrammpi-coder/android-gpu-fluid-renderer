#version 310 es
precision highp float;
precision highp int;

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTexCoord;
layout(location = 3) in vec4 aTangent;
layout(location = 4) in vec4 aColor;
layout(location = 5) in vec2 aTexCoord1;

struct MorphDelta { vec4 position; vec4 normal; vec4 tangent; };
struct Influence { uvec4 joints; vec4 weights; };
layout(std430, binding = 4) readonly buffer MorphTargets { MorphDelta morphTargets[]; };
layout(std430, binding = 5) readonly buffer MorphWeights { float morphWeights[]; };
layout(std430, binding = 6) readonly buffer JointMatrices { mat4 jointMatrices[]; };
layout(std430, binding = 7) readonly buffer SkinInfluences { Influence influences[]; };
uniform int uVertexCount;
uniform int uMorphCount;
uniform int uInfluenceSets;
uniform float uHandedness;
uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat3 uNormalMatrix;
uniform mat4 uLightSpaceMatrix;
uniform vec4 uWindParams; // xyz = wind dir, w = strength
uniform float uWindTime;
uniform int uDisplaceWater, uFitShoreline;
uniform highp sampler2D uWetMudAlbedoTex, uWetnessTex;
uniform vec4 uWaveBounds, uShorelineBounds, uWaterWaveParams;
uniform vec2 uWaterWaveDirection, uWaterCurrentVelocity;
uniform float uSceneTime;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
out vec2 vUV1;
out vec4 vTangent;
out vec4 vColor;
out vec4 vLightSpacePos;
out float vLocalY;

vec3 safeNormalize(vec3 value, vec3 fallback) {
    float lengthSquared = dot(value, value);
    return lengthSquared > 1e-16 ? value * inversesqrt(lengthSquared) : fallback;
}
void main() {
    vec3 position = aPosition;
    vec3 normal = aNormal;
    vec3 tangent = aTangent.xyz;
    for (int target = 0; target < uMorphCount; ++target) {
        float weight = morphWeights[target];
        if (abs(weight) < 1e-8) continue;
        MorphDelta delta = morphTargets[target * uVertexCount + gl_VertexID];
        position += weight * delta.position.xyz;
        normal += weight * delta.normal.xyz;
        tangent += weight * delta.tangent.xyz;
    }
    float skinHandedness = 1.0;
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
            mat3 linearSkin = mat3(skin);
            float det = determinant(linearSkin);
            normal = abs(det) > 1e-12 ? transpose(inverse(linearSkin)) * normal : normal;
            tangent = linearSkin * tangent;
            skinHandedness = det < 0.0 ? -1.0 : 1.0;
        }
    }
    vec4 worldPosition = uModel * vec4(position, 1.0);
    if (uWindParams.w > 0.0001) {
        float heightMask = clamp(aPosition.y, 0.0, 2.5);
        float phase = worldPosition.x * 1.4 + worldPosition.z * 1.1 + uWindTime;
        float gust = sin(phase) + 0.45 * sin(phase * 2.3 + 1.1);
        worldPosition.xyz += uWindParams.xyz * (gust * uWindParams.w * heightMask);
    }
    if(uDisplaceWater!=0) {
        vec2 point=worldPosition.xz;
        float height=0.0;
        if(uWaveBounds.z>0.0)
            height=textureLod(uWetMudAlbedoTex,(point-uWaveBounds.xy)/uWaveBounds.zw,0.0).r;
        vec2 d=normalize(uWaterWaveDirection);
        vec2 e=vec2(.6*d.x-.8*d.y,.8*d.x+.6*d.y);
        float k=6.2831853/uWaterWaveParams.y;
        vec2 parcel=point-uWaterCurrentVelocity*uSceneTime;
        float a=sqrt(9.81*k)*uWaterWaveParams.z;
        float b=sqrt(9.81*k*1.7)*uWaterWaveParams.z;
        height+=uWaterWaveParams.x*(sin(dot(parcel,d)*k-a*uSceneTime)
            +.35*sin(dot(parcel,e)*k*1.7-b*uSceneTime+.7));
        float coverage=1.0;
        if(uFitShoreline!=0) {
            float depth=textureLod(uWetnessTex,(point-uShorelineBounds.xy)/uShorelineBounds.zw,0.0).r;
            coverage=smoothstep(.015,.20,depth);
        }
        worldPosition.y+=height*coverage;
    }
    vWorldPos = worldPosition.xyz;
    vNormal = safeNormalize(uNormalMatrix * normal, vec3(0.0, 1.0, 0.0));
    vTangent = vec4(safeNormalize(mat3(uModel) * tangent, vec3(1.0, 0.0, 0.0)), aTangent.w * uHandedness * skinHandedness);
    vUV = aTexCoord;
    vUV1 = aTexCoord1;
    vColor = aColor;
    vLocalY = aPosition.y;
    vLightSpacePos = uLightSpaceMatrix * worldPosition;
    gl_Position = uProjection * uView * worldPosition;
}
