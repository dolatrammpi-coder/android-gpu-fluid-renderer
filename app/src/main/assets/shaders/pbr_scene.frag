#version 310 es
precision highp float;
precision highp int;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in vec2 vUV1;
in vec4 vTangent;
in vec4 vColor;
in vec4 vLightSpacePos;
in float vLocalY;

uniform sampler2D uAlbedoTex;
uniform sampler2D uNormalTex;
uniform sampler2D uMetallicRoughnessTex;
uniform sampler2D uAoTex;
uniform sampler2D uEmissiveTex;
uniform sampler2D uHdriTex;
uniform sampler2D uWetnessTex;
uniform sampler2D uWetMudAlbedoTex;
uniform sampler2D uShadowMap;
uniform int uShadowsEnabled;
uniform vec4 uFogParams; // rgb = fog color, a = density
uniform float uFogStart;
uniform float uFogHeightFalloff;
uniform float uFoliageSss;
uniform int uIsFoliage;
uniform int uIsWater;
uniform float uCanopyDapple;
uniform float uSceneTime;
uniform mat3 uBaseUvTransform;
uniform mat3 uNormalUvTransform;
uniform mat3 uMrUvTransform;
uniform mat3 uAoUvTransform;
uniform mat3 uEmissiveUvTransform;
uniform int uBaseUvSet;
uniform int uNormalUvSet;
uniform int uMrUvSet;
uniform int uAoUvSet;
uniform int uEmissiveUvSet;
uniform int uAlphaMode;
uniform int uUnlit;
uniform int uHasNormals;
uniform int uHasWetMudTexture;
uniform float uAlphaCutoff;
uniform float uOcclusionStrength;
uniform float uEnvironmentMaxLod;
uniform vec4 uBaseColorFactor;
uniform vec3 uEmissiveFactor;
uniform vec4 uMaterialFactors; // metallic, roughness, normal scale, terrain
uniform vec4 uTerrainBounds;  // minX, minZ, sizeX, sizeZ
uniform vec3 uCameraPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
// Cinema Clay-to-Code Reveal uniforms (v1.3.0)
uniform float uClayRevealEnabled;
uniform float uClayProgress;
uniform vec3 uClayColor;
uniform float uClayRoughness;
uniform vec3 uRevealAxis;
uniform vec2 uRevealRange;
uniform vec3 uRevealEdgeColor;
uniform float uRevealEdgeWidth;

layout(location = 0) out vec4 outColor;
const float PI = 3.14159265359;

vec3 srgbToLinear(vec3 color) {
    return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), color));
}
vec2 textureUV(mat3 transform, int set) { return (transform * vec3(set == 1 ? vUV1 : vUV, 1.0)).xy; }
vec3 safeNormalize(vec3 value, vec3 fallback) {
    float lengthSquared = dot(value, value);
    return lengthSquared > 1e-16 ? value * inversesqrt(lengthSquared) : fallback;
}
vec2 dirToEquirectUV(vec3 d) {
    vec3 n = normalize(d);
    return vec2(atan(n.z, n.x) / (2.0 * PI) + 0.5, 0.5 - asin(clamp(n.y, -1.0, 1.0)) / PI);
}
float D_GGX(float nh, float roughness) {
    float a = roughness * roughness, a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-7);
}
float G_SchlickGGX(float nv, float roughness) {
    float r = roughness + 1.0, k = r * r / 8.0;
    return nv / max(nv * (1.0 - k) + k, 1e-6);
}
vec3 fresnel(float cosine, vec3 f0) { return f0 + (1.0 - f0) * pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0); }

