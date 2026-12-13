#version 310 es
/*
 * fluid_thickness.frag — Pass 3 Additive Chord-Length Thickness Buffer
 * Ported & adapted from minnakan/PositionBasedFluids (MIT License)
 */
precision highp float;

flat in vec3 vViewCenter;
flat in float vRadius;
flat in float vFoam;
flat in vec3 vViewVelDir;
flat in float vStretch;

uniform mat4 uProjection;
uniform sampler2D uSceneDepthTex;
uniform vec2 uScreenSize;

layout(location = 0) out vec2 outThicknessFoam; // r = chord thickness (m), g = weighted foam

void main() {
    if (vRadius <= 0.0) discard;

    vec2 spriteCoord = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(spriteCoord, spriteCoord);
    if (r2 > 1.0) discard;

    float nz = sqrt(1.0 - r2);
    vec3 hitView = vViewCenter + vec3(spriteCoord * vRadius, nz * vRadius);
    vec4 clip = uProjection * vec4(hitView, 1.0);
    float fragDepth = (clip.z / clip.w) * 0.5 + 0.5;

    vec2 screenUV = gl_FragCoord.xy / uScreenSize;
    float sceneDepth = texture(uSceneDepthTex, screenUV).r;
    if (fragDepth >= sceneDepth) discard;

    float chord = 2.0 * nz * vRadius;
    outThicknessFoam = vec2(chord, vFoam * chord);
}
