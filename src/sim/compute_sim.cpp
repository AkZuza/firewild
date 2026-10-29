#include "sim/compute_sim.h"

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

ComputeSimulation::ComputeSimulation(const std::string& stepPath,
                                     const std::string& instancePath) {
    m_ready = m_shader.loadCompute(stepPath) && m_instShader.loadCompute(instancePath);
    if (!m_ready) {
        std::fprintf(stderr, "[compute] failed to load %s / %s\n",
                     stepPath.c_str(), instancePath.c_str());
        return;
    }
    glGenBuffers(1, &m_counter);
    glBindBuffer(SSBO, m_counter);
    glBufferData(SSBO, sizeof(uint32_t), nullptr, GL_DYNAMIC_READ);
}

ComputeSimulation::~ComputeSimulation() {
    destroyBuffers();
    if (m_counter) glDeleteBuffers(1, &m_counter);
    if (m_timer) glDeleteQueries(1, &m_timer);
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

void ComputeSimulation::prepareDevice(const Grid& g) {
    ensureBuffers(g);
    if (m_uploadStatic) { uploadStatic(g); m_uploadStatic = false; }
    if (m_uploadState)  { uploadState(g);  m_uploadState = false; }
}

void ComputeSimulation::step(Grid& g, const SimParams& p) {
    if (!m_ready) return;
    prepareDevice(g);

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

    // Time just the dispatch with an asynchronous GL_TIME_ELAPSED query. Unlike
    // the previous glFinish-bracketed wall-clock, this needs no pre-dispatch
    // pipeline drain and no post-dispatch stall: the GPU records the elapsed
    // kernel time itself, and we read it after the readback below (which has
    // already synced), so timing costs the CPU nothing. (NVIDIA reports real
    // nanoseconds here; Mesa historically returned 0, hence the old fallback.)
    const GLuint gx = (g.W + 15) / 16, gy = (g.H + 15) / 16;
    if (!m_timer) glGenQueries(1, &m_timer);
    glBeginQuery(GL_TIME_ELAPSED, m_timer);
    glDispatchCompute(gx, gy, 1);
    glEndQuery(GL_TIME_ELAPSED);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    // The new generation now lives in m_state[wr]/m_fuel[wr] on the device. We
    // no longer copy it back to the host every step -- the renderer builds its
    // instance buffer straight from the device (buildInstances), and the host
    // grid is resynced only on demand (syncToHost). g.swap() still advances the
    // tick (the per-cell RNG depends on it) and keeps the host ping-pong in step.
    GLuint64 elapsedNs = 0;
    glGetQueryObjectui64v(m_timer, GL_QUERY_RESULT, &elapsedNs);  // waits on the kernel
    m_deviceMs = static_cast<double>(elapsedNs) / 1.0e6;

    g.swap();
    m_gpuCur = wr;
    m_hostStale = true;    // host grid now lags the device until syncToHost
}

void ComputeSimulation::syncToHost(Grid& g) {
    if (!m_ready || !m_hostStale) return;
    const int n = g.count();
    glBindBuffer(SSBO, m_state[m_gpuCur]);
    glGetBufferSubData(SSBO, 0, static_cast<GLsizeiptr>(n) * sizeof(uint32_t), m_scratch.data());
    uint8_t* s = g.curState();
    for (int i = 0; i < n; ++i) s[i] = static_cast<uint8_t>(m_scratch[i]);
    glBindBuffer(SSBO, m_fuel[m_gpuCur]);
    glGetBufferSubData(SSBO, 0, static_cast<GLsizeiptr>(n) * sizeof(float), g.curFuel());
    m_hostStale = false;
}

int ComputeSimulation::buildInstances(Grid& g, GLuint instVbo, int capacity,
                                      float spacing, float ox, float oz,
                                      const SimParams& p) {
    if (!m_ready) return 0;
    prepareDevice(g);  // make sure the device grid is current (first frame / after edits)

    // Zero the instance counter, then let one thread per cell append its tree.
    const uint32_t zero = 0;
    glBindBuffer(SSBO, m_counter);
    glBufferSubData(SSBO, 0, sizeof(uint32_t), &zero);

    m_instShader.use();
    glBindBufferBase(SSBO, 0, m_terrain);
    glBindBufferBase(SSBO, 1, m_treeH);
    glBindBufferBase(SSBO, 3, m_dens);
    glBindBufferBase(SSBO, 4, m_state[m_gpuCur]);
    glBindBufferBase(SSBO, 6, m_fuel[m_gpuCur]);
    glBindBufferBase(SSBO, 8, instVbo);     // written as an SSBO, drawn as a VBO
    glBindBufferBase(SSBO, 9, m_counter);

    m_instShader.setInt("uW", g.W);
    m_instShader.setInt("uH", g.H);
    m_instShader.setFloat("uSpacing", spacing);
    m_instShader.setFloat("uOx", ox);
    m_instShader.setFloat("uOz", oz);
    m_instShader.setFloat("uBurnTime", p.burnTime);
    m_instShader.setInt("uCapacity", capacity);

    const GLuint groups = (static_cast<GLuint>(g.count()) + 255) / 256;
    glDispatchCompute(groups, 1, 1);
    // Make the writes visible both to the pending readback and to vertex fetch.
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    uint32_t count = 0;
    glBindBuffer(SSBO, m_counter);
    glGetBufferSubData(SSBO, 0, sizeof(uint32_t), &count);
    return static_cast<int>(count > static_cast<uint32_t>(capacity)
                                ? static_cast<uint32_t>(capacity) : count);
}

} // namespace fw
