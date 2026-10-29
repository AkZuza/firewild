#pragma once

#include <cstdint>

#include <glad/gl.h>
#include <glm/glm.hpp>

#include "render/mesh.h"

namespace fw {

// One tree instance. Packed tight (28 bytes, all 4-byte aligned) so it maps
// straight to vertex attributes with no padding.
struct InstanceData {
    glm::vec3 offset;  // world position of the tree base
    glm::vec2 scale;   // x = height scale, y = radius scale
    float state;       // 0 unburnt, 1 burning, 2 burnt
    float burn;        // 0..1 glow/char intensity
};
static_assert(sizeof(InstanceData) == 28, "InstanceData must stay tightly packed");

// Uploads one mesh once and redraws it N times with per-instance data. The
// instance buffer is orphaned+refilled each tick for now; it is the natural
// place to add true double-buffered persistent mapping when we overlap the
// simulation and the draw.
class InstanceRenderer {
public:
    ~InstanceRenderer();

    void create(const MeshData& mesh, int maxInstances);
    void updateInstances(const InstanceData* data, int count);
    void draw() const;

    // For the GPU instancing path: the instance buffer can be bound as an SSBO
    // and filled by a compute shader, then its instance count set directly.
    GLuint instanceBuffer() const { return m_instVbo; }
    int capacity() const { return m_capacity; }
    void setCount(int count) { m_count = count < m_capacity ? count : m_capacity; }

private:
    GLuint m_vao = 0;
    GLuint m_vbo = 0;       // mesh vertices
    GLuint m_ebo = 0;       // mesh indices
    GLuint m_instVbo = 0;   // per-instance data
    GLsizei m_indexCount = 0;
    int m_capacity = 0;
    int m_count = 0;
};

} // namespace fw
