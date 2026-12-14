#version 310 es
precision highp float;
out vec2 vUV;
void main() {
    vec2 p = vec2((gl_VertexID & 1) << 2, (gl_VertexID & 2) << 1) - 1.0;
    vUV = p * 0.5 + 0.5;
    gl_Position = vec4(p, 1.0, 1.0);
}
