#include "sim/cuda_sim.h"

#include <cstdio>

#include <cuda_runtime.h>
#include <cuda_gl_interop.h>

// CUDA backend implementation. See sim/cuda_sim.h for the design; the two
// kernels below are line-for-line ports of sim/spread.h::step_cell and
// assets/shaders/instances.comp, kept in the same multiply/branch order so the
// device results track the CPU reference just as the compute-shader backend does.

namespace fw {

namespace {

// Minimal error check: log once and carry on (the caller gates on ok()).
#define CU_CHECK(call)                                                         \
    do {                                                                       \
        cudaError_t _e = (call);                                               \
        if (_e != cudaSuccess)                                                 \
            std::fprintf(stderr, "[cuda] %s failed: %s\n", #call,              \
                         cudaGetErrorString(_e));                              \
    } while (0)

constexpr uint32_t UNBURNT = 0u, BURNING = 1u, BURNT = 2u, EMPTY = 3u;

__device__ inline uint32_t hash_u32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16; return x;
}

__device__ inline float rand01(int x, int y, uint32_t tick, uint32_t seed) {
    uint32_t h = hash_u32((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^
                          tick * 83492791u ^ seed);
    return (h >> 8) * (1.0f / 16777216.0f);
}

// Port of step_cell (one tick for one cell), reading the current buffers and
// writing the next.
__global__ void fire_step(const float* terrain, const float* treeH,
                          const float* moist, const float* dens,
                          const uint32_t* stateIn, uint32_t* stateOut,
                          const float* fuelIn, float* fuelOut,
                          int W, int H, uint32_t tick, uint32_t seed,
                          float windX, float windZ, float windGain,
                          float slopeGain, float baseProb, float burnTime,
                          int moore) {
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= W || y >= H) return;
    int i = y * W + x;
    uint32_t s = stateIn[i];

    if (s == EMPTY || s == BURNT) { stateOut[i] = s; fuelOut[i] = 0.0f; return; }

    if (s == BURNING) {
        float f = fuelIn[i] - 1.0f;
        if (f <= 0.0f) { stateOut[i] = BURNT;   fuelOut[i] = 0.0f; }
        else           { stateOut[i] = BURNING; fuelOut[i] = f;   }
        return;
    }

    // UNBURNT: combine ignition chances from every burning neighbour.
    float tElev  = terrain[i];
    float moistF = 1.0f - moist[i];
    float densF  = dens[i];
    float survive = 1.0f;
    int x0 = x > 0 ? x - 1 : x;
    int x1 = x < W - 1 ? x + 1 : x;
    int y0 = y > 0 ? y - 1 : y;
    int y1 = y < H - 1 ? y + 1 : y;
    for (int ny = y0; ny <= y1; ++ny) {
        for (int nx = x0; nx <= x1; ++nx) {
            if (nx == x && ny == y) continue;
            if (moore == 0 && nx != x && ny != y) continue;
            int nb = ny * W + nx;
            if (stateIn[nb] != BURNING) continue;
            float dx = (float)(x - nx);
            float dz = (float)(y - ny);
            float inv = 1.0f / sqrtf(dx * dx + dz * dz);
            dx *= inv; dz *= inv;
            float windF  = expf(windGain * (windX * dx + windZ * dz));
            float slopeF = expf(slopeGain * (tElev - terrain[nb]) * inv);
            float prob = baseProb * windF * slopeF * moistF * densF;
            prob = prob < 0.0f ? 0.0f : (prob > 1.0f ? 1.0f : prob);
            survive *= (1.0f - prob);
        }
    }

    float pIgnite = 1.0f - survive;
    if (pIgnite > 0.0f && rand01(x, y, tick, seed) < pIgnite) {
        stateOut[i] = BURNING;
        fuelOut[i]  = burnTime * (0.5f + dens[i]) * (0.5f + 0.5f * treeH[i]);
    } else {
        stateOut[i] = UNBURNT;
        fuelOut[i]  = 0.0f;
    }
}

// Port of instances.comp: one thread per cell appends a 7-float InstanceData.
__global__ void build_instances(const float* terrain, const float* treeH,
                                const float* dens, const uint32_t* stateIn,
                                const float* fuelIn, float* inst,
                                uint32_t* counter, int W, int H, float spacing,
                                float ox, float oz, float burnTime, int capacity) {
    uint32_t gid = blockIdx.x * blockDim.x + threadIdx.x;
    uint32_t n = (uint32_t)W * (uint32_t)H;
    if (gid >= n) return;

    uint32_t s = stateIn[gid];
    if (s == EMPTY) return;

    uint32_t slot = atomicAdd(counter, 1u);
    if (slot >= (uint32_t)capacity) return;

    int x = (int)(gid % (uint32_t)W);
    int y = (int)(gid / (uint32_t)W);
    float th = treeH[gid];
    float de = dens[gid];
    float denom = burnTime * (0.5f + de) * (0.5f + 0.5f * th);
    float burn  = denom > 0.0f ? fminf(fmaxf(fuelIn[gid] / denom, 0.0f), 1.0f) : 0.0f;

    // Per-tree scatter within the cell (matches the CPU/GLSL instance builders).
    float jx = (rand01(x, y, 0u, 0x1234u) - 0.5f) * spacing * 0.8f;
    float jz = (rand01(x, y, 0u, 0x9abcu) - 0.5f) * spacing * 0.8f;

    uint32_t b = slot * 7u;
    inst[b + 0] = (float)x * spacing - ox + jx;
    inst[b + 1] = terrain[gid];
    inst[b + 2] = (float)y * spacing - oz + jz;
    inst[b + 3] = th;
    inst[b + 4] = 0.55f;
    inst[b + 5] = (float)s;
    inst[b + 6] = burn;
}

} // namespace

