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
uniform float uTime;

out vec3  vWorld;
out vec3  vNormal;
out vec3  vColor;
out float vFoliage;
out float vState;
out float vBurn;
out float vLocalH;   // 0 at base, 1 at crown -- for heat rising up the canopy

void main() {
    vec3 scaled = aPos * vec3(iScale.y, iScale.x, iScale.y);

    // Burning crowns sway a little: a cheap per-tree sine driven by world pos
    // and time, strongest at the top of the foliage, zero at the trunk base.
    float sway = 0.0;
    if (iState > 0.5 && iState < 1.5 && aFoliage > 0.5) {
        float ph = iOffset.x * 0.7 + iOffset.z * 0.9;
        sway = sin(uTime * 4.0 + ph) * 0.06 * aPos.y;
    }
    vec3 world = scaled + iOffset + vec3(sway, 0.0, sway * 0.5);

    gl_Position = uProj * uView * vec4(world, 1.0);

    vWorld   = world;
    vNormal  = aNormal;
    vColor   = aColor;
    vFoliage = aFoliage;
    vState   = iState;
    vBurn    = iBurn;
    vLocalH  = clamp(aPos.y, 0.0, 1.0);
}
