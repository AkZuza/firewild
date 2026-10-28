#pragma once

#include <glad/gl.h>

#include "render/mesh.h"

namespace fw {

// Draws a single non-instanced mesh (terrain, water, ...). Shares the Vertex
// layout with the instanced tree mesh, using attribute locations 0..3.
class MeshRenderer {
public:
    ~MeshRenderer();

    void upload(const MeshData& mesh);  // (re)creates GL objects from mesh data
    void draw() const;
    bool valid() const { return m_vao != 0 && m_indexCount > 0; }

private:
    void destroy();

    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_ebo = 0;
    GLsizei m_indexCount = 0;
};

} // namespace fw