CudaSimulation::CudaSimulation() {
    int devices = 0;
    cudaError_t e = cudaGetDeviceCount(&devices);
    if (e != cudaSuccess || devices == 0) {
        std::fprintf(stderr, "[cuda] no CUDA device available (%s)\n",
                     cudaGetErrorString(e));
        return;
    }
    cudaEvent_t start = nullptr, stop = nullptr;
    CU_CHECK(cudaEventCreate(&start));
    CU_CHECK(cudaEventCreate(&stop));
    m_evStart = start;
    m_evStop = stop;
    m_ready = (start && stop);
}

CudaSimulation::~CudaSimulation() {
    destroyBuffers();
    if (m_evStart) cudaEventDestroy((cudaEvent_t)m_evStart);
    if (m_evStop)  cudaEventDestroy((cudaEvent_t)m_evStop);
}

void CudaSimulation::destroyBuffers() {
    if (m_instRes) { cudaGraphicsUnregisterResource(m_instRes); m_instRes = nullptr; }
    m_instVbo = 0;
    cudaFree(m_dTerrain); cudaFree(m_dTreeH); cudaFree(m_dMoist); cudaFree(m_dDens);
    cudaFree(m_dState[0]); cudaFree(m_dState[1]);
    cudaFree(m_dFuel[0]);  cudaFree(m_dFuel[1]);
    cudaFree(m_dCounter);
    m_dTerrain = m_dTreeH = m_dMoist = m_dDens = nullptr;
    m_dState[0] = m_dState[1] = nullptr;
    m_dFuel[0] = m_dFuel[1] = nullptr;
    m_dCounter = nullptr;
}

void CudaSimulation::ensureBuffers(const Grid& g) {
    if (g.W == m_W && g.H == m_H && m_dState[0]) return;
    destroyBuffers();
    m_W = g.W;
    m_H = g.H;
    const size_t n = (size_t)m_W * m_H;
    CU_CHECK(cudaMalloc(&m_dTerrain, n * sizeof(float)));
    CU_CHECK(cudaMalloc(&m_dTreeH,   n * sizeof(float)));
    CU_CHECK(cudaMalloc(&m_dMoist,   n * sizeof(float)));
    CU_CHECK(cudaMalloc(&m_dDens,    n * sizeof(float)));
    CU_CHECK(cudaMalloc(&m_dState[0], n * sizeof(uint32_t)));
    CU_CHECK(cudaMalloc(&m_dState[1], n * sizeof(uint32_t)));
    CU_CHECK(cudaMalloc(&m_dFuel[0],  n * sizeof(float)));
    CU_CHECK(cudaMalloc(&m_dFuel[1],  n * sizeof(float)));
    CU_CHECK(cudaMalloc(&m_dCounter,  sizeof(uint32_t)));
    m_scratch.resize(n);
    m_gpuCur = 0;
    m_uploadStatic = true;
    m_uploadState = true;
}

void CudaSimulation::uploadStatic(const Grid& g) {
    const size_t bytes = (size_t)g.count() * sizeof(float);
    CU_CHECK(cudaMemcpy(m_dTerrain, g.terrain.data(),    bytes, cudaMemcpyHostToDevice));
    CU_CHECK(cudaMemcpy(m_dTreeH,   g.treeHeight.data(), bytes, cudaMemcpyHostToDevice));
    CU_CHECK(cudaMemcpy(m_dMoist,   g.moisture.data(),   bytes, cudaMemcpyHostToDevice));
    CU_CHECK(cudaMemcpy(m_dDens,    g.density.data(),    bytes, cudaMemcpyHostToDevice));
}

