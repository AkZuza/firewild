#version 430 core

// Per-vertex (mesh)
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in float aFoliage;

// Per-instance (tree)
layout(location = 4) in vec3  iOffset;
layout(location = 5) in vec2  iScale;   // x = height, y = radius
layout(location = 6) in float iState;   // 0 unburnt, 1 burning, 2 burnt
layout(location = 7) in float iBurn;    // 0..1

uniform mat4 uView;
uniform mat4 uProj;

out vec3  vNormal;
out vec3  vColor;
out float vFoliage;
out float vState;
out float vBurn;

void main() {
    vec3 scaled = aPos * vec3(iScale.y, iScale.x, iScale.y);
    vec3 world  = scaled + iOffset;
    gl_Position = uProj * uView * vec4(world, 1.0);

    vNormal  = aNormal;
    vColor   = aColor;
    vFoliage = aFoliage;
    vState   = iState;
    vBurn    = iBurn;
}
