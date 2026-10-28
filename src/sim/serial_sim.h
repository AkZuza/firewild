#pragma once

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
class OpenMPSimulation final : public ISimulation {
public:
    const char* name() const override { return "OpenMP (CPU)"; }
    void step(Grid& g, const SimParams& p) override;
};

} // namespace fw
