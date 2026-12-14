#version 310 es
/*
 * water_surface.frag — Passes 5, 6 & 7: Surface Normal Reconstruction, Physically-Based Optical Water
 * Shading (IOR 1.333, Fresnel, HDRI Reflection, Depth-Safe Refraction, Beer-Lambert Attenuation,
 * GGX Sun Specular, Physically-Triggered Impact Aeration) & Scene Composite.
 * Base SSFR architecture ported from minnakan/PositionBasedFluids (MIT License) & xuxmin/pbf (MIT License),
 * extended with foreground-safe depth refraction, HDRI reflections, and turbulent aeration.
 */
precision highp float;

in vec2 vUV;
layout(location = 0) out vec4 outColor;

uniform sampler2D uFluidDepthTex;     // smoothed linear view-space depth (r), foam (g)
uniform sampler2D uThicknessTex;      // accumulated fluid thickness (r), foam*thickness (g)
uniform sampler2D uSceneColorTex;     // Pass 1 opaque PBR scene color
uniform sampler2D uSceneDepthTex;     // Pass 1 opaque hardware depth [0..1]
uniform sampler2D uHdriTex;           // equirectangular outdoor farmland HDRI

uniform mat4 uProjection;
uniform mat4 uInvProjection;
uniform mat4 uInvView;
uniform vec2 uScreenSize;
uniform vec3 uSunDirView;
uniform vec3 uSunColor;
uniform float uTime;

// Water optical parameters (from water_material.json)
uniform vec3  uAbsorptionCoeff;       // Beer-Lambert RGB absorption (clear irrigation water)
uniform float uIOR;                   // 1.333
uniform float uRefractionScale;
uniform float uSpecularStrength;
uniform float uFoamThreshold;

const float DEPTH_FAR = 1.0e4;
const float PI = 3.14159265359;

vec3 reconstructViewPos(vec2 uv, float linearDepth) {
    vec2 ndc = uv * 2.0 - 1.0;
    return vec3(ndc.x / uProjection[0][0] * linearDepth,
                ndc.y / uProjection[1][1] * linearDepth,
                -linearDepth);
}

float linearizeSceneDepth(float d) {
    float zNdc = d * 2.0 - 1.0;
    vec4 v = uInvProjection * vec4(0.0, 0.0, zNdc, 1.0);
    return -v.z / v.w;
}

vec2 dirToEquirectUV(vec3 d) {
    vec3 n = normalize(d);
    float u = atan(n.z, n.x) / (2.0 * PI) + 0.5;
    float v = asin(clamp(n.y, -1.0, 1.0)) / PI + 0.5;
    return vec2(u, 1.0 - v);
}

