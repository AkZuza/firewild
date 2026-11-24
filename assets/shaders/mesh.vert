#version 430 core

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in float aFoliage;  // unused here

uniform mat4 uView;
uniform mat4 uProj;

out vec3 vWorld;
out vec3 vNormal;
out vec3 vColor;

void main() {
    gl_Position = uProj * uView * vec4(aPos, 1.0);
    vWorld = aPos;
    vNormal = aNormal;
    vColor = aColor;
}
