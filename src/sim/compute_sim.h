#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <glad/gl.h>

#include "render/gl_shader.h"
#include "sim/simulation.h"

namespace fw {

// GPU backend. The grid lives in ping-pong shader-storage buffers and a compute
// shader advances it entirely on the device. The dispatch is timed with a GL
// timer query (GL_TIME_ELAPSED), so deviceStepMs() reports true GPU kernel time
// independent of the CPU. After each step the new state is read back into the
// host Grid so the existing renderer and determinism checks keep working; that
// readback is deliberately outside the timed region. (A later pass can write the
// instance buffer straight from the GPU and drop the readback entirely.)
class ComputeSimulation final : public ISimulation {
public:
    explicit ComputeSimulation(const std::string& compPath);
    ~ComputeSimulation() override;

    bool ok() const { return m_ready; }

    const char* name() const override { return "Compute shader (GPU)"; }
    void step(Grid& g, const SimParams& p) override;
    double deviceStepMs() const override { return m_deviceMs; }
    void notifyStateChanged() override { m_uploadState = true; }
    void notifyWorldChanged() override { m_uploadStatic = m_uploadState = true; }

private:
    void ensureBuffers(const Grid& g);
    void uploadStatic(const Grid& g);
    void uploadState(const Grid& g);
    void destroyBuffers();

    Shader m_shader;
    bool m_ready = false;

    GLuint m_terrain = 0, m_treeH = 0, m_moist = 0, m_dens = 0;
    GLuint m_state[2] = {0, 0};
    GLuint m_fuel[2] = {0, 0};

    int m_W = 0, m_H = 0;
    int m_gpuCur = 0;
    bool m_uploadStatic = true;
    bool m_uploadState = true;
    double m_deviceMs = -1.0;

    std::vector<uint32_t> m_scratch;  // uint32 (GPU) <-> uint8 (host) state
};

} // namespace fw
