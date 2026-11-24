#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sim/grid.h"
#include "sim/simulation.h"

// Fair, reproducible benchmarking for the backend comparison.
//
// Why this exists: timing a single uninstrumented run (as the old "Benchmark"
// button did) is not a fair measurement. Three things make it unfair, and this
// module fixes each one:
//
//   1. Non-stationary workload. A step's cost depends on how much is burning
//      (only the fire front runs the expensive exp/sqrt path). If the fire
//      ignites and burns out *during* the timed run, "ms/step" is averaging a
//      transient. We fix the comparison by (a) priming the fire to a developed,
//      active state once, then (b) starting every backend and every trial from
//      that *same* snapshot. Because the sim is deterministic, all backends then
//      process an identical sequence of states -> apples-to-apples.
//   2. No warmup. The first steps pay cold caches, CPU turbo ramp, and (GPU)
//      buffer upload. Those are discarded.
//   3. Single trial. We run several trials and report median +/- stddev, not one
//      noisy number.
//
// It is also non-destructive: the caller's Grid is restored to its incoming
// state before each function returns, so benchmarking never burns down the
// scene the user is watching.

namespace fw {

// A saved copy of a Grid's dynamic (double-buffered) state, enough to rewind a
// run to an exact starting point. Static fields (terrain/trees) are not copied
// because benchmarking never changes them.
struct GridSnapshot {
    std::vector<uint8_t> state[2];
    std::vector<float>   fuel[2];
    int cur = 0;
    uint32_t tick = 0;
};

GridSnapshot snapshot_grid(const Grid& g);
void restore_grid(Grid& g, const GridSnapshot& s);

// FNV-1a hash of the grid's current dynamic state (state + fuel). Two backends
// that computed the same thing produce the same checksum; this is what lets the
// sweep double as a cross-backend determinism check.
uint64_t checksum_grid(const Grid& g);

struct BenchConfig {
    int primeSteps   = 60;   // develop the fire from ignition before timing
    int warmupSteps  = 10;   // timed-but-discarded steps (caches, turbo, upload)
    int measureSteps = 100;  // steps per trial
    int trials       = 7;    // trials; stats are taken across these
};

struct BenchResult {
    std::string backend;
    int   width = 0, height = 0;
    int   threads = 1;         // backend concurrency (0 = GPU)
    int   trials = 0;
    int   measureSteps = 0;
    double meanMs = 0.0;       // per-step
    double medianMs = 0.0;
    double stddevMs = 0.0;
    double minMs = 0.0;
    double mcellsPerSec = 0.0; // from the median
    double speedup = 0.0;      // vs. the serial baseline at this size (sweep only)
    double imbalance = 0.0;    // thread-pool max/mean worker time (0 = n/a)
    uint64_t checksum = 0;     // final-state hash after measureSteps (determinism)
    bool  gpuTimed = false;    // true -> times are GPU kernel time, not wall time
};

// Benchmark one backend on grid g *from g's current state*. Restores g before
// returning. The caller is responsible for putting g into the desired start
// state (e.g. a primed, developed fire) first; every trial rewinds to it.
BenchResult benchmark_backend(ISimulation& sim, Grid& g, const SimParams& p,
                              const BenchConfig& cfg);

// Full sweep: for each grid size, generate a world, prime the fire once with the
// serial kernel (so the start state is canonical and backend-independent), then
// benchmark every backend from that identical snapshot. Fills in speedup vs. the
// serial baseline per size. Uses its own temporary Grid, so the caller's world
// is untouched; GPU backends do, however, resize their device buffers, so the
// caller should re-sync the active backend to its own grid afterwards. If
// csvPath is non-empty the results are also written there as CSV.
std::vector<BenchResult> run_sweep(const std::vector<ISimulation*>& backends,
                                   const std::vector<int>& sizes,
                                   const SimParams& p, const BenchConfig& cfg,
                                   uint32_t seed, const std::string& csvPath);

// Append results to an open-able CSV path (header written if the file is new).
// Returns false if the file could not be opened.
bool write_csv(const std::string& path, const std::vector<BenchResult>& rows);

} // namespace fw
