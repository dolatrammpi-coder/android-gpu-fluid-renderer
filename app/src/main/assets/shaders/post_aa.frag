#version 310 es
/*
 * post_aa.frag — Pass 9 FXAA + Bokeh Depth of Field + Selective HDR Bloom +
 * Temporal Stabilization + Vignette + ACES Filmic Tone Mapping (v1.3.0)
 * Prepares crisp, cinema-grade linear->sRGB frames for Pass 10 MediaCodec H.264 encoder.
 */
precision highp float;

in vec2 vUV;
layout(location = 0) out vec4 outColor;

uniform sampler2D uCurrentFrameTex;
uniform sampler2D uPrevFrameTex;
uniform sampler2D uSceneDepthTex;
uniform vec2 uInvScreenSize;
uniform float uTemporalWeight;
uniform float uExposure;

// Cinema post-processing uniforms (v1.3.0; all safely off at 0.0)
uniform mat4 uInvProjection;
uniform float uDofFocusDistance;
uniform float uDofAperture;
uniform float uDofMaxBlurPx;
uniform float uBloomThreshold;
uniform float uBloomIntensity;
uniform float uBloomRadius;
uniform float uVignetteStrength;
uniform vec3 uSunScreenPos; // xy = sun UV, z = visibility weight
uniform vec3 uSunTint;
uniform float uGodRaysIntensity;
uniform float uColorGradeWarmth;

const float GOLDEN_ANGLE = 2.39996323;

