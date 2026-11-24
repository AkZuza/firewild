#pragma once

#include <string>

#include "sim/simulation.h"

namespace fw {

// Reference implementation: a single thread walks every cell in order. This is
// the correctness baseline that every parallel backend is measured and verified
// against.
class SerialSimulation final : public ISimulation {
public:
    const char* name() const override { return "Serial (CPU)"; }
    void step(Grid& g, const SimParams& p) override;
};

// OpenMP backend: identical kernel, the outer loop split across cores with a
// single `#pragma omp parallel for`. Because ignition uses a counter-based RNG
// and writes go to a separate buffer, the result is bit-identical to Serial.
//
// The loop schedule is selectable so the three policies can be compared head to
// head. This matters here because the workload is badly *imbalanced*: only the
// thin fire front runs the expensive ignition path, so a `static` block split
// dumps almost all the work on whichever thread owns the front. `dynamic` and
// `guided` hand out chunks on demand and should recover some of that loss -- the
// sweep shows exactly how much.
enum class OmpSchedule { Static, Dynamic, Guided };

class OpenMPSimulation final : public ISimulation {
public:
    // chunk <= 0 uses a sensible per-policy default (set in the .cpp).
    explicit OpenMPSimulation(OmpSchedule sched = OmpSchedule::Static, int chunk = 0);

    const char* name() const override { return m_name.c_str(); }
    void step(Grid& g, const SimParams& p) override;
    int threadCount() const override;  // omp_get_max_threads()

private:
    OmpSchedule m_sched;
    int m_chunk;
    std::string m_name;
};

} // namespace fw
