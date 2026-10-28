#pragma once

#include <cstdint>
#include <vector>

namespace fw {

// Per-cell dynamic state. Kept to a single byte so a whole grid of state is
// cache-friendly and cheap to upload to the GPU later.
enum class Cell : uint8_t {
    Unburnt = 0,
    Burning = 1,
    Burnt   = 2,
    Empty   = 3,  // no fuel (water / rock / firebreak) -- never ignites
};

// The simulation grid. Static per-cell properties are set once by generate();
// the dynamic fields (state, fuel) are double-buffered so a step reads from the
// `cur` buffer and writes the next generation into the other one, which makes a
// step embarrassingly parallel with no locks. swap() flips them.
struct Grid {
    int W = 0;
    int H = 0;
    uint32_t tick = 0;      // advances every step; feeds the per-cell RNG
    float waterLevel = 0.0f;  // world-space y of the water surface

    // Static properties (index = y*W + x).
    std::vector<float> terrain;     // elevation in world units (drives slope)
    std::vector<float> treeHeight;  // visual height + fuel load
    std::vector<float> moisture;    // 0..1, higher = harder to ignite
    std::vector<float> density;     // 0..1, fuel density

    // Dynamic, double-buffered.
    std::vector<uint8_t> state[2];
    std::vector<float>   fuel[2];   // remaining burn time for a burning cell
    int cur = 0;

    int idx(int x, int y) const { return y * W + x; }
    int count() const { return W * H; }

    uint8_t*       curState()       { return state[cur].data(); }
    const uint8_t* curState() const { return state[cur].data(); }
    float*         curFuel()        { return fuel[cur].data(); }
    const float*   curFuel()  const { return fuel[cur].data(); }

    uint8_t* nextState() { return state[1 - cur].data(); }
    float*   nextFuel()  { return fuel[1 - cur].data(); }

    void swap() { cur = 1 - cur; ++tick; }
};

// Parameters the spread model reads. Shared verbatim by every backend so the
// comparison is apples-to-apples.
struct SimParams {
    float windX = 1.0f;       // wind direction * strength (world XZ plane)
    float windZ = 0.0f;
    float windGain = 1.2f;    // how strongly wind biases spread (c_wind)
    float slopeGain = 2.0f;   // how strongly uphill accelerates spread (c_slope)
    float baseProb = 0.30f;   // base per-neighbour ignition probability
    float burnTime = 6.0f;    // base number of ticks a cell stays burning
    uint32_t seed = 1337u;    // global RNG seed
    bool  moore = true;       // 8-neighbourhood if true, else 4-neighbourhood
};

// Fill the static fields with a procedurally generated landscape and reset all
// dynamic state to Unburnt (Empty where terrain is below the water line).
void generate(Grid& g, int width, int height, uint32_t seed);

// Reset only the dynamic state (keeps terrain/trees) so a run can be replayed.
void reset_state(Grid& g);

// Light a fire at a cell (no-op if out of bounds or Empty).
void ignite(Grid& g, int x, int y, const SimParams& p);

} // namespace fw
