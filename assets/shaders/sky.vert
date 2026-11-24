#version 430 core

// Attributeless fullscreen triangle: three verts cover the screen, no VBO. The
// fragment shader reconstructs a world-space view ray per pixel, so the sky is
// drawn as a true dome gradient rather than a flat clear colour.

out vec2 vNdc;

void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);  // (0,0)(2,0)(0,2)
    vNdc = p * 2.0 - 1.0;
    gl_Position = vec4(vNdc, 1.0, 1.0);  // z = 1 -> far plane, behind everything
}
