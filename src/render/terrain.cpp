#include "render/terrain.h"

#include <algorithm>
#include <cmath>

namespace fw {

namespace {

// Pick a ground colour from height above the water line and local steepness.
glm::vec3 ground_color(float heightAboveWater, float slope, float moisture) {
    const glm::vec3 lakebed(0.40f, 0.34f, 0.24f);
    const glm::vec3 sand(0.76f, 0.70f, 0.48f);
    const glm::vec3 grassWet(0.20f, 0.44f, 0.16f);
    const glm::vec3 grassDry(0.46f, 0.44f, 0.22f);
    const glm::vec3 rock(0.42f, 0.40f, 0.38f);

    if (heightAboveWater < 0.0f) return lakebed;              // underwater
    if (heightAboveWater < 0.4f)                              // shoreline
        return glm::mix(sand, grassWet, heightAboveWater / 0.4f);

    glm::vec3 grass = glm::mix(grassWet, grassDry, 1.0f - std::clamp(moisture, 0.0f, 1.0f));
    float rockiness = std::clamp((slope - 0.9f) / 0.8f, 0.0f, 1.0f);  // steep -> rock
    float alt = std::clamp((heightAboveWater - 5.0f) / 4.0f, 0.0f, 1.0f);  // high -> rock
    return glm::mix(grass, rock, std::max(rockiness, alt));
}

} // namespace

MeshData make_terrain(const Grid& g, float spacing) {
    MeshData m;
    const int W = g.W, H = g.H;
    if (W < 2 || H < 2) return m;

    const float ox = (W - 1) * 0.5f * spacing;
    const float oz = (H - 1) * 0.5f * spacing;
    m.vertices.reserve(static_cast<size_t>(W) * H);

    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int i = g.idx(x, y);
            float h = g.terrain[i];

            // Central-difference normal + slope from the heightfield.
            int xm = x > 0 ? x - 1 : x, xp = x < W - 1 ? x + 1 : x;
            int ym = y > 0 ? y - 1 : y, yp = y < H - 1 ? y + 1 : y;
            float dhdx = (g.terrain[g.idx(xp, y)] - g.terrain[g.idx(xm, y)]) /
                         ((xp - xm) * spacing);
            float dhdz = (g.terrain[g.idx(x, yp)] - g.terrain[g.idx(x, ym)]) /
                         ((yp - ym) * spacing);
            glm::vec3 n = glm::normalize(glm::vec3(-dhdx, 1.0f, -dhdz));
            float slope = std::sqrt(dhdx * dhdx + dhdz * dhdz);

            Vertex v{};
            v.pos = glm::vec3(x * spacing - ox, h, y * spacing - oz);
            v.normal = n;
            v.color = ground_color(h - g.waterLevel, slope, g.moisture[i]);
            v.foliage = 0.0f;
            m.vertices.push_back(v);
        }
    }

    m.indices.reserve(static_cast<size_t>(W - 1) * (H - 1) * 6);
    for (int y = 0; y < H - 1; ++y) {
        for (int x = 0; x < W - 1; ++x) {
            uint32_t a = static_cast<uint32_t>(y * W + x);
            uint32_t b = a + 1;
            uint32_t c = a + W;
            uint32_t d = c + 1;
            m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
        }
    }
    return m;
}

MeshData make_water(const Grid& g, float spacing) {
    MeshData m;
    const float ox = (g.W - 1) * 0.5f * spacing;
    const float oz = (g.H - 1) * 0.5f * spacing;
    const float y = g.waterLevel;
    const glm::vec3 blue(0.16f, 0.34f, 0.52f);
    const glm::vec3 up(0, 1, 0);
    // Extend a touch past the terrain edge so the shoreline reads cleanly.
    const float ex = ox + spacing, ez = oz + spacing;
    m.vertices = {
        {{-ex, y, -ez}, up, blue, 0.0f},
        {{ ex, y, -ez}, up, blue, 0.0f},
        {{ ex, y,  ez}, up, blue, 0.0f},
        {{-ex, y,  ez}, up, blue, 0.0f},
    };
    m.indices = {0, 2, 1, 0, 3, 2};
    return m;
}

} // namespace fw
