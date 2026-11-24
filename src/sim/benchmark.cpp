#include "sim/benchmark.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "sim/serial_sim.h"
#include "sim/thread_sim.h"

namespace fw {

namespace {

double now_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

// FNV-1a over a byte range, folded into a running hash.
void fnv1a(uint64_t& h, const void* data, size_t bytes) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < bytes; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
}

double mean_of(const std::vector<double>& v) {
    double s = 0.0;
    for (double x : v) s += x;
    return v.empty() ? 0.0 : s / v.size();
}

double median_of(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    size_t n = v.size();
    return (n & 1) ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

double stddev_of(const std::vector<double>& v, double mean) {
    if (v.size() < 2) return 0.0;
    double s = 0.0;
    for (double x : v) s += (x - mean) * (x - mean);
    return std::sqrt(s / (v.size() - 1));  // sample stddev
}

} // namespace

GridSnapshot snapshot_grid(const Grid& g) {
    GridSnapshot s;
    for (int b = 0; b < 2; ++b) {
        s.state[b] = g.state[b];
        s.fuel[b]  = g.fuel[b];
    }
    s.cur = g.cur;
    s.tick = g.tick;
    return s;
}

void restore_grid(Grid& g, const GridSnapshot& s) {
    for (int b = 0; b < 2; ++b) {
        g.state[b] = s.state[b];
        g.fuel[b]  = s.fuel[b];
    }
    g.cur = s.cur;
    g.tick = s.tick;
}

double modeled_step_bytes(int cells, bool gpu) {
    // Per cell: read state + fuel + terrain + treeHeight + moisture + density;
    // write state + fuel. state is 1 B on the host (uint8) but 4 B in the GPU
    // SSBO (uint32); every other field is a 4-byte float.
    const int stateB = gpu ? 4 : 1;
    const int readB  = stateB + 4 /*fuel*/ + 4 + 4 + 4 + 4 /*4 static floats*/;
    const int writeB = stateB + 4 /*fuel*/;
    return static_cast<double>(cells) * (readB + writeB);
}

uint64_t checksum_grid(const Grid& g) {
    uint64_t h = 1469598103934665603ull;  // FNV offset basis
    const int n = g.count();
    fnv1a(h, g.curState(), static_cast<size_t>(n) * sizeof(uint8_t));
    fnv1a(h, g.curFuel(),  static_cast<size_t>(n) * sizeof(float));
    return h;
}

BenchResult benchmark_backend(ISimulation& sim, Grid& g, const SimParams& p,
                              const BenchConfig& cfg) {
    const GridSnapshot snap = snapshot_grid(g);

    // Warmup: one timed-but-discarded run from the snapshot. Pays cold caches,
    // CPU turbo ramp, and (GPU) the first device upload + buffer sizing.
    restore_grid(g, snap);
    sim.notifyStateChanged();
    for (int i = 0; i < cfg.warmupSteps; ++i) sim.step(g, p);
    sim.syncToHost(g);

    std::vector<double> perStepMs;  // ms/step, one entry per trial
    perStepMs.reserve(cfg.trials);
    uint64_t checksum = 0;
    bool gpuTimed = false;

    for (int t = 0; t < cfg.trials; ++t) {
        restore_grid(g, snap);
        sim.notifyStateChanged();  // GPU: re-upload the restored start state

        double devSum = 0.0;
        bool gpu = false;
        const double t0 = now_ms();
        for (int s = 0; s < cfg.measureSteps; ++s) {
            sim.step(g, p);
            double d = sim.deviceStepMs();  // >= 0 only for GPU backends
            if (d >= 0.0) { devSum += d; gpu = true; }
        }
        const double wall = now_ms() - t0;

        // GPU: use measured kernel time (state stays device-resident, so wall
        // time would also include driver sync). CPU: wall time.
        const double ms = gpu ? devSum / cfg.measureSteps : wall / cfg.measureSteps;
        perStepMs.push_back(ms);
        gpuTimed = gpu;

        // Checksum the end state of the first trial (all trials are identical).
        if (t == 0) {
            sim.syncToHost(g);
            checksum = checksum_grid(g);
        }
    }

    // Load-imbalance metric for the manual thread pool: captured from the final
    // measured step, it shows how lopsided the static block split is (the stripe
    // owning the fire front does most of the work).
    double imbalance = 0.0;
    if (auto* th = dynamic_cast<ThreadedSimulation*>(&sim))
        imbalance = th->lastWorkerStats().imbalance;

    // Leave the grid and backend exactly as we found them.
    restore_grid(g, snap);
    sim.notifyStateChanged();

    BenchResult r;
    r.backend = sim.name();
    r.width = g.W;
    r.height = g.H;
    r.threads = sim.threadCount();
    r.trials = cfg.trials;
    r.measureSteps = cfg.measureSteps;
    r.meanMs = mean_of(perStepMs);
    r.medianMs = median_of(perStepMs);
    r.stddevMs = stddev_of(perStepMs, r.meanMs);
    r.minMs = perStepMs.empty() ? 0.0 : *std::min_element(perStepMs.begin(), perStepMs.end());
    r.mcellsPerSec = r.medianMs > 0.0
                         ? static_cast<double>(g.count()) / (r.medianMs / 1000.0) / 1e6
                         : 0.0;
    r.imbalance = imbalance;
    r.achievedGBs = r.medianMs > 0.0
                        ? modeled_step_bytes(g.count(), gpuTimed) / (r.medianMs / 1000.0) / 1e9
                        : 0.0;
    r.checksum = checksum;
    r.gpuTimed = gpuTimed;
    return r;
}

std::vector<BenchResult> run_sweep(const std::vector<ISimulation*>& backends,
                                   const std::vector<int>& sizes,
                                   const SimParams& p, const BenchConfig& cfg,
                                   uint32_t seed, const std::string& csvPath) {
    std::vector<BenchResult> out;
    SerialSimulation primer;  // canonical, backend-independent start state

    for (int size : sizes) {
        Grid g;
        generate(g, size, size, seed);
        reset_state(g);
        ignite(g, size / 2, size / 2, p);

        // Prime the fire to a developed front so the timed workload is
        // representative rather than a single just-ignited cell. Clamp on small
        // grids so the fire does not fully burn out before we snapshot it.
        const int prime = std::min(cfg.primeSteps, std::max(1, size / 3));
        for (int i = 0; i < prime; ++i) primer.step(g, p);

        double serialMedian = 0.0;
        const size_t firstRow = out.size();
        for (ISimulation* sim : backends) {
            sim->notifyWorldChanged();  // GPU: resize + re-upload for this size
            BenchResult r = benchmark_backend(*sim, g, p, cfg);
            if (r.threads == 1 && serialMedian == 0.0) serialMedian = r.medianMs;
            out.push_back(r);
        }
        // Fill speedup vs. the serial baseline for this size.
        if (serialMedian > 0.0)
            for (size_t i = firstRow; i < out.size(); ++i)
                out[i].speedup = serialMedian / out[i].medianMs;
    }

    if (!csvPath.empty()) write_csv(csvPath, out);
    return out;
}

std::vector<VerifyResult> verify_backends(const std::vector<ISimulation*>& backends,
                                          Grid& g, const SimParams& p, int steps) {
    std::vector<VerifyResult> out;
    const GridSnapshot snap = snapshot_grid(g);
    const int n = g.count();

    // Serial reference: advance a fresh serial kernel from the snapshot and
    // keep its final state/fuel to diff every backend against.
    SerialSimulation ref;
    restore_grid(g, snap);
    for (int i = 0; i < steps; ++i) ref.step(g, p);
    const std::vector<uint8_t> refState(g.curState(), g.curState() + n);
    const std::vector<float>   refFuel(g.curFuel(), g.curFuel() + n);

    for (ISimulation* sim : backends) {
        restore_grid(g, snap);
        sim->notifyStateChanged();  // GPU: re-upload the restored start state
        for (int i = 0; i < steps; ++i) sim->step(g, p);
        sim->syncToHost(g);

        const uint8_t* s = g.curState();
        const float* fu = g.curFuel();
        int diff = 0;
        float maxFuel = 0.0f;
        for (int i = 0; i < n; ++i) {
            if (s[i] != refState[i]) ++diff;
            float d = std::fabs(fu[i] - refFuel[i]);
            if (d > maxFuel) maxFuel = d;
        }

        VerifyResult r;
        r.backend = sim->name();
        r.diffCells = diff;
        r.maxFuelDiff = maxFuel;
        r.checksum = checksum_grid(g);
        r.match = (diff == 0);
        out.push_back(r);
    }

    restore_grid(g, snap);  // leave the live grid untouched
    return out;
}

bool write_csv(const std::string& path, const std::vector<BenchResult>& rows) {
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return false;
    std::fprintf(f,
                 "backend,width,height,cells,threads,trials,measure_steps,"
                 "mean_ms,median_ms,stddev_ms,min_ms,mcells_per_s,speedup_vs_serial,"
                 "imbalance,achieved_gb_s,gpu_timed,checksum\n");
    for (const auto& r : rows) {
        std::fprintf(f,
                     "%s,%d,%d,%d,%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%.3f,%.4f,%.3f,%.2f,%d,%llu\n",
                     r.backend.c_str(), r.width, r.height, r.width * r.height,
                     r.threads, r.trials, r.measureSteps, r.meanMs, r.medianMs,
                     r.stddevMs, r.minMs, r.mcellsPerSec, r.speedup, r.imbalance,
                     r.achievedGBs, r.gpuTimed ? 1 : 0,
                     static_cast<unsigned long long>(r.checksum));
    }
    std::fclose(f);
    return true;
}

} // namespace fw