void CudaSimulation::uploadState(const Grid& g) {
    const int n = g.count();
    const uint8_t* s = g.curState();
    for (int i = 0; i < n; ++i) m_scratch[i] = s[i];  // uint8 -> uint32
    CU_CHECK(cudaMemcpy(m_dState[m_gpuCur], m_scratch.data(),
                        (size_t)n * sizeof(uint32_t), cudaMemcpyHostToDevice));
    CU_CHECK(cudaMemcpy(m_dFuel[m_gpuCur], g.curFuel(),
                        (size_t)n * sizeof(float), cudaMemcpyHostToDevice));
}

void CudaSimulation::prepareDevice(const Grid& g) {
    ensureBuffers(g);
    if (m_uploadStatic) { uploadStatic(g); m_uploadStatic = false; }
    if (m_uploadState)  { uploadState(g);  m_uploadState = false; }
}

void CudaSimulation::step(Grid& g, const SimParams& p) {
    if (!m_ready) return;
    prepareDevice(g);

    const int rd = m_gpuCur, wr = 1 - m_gpuCur;
    dim3 block(16, 16);
    dim3 grid((g.W + 15) / 16, (g.H + 15) / 16);

    CU_CHECK(cudaEventRecord((cudaEvent_t)m_evStart));
    fire_step<<<grid, block>>>(m_dTerrain, m_dTreeH, m_dMoist, m_dDens,
                               m_dState[rd], m_dState[wr], m_dFuel[rd], m_dFuel[wr],
                               g.W, g.H, g.tick, p.seed, p.windX, p.windZ,
                               p.windGain, p.slopeGain, p.baseProb, p.burnTime,
                               p.moore ? 1 : 0);
    CU_CHECK(cudaEventRecord((cudaEvent_t)m_evStop));
    CU_CHECK(cudaEventSynchronize((cudaEvent_t)m_evStop));
    float ms = 0.0f;
    CU_CHECK(cudaEventElapsedTime(&ms, (cudaEvent_t)m_evStart, (cudaEvent_t)m_evStop));
    m_deviceMs = ms;

    g.swap();           // advance tick (RNG) + keep host ping-pong aligned
    m_gpuCur = wr;
    m_hostStale = true;
}

void CudaSimulation::syncToHost(Grid& g) {
    if (!m_ready || !m_hostStale) return;
    const int n = g.count();
    CU_CHECK(cudaMemcpy(m_scratch.data(), m_dState[m_gpuCur],
                        (size_t)n * sizeof(uint32_t), cudaMemcpyDeviceToHost));
    uint8_t* s = g.curState();
    for (int i = 0; i < n; ++i) s[i] = (uint8_t)m_scratch[i];
    CU_CHECK(cudaMemcpy(g.curFuel(), m_dFuel[m_gpuCur],
                        (size_t)n * sizeof(float), cudaMemcpyDeviceToHost));
    m_hostStale = false;
}

void CudaSimulation::registerVbo(GLuint instVbo) {
    if (m_instVbo == instVbo && m_instRes) return;
    if (m_instRes) { cudaGraphicsUnregisterResource(m_instRes); m_instRes = nullptr; }
    CU_CHECK(cudaGraphicsGLRegisterBuffer(&m_instRes, instVbo,
                                          cudaGraphicsRegisterFlagsWriteDiscard));
    m_instVbo = instVbo;
}

int CudaSimulation::buildInstances(Grid& g, GLuint instVbo, int capacity,
                                   float spacing, float ox, float oz,
                                   const SimParams& p) {
    if (!m_ready) return 0;
    prepareDevice(g);
    registerVbo(instVbo);

    // Map the GL instance VBO so the kernel can write it directly (zero-copy).
    float* dInst = nullptr;
    size_t mappedBytes = 0;
    CU_CHECK(cudaGraphicsMapResources(1, &m_instRes));
    CU_CHECK(cudaGraphicsResourceGetMappedPointer((void**)&dInst, &mappedBytes, m_instRes));

    CU_CHECK(cudaMemset(m_dCounter, 0, sizeof(uint32_t)));

    const int threads = 256;
    const int blocks = (g.count() + threads - 1) / threads;
    build_instances<<<blocks, threads>>>(m_dTerrain, m_dTreeH, m_dDens,
                                         m_dState[m_gpuCur], m_dFuel[m_gpuCur],
                                         dInst, m_dCounter, g.W, g.H, spacing,
                                         ox, oz, p.burnTime, capacity);

    uint32_t count = 0;
    CU_CHECK(cudaMemcpy(&count, m_dCounter, sizeof(uint32_t), cudaMemcpyDeviceToHost));
    CU_CHECK(cudaGraphicsUnmapResources(1, &m_instRes));

    return (int)(count > (uint32_t)capacity ? (uint32_t)capacity : count);
}

} // namespace fw
