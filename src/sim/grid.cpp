#include "sim/grid.h"

#include <algorithm>
#include <cmath>

#include "sim/spread.h"

namespace fw {

namespace {

// Smooth value noise built from the same integer hash the sim uses, so the
// world is fully reproducible from a seed with no external assets.
float vnoise(float x, float y, uint32_t seed) {
    int xi = static_cast<int>(std::floor(x));
    int yi = static_cast<int>(std::floor(y));
    float xf = x - xi;
    float yf = y - yi;
    auto corner = [&](int cx, int cy) {
        uint32_t h = hash_u32(static_cast<uint32_t>(cx) * 374761393u ^
                              static_cast<uint32_t>(cy) * 668265263u ^ seed);
        return (h >> 8) * (1.0f / 16777216.0f);
    };
    auto smooth = [](float t) { return t * t * (3.0f - 2.0f * t); };
    float sx = smooth(xf), sy = smooth(yf);
    float a = corner(xi, yi),     b = corner(xi + 1, yi);
    float c = corner(xi, yi + 1), d = corner(xi + 1, yi + 1);
    return (a * (1 - sx) + b * sx) * (1 - sy) + (c * (1 - sx) + d * sx) * sy;
}

// A few octaves of value noise in [0,1].
float fbm(float x, float y, uint32_t seed) {
    float v = 0.0f, amp = 0.5f, freq = 1.0f, norm = 0.0f;
    for (int o = 0; o < 4; ++o) {
        v += amp * vnoise(x * freq, y * freq, seed + o * 101u);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.0f;
    }
    return v / norm;
}

} // namespace

// Terrain tuning shared by generation and the water plane.
static constexpr float kRelief = 12.0f;     // world units from valley to ridge
static constexpr float kWaterElev = 0.28f;  // elevations below this are water

void generate(Grid& g, int width, int height, uint32_t seed) {
    g.W = width;
    g.H = height;
    g.tick = 0;
    g.cur = 0;
    g.waterLevel = kWaterElev * kRelief;
    const int n = width * height;
    g.terrain.resize(n);
    g.treeHeight.resize(n);
    g.moisture.resize(n);
    g.density.resize(n);
    for (int b = 0; b < 2; ++b) {
        g.state[b].assign(n, static_cast<uint8_t>(Cell::Unburnt));
        g.fuel[b].assign(n, 0.0f);
    }

    const float fscale = 3.5f / std::max(width, height);  // features span the map
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int i = g.idx(x, y);
            float elev = fbm(x * fscale, y * fscale, seed);
            float moist = fbm(x * fscale + 50.0f, y * fscale + 50.0f, seed ^ 0x9e3779b9u);
            float veg  = fbm(x * fscale + 17.0f, y * fscale - 23.0f, seed ^ 0x51ed270bu);

            g.terrain[i] = elev * kRelief;               // world units of relief
            g.moisture[i] = 0.1f + 0.8f * moist;         // damp valleys, dry ridges
            g.density[i] = veg;                          // fuel density

            // Below the water line (or barren) -> no tree, cannot burn.
            if (elev < kWaterElev || veg < 0.2f) {
                g.treeHeight[i] = 0.0f;
                g.state[0][i] = g.state[1][i] = static_cast<uint8_t>(Cell::Empty);
            } else {
                // Smooth vegetation sets the regional height; a per-tree random
                // factor then spreads individual trees from stunted to towering,
                // so each regeneration (seed) gives a different, lumpy canopy.
                float jitter = rand01(x, y, 0u, seed ^ 0x5bd1e995u);  // 0..1 per tree
                g.treeHeight[i] = (0.5f + 1.5f * veg) * (0.45f + 1.05f * jitter);
            }
        }
    }
}

void reset_state(Grid& g) {
    g.tick = 0;
    g.cur = 0;
    const int n = g.count();
    for (int i = 0; i < n; ++i) {
        bool empty = g.treeHeight[i] <= 0.0f;
        uint8_t s = static_cast<uint8_t>(empty ? Cell::Empty : Cell::Unburnt);
        g.state[0][i] = g.state[1][i] = s;
        g.fuel[0][i] = g.fuel[1][i] = 0.0f;
    }
}

void ignite(Grid& g, int x, int y, const SimParams& p) {
    if (x < 0 || y < 0 || x >= g.W || y >= g.H) return;
    const int i = g.idx(x, y);
    if (static_cast<Cell>(g.state[g.cur][i]) != Cell::Unburnt) return;
    float f = ignite_fuel(g, p, i);
    g.state[g.cur][i] = static_cast<uint8_t>(Cell::Burning);
    g.fuel[g.cur][i] = f;
}

} // namespace fw
