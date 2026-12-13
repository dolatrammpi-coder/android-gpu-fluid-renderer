#version 310 es
/*
 * fluid_depth.vert — SSFR Particle Impostor Vertex Shader (Velocity-Aligned Ellipsoids)
 * Ported & adapted for OpenGL ES 3.10 from minnakan/PositionBasedFluids (MIT License)
 */
precision highp float;

struct Particle {
    vec4 positionLife;     // xyz = world pos (m), w = remaining lifetime (<=0 inactive)
    vec4 velocitySpeed;    // xyz = velocity (m/s), w = impact/turbulence foam factor [0..1]
    vec4 predictedDensity; // xyz = predicted pos (m), w = density (kg/m^3)
    vec4 lambdaMeta;       // x = PBF lambda, y = radius scale, z = active flag (>0.5 active), w = age (s)
};

struct SplashParticle {
    vec4 positionLife;     // xyz = world pos (m), w = remaining life (s)
    vec4 velocitySize;     // xyz = velocity (m/s), w = droplet radius (m)
};


layout(std430, binding = 1) readonly buffer ParticleBuffer {
    Particle particles[];
};

uniform mat4 uView;
uniform mat4 uProjection;
uniform vec2 uScreenSize;
uniform float uParticleRadius;

flat out vec3 vViewCenter;
flat out float vRadius;
flat out float vFoam;
flat out vec3 vViewVelDir;
flat out float vStretch;

void main() {
    uint id = uint(gl_VertexID);
    Particle p = particles[id];

    if (p.lambdaMeta.z < 0.5) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        gl_PointSize = 0.0;
        vViewCenter = vec3(0.0);
        vRadius = 0.0;
        vFoam = 0.0;
        vViewVelDir = vec3(0.0, 1.0, 0.0);
        vStretch = 1.0;
        return;
    }

    vec4 vc = uView * vec4(p.positionLife.xyz, 1.0);
    vViewCenter = vc.xyz;
    vRadius = uParticleRadius * p.lambdaMeta.y * 1.45;
    vFoam = p.velocitySpeed.w;

    vec3 vv = mat3(uView) * p.velocitySpeed.xyz;
    float spd = length(vv);
    vViewVelDir = (spd > 0.25) ? (vv / spd) : vec3(0.0, -1.0, 0.0);
    // Slight ellipsoid stretch along velocity for smooth continuous liquid stream
    vStretch = clamp(1.0 + spd * 0.08, 1.0, 1.75);

    float depth = max(-vc.z, 0.02);
    float projScale = uProjection[1][1] * uScreenSize.y * 0.5;
    gl_PointSize = clamp(2.15 * vRadius * vStretch * projScale / depth, 1.5, 192.0);
    gl_Position = uProjection * vc;
}
