#version 310 es
/*
 * fluid_depth.frag — Pass 2 SSFR Ellipsoid/Sphere Linear Depth Output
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

layout(location = 0) out vec2 outDepthFoam; // r = linear view-space depth, g = local foam/aeration

void main() {
    if (vRadius <= 0.0) discard;

    vec2 spriteCoord = gl_PointCoord * 2.0 - 1.0;
    spriteCoord.y = -spriteCoord.y;

    // Velocity-aligned ellipsoid compression in screen plane
    vec2 vel2 = vViewVelDir.xy;
    float vel2Len = length(vel2);
    vec2 nxy = spriteCoord;
    if (vel2Len > 0.05) {
        vec2 axis = vel2 / vel2Len;
        vec2 perp = vec2(-axis.y, axis.x);
        float a = dot(spriteCoord, axis) / vStretch;
        float b = dot(spriteCoord, perp);
        nxy = vec2(a, b);
    }

    float r2 = dot(nxy, nxy);
    if (r2 > 1.0) discard;

    float nz = sqrt(1.0 - r2);
    vec3 hitView = vViewCenter + vec3(spriteCoord * vRadius, nz * vRadius);
    float linearDepth = -hitView.z;

    vec4 clip = uProjection * vec4(hitView, 1.0);
    float fragDepth = (clip.z / clip.w) * 0.5 + 0.5;

    // Occlude fluid behind opaque scene geometry (Pass 1 depth buffer)
    vec2 screenUV = gl_FragCoord.xy / uScreenSize;
    float sceneDepth = texture(uSceneDepthTex, screenUV).r;
    if (fragDepth >= sceneDepth) discard;

    gl_FragDepth = fragDepth;
    outDepthFoam = vec2(linearDepth, vFoam);
}
