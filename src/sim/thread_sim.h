#pragma once

#include <atomic>
#include <barrier>
#include <memory>
#include <thread>
#include <vector>

#include "sim/simulation.h"

namespace fw {

// Manual CPU threading with a *persistent* worker pool. Spawning threads every
// step would be dominated by thread-creation overhead at ~sub-millisecond step
// times and make manual threading look artificially bad next to OpenMP, so the
// workers are created once and reused; each step the grid is split into
// contiguous index ranges (one stripe per worker). Result stays bit-identical
// to Serial because the kernel and RNG are the same.
class ThreadedSimulation final : public ISimulation {
public:
    explicit ThreadedSimulation(int threads = 0);  // 0 -> hardware_concurrency
    ~ThreadedSimulation() override;

    const char* name() const override { return "std::thread (CPU)"; }
    void step(Grid& g, const SimParams& p) override;
    int threadCount() const override { return m_threads; }

    // Per-worker busy time for the most recent step, exposing load imbalance:
    // with a static block split, the worker owning the fire-front stripe does
    // most of the work while the rest idle. imbalance = max/mean (1.0 = perfect,
    // higher = worse; it caps the achievable speedup).
    struct WorkerStats {
        double maxMs = 0.0, minMs = 0.0, meanMs = 0.0, imbalance = 1.0;
        int workers = 0;
    };
    WorkerStats lastWorkerStats() const;

private:
    void worker(int id);

    int m_threads;
    std::vector<std::thread> m_pool;
    std::unique_ptr<std::barrier<>> m_start;  // release workers for a step
    std::unique_ptr<std::barrier<>> m_done;   // wait for all stripes to finish
    std::atomic<bool> m_stop{false};

    // Shared inputs for the current step (set by step() before releasing).
    Grid* m_grid = nullptr;
    const SimParams* m_params = nullptr;
    uint8_t* m_outState = nullptr;
    float* m_outFuel = nullptr;

    // Busy milliseconds each worker spent on its stripe this step. Written by the
    // workers, read by the main thread after the done-barrier (which synchronises
    // the writes), so no extra locking is needed.
    std::vector<double> m_workerMs;
};

} // namespace fw
