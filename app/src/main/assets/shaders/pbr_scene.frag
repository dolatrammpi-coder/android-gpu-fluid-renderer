#version 310 es
/*
 * pbr_scene.frag — Pass 1 PBR Metallic-Roughness + HDRI IBL + Persistent GPU Soil Wetness
 */
precision highp float;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in vec4 vTangent;

uniform sampler2D uAlbedoTex;
uniform sampler2D uNormalTex;
uniform sampler2D uRoughnessTex;
uniform sampler2D uMetallicTex;
uniform sampler2D uAoTex;
uniform sampler2D uHdriTex;
uniform sampler2D uWetnessTex;
uniform sampler2D uWetMudAlbedoTex;

uniform vec4 uBaseColorFactor;
uniform vec4 uMaterialFactors;   // x = metallic, y = roughness, z = normalScale, w = isTerrain (0/1)
uniform vec4 uTerrainBounds;     // x = minX, y = minZ, z = sizeX, w = sizeZ
uniform vec3 uCameraPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;

layout(location = 0) out vec4 outColor;

const float PI = 3.14159265359;

vec2 dirToEquirectUV(vec3 d) {
    vec3 n = normalize(d);
    float u = atan(n.z, n.x) / (2.0 * PI) + 0.5;
    float v = asin(clamp(n.y, -1.0, 1.0)) / PI + 0.5;
    return vec2(u, 1.0 - v);
}

float D_GGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-5);
}

float G_SchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
}

float G_Smith(float NdotV, float NdotL, float roughness) {
    return G_SchlickGGX(NdotV, roughness) * G_SchlickGGX(NdotL, roughness);
}

vec3 F_Schlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

void main() {
    vec3 albedo = pow(texture(uAlbedoTex, vUV).rgb, vec3(2.2)) * uBaseColorFactor.rgb;
    float roughness = clamp(texture(uRoughnessTex, vUV).g * uMaterialFactors.y, 0.04, 1.0);
    float metallic  = clamp(texture(uMetallicTex, vUV).b * uMaterialFactors.x, 0.0, 1.0);
    float ao        = texture(uAoTex, vUV).r;

    // Tangent-space normal mapping
    vec3 N = normalize(vNormal);
    vec3 T = normalize(vTangent.xyz - N * dot(vTangent.xyz, N));
    vec3 B = cross(N, T) * vTangent.w;
    vec3 mapN = texture(uNormalTex, vUV).xyz * 2.0 - 1.0;
    mapN.xy *= uMaterialFactors.z;
    N = normalize(mat3(T, B, N) * mapN);

    // Dynamic persistent soil wetness, mud darkening & shallow puddles on terrain
    if (uMaterialFactors.w > 0.5) {
        vec2 wUV = vec2(
            (vWorldPos.x - uTerrainBounds.x) / max(uTerrainBounds.z, 1e-4),
            (vWorldPos.z - uTerrainBounds.y) / max(uTerrainBounds.w, 1e-4)
        );
        if (all(greaterThanEqual(wUV, vec2(0.0))) && all(lessThanEqual(wUV, vec2(1.0)))) {
            vec4 wetData = texture(uWetnessTex, wUV);
            float wetness = clamp(wetData.r, 0.0, 1.0);
            float puddle  = clamp(wetData.g * 12.0, 0.0, 1.0);
            float ripple  = wetData.b;
            float mud     = clamp(wetData.a, 0.0, 1.0);

            // Blend dry soil into wet muddy soil while preserving fine soil texture detail
            vec3 mudAlbedo = pow(texture(uWetMudAlbedoTex, vUV * 1.15).rgb, vec3(2.2));
            albedo = mix(albedo, mudAlbedo * 0.62, wetness * 0.72 + mud * 0.25);
            // Progressive darkening from moisture absorption (porosity effect)
            albedo *= mix(1.0, 0.42, wetness);
            // Wet soil & puddles become dramatically smoother (specular sheen)
            roughness = mix(roughness, 0.14, wetness * 0.85);
            roughness = mix(roughness, 0.035, puddle);

            // Flatten soil micro-normal where shallow puddle accumulates + add subtle ripple normal
            vec3 puddleN = normalize(vec3(ripple * 0.18, 1.0, -ripple * 0.14));
            N = normalize(mix(N, puddleN, puddle * 0.9));
        }
    }

    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 L = normalize(uSunDir);
    vec3 H = normalize(V + L);

    float NdotV = max(dot(N, V), 1e-4);
    float NdotL = max(dot(N, L), 0.0);
    float NdotH = max(dot(N, H), 0.0);
    float HdotV = max(dot(H, V), 0.0);

    vec3 F0 = mix(vec3(0.04), albedo, metallic);
    float D = D_GGX(NdotH, roughness);
    float G = G_Smith(NdotV, NdotL, roughness);
    vec3  F = F_Schlick(HdotV, F0);

    vec3 spec = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-4);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    vec3 direct = (kD * albedo / PI + spec) * uSunColor * NdotL;

    // Equirectangular HDRI IBL approximation (diffuse + roughness-weighted reflection)
    vec3 R = reflect(-V, N);
    vec3 envDiff = textureLod(uHdriTex, dirToEquirectUV(N), 4.0).rgb;
    vec3 envSpec = textureLod(uHdriTex, dirToEquirectUV(R), roughness * 5.0).rgb;
    vec3 F_ibl = F_Schlick(NdotV, F0);
    vec3 ambient = ((vec3(1.0) - F_ibl) * (1.0 - metallic) * albedo * envDiff * 0.65
                  + F_ibl * envSpec * mix(0.85, 0.2, roughness)) * ao;

    outColor = vec4(direct + ambient, 1.0);
}
