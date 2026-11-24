#include "sim/serial_sim.h"

#include <omp.h>

#include "sim/spread.h"

namespace fw {

void SerialSimulation::step(Grid& g, const SimParams& p) {
    uint8_t* outState = g.nextState();
    float*   outFuel  = g.nextFuel();
    for (int y = 0; y < g.H; ++y)
        for (int x = 0; x < g.W; ++x)
            step_cell(g, p, x, y, outState, outFuel);
    g.swap();
}

namespace {
omp_sched_t to_kind(OmpSchedule s) {
    switch (s) {
        case OmpSchedule::Dynamic: return omp_sched_dynamic;
        case OmpSchedule::Guided:  return omp_sched_guided;
        case OmpSchedule::Static:
        default:                   return omp_sched_static;
    }
}
const char* sched_label(OmpSchedule s) {
    switch (s) {
        case OmpSchedule::Dynamic: return "dynamic";
        case OmpSchedule::Guided:  return "guided";
        default:                   return "static";
    }
}
// Per-policy default chunk (in cells) when the caller passes chunk <= 0.
//   static  -> 0: OpenMP gives each thread one contiguous block (the imbalanced
//              baseline we want to contrast against).
//   dynamic -> a few rows' worth, so threads re-request work as the front moves,
//              without paying scheduling overhead per single cell.
//   guided  -> 0: shrinking chunks, implementation-chosen.
int default_chunk(OmpSchedule s) {
    return s == OmpSchedule::Dynamic ? 2048 : 0;
}
} // namespace

OpenMPSimulation::OpenMPSimulation(OmpSchedule sched, int chunk)
    : m_sched(sched), m_chunk(chunk > 0 ? chunk : default_chunk(sched)) {
    m_name = std::string("OpenMP ") + sched_label(sched);
}

void OpenMPSimulation::step(Grid& g, const SimParams& p) {
    uint8_t* outState = g.nextState();
    float*   outFuel  = g.nextFuel();
    const int W = g.W;
    const int N = g.W * g.H;
    // Select the policy at runtime so one kernel serves all three; set once per
    // step on the main thread, before the parallel region reads it.
    omp_set_schedule(to_kind(m_sched), m_chunk);
#pragma omp parallel for schedule(runtime)
    for (int i = 0; i < N; ++i)
        step_cell(g, p, i % W, i / W, outState, outFuel);
    g.swap();
}

int OpenMPSimulation::threadCount() const { return omp_get_max_threads(); }

} // namespace fw
