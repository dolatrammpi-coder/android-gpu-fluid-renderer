#version 310 es
/*
 * pbr_scene.vert — Pass 1 Opaque Metallic-Roughness PBR Scene Vertex Shader
 */
precision highp float;

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTexCoord;
layout(location = 3) in vec4 aTangent;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat3 uNormalMatrix;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
out vec4 vTangent;

void main() {
    vec4 wp = uModel * vec4(aPosition, 1.0);
    vWorldPos = wp.xyz;
    vNormal = normalize(uNormalMatrix * aNormal);
    vUV = aTexCoord;
    vTangent = vec4(normalize(uNormalMatrix * aTangent.xyz), aTangent.w);
    gl_Position = uProjection * uView * wp;
}