float computeCanopyDapple(vec3 worldPos, vec3 sunDir, float timeSec) {
    // Project world position onto a plane perpendicular to sun rays for swaying leaf-dapple light
    vec3 upVec = abs(sunDir.y) > 0.95 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    vec3 rightVec = normalize(cross(upVec, sunDir));
    vec3 fwdVec = cross(sunDir, rightVec);
    vec2 p = vec2(dot(worldPos, rightVec), dot(worldPos, fwdVec));
    vec2 sway = vec2(sin(timeSec * 0.85 + p.y * 0.4), cos(timeSec * 0.70 + p.x * 0.4)) * 0.14;
    vec2 q = p * 1.15 + sway;
    float w1 = sin(q.x * 1.7 + sin(q.y * 1.3)) * cos(q.y * 1.5 - cos(q.x * 1.1));
    float w2 = sin((q.x + q.y) * 2.9 + timeSec * 0.35) * 0.5;
    float pattern = clamp(0.62 + 0.32 * w1 + 0.18 * w2, 0.25, 1.15);
    return pattern;
}

float computeShadow(vec4 lightSpacePos, float nl) {
    vec3 projCoords = lightSpacePos.xyz / max(lightSpacePos.w, 1e-6);
    projCoords = projCoords * 0.5 + 0.5;
    if (projCoords.z > 1.0 || projCoords.z < 0.0 ||
        projCoords.x < 0.0 || projCoords.x > 1.0 ||
        projCoords.y < 0.0 || projCoords.y > 1.0) {
        return 0.0;
    }
    float bias = max(0.0028 * (1.0 - nl), 0.0008);
    vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0));
    float shadow = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float pcfDepth = texture(uShadowMap, projCoords.xy + vec2(x, y) * texelSize).r;
            shadow += (projCoords.z - bias > pcfDepth) ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

