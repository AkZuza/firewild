#include "sim/serial_sim.h"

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

void OpenMPSimulation::step(Grid& g, const SimParams& p) {
    uint8_t* outState = g.nextState();
    float*   outFuel  = g.nextFuel();
    const int W = g.W;
    const int N = g.W * g.H;
#pragma omp parallel for schedule(static)
    for (int i = 0; i < N; ++i)
        step_cell(g, p, i % W, i / W, outState, outFuel);
    g.swap();
}

} // namespace fw