void main() {
    vec3 bgScene = texture(uSceneColorTex, vUV).rgb;
    vec2 fluidDF = texture(uFluidDepthTex, vUV).rg;
    float depth = fluidDF.r;

    // Outside fluid silhouette: pass through Pass 1 opaque scene unmodified
    if (depth <= 0.0 || depth >= DEPTH_FAR) {
        outColor = vec4(bgScene, 1.0);
        return;
    }

    // Filtering may expand a silhouette across an opaque edge; recheck depth after filtering.
    if (depth >= linearizeSceneDepth(texture(uSceneDepthTex, vUV).r)) {
        outColor = vec4(bgScene, 1.0);
        return;
    }

    // Pass 5: Reconstruct 3D view-space position & edge-preserving surface normal
    vec3 P = reconstructViewPos(vUV, depth);
    vec2 px = 1.0 / vec2(textureSize(uFluidDepthTex, 0));

    float dR = texture(uFluidDepthTex, vUV + vec2(px.x, 0.0)).r;
    float dL = texture(uFluidDepthTex, vUV - vec2(px.x, 0.0)).r;
    float dU = texture(uFluidDepthTex, vUV + vec2(0.0, px.y)).r;
    float dD = texture(uFluidDepthTex, vUV - vec2(0.0, px.y)).r;

    vec3 dxR = (dR > 0.0 && dR < DEPTH_FAR) ? (reconstructViewPos(vUV + vec2(px.x, 0.0), dR) - P) : vec3(1e3);
    vec3 dxL = (dL > 0.0 && dL < DEPTH_FAR) ? (P - reconstructViewPos(vUV - vec2(px.x, 0.0), dL)) : vec3(1e3);
    vec3 dx  = (abs(dxR.z) < abs(dxL.z)) ? dxR : dxL;

    vec3 dyU = (dU > 0.0 && dU < DEPTH_FAR) ? (reconstructViewPos(vUV + vec2(0.0, px.y), dU) - P) : vec3(1e3);
    vec3 dyD = (dD > 0.0 && dD < DEPTH_FAR) ? (P - reconstructViewPos(vUV - vec2(0.0, px.y), dD)) : vec3(1e3);
    vec3 dy  = (abs(dyU.z) < abs(dyD.z)) ? dyU : dyD;

    vec3 crossed = cross(dx, dy);
    vec3 N = dot(crossed, crossed) > 1e-10 ? normalize(crossed) : vec3(0.0, 0.0, 1.0);
    if (N.z < 0.0) N = -N;

    // Subtle high-frequency surface normal micro-ripples for natural turbulent stream look
    vec3 worldP = (uInvView * vec4(P, 1.0)).xyz;
    float micro1 = sin(worldP.x * 55.0 + worldP.y * 42.0 - uTime * 18.0);
    float micro2 = cos(worldP.z * 61.0 - worldP.y * 37.0 + uTime * 14.0);
    N = normalize(N + vec3(micro1, micro2, 0.0) * 0.035);

    vec3 V = normalize(-P);
    vec3 L = normalize(uSunDirView);
    vec3 H = normalize(L + V);

    vec2 thickFoam = texture(uThicknessTex, vUV).rg;
    float thickness = max(thickFoam.r, 0.005);

    // Pass 6: Depth-safe Screen-Space Refraction (prevents refracting foreground objects like pipe)
    vec3 refractDir = refract(-V, N, 1.0 / uIOR);
    vec2 refractUV = clamp(vUV + refractDir.xy * min(thickness, 0.45) * uRefractionScale, vec2(0.002), vec2(0.998));
    float refractSceneDepth = linearizeSceneDepth(texture(uSceneDepthTex, refractUV).r);
    // If refracted sample hits an object IN FRONT of the water, fall back to unrefracted vUV
    vec3 sceneRefracted = (refractSceneDepth >= depth - 0.02)
                        ? texture(uSceneColorTex, refractUV).rgb
                        : bgScene;

    // Beer-Lambert thickness-dependent light attenuation (clear transparent water!)
    vec3 transmittance = exp(-uAbsorptionCoeff * thickness);
    vec3 deepTint = vec3(0.16, 0.24, 0.22); // subtle natural mineral tint only in thick core
    vec3 transmitted = sceneRefracted * transmittance + deepTint * (vec3(1.0) - transmittance) * 0.18;

    // HDRI Environment Reflection + Schlick Fresnel (F0 = ((1-1.333)/(1+1.333))^2 = 0.0204)
    float f0 = pow((1.0 - uIOR) / (1.0 + uIOR), 2.0);
    float NdotV = max(dot(N, V), 0.0);
    float fresnel = f0 + (1.0 - f0) * pow(1.0 - NdotV, 5.0);

    vec3 worldR = normalize(mat3(uInvView) * reflect(-V, N));
    vec3 envReflect = textureLod(uHdriTex, dirToEquirectUV(worldR), 0.5).rgb;

    // Physically plausible GGX-like sharp sunlight specular highlight
    float NdotH = max(dot(N, H), 0.0);
    float specSharp = pow(NdotH, 320.0) * uSpecularStrength;
    float specBroad = pow(NdotH, 48.0) * (uSpecularStrength * 0.18);
    vec3 sunSpec = uSunColor * (specSharp + specBroad);

    // Subtle internal scattering when backlit by sun
    float backScatter = pow(clamp(dot(V, -L + N * 0.35), 0.0, 1.0), 4.0) * clamp(thickness * 1.8, 0.0, 0.45);
    vec3 scatterCol = uSunColor * vec3(0.45, 0.58, 0.52) * backScatter * 0.25;

    vec3 waterCol = mix(transmitted, envReflect, fresnel) + sunSpec + scatterCol;

    // Physically-triggered white aeration ONLY at turbulent impact zones (never plastic/opaque stream)
    float localFoam = clamp(fluidDF.g + (thickFoam.g / max(thickness, 0.01)) * 0.4, 0.0, 1.0);
    float aeration = smoothstep(uFoamThreshold, 1.0, localFoam) * 0.65;
    vec3 foamCol = vec3(0.86, 0.90, 0.92) * (0.45 + 0.55 * max(dot(N, L), 0.0));
    waterCol = mix(waterCol, foamCol, aeration);

    // Smooth edge feathering so thin silhouette edges blend seamlessly with background
    float edgeAlpha = smoothstep(0.002, 0.028, thickness);
    outColor = vec4(mix(bgScene, waterCol, edgeAlpha), 1.0);
}