void main() {
    vec4 base = texture(uAlbedoTex, textureUV(uBaseUvTransform, uBaseUvSet));
    float alpha = base.a * uBaseColorFactor.a * vColor.a;
    if (uAlphaMode == 1 && alpha < uAlphaCutoff) discard;
    if (uAlphaMode == 2 && alpha <= 0.001) discard;
    if (uAlphaMode != 2) alpha = 1.0;
    vec3 albedo = srgbToLinear(base.rgb) * uBaseColorFactor.rgb * vColor.rgb;
    if (uUnlit != 0) { outColor = vec4(albedo, alpha); return; }
    vec4 mr = texture(uMetallicRoughnessTex, textureUV(uMrUvTransform, uMrUvSet));
    float roughness = clamp(mr.g * uMaterialFactors.y, 0.045, 1.0);
    float metallic = clamp(mr.b * uMaterialFactors.x, 0.0, 1.0);
    float ao = mix(1.0, texture(uAoTex, textureUV(uAoUvTransform, uAoUvSet)).r, uOcclusionStrength);
    vec3 emissive = srgbToLinear(texture(uEmissiveTex, textureUV(uEmissiveUvTransform, uEmissiveUvSet)).rgb) * uEmissiveFactor;

    vec3 geometric = safeNormalize(cross(dFdx(vWorldPos), dFdy(vWorldPos)), vec3(0.0, 1.0, 0.0));
    vec3 N = uHasNormals != 0 ? safeNormalize(vNormal, geometric) : (gl_FrontFacing ? geometric : -geometric);
    if (!gl_FrontFacing) N = -N;
    // Derivatives use the normal texture's own UV set and transform. This also
    // handles KHR_texture_transform rotations, missing tangents and skinning.
    vec2 normalUV = textureUV(uNormalUvTransform, uNormalUvSet);
    vec2 uvDx = dFdx(normalUV), uvDy = dFdy(normalUV);
    float uvDet = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
    vec3 T, B;
    if (abs(uvDet) > 1e-10) {
        vec3 dpDx = dFdx(vWorldPos), dpDy = dFdy(vWorldPos);
        T = (dpDx * uvDy.y - dpDy * uvDx.y) / uvDet;
        B = (dpDy * uvDx.x - dpDx * uvDy.x) / uvDet;
        T = safeNormalize(T - N * dot(T, N), vec3(1.0, 0.0, 0.0));
        B = safeNormalize(cross(N, T), vec3(0.0, 0.0, 1.0)) * (dot(cross(N, T), B) < 0.0 ? -1.0 : 1.0);
    } else {
        vec3 fallbackT = abs(N.y) < 0.95 ? cross(vec3(0.0, 1.0, 0.0), N) : cross(vec3(1.0, 0.0, 0.0), N);
        T = safeNormalize(vTangent.xyz - N * dot(vTangent.xyz, N), normalize(fallbackT));
        B = cross(N, T) * vTangent.w;
    }
    vec3 mappedNormal = texture(uNormalTex, normalUV).xyz * 2.0 - 1.0;
    mappedNormal.xy *= uMaterialFactors.z;
    N = safeNormalize(mat3(T, B, N) * mappedNormal, N);

    // Native Clay-to-Code Reveal: smooth global blend or world-space scanline sweep
    float revealMask = 1.0;
    vec3 revealGlow = vec3(0.0);
    if (uClayRevealEnabled > 0.5) {
        float progress = clamp(uClayProgress, 0.0, 1.0);
        if (uRevealRange.y > uRevealRange.x) {
            float axisPos = dot(vWorldPos, safeNormalize(uRevealAxis, vec3(1.0, 0.0, 0.0)));
            float edgeW = max(uRevealEdgeWidth, 0.005);
            float front = mix(uRevealRange.x - edgeW, uRevealRange.y + edgeW, progress);
            revealMask = 1.0 - smoothstep(front - edgeW, front + edgeW, axisPos);
            float sweepActive = step(0.001, progress) * step(progress, 0.999);
            float glowBand = exp(-pow((axisPos - front) / max(edgeW * 0.42, 0.002), 2.0)) * sweepActive;
            revealGlow = uRevealEdgeColor * glowBand * 2.4;
        } else {
            revealMask = progress;
        }
        vec3 clayLinear = srgbToLinear(uClayColor);
        albedo = mix(clayLinear, albedo, revealMask);
        roughness = mix(clamp(uClayRoughness, 0.045, 1.0), roughness, revealMask);
        metallic = mix(0.0, metallic, revealMask);
        emissive = emissive * revealMask + revealGlow;
    }

    float waterFilm = 0.0, filmDepth = 0.0;
    vec3 filmNormal = vec3(0.0, 1.0, 0.0);
    if (uMaterialFactors.w > 0.5) {
        vec2 wetUV = (vWorldPos.xz - uTerrainBounds.xy) / max(uTerrainBounds.zw, vec2(1e-4));
        if (all(greaterThanEqual(wetUV, vec2(0.0))) && all(lessThanEqual(wetUV, vec2(1.0)))) {
            vec4 wet = texture(uWetnessTex, wetUV);
            float wetness = clamp(wet.r, 0.0, 1.0), mud = clamp(wet.a, 0.0, 1.0);
            // V7's green channel is film depth in metres, not an opacity mask.
            filmDepth = max(wet.g, 0.0);
            waterFilm = smoothstep(0.0007, 0.012, filmDepth);
            vec3 mudAlbedo = uHasWetMudTexture != 0 ? srgbToLinear(texture(uWetMudAlbedoTex, vUV * 1.15).rgb) : albedo;
            albedo = mix(albedo, mudAlbedo * 0.62, clamp(wetness * 0.62 + mud * 0.19, 0.0, 0.82));
            albedo *= mix(1.0, 0.58, wetness);
            roughness = mix(roughness, 0.14, wetness * 0.85);
            roughness = mix(roughness, 0.24, waterFilm);
            vec2 d = 1.0 / vec2(textureSize(uWetnessTex, 0));
            float bx = texture(uWetnessTex, wetUV + vec2(d.x, 0.0)).b - texture(uWetnessTex, wetUV - vec2(d.x, 0.0)).b;
            float bz = texture(uWetnessTex, wetUV + vec2(0.0, d.y)).b - texture(uWetnessTex, wetUV - vec2(0.0, d.y)).b;
            filmNormal = normalize(vec3(-0.085 * bx, 1.0, -0.085 * bz));
            N = normalize(mix(N, filmNormal, waterFilm * 0.65));
        }
    }
    // Stylized diorama foliage shading: warm sunlit crown tops + rich cool-purple shadow undersides
    float crownTopMask = 0.5;
    if (uIsFoliage != 0) {
        float v1 = sin(vWorldPos.x * 0.45 + vWorldPos.z * 0.38) * cos(vWorldPos.z * 0.52 - vWorldPos.x * 0.31);
        float v2 = sin((vWorldPos.x - vWorldPos.z) * 2.1 + vWorldPos.y * 1.8);
        float patchVar = clamp(0.5 + 0.30 * v1 + 0.20 * v2, 0.0, 1.0);
        // Crown height + upward normal mask creates sculpted 3D volume instead of flat leaf cards
        float hGrad = smoothstep(0.15, 2.2, max(vLocalY, 0.0));
        float nUp = clamp(N.y * 0.5 + 0.5, 0.0, 1.0);
        crownTopMask = clamp(hGrad * 0.55 + nUp * 0.45, 0.0, 1.0);
        vec3 coolShade = vec3(0.84, 0.85, 0.96);
        vec3 warmCrown = vec3(1.22, 1.12, 0.92);
        albedo *= mix(coolShade, warmCrown, clamp(crownTopMask * 0.72 + patchVar * 0.28, 0.0, 1.0));
        float heightAo = mix(0.72, 1.08, hGrad);
        float crownAo = mix(0.80, 1.08, nUp);
        ao *= clamp(heightAo * crownAo, 0.64, 1.0);
        roughness = clamp(max(roughness, 0.72), 0.045, 1.0);
    } else if (uMaterialFactors.w > 0.5) {
        // Subtle organic moss/soil micro-variation on terrain ground
        float g1 = sin(vWorldPos.x * 1.3 + cos(vWorldPos.z * 1.1)) * cos(vWorldPos.z * 1.5);
        float g2 = sin((vWorldPos.x + vWorldPos.z) * 3.7);
        albedo *= mix(vec3(0.88, 0.90, 0.84), vec3(1.08, 1.04, 0.92), clamp(0.5 + 0.35 * g1 + 0.15 * g2, 0.0, 1.0));
    }

    vec3 V = safeNormalize(uCameraPos - vWorldPos, N);
    vec3 L = safeNormalize(uSunDir, vec3(0.0, 1.0, 0.0));
    vec3 H = safeNormalize(V + L, N);
    float nv = max(dot(N, V), 1e-4), nl = max(dot(N, L), 0.0);
    float nh = max(dot(N, H), 0.0), hv = max(dot(H, V), 0.0);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 F = fresnel(hv, f0);
    float D = D_GGX(nh, roughness);
    float G = G_SchlickGGX(nv, roughness) * G_SchlickGGX(nl, roughness);
    vec3 specular = D * G * F / max(4.0 * nv * nl, 1e-4);
    float shadow = uShadowsEnabled != 0 ? computeShadow(vLightSpacePos, nl) : 0.0;
    float dapple = uCanopyDapple > 0.001 ? mix(1.0, computeCanopyDapple(vWorldPos, L, uSceneTime), clamp(uCanopyDapple, 0.0, 1.0)) : 1.0;
    // Stylized wrap lighting for foliage so canopies read as soft 3D puffs instead of harsh flat planes
    float foliageWrapNl = (uIsFoliage != 0) ? clamp((dot(N, L) + 0.42) / 1.42, 0.0, 1.0) : nl;
    float shadowStrength = (uIsFoliage != 0) ? 0.46 : 0.70;
    vec3 direct = ((1.0 - F) * (1.0 - metallic) * albedo / PI * foliageWrapNl + specular * nl) * uSunColor * (1.0 - shadow * shadowStrength) * dapple;
    vec3 envDiffuse = textureLod(uHdriTex, dirToEquirectUV(N), uEnvironmentMaxLod).rgb;
    vec3 envSpecular = textureLod(uHdriTex, dirToEquirectUV(reflect(-V, N)), roughness * uEnvironmentMaxLod).rgb;
    vec3 envF = fresnel(nv, f0);
    // Stylized hemisphere bounce: cool violet-blue shadow underside + warm sunlit sky fill
    float hemi = clamp(N.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 hemiLight = (uIsFoliage != 0)
        ? mix(vec3(0.28, 0.30, 0.56), vec3(0.56, 0.62, 0.80), hemi)
        : mix(vec3(0.30, 0.28, 0.32), vec3(0.42, 0.56, 0.82), hemi);
    float ambScale = (uIsFoliage != 0) ? 0.56 : 0.46;
    vec3 ambient = ((1.0 - envF) * (1.0 - metallic) * albedo * (envDiffuse * ambScale + hemiLight * ((uIsFoliage != 0) ? 0.46 : 0.22)) +
                    envF * envSpecular * mix(0.85, 0.2, roughness)) * ao;
    vec3 foliageSss = vec3(0.0);
    if (uIsFoliage != 0 && uFoliageSss > 0.001) {
        float backLight = pow(clamp(dot(V, -L), 0.0, 1.0), 2.4);
        float wrapLight = clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0);
        float rimGlow = pow(clamp(1.0 - nv, 0.0, 1.0), 2.6) * crownTopMask;
        // Preserve vibrant autumn orange/gold/red hues while adding warm golden sunlit rim
        vec3 sssTint = albedo * vec3(1.26, 1.10, 0.76);
        foliageSss = sssTint * uSunColor * (backLight * 0.55 + wrapLight * 0.26 + rimGlow * 0.28) * (0.35 + 0.65 * crownTopMask) * uFoliageSss * (1.0 - shadow * 0.35);
    }
    vec3 result = direct + ambient + foliageSss + emissive;
    // Animated stylized turquoise-cobalt river shader (organic non-grid ripples + crisp sun glints)
    if (uIsWater != 0) {
        float t = uSceneTime;
        vec2 wp = vWorldPos.xz;
        // Domain-warped non-orthogonal wave directions (eliminates any checkerboard/dot grid)
        vec2 d1 = vec2( 0.96,  0.28);
        vec2 d2 = vec2(-0.42,  0.91);
        vec2 d3 = vec2( 0.74, -0.67);
        vec2 d4 = vec2(-0.88, -0.47);
        vec2 d5 = vec2( 0.21,  0.98);
        float warp = sin(dot(wp, vec2(0.19, 0.13)) - t * 0.45) * 1.6
                   + cos(dot(wp, vec2(-0.14, 0.23)) + t * 0.35) * 1.2;
        float p1 = dot(wp, d1) * 0.85 + warp * 0.40 - t * 1.10;
        float p2 = dot(wp, d2) * 1.43 - warp * 0.32 - t * 1.55;
        float p3 = dot(wp, d3) * 2.37 + warp * 0.25 + t * 1.95;
        float p4 = dot(wp, d4) * 3.81 - warp * 0.18 - t * 2.45;
        float p5 = dot(wp, d5) * 5.65 + warp * 0.12 - t * 3.10;
        // Analytical wave slope for crisp natural normals
        vec2 slope = d1 * cos(p1) * 0.032
                   + d2 * cos(p2) * 0.026
                   + d3 * cos(p3) * 0.020
                   + d4 * cos(p4) * 0.015
                   + d5 * cos(p5) * 0.010;
        vec3 waterN = normalize(vec3(-slope.x, 1.0, -slope.y));
        float wNv = max(dot(waterN, V), 0.02);
        float wNl = max(dot(waterN, L), 0.0);
        vec3 wH = safeNormalize(V + L, waterN);
        float wNh = max(dot(waterN, wH), 0.0);
        // Smooth organic turquoise-to-cobalt river depth gradient
        float depthNoise = 0.5 + 0.30 * sin(wp.x * 0.14 + warp * 0.35) + 0.20 * cos(wp.y * 0.09 - wp.x * 0.11);
        float band = clamp(depthNoise + (sin(p1) * 0.06 + sin(p2) * 0.04), 0.0, 1.0);
        vec3 shallowTurquoise = srgbToLinear(vec3(0.05, 0.72, 0.78));
        vec3 deepCobalt       = srgbToLinear(vec3(0.04, 0.30, 0.62));
        vec3 waterBase = mix(deepCobalt, shallowTurquoise, band);
        // Vivid royal-blue bridge shadow (matches Segment Zero aerial river shadow)
        vec3 shadowTint = mix(vec3(0.20, 0.44, 0.84), vec3(1.0), 1.0 - shadow * 0.74);
        vec3 skyRefl = textureLod(uHdriTex, dirToEquirectUV(reflect(-V, waterN)), min(1.0, uEnvironmentMaxLod)).rgb;
        float wFresnel = 0.04 + 0.48 * pow(1.0 - wNv, 4.0);
        // Delicate horizontal sunlit water streaks (fine anisotropic ripples, zero oval blobs)
        float streak1 = sin(wp.x * 0.95 + sin(wp.y * 2.6 - t * 1.4) * 1.8 - t * 0.8);
        float streak2 = sin(wp.y * 4.8 + wp.x * 0.55 - t * 2.3 + sin(wp.x * 1.7 + t * 0.7));
        float streak3 = sin(wp.y * 8.4 - wp.x * 0.85 + t * 2.9);
        float fineGlint = smoothstep(0.86, 0.99, (streak1 * 0.5 + 0.5) * (streak2 * 0.5 + 0.5) * (0.65 + 0.35 * streak3));
        vec3 sunSparkle = uSunColor * (pow(wNh, 220.0) * 2.1 + pow(wNh, 56.0) * 0.16) * (1.0 - shadow * 0.88)
                        + vec3(0.92, 0.98, 1.0) * fineGlint * 0.65 * (1.0 - shadow * 0.72);
        result = mix(waterBase * (0.52 + 0.68 * wNl) * shadowTint, skyRefl * 0.75, clamp(wFresnel, 0.0, 0.48))
               + sunSparkle;
    }
    if (waterFilm > 0.0) {
        float filmNv = max(dot(filmNormal, V), 0.0), filmNl = max(dot(filmNormal, L), 0.0);
        float filmFresnel = 0.02037 + 0.97963 * pow(1.0 - filmNv, 5.0);
        vec3 reflected = textureLod(uHdriTex, dirToEquirectUV(reflect(-V, filmNormal)), min(0.6, uEnvironmentMaxLod)).rgb;
        float filmNh = max(dot(filmNormal, H), 0.0);
        vec3 sun = min(uSunColor, vec3(3.0)) * filmNl * 0.42 * pow(filmNh, 92.0);
        vec3 through = result * exp(-vec3(1.4, 2.1, 3.2) * filmDepth / max(filmNv, 0.38));
        vec3 film = mix(through, reflected, min(filmFresnel, 0.80)) + sun;
        result = mix(result, film, waterFilm * 0.94);
    }
    if (uFogParams.a > 0.0001) {
        vec3 toFrag = vWorldPos - uCameraPos;
        float dist = length(toFrag);
        vec3 viewDir = toFrag / max(dist, 1e-4);
        float heightAtten = exp(-max(vWorldPos.y, 0.0) * max(uFogHeightFalloff, 0.0));
        float fogDist = max(dist - max(uFogStart, 0.0), 0.0);
        float fogAmount = clamp((1.0 - exp(-fogDist * uFogParams.a)) * mix(0.45, 1.0, heightAtten), 0.0, 0.82);
        float sunScatter = pow(max(dot(viewDir, L), 0.0), 6.0);
        vec3 sunTint = clamp(uSunColor * 0.35, vec3(0.0), vec3(1.2));
        vec3 fogCol = mix(srgbToLinear(uFogParams.rgb), sunTint, clamp(sunScatter * 0.55, 0.0, 0.65));
        result = mix(result, fogCol, fogAmount);
    }
    outColor = vec4(result, alpha);
}
