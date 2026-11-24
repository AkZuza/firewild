#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace fw {

struct Vertex {
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec3 color;   // base/material colour
    float foliage;     // 1 = leaves (tint by fire state), 0 = trunk (stays wood)
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};

// Procedural low-poly tree (trunk + two foliage cones), base at y=0, ~1.4 tall.
// Used as the default so the app runs with zero external assets; a loaded model
// can replace it at any time.
MeshData make_tree();

// Procedural low-poly deer/stag built from boxes, facing +X, feet at y=0 and
// about 1 unit tall. Drawn per-animal with a model matrix (see the wildlife
// system in App); foliage=0 everywhere so it is never fire-tinted.
MeshData make_animal();

// Load an .obj into a MeshData. Leaves are tinted by fire state, so by default
// every vertex is marked foliage=1 (the whole model recolours). Returns false
// (and leaves `out` untouched) if the file can't be read.
bool load_obj(const std::string& path, MeshData& out);

} // namespace fw
