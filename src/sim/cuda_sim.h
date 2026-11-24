#pragma once

#include <cstdint>
#include <vector>

#include <glad/gl.h>

#include "sim/simulation.h"

// CUDA backend with OpenGL interop. Structurally a twin of ComputeSimulation
// (sim/compute_sim.h): the grid lives in ping-pong device buffers and a kernel
// advances it on-device; a second kernel writes the renderer's instance buffer
// straight into the GL VBO via CUDA/GL interop, so the step never copies the
// grid back to the host. The port of step_cell is kept bit-faithful to
// sim/spread.h (same integer hash and multiply order), exactly as fire.comp is.
//
// This whole translation unit only compiles when FIREWILD_ENABLE_CUDA=ON (which
// defines FIREWILD_HAS_CUDA and enables the CUDA language in CMake). The header
// deliberately exposes no CUDA types, so core/app.cpp can include it as plain
// C++; the CUDA-opaque handles are held as void*/forward-declared pointers and
// cast inside the .cu.
//
// NOTE: built but not yet run in CI on this checkout -- no local nvcc. The logic
// mirrors the verified compute-shader backend; expect to shake out small nvcc
// and interop issues on first build against a real toolkit.

struct cudaGraphicsResource;  // opaque; defined by the CUDA runtime in the .cu

namespace fw {

class CudaSimulation final : public ISimulation {
public:
    CudaSimulation();
    ~CudaSimulation() override;

    bool ok() const { return m_ready; }

    const char* name() const override { return "CUDA (GPU)"; }
    void step(Grid& g, const SimParams& p) override;
    double deviceStepMs() const override { return m_deviceMs; }
    int threadCount() const override { return 0; }  // GPU: not a thread count

    void notifyStateChanged() override { m_uploadState = true; m_hostStale = false; }
    void notifyWorldChanged() override {
        m_uploadStatic = m_uploadState = true; m_hostStale = false;
    }
    void notifyStaticChanged() override { m_uploadStatic = true; }
    void syncToHost(Grid& g) override;

    // On-device instance build straight into the GL VBO (mirrors instances.comp).
    int buildInstances(Grid& g, GLuint instVbo, int capacity,
                       float spacing, float ox, float oz, const SimParams& p);

private:
    void ensureBuffers(const Grid& g);
    void prepareDevice(const Grid& g);
    void uploadStatic(const Grid& g);
    void uploadState(const Grid& g);
    void destroyBuffers();
    void registerVbo(GLuint instVbo);  // (re)register the instance VBO for interop

    bool m_ready = false;
    int m_W = 0, m_H = 0;
    int m_gpuCur = 0;

    // Device pointers (allocated with cudaMalloc in the .cu).
    float*    m_dTerrain = nullptr;
    float*    m_dTreeH   = nullptr;
    float*    m_dMoist   = nullptr;
    float*    m_dDens    = nullptr;
    uint32_t* m_dState[2] = {nullptr, nullptr};
    float*    m_dFuel[2]  = {nullptr, nullptr};
    uint32_t* m_dCounter  = nullptr;   // instance append counter

    void* m_evStart = nullptr;         // cudaEvent_t (kernel timing)
    void* m_evStop  = nullptr;
    cudaGraphicsResource* m_instRes = nullptr;  // registered instance VBO
    GLuint m_instVbo = 0;

    std::vector<uint32_t> m_scratch;   // uint8 (host) <-> uint32 (device) state

    bool m_uploadStatic = true;
    bool m_uploadState = true;
    bool m_hostStale = false;
    double m_deviceMs = -1.0;
};

} // namespace fw