float luma(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

vec3 acesFilm(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

float linearDepthAt(vec2 uv) {
    float z = texture(uSceneDepthTex, clamp(uv, vec2(0.001), vec2(0.999))).r;
    if (z >= 0.99999) return 500.0;
    vec4 clip = vec4(uv * 2.0 - 1.0, z * 2.0 - 1.0, 1.0);
    vec4 viewPos = uInvProjection * clip;
    return abs(viewPos.z / max(abs(viewPos.w), 1e-5));
}

float computeCoC(float depth) {
    float focus = max(uDofFocusDistance, 0.1);
    float diff = abs(depth - focus) / max(depth, 0.1);
    return clamp(diff * uDofAperture * 100.0, 0.0, max(uDofMaxBlurPx, 0.0));
}

vec3 sampleBloomPrefilter(vec2 uv) {
    vec3 c = texture(uCurrentFrameTex, clamp(uv, vec2(0.001), vec2(0.999))).rgb;
    float br = max(c.r, max(c.g, c.b));
    float knee = uBloomThreshold * 0.35 + 1e-4;
    float soft = clamp(br - uBloomThreshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 1e-5);
    float contrib = max(soft, br - uBloomThreshold) / max(br, 1e-4);
    return c * max(contrib, 0.0);
}

void main() {
    vec3 rgbM  = texture(uCurrentFrameTex, vUV).rgb;
    vec3 rgbNW = texture(uCurrentFrameTex, vUV + vec2(-1.0, -1.0) * uInvScreenSize).rgb;
    vec3 rgbNE = texture(uCurrentFrameTex, vUV + vec2( 1.0, -1.0) * uInvScreenSize).rgb;
    vec3 rgbSW = texture(uCurrentFrameTex, vUV + vec2(-1.0,  1.0) * uInvScreenSize).rgb;
    vec3 rgbSE = texture(uCurrentFrameTex, vUV + vec2( 1.0,  1.0) * uInvScreenSize).rgb;

    float lM  = luma(rgbM);
    float lNW = luma(rgbNW);
    float lNE = luma(rgbNE);
    float lSW = luma(rgbSW);
    float lSE = luma(rgbSE);

    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));

    vec2 dir;
    dir.x = -((lNW + lNE) - (lSW + lSE));
    dir.y =  ((lNW + lSW) - (lNE + lSE));

    float dirReduce = max((lNW + lNE + lSW + lSE) * (0.25 * 0.125), 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * uInvScreenSize;

    vec3 rgbA = 0.5 * (
        texture(uCurrentFrameTex, vUV + dir * (1.0 / 3.0 - 0.5)).rgb +
        texture(uCurrentFrameTex, vUV + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 rgbB = rgbA * 0.5 + 0.25 * (
        texture(uCurrentFrameTex, vUV + dir * -0.5).rgb +
        texture(uCurrentFrameTex, vUV + dir *  0.5).rgb);

    float lB = luma(rgbB);
    vec3 aaCol = ((lB < lMin) || (lB > lMax)) ? rgbA : rgbB;

    // 16-tap Vogel-disk Bokeh Depth of Field (focus pulls with foreground bleed guard)
    if (uDofAperture > 0.0001 && uDofMaxBlurPx > 0.25) {
        float centerDepth = linearDepthAt(vUV);
        float centerCoC = computeCoC(centerDepth);
        if (centerCoC > 0.35) {
            vec3 acc = aaCol;
            float weightSum = 1.0;
            const int TAPS = 16;
            for (int i = 0; i < TAPS; ++i) {
                float fi = float(i) + 0.5;
                float r = sqrt(fi / float(TAPS)) * centerCoC;
                float theta = fi * GOLDEN_ANGLE;
                vec2 offset = vec2(cos(theta), sin(theta)) * r * uInvScreenSize;
                vec2 sampleUV = clamp(vUV + offset, vec2(0.001), vec2(0.999));
                float sDepth = linearDepthAt(sampleUV);
                float sCoC = computeCoC(sDepth);
                // Prevent sharp foreground from bleeding onto blurred background
                float w = (sDepth < centerDepth - 0.05) ? clamp(sCoC / max(centerCoC, 0.001), 0.0, 1.0) : 1.0;
                vec3 sCol = texture(uCurrentFrameTex, sampleUV).rgb;
                // Slight bokeh highlight boost for specular circles
                float highlightW = 1.0 + 0.25 * clamp(luma(sCol) - 1.0, 0.0, 2.0);
                w *= highlightW;
                acc += sCol * w;
                weightSum += w;
            }
            aaCol = acc / max(weightSum, 1e-4);
        }
    }

    // 12-tap dual-ring Selective HDR Bloom before tone mapping
    if (uBloomIntensity > 0.001 && uBloomRadius > 0.01) {
        vec3 bloomAcc = sampleBloomPrefilter(vUV) * 0.16;
        float bloomW = 0.16;
        const int BLOOM_TAPS = 12;
        for (int i = 0; i < BLOOM_TAPS; ++i) {
            float fi = float(i) + 0.5;
            float ring = (i < 6) ? 1.0 : 2.2;
            float theta = fi * GOLDEN_ANGLE;
            vec2 off = vec2(cos(theta), sin(theta)) * (uBloomRadius * ring) * uInvScreenSize;
            float w = (i < 6) ? 0.10 : 0.04;
            bloomAcc += sampleBloomPrefilter(vUV + off) * w;
            bloomW += w;
        }
        aaCol += (bloomAcc / max(bloomW, 1e-4)) * uBloomIntensity;
    }

    // Neighborhood-clamped subtle temporal stabilization to eliminate specular shimmer
    if (uTemporalWeight > 0.001) {
        vec3 prevCol = texture(uPrevFrameTex, vUV).rgb;
        vec3 nMin = min(rgbM, min(min(rgbNW, rgbNE), min(rgbSW, rgbSE)));
        vec3 nMax = max(rgbM, max(max(rgbNW, rgbNE), max(rgbSW, rgbSE)));
        prevCol = clamp(prevCol, nMin, nMax);
        aaCol = mix(aaCol, prevCol, uTemporalWeight);
    }

    // Screen-space volumetric sun shafts (god rays) streaming through canopy gaps
    if (uGodRaysIntensity > 0.001 && uSunScreenPos.z > 0.01) {
        vec2 sunUv = uSunScreenPos.xy;
        vec2 deltaUv = (vUV - sunUv) * (0.68 / 12.0);
        vec2 rayUv = vUV;
        float illuminationDecay = 1.0;
        float rayAccum = 0.0;
        for (int i = 0; i < 12; ++i) {
            rayUv -= deltaUv;
            vec2 cUv = clamp(rayUv, vec2(0.001), vec2(0.999));
            float z = texture(uSceneDepthTex, cUv).r;
            float skyMask = smoothstep(0.992, 0.9995, z);
            float skyLuma = clamp(luma(texture(uCurrentFrameTex, cUv).rgb), 0.0, 2.0);
            rayAccum += skyMask * (0.45 + 0.55 * skyLuma) * illuminationDecay;
            illuminationDecay *= 0.88;
        }
        float radialFade = exp(-length(vUV - sunUv) * 1.15);
        vec3 rayCol = mix(vec3(1.0, 0.88, 0.68), uSunTint, 0.6);
        aaCol += rayCol * (rayAccum / 12.0) * radialFade * uGodRaysIntensity * uSunScreenPos.z * 0.55;
    }

    // Subtle golden-hour filmic warmth and shadow/highlight separation
    if (uColorGradeWarmth > 0.001) {
        float w = clamp(uColorGradeWarmth, 0.0, 1.0);
        vec3 warmLift = vec3(1.0 + 0.14 * w, 1.0 + 0.04 * w, 1.0 - 0.12 * w);
        vec3 coolShadow = vec3(1.0 - 0.05 * w, 1.0 + 0.02 * w, 1.0 + 0.07 * w);
        float lum = clamp(luma(aaCol), 0.0, 1.0);
        aaCol *= mix(coolShadow, warmLift, smoothstep(0.08, 0.72, lum));
    }

    // Subtle cinematic vignette
    if (uVignetteStrength > 0.001) {
        vec2 centered = vUV * 2.0 - 1.0;
        float dist2 = dot(centered, centered);
        float vig = clamp(1.0 - dist2 * 0.35 * uVignetteStrength, 0.25, 1.0);
        aaCol *= vig;
    }

    vec3 mapped = acesFilm(aaCol * uExposure);
    vec3 srgb = pow(mapped, vec3(1.0 / 2.2));
    outColor = vec4(srgb, 1.0);
}
