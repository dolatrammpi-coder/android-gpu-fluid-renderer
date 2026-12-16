#version 310 es
precision highp float;
in vec2 vUV;
layout(location = 0) out vec4 outColor;
uniform sampler2D uHdriTex;
uniform mat4 uInvProjection;
uniform mat4 uInvView;
void main() {
    vec4 v = uInvProjection * vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
    vec3 ray = normalize(mat3(uInvView) * v.xyz);
    vec2 uv = vec2(atan(ray.z, ray.x) * 0.1591549431 + 0.5,
                   0.5 - asin(clamp(ray.y, -1.0, 1.0)) * 0.3183098862);
    outColor = vec4(texture(uHdriTex, uv).rgb, 1.0);
}
