#include "render/mesh.h"

#define TINYOBJLOADER_IMPLEMENTATION
#include <tiny_obj_loader.h>

#include <cctype>
#include <cmath>

namespace fw {

namespace {

constexpr float kPi = 3.14159265358979323846f;

// Append a cone (apex up) around the y-axis.
void add_cone(MeshData& m, float baseY, float apexY, float radius, int seg,
              glm::vec3 color, float foliage) {
    const float h = apexY - baseY;
    const float slope = radius / std::max(h, 1e-4f);
    const uint32_t apex = static_cast<uint32_t>(m.vertices.size());
    m.vertices.push_back({{0, apexY, 0}, {0, 1, 0}, color, foliage});
    const uint32_t ring = static_cast<uint32_t>(m.vertices.size());
    for (int i = 0; i < seg; ++i) {
        float a = (2.0f * kPi * i) / seg;
        float c = std::cos(a), s = std::sin(a);
        glm::vec3 n = glm::normalize(glm::vec3(c, slope, s));
        m.vertices.push_back({{c * radius, baseY, s * radius}, n, color, foliage});
    }
    for (int i = 0; i < seg; ++i) {
        uint32_t a = ring + i;
        uint32_t b = ring + (i + 1) % seg;
        m.indices.insert(m.indices.end(), {apex, a, b});
    }
}

// Append a closed cylinder (trunk) around the y-axis.
void add_cylinder(MeshData& m, float y0, float y1, float radius, int seg,
                  glm::vec3 color, float foliage) {
    const uint32_t base = static_cast<uint32_t>(m.vertices.size());
    for (int i = 0; i < seg; ++i) {
        float a = (2.0f * kPi * i) / seg;
        float c = std::cos(a), s = std::sin(a);
        glm::vec3 n(c, 0, s);
        m.vertices.push_back({{c * radius, y0, s * radius}, n, color, foliage});
        m.vertices.push_back({{c * radius, y1, s * radius}, n, color, foliage});
    }
    for (int i = 0; i < seg; ++i) {
        uint32_t a = base + 2 * i;
        uint32_t b = base + 2 * ((i + 1) % seg);
        m.indices.insert(m.indices.end(), {a, a + 1, b + 1, a, b + 1, b});
    }
}

// Append an axis-aligned box centred at c with half-extents h. Flat per-face
// normals; winding is irrelevant since the app doesn't cull faces.
void add_box(MeshData& m, glm::vec3 c, glm::vec3 h, glm::vec3 color) {
    auto V = [&](float x, float y, float z) { return c + glm::vec3(x * h.x, y * h.y, z * h.z); };
    struct Face { glm::vec3 a, b, c, d, n; };
    const Face faces[6] = {
        {V(1, -1, -1), V(1, 1, -1), V(1, 1, 1), V(1, -1, 1), {1, 0, 0}},
        {V(-1, -1, 1), V(-1, 1, 1), V(-1, 1, -1), V(-1, -1, -1), {-1, 0, 0}},
        {V(-1, 1, -1), V(-1, 1, 1), V(1, 1, 1), V(1, 1, -1), {0, 1, 0}},
        {V(-1, -1, 1), V(-1, -1, -1), V(1, -1, -1), V(1, -1, 1), {0, -1, 0}},
        {V(-1, -1, 1), V(1, -1, 1), V(1, 1, 1), V(-1, 1, 1), {0, 0, 1}},
        {V(1, -1, -1), V(-1, -1, -1), V(-1, 1, -1), V(1, 1, -1), {0, 0, -1}},
    };
    for (const Face& f : faces) {
        uint32_t base = static_cast<uint32_t>(m.vertices.size());
        m.vertices.push_back({f.a, f.n, color, 0.0f});
        m.vertices.push_back({f.b, f.n, color, 0.0f});
        m.vertices.push_back({f.c, f.n, color, 0.0f});
        m.vertices.push_back({f.d, f.n, color, 0.0f});
        m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
}

} // namespace

MeshData make_animal() {
    MeshData m;
    const glm::vec3 body(0.46f, 0.31f, 0.19f);   // deer brown
    const glm::vec3 dark(0.30f, 0.20f, 0.13f);   // legs / underside
    const glm::vec3 tan(0.55f, 0.46f, 0.33f);    // antlers
    const glm::vec3 pale(0.80f, 0.74f, 0.62f);   // tail tuft

    // Four legs.
    add_box(m, {0.26f, 0.18f, 0.12f}, {0.045f, 0.18f, 0.045f}, dark);
    add_box(m, {0.26f, 0.18f, -0.12f}, {0.045f, 0.18f, 0.045f}, dark);
    add_box(m, {-0.26f, 0.18f, 0.12f}, {0.045f, 0.18f, 0.045f}, dark);
    add_box(m, {-0.26f, 0.18f, -0.12f}, {0.045f, 0.18f, 0.045f}, dark);

    add_box(m, {0.0f, 0.52f, 0.0f}, {0.34f, 0.15f, 0.17f}, body);    // torso
    add_box(m, {0.34f, 0.66f, 0.0f}, {0.09f, 0.16f, 0.08f}, body);   // neck
    add_box(m, {0.49f, 0.80f, 0.0f}, {0.13f, 0.10f, 0.09f}, body);   // head
    add_box(m, {0.62f, 0.76f, 0.0f}, {0.06f, 0.055f, 0.055f}, dark); // snout
    add_box(m, {0.44f, 0.93f, 0.08f}, {0.025f, 0.07f, 0.015f}, body);// ears
    add_box(m, {0.44f, 0.93f, -0.08f}, {0.025f, 0.07f, 0.015f}, body);
    add_box(m, {-0.36f, 0.56f, 0.0f}, {0.05f, 0.09f, 0.035f}, pale); // tail

    // Simple antlers: a pair of uprights with a forward prong each.
    add_box(m, {0.46f, 1.02f, 0.06f}, {0.02f, 0.11f, 0.02f}, tan);
    add_box(m, {0.46f, 1.02f, -0.06f}, {0.02f, 0.11f, 0.02f}, tan);
    add_box(m, {0.55f, 1.08f, 0.06f}, {0.07f, 0.02f, 0.02f}, tan);
    add_box(m, {0.55f, 1.08f, -0.06f}, {0.07f, 0.02f, 0.02f}, tan);
    return m;
}

MeshData make_tree() {
    // A layered low-poly conifer: a tapered trunk and four overlapping foliage
    // tiers (widest at the base, pointed at the crown). More radial segments
    // than before for a rounder silhouette, and slightly different greens per
    // tier so the shader's luminance-based tint gives each layer its own shade.
    MeshData m;
    const int seg = 12;
    const glm::vec3 wood(0.33f, 0.21f, 0.11f);

    add_cylinder(m, 0.0f, 0.55f, 0.06f, 8, wood, 0.0f);

    struct Tier { float baseY, apexY, radius; glm::vec3 leaf; };
    const Tier tiers[] = {
        {0.30f, 0.80f, 0.46f, {0.13f, 0.40f, 0.12f}},  // bottom, widest, darkest
        {0.58f, 1.08f, 0.37f, {0.15f, 0.46f, 0.14f}},
        {0.88f, 1.38f, 0.27f, {0.18f, 0.52f, 0.16f}},
        {1.18f, 1.75f, 0.16f, {0.22f, 0.58f, 0.18f}},  // top, pointed, brightest
    };
    for (const Tier& t : tiers)
        add_cone(m, t.baseY, t.apexY, t.radius, seg, t.leaf, 1.0f);
    return m;
}

bool load_obj(const std::string& path, MeshData& out) {
    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;
    std::string warn, err;

    // Materials (.mtl) sit next to the .obj, so point tinyobj at its directory.
    std::string basedir = path.substr(0, path.find_last_of("/\\") + 1);
    if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err,
                          path.c_str(), basedir.c_str()))
        return false;

