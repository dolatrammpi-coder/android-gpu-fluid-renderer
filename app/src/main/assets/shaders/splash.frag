#version 310 es
/*
 * splash.frag — Pass 8 Refracting/Specular Micro-Droplets & Splash Spray
 */
precision highp float;

flat in float vAlpha;
flat in float vViewDepth;

uniform sampler2D uSceneDepthTex;
uniform mat4 uInvProjection;
uniform vec2 uScreenSize;
uniform vec3 uSunColor;

layout(location = 0) out vec4 outColor;

float linearizeSceneDepth(float d) {
    float zNdc = d * 2.0 - 1.0;
    vec4 v = uInvProjection * vec4(0.0, 0.0, zNdc, 1.0);
    return -v.z / v.w;
}

void main() {
    if (vAlpha <= 0.01) discard;
    vec2 p = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(p, p);
    if (r2 > 1.0) discard;

    vec2 screenUV = gl_FragCoord.xy / uScreenSize;
    float sceneLinD = linearizeSceneDepth(texture(uSceneDepthTex, screenUV).r);
    if (vViewDepth > sceneLinD) discard;

    float nz = sqrt(1.0 - r2);
    vec3 N = normalize(vec3(p.x, -p.y, nz));
    float rim = pow(1.0 - nz, 2.2);
    float glint = pow(max(dot(N, normalize(vec3(0.4, 0.7, 0.55))), 0.0), 32.0);

    vec3 col = mix(vec3(0.75, 0.84, 0.88), uSunColor * 1.25, glint);
    float alpha = (0.18 + 0.52 * rim + 0.30 * glint) * vAlpha * (1.0 - r2);
    outColor = vec4(col, clamp(alpha, 0.0, 0.85));
}
