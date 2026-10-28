#pragma once

#include <cmath>
#include <cstdint>

#include "sim/grid.h"

// The ignition model, kept header-only so every backend (serial, OpenMP,
// std::thread, and a GLSL/CUDA port later) computes bit-identical results.
//
// Randomness is *counter-based*: the random value for a cell this tick is a pure
// hash of (x, y, tick, seed). There is no shared RNG state, so the result does
// not depend on evaluation order or thread count -- which is what makes the
// parallel backends both lock-free and verifiably equal to the serial one.
namespace fw {

// Integer hash (Chris Wellons' lowbias32) -> uniform float in [0, 1).
inline uint32_t hash_u32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

inline float rand01(int x, int y, uint32_t tick, uint32_t seed) {
    uint32_t h = hash_u32(static_cast<uint32_t>(x) * 73856093u ^
                          static_cast<uint32_t>(y) * 19349663u ^
                          tick * 83492791u ^ seed);
    return (h >> 8) * (1.0f / 16777216.0f);  // top 24 bits -> [0,1)
}

// Probability that cell (x,y) is ignited this tick by a single burning
// neighbour sitting at (nx,ny). Combines wind alignment, slope, moisture and
// fuel density. Returns 0 if the neighbour is not actually burning.
inline float neighbour_ignite_prob(const Grid& g, const SimParams& p,
                                    int x, int y, int nx, int ny) {
    const int me = g.idx(x, y);
    const int nb = g.idx(nx, ny);

    // Spread direction points from the burning neighbour toward this cell.
    float dx = static_cast<float>(x - nx);
    float dz = static_cast<float>(y - ny);
    float inv = 1.0f / std::sqrt(dx * dx + dz * dz);
    dx *= inv;
    dz *= inv;

    // Wind: fire carried downwind ignites faster.
    float windAlign = p.windX * dx + p.windZ * dz;
    float windF = std::exp(p.windGain * windAlign);

    // Slope: fire climbs. Positive when this cell is above the neighbour.
    float slope = (g.terrain[me] - g.terrain[nb]) * inv;
    float slopeF = std::exp(p.slopeGain * slope);

    float moistF = 1.0f - g.moisture[me];   // wet -> less likely
    float densF  = g.density[me];           // sparse fuel -> less likely

    float prob = p.baseProb * windF * slopeF * moistF * densF;
    return prob < 0.0f ? 0.0f : (prob > 1.0f ? 1.0f : prob);
}

// Fuel load (ticks of burning) for a cell that just caught fire.
inline float ignite_fuel(const Grid& g, const SimParams& p, int cell) {
    return p.burnTime * (0.5f + g.density[cell]) * (0.5f + 0.5f * g.treeHeight[cell]);
}

// Advance a single cell from the current buffer into the next. This is the hot
// kernel every backend calls; keeping it in one place guarantees they agree.
inline void step_cell(const Grid& g, const SimParams& p, int x, int y,
                      uint8_t* outState, float* outFuel) {
    const int i = g.idx(x, y);
    const Cell s = static_cast<Cell>(g.curState()[i]);

    if (s == Cell::Empty || s == Cell::Burnt) {
        outState[i] = g.curState()[i];
        outFuel[i]  = 0.0f;
        return;
    }

    if (s == Cell::Burning) {
        float f = g.curFuel()[i] - 1.0f;
        if (f <= 0.0f) {
            outState[i] = static_cast<uint8_t>(Cell::Burnt);
            outFuel[i]  = 0.0f;
        } else {
            outState[i] = static_cast<uint8_t>(Cell::Burning);
            outFuel[i]  = f;
        }
        return;
    }

    // s == Unburnt: combine ignition chances from all burning neighbours as
    // P = 1 - prod(1 - p_k), then roll one deterministic number for this cell.
    float survive = 1.0f;
    const int x0 = x > 0 ? x - 1 : x;
    const int x1 = x < g.W - 1 ? x + 1 : x;
    const int y0 = y > 0 ? y - 1 : y;
    const int y1 = y < g.H - 1 ? y + 1 : y;
    for (int ny = y0; ny <= y1; ++ny) {
        for (int nx = x0; nx <= x1; ++nx) {
            if (nx == x && ny == y) continue;
            if (!p.moore && nx != x && ny != y) continue;  // 4-neighbourhood
            if (static_cast<Cell>(g.curState()[g.idx(nx, ny)]) != Cell::Burning) continue;
            survive *= (1.0f - neighbour_ignite_prob(g, p, x, y, nx, ny));
        }
    }

    float pIgnite = 1.0f - survive;
    if (pIgnite > 0.0f && rand01(x, y, g.tick, p.seed) < pIgnite) {
        outState[i] = static_cast<uint8_t>(Cell::Burning);
        outFuel[i]  = ignite_fuel(g, p, i);
    } else {
        outState[i] = static_cast<uint8_t>(Cell::Unburnt);
        outFuel[i]  = 0.0f;
    }
}

} // namespace fw
