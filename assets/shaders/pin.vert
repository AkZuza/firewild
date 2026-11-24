#version 430 core

// A dropped map pin, drawn as a camera-facing vertical beam (two triangles, no
// VBO). The beam rises from the pinned ground point; the fragment shader makes
// it glow so the bloom pass turns it into a beacon.

uniform mat4  uViewProj;
uniform vec3  uPinPos;   // ground point
uniform vec3  uRight;    // world-space camera right (horizontal)
uniform float uWidth;
uniform float uHeight;

out vec2 vUV;

void main() {
    vec2 c[6] = vec2[](vec2(-0.5, 0.0), vec2(0.5, 0.0), vec2(0.5, 1.0),
                       vec2(-0.5, 0.0), vec2(0.5, 1.0), vec2(-0.5, 1.0));
    vec2 p = c[gl_VertexID];
    vec3 world = uPinPos + uRight * (p.x * uWidth) + vec3(0.0, 1.0, 0.0) * (p.y * uHeight);
    gl_Position = uViewProj * vec4(world, 1.0);
    vUV = p + vec2(0.5, 0.0);  // x in [0,1], y in [0,1]
}
