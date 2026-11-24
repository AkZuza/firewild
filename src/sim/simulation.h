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

    // GPU backends measure the dispatch with a device timer and return it in
    // milliseconds; CPU backends return < 0, meaning "use the wall-clock time".
    virtual double deviceStepMs() const { return -1.0; }

    // Degree of concurrency the backend runs at, for the benchmark CSV: the
    // CPU thread count, or 0 for a GPU backend (massively parallel, not a thread
    // count). Serial is 1.
    virtual int threadCount() const { return 1; }

    // The host Grid's dynamic state was changed from outside (reset, ignite, a
    // switch from another backend). A GPU-resident backend must re-upload before
    // its next step; CPU backends ignore this.
    virtual void notifyStateChanged() {}

    // The whole world was regenerated (terrain + trees + state). A GPU-resident
    // backend must re-upload its static buffers too.
    virtual void notifyWorldChanged() {}

    // Only the static per-cell fields changed (e.g. terrain relief rescaled),
    // the dynamic fire state did not. A GPU-resident backend re-uploads its
    // static buffers but leaves its device-side state untouched; CPU backends
    // read the Grid live and ignore this.
    virtual void notifyStaticChanged() {}

    // Flush any device-resident state back into the host Grid. CPU backends keep
    // the Grid current already, so this is a no-op for them; a GPU backend that
    // advances the grid on-device without reading it back every step uses this
    // to resync before the host state is read or another backend takes over.
    virtual void syncToHost(Grid& g) { (void)g; }
};

} // namespace fw
