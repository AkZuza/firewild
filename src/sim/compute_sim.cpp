#include "sim/compute_sim.h"

#include <chrono>
#include <cstdio>

namespace fw {

namespace {
constexpr GLenum SSBO = GL_SHADER_STORAGE_BUFFER;

GLuint make_buffer(GLsizeiptr bytes, GLenum usage) {
    GLuint b = 0;
    glGenBuffers(1, &b);
    glBindBuffer(SSBO, b);
    glBufferData(SSBO, bytes, nullptr, usage);
    return b;
}
} // namespace

ComputeSimulation::ComputeSimulation(const std::string& compPath) {
    m_ready = m_shader.loadCompute(compPath);
    if (!m_ready) {
        std::fprintf(stderr, "[compute] failed to load %s\n", compPath.c_str());
        return;
    }
}

ComputeSimulation::~ComputeSimulation() {
    destroyBuffers();
}

void ComputeSimulation::destroyBuffers() {
    GLuint all[] = {m_terrain, m_treeH, m_moist, m_dens, m_state[0], m_state[1], m_fuel[0], m_fuel[1]};
    glDeleteBuffers(8, all);
    m_terrain = m_treeH = m_moist = m_dens = 0;
    m_state[0] = m_state[1] = m_fuel[0] = m_fuel[1] = 0;
}

void ComputeSimulation::ensureBuffers(const Grid& g) {
    if (g.W == m_W && g.H == m_H && m_state[0] != 0) return;
    destroyBuffers();
    m_W = g.W;
    m_H = g.H;
    const GLsizeiptr n = static_cast<GLsizeiptr>(m_W) * m_H;
    m_terrain = make_buffer(n * sizeof(float), GL_STATIC_DRAW);
    m_treeH   = make_buffer(n * sizeof(float), GL_STATIC_DRAW);
    m_moist   = make_buffer(n * sizeof(float), GL_STATIC_DRAW);
    m_dens    = make_buffer(n * sizeof(float), GL_STATIC_DRAW);
    m_state[0] = make_buffer(n * sizeof(uint32_t), GL_DYNAMIC_DRAW);
    m_state[1] = make_buffer(n * sizeof(uint32_t), GL_DYNAMIC_DRAW);
    m_fuel[0]  = make_buffer(n * sizeof(float), GL_DYNAMIC_DRAW);
    m_fuel[1]  = make_buffer(n * sizeof(float), GL_DYNAMIC_DRAW);
    m_scratch.resize(static_cast<size_t>(n));
    m_gpuCur = 0;
    m_uploadStatic = true;
    m_uploadState = true;
}

void ComputeSimulation::uploadStatic(const Grid& g) {
    const GLsizeiptr bytes = static_cast<GLsizeiptr>(g.count()) * sizeof(float);
    glBindBuffer(SSBO, m_terrain); glBufferSubData(SSBO, 0, bytes, g.terrain.data());
    glBindBuffer(SSBO, m_treeH);   glBufferSubData(SSBO, 0, bytes, g.treeHeight.data());
    glBindBuffer(SSBO, m_moist);   glBufferSubData(SSBO, 0, bytes, g.moisture.data());
    glBindBuffer(SSBO, m_dens);    glBufferSubData(SSBO, 0, bytes, g.density.data());
}

void ComputeSimulation::uploadState(const Grid& g) {
    const int n = g.count();
    const uint8_t* s = g.curState();
    for (int i = 0; i < n; ++i) m_scratch[i] = s[i];
    glBindBuffer(SSBO, m_state[m_gpuCur]);
    glBufferSubData(SSBO, 0, static_cast<GLsizeiptr>(n) * sizeof(uint32_t), m_scratch.data());
    glBindBuffer(SSBO, m_fuel[m_gpuCur]);
    glBufferSubData(SSBO, 0, static_cast<GLsizeiptr>(n) * sizeof(float), g.curFuel());
}

void ComputeSimulation::step(Grid& g, const SimParams& p) {
    if (!m_ready) return;
    ensureBuffers(g);
    if (m_uploadStatic) { uploadStatic(g); m_uploadStatic = false; }
    if (m_uploadState)  { uploadState(g);  m_uploadState = false; }

    const int rd = m_gpuCur, wr = 1 - m_gpuCur;
    m_shader.use();
    glBindBufferBase(SSBO, 0, m_terrain);
    glBindBufferBase(SSBO, 1, m_treeH);
    glBindBufferBase(SSBO, 2, m_moist);
    glBindBufferBase(SSBO, 3, m_dens);
    glBindBufferBase(SSBO, 4, m_state[rd]);
    glBindBufferBase(SSBO, 5, m_state[wr]);
    glBindBufferBase(SSBO, 6, m_fuel[rd]);
    glBindBufferBase(SSBO, 7, m_fuel[wr]);

    m_shader.setInt("uW", g.W);
    m_shader.setInt("uH", g.H);
    m_shader.setUint("uTick", g.tick);
    m_shader.setUint("uSeed", p.seed);
    m_shader.setVec2("uWind", glm::vec2(p.windX, p.windZ));
    m_shader.setFloat("uWindGain", p.windGain);
    m_shader.setFloat("uSlopeGain", p.slopeGain);
    m_shader.setFloat("uBaseProb", p.baseProb);
    m_shader.setFloat("uBurnTime", p.burnTime);
    m_shader.setInt("uMoore", p.moore ? 1 : 0);

    // Time the dispatch itself: drain prior GPU work, dispatch, wait for it to
    // finish. Wall-clock around a flushed dispatch is robust across drivers
    // (Mesa's GL_TIME_ELAPSED returned 0 here) and excludes the readback below.
    const GLuint gx = (g.W + 15) / 16, gy = (g.H + 15) / 16;
    glFinish();
    auto t0 = std::chrono::steady_clock::now();
    glDispatchCompute(gx, gy, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);
    glFinish();
    auto t1 = std::chrono::steady_clock::now();
    m_deviceMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    // Read the new generation back into the host grid (outside the timed region).
    const int n = g.count();
    glBindBuffer(SSBO, m_state[wr]);
    glGetBufferSubData(SSBO, 0, static_cast<GLsizeiptr>(n) * sizeof(uint32_t), m_scratch.data());
    uint8_t* ns = g.nextState();
    for (int i = 0; i < n; ++i) ns[i] = static_cast<uint8_t>(m_scratch[i]);
    glBindBuffer(SSBO, m_fuel[wr]);
    glGetBufferSubData(SSBO, 0, static_cast<GLsizeiptr>(n) * sizeof(float), g.nextFuel());

    g.swap();              // host mirrors the GPU ping-pong
    m_gpuCur = wr;
}

} // namespace fw
