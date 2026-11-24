#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <glad/gl.h>

#include "render/gl_shader.h"
#include "sim/simulation.h"

namespace fw {

// GPU backend. The grid lives in ping-pong shader-storage buffers and a compute
// shader (fire.comp) advances it entirely on the device. The dispatch is timed
// with a GL timer query (GL_TIME_ELAPSED), so deviceStepMs() reports true GPU
// kernel time independent of the CPU.
//
// The step does NOT copy the grid back to the host: a second compute pass
// (instances.comp, via buildInstances) turns the device grid straight into the
// renderer's instance buffer, so nothing but a 4-byte instance count crosses the
// bus per frame. The host Grid is resynced only on demand (syncToHost) -- when
// another backend takes over or the user edits the fire -- which keeps the
// cross-backend determinism comparison working without paying for a per-step
// readback of the whole grid.
class ComputeSimulation final : public ISimulation {
public:
    // fire.comp advances the grid; instances.comp turns the grid into the tree
    // instance buffer on-device (see buildInstances).
    ComputeSimulation(const std::string& stepPath, const std::string& instancePath);
    ~ComputeSimulation() override;

    bool ok() const { return m_ready; }

    const char* name() const override { return "Compute shader (GPU)"; }
    void step(Grid& g, const SimParams& p) override;
    double deviceStepMs() const override { return m_deviceMs; }
    int threadCount() const override { return 0; }  // GPU: not a thread count
    // Host grid edited elsewhere -> re-upload before the next step; the GPU copy
    // is no longer ahead of the host.
    void notifyStateChanged() override { m_uploadState = true; m_hostStale = false; }
    void notifyWorldChanged() override {
        m_uploadStatic = m_uploadState = true; m_hostStale = false;
    }
    // Re-upload the static buffers only; the device-side fire state (which may
    // be ahead of the host) is left running.
    void notifyStaticChanged() override { m_uploadStatic = true; }
    // Pull the device state back into the host grid, but only if the GPU has
    // advanced past it since the last sync (the per-step readback is gone).
    void syncToHost(Grid& g) override;

    // Build the per-instance tree buffer straight from the device grid into
    // `instVbo` (bound as an SSBO) and return the instance count. Lets the
    // renderer draw without the step ever copying the grid back to the host.
    int buildInstances(Grid& g, GLuint instVbo, int capacity,
                       float spacing, float ox, float oz, const SimParams& p);

private:
    void ensureBuffers(const Grid& g);
    void prepareDevice(const Grid& g);  // ensureBuffers + flush pending uploads
    void uploadStatic(const Grid& g);
    void uploadState(const Grid& g);
    void destroyBuffers();

    Shader m_shader;       // fire.comp  (one simulation tick)
    Shader m_instShader;   // instances.comp (grid -> instance buffer)
    bool m_ready = false;

    GLuint m_terrain = 0, m_treeH = 0, m_moist = 0, m_dens = 0;
    GLuint m_state[2] = {0, 0};
    GLuint m_fuel[2] = {0, 0};
    GLuint m_counter = 0;      // atomic instance counter for buildInstances

    int m_W = 0, m_H = 0;
    int m_gpuCur = 0;
    GLuint m_timer = 0;        // GL_TIME_ELAPSED query, lazily created
    bool m_uploadStatic = true;
    bool m_uploadState = true;
    bool m_hostStale = false;  // GPU advanced past the host grid since last sync
    double m_deviceMs = -1.0;

    std::vector<uint32_t> m_scratch;  // uint32 (GPU) <-> uint8 (host) state
};

} // namespace fw
