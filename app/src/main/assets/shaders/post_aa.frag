#version 310 es
/*
 * post_aa.frag — Pass 9 FXAA + Temporal Stabilization + ACES Filmic Tone Mapping
 * Prepares crisp, artifact-free linear->sRGB frames for Pass 10 MediaCodec H.264 encoder.
 */
precision highp float;

in vec2 vUV;
layout(location = 0) out vec4 outColor;

uniform sampler2D uCurrentFrameTex;
uniform sampler2D uPrevFrameTex;
uniform vec2 uInvScreenSize;
uniform float uTemporalWeight;  // e.g. 0.08 subtle stabilization (0.0 on frame 0)
uniform float uExposure;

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

    // Neighborhood-clamped subtle temporal stabilization to eliminate specular shimmer
    if (uTemporalWeight > 0.001) {
        vec3 prevCol = texture(uPrevFrameTex, vUV).rgb;
        vec3 nMin = min(rgbM, min(min(rgbNW, rgbNE), min(rgbSW, rgbSE)));
        vec3 nMax = max(rgbM, max(max(rgbNW, rgbNE), max(rgbSW, rgbSE)));
        prevCol = clamp(prevCol, nMin, nMax);
        aaCol = mix(aaCol, prevCol, uTemporalWeight);
    }

    vec3 mapped = acesFilm(aaCol * uExposure);
    vec3 srgb = pow(mapped, vec3(1.0 / 2.2));
    outColor = vec4(srgb, 1.0);
}
