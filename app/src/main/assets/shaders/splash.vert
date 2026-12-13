#version 310 es
/*
 * splash.vert — Pass 8 Secondary Spray, Splashes & Detached Droplets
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


layout(std430, binding = 5) readonly buffer SplashBuffer {
    SplashParticle splashes[];
};

uniform mat4 uView;
uniform mat4 uProjection;
uniform vec2 uScreenSize;

flat out float vAlpha;
flat out float vViewDepth;

void main() {
    uint id = uint(gl_VertexID);
    SplashParticle sp = splashes[id];
    if (sp.positionLife.w <= 0.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        gl_PointSize = 0.0;
        vAlpha = 0.0;
        vViewDepth = 1e4;
        return;
    }

    vec4 vc = uView * vec4(sp.positionLife.xyz, 1.0);
    vViewDepth = -vc.z;
    float depth = max(vViewDepth, 0.02);
    float projScale = uProjection[1][1] * uScreenSize.y * 0.5;
    gl_PointSize = clamp(2.0 * sp.velocitySize.w * projScale / depth, 1.5, 22.0);
    vAlpha = clamp(sp.positionLife.w * 2.5, 0.0, 1.0);
    gl_Position = uProjection * vc;
}
