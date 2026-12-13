#version 310 es
/*
 * fluid_smoothing.frag — Pass 4 Separable Narrow-Range Depth Filter (Truong & Yuksel 2018)
 * Ported to GLSL ES 3.10 from minnakan/PositionBasedFluids (MIT License, Copyright (c) 2025 K U Minnakan Seral)
 */
precision highp float;

in vec2 vUV;
layout(location = 0) out vec2 outDepthFoam;

uniform sampler2D uDepthTex;
uniform vec2  uBlurDir;         // (1/W, 0) or (0, 1/H)
uniform float uParticleRadius;
uniform float uProjScale;       // projection[1][1] * height * 0.5
uniform int   uMaxFilterSize;
uniform float uFilterScale;
uniform float uThresholdRatio;

const float DEPTH_FAR = 1.0e4;

void narrowRange(inout float s, inout float w, inout float wOther,
                 inout float upper, inout float lower, float upperClamp, float threshold) {
    if (s < lower) {
        w = 0.0;
        wOther = 0.0;
    } else if (s > upper) {
        s = upperClamp;
    } else {
        upper = max(upper, s + threshold);
        lower = min(lower, s - threshold);
    }
}

void main() {
    vec2 center = texture(uDepthTex, vUV).rg;
    float d = center.r;
    if (d <= 0.0 || d >= DEPTH_FAR) {
        outDepthFoam = center;
        return;
    }

    int filterSize = min(uMaxFilterSize, int(ceil(uFilterScale * uParticleRadius * uProjScale / max(d, 0.05))));
    if (filterSize < 1) {
        outDepthFoam = center;
        return;
    }

    float threshold = uParticleRadius * uThresholdRatio;
    float upperClamp = d + uParticleRadius;
    float sigma = max(float(filterSize) / 3.0, 0.5);
    float twoSigma2 = 2.0 * sigma * sigma;

    float upper1 = d + threshold, lower1 = d - threshold;
    float upper2 = upper1, lower2 = lower1;

    float sumD = d;
    float sumF = center.g;
    float wSum = 1.0;

    for (int i = 1; i <= 24; ++i) {
        if (i > filterSize) break;
        vec2 off = uBlurDir * float(i);
        vec2 s1v = texture(uDepthTex, vUV + off).rg;
        vec2 s2v = texture(uDepthTex, vUV - off).rg;
        float s1 = s1v.r;
        float s2 = s2v.r;

        float w = exp(-float(i * i) / twoSigma2);
        float w1 = (s1 > 0.0 && s1 < DEPTH_FAR) ? w : 0.0;
        float w2 = (s2 > 0.0 && s2 < DEPTH_FAR) ? w : 0.0;

        if (w1 > 0.0) narrowRange(s1, w1, w2, upper1, lower1, upperClamp, threshold);
        if (w2 > 0.0) narrowRange(s2, w2, w1, upper2, lower2, upperClamp, threshold);

        sumD += w1 * s1 + w2 * s2;
        sumF += w1 * s1v.g + w2 * s2v.g;
        wSum += w1 + w2;
    }

    outDepthFoam = vec2(sumD / wSum, sumF / wSum);
}
