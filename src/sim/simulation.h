#pragma once

#include "sim/grid.h"

namespace fw {

// A backend is a stateless operator that advances a Grid by one tick. Keeping
// backends stateless (all data lives in the Grid) is what lets the UI hot-swap
// between Serial / OpenMP / compute-shader / CUDA at runtime and still feed them
// the exact same state -- the core of the performance comparison.
class ISimulation {
public:
    virtual ~ISimulation() = default;

    // Short label shown in the UI.
    virtual const char* name() const = 0;

    // Advance one generation: read g's current buffer, write the next, swap.
    virtual void step(Grid& g, const SimParams& p) = 0;
};

} // namespace fw