    // Per-material: base colour (from Kd) and whether it's foliage (tints with
    // fire) or wood/other (keeps its colour). Decided by the material name.
    struct Mat { glm::vec3 color; float foliage; };
    std::vector<Mat> mats;
    mats.reserve(materials.size());
    for (const auto& mt : materials) {
        std::string n = mt.name;
        for (char& c : n) c = static_cast<char>(std::tolower(c));
        bool leaf = n.find("leaf") != std::string::npos ||
                    n.find("foliage") != std::string::npos ||
                    n.find("pine") != std::string::npos;
        mats.push_back({{mt.diffuse[0], mt.diffuse[1], mt.diffuse[2]}, leaf ? 1.0f : 0.0f});
    }

    MeshData m;
    for (const auto& shape : shapes) {
        for (size_t f = 0; f < shape.mesh.indices.size(); ++f) {
            const auto& idx = shape.mesh.indices[f];
            int matId = shape.mesh.material_ids.empty()
                            ? -1
                            : shape.mesh.material_ids[f / 3];
            Vertex v{};
            v.pos = {attrib.vertices[3 * idx.vertex_index + 0],
                     attrib.vertices[3 * idx.vertex_index + 1],
                     attrib.vertices[3 * idx.vertex_index + 2]};
            if (idx.normal_index >= 0) {
                v.normal = {attrib.normals[3 * idx.normal_index + 0],
                            attrib.normals[3 * idx.normal_index + 1],
                            attrib.normals[3 * idx.normal_index + 2]};
            } else {
                v.normal = {0, 1, 0};
            }
            if (matId >= 0 && matId < static_cast<int>(mats.size())) {
                v.color = mats[matId].color;
                v.foliage = mats[matId].foliage;
            } else {
                v.color = {0.16f, 0.52f, 0.14f};  // leafy fallback
                v.foliage = 1.0f;
            }
            m.indices.push_back(static_cast<uint32_t>(m.vertices.size()));
            m.vertices.push_back(v);
        }
    }
    if (m.vertices.empty()) return false;
    out = std::move(m);
    return true;
}

} // namespace fw
