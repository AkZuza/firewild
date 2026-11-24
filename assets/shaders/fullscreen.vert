#version 430 core

// Attributeless fullscreen triangle with a UV out, shared by the post passes.
out vec2 vUV;

void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);  // (0,0)(2,0)(0,2)
    vUV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
