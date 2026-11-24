#include "core/app.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <imgui.h>

#include "render/mesh.h"
#include "render/terrain.h"
#include "sim/compute_sim.h"
#include "sim/serial_sim.h"
#include "sim/spread.h"
#include "sim/thread_sim.h"
#ifdef FIREWILD_HAS_CUDA
#include "sim/cuda_sim.h"
#endif

namespace fw {

namespace {
std::string asset(const char* rel) { return std::string(FIREWILD_ASSET_DIR) + "/" + rel; }
double now_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
} // namespace

bool App::init(GLFWwindow* window, float aspect) {
    m_window = window;

    m_backends.push_back(std::make_unique<SerialSimulation>());
    // Three OpenMP scheduling policies, so the imbalanced-workload comparison is
    // visible head to head (see OpenMPSimulation).
    m_backends.push_back(std::make_unique<OpenMPSimulation>(OmpSchedule::Static));
    m_backends.push_back(std::make_unique<OpenMPSimulation>(OmpSchedule::Dynamic));
    m_backends.push_back(std::make_unique<OpenMPSimulation>(OmpSchedule::Guided));
    m_backends.push_back(std::make_unique<ThreadedSimulation>());
    {
        auto gpu = std::make_unique<ComputeSimulation>(asset("shaders/fire.comp"),
                                                       asset("shaders/instances.comp"));
        if (gpu->ok()) m_backends.push_back(std::move(gpu));
        else std::fprintf(stderr, "[app] compute backend unavailable, skipping\n");
    }
#ifdef FIREWILD_HAS_CUDA
    {
        auto cuda = std::make_unique<CudaSimulation>();
        if (cuda->ok()) m_backends.push_back(std::move(cuda));
        else std::fprintf(stderr, "[app] CUDA backend unavailable, skipping\n");
    }
#endif

    if (!m_shader.load(asset("shaders/tree.vert"), asset("shaders/tree.frag")) ||
        !m_meshShader.load(asset("shaders/mesh.vert"), asset("shaders/mesh.frag")) ||
        !m_skyShader.load(asset("shaders/sky.vert"), asset("shaders/sky.frag"))) {
        std::fprintf(stderr, "[app] shader load failed\n");
        return false;
    }
    glGenVertexArrays(1, &m_skyVao);  // empty VAO for the attributeless sky pass
    if (!m_bloom.init(std::string(FIREWILD_ASSET_DIR)))
        m_bloomOn = false;  // fall back to direct rendering if bloom won't load

    m_pinShader.load(asset("shaders/pin.vert"), asset("shaders/pin.frag"));
    glGenVertexArrays(1, &m_pinVao);

    m_animalShader.load(asset("shaders/animal.vert"), asset("shaders/animal.frag"));
    m_animalMesh = make_animal();
    m_animalRenderer.upload(m_animalMesh);

    // Use the procedural layered conifer by default; FIREWILD_TREE_OBJ=1 loads a
    // real model from assets/models/tree.obj instead.
    if (std::getenv("FIREWILD_TREE_OBJ") && load_obj(asset("models/tree.obj"), m_mesh))
        std::printf("[app] loaded model assets/models/tree.obj (%zu verts)\n", m_mesh.vertices.size());
    else {
        m_mesh = make_tree();
        std::printf("[app] using procedural layered conifer (FIREWILD_TREE_OBJ=1 to use the OBJ)\n");
    }

    buildWorld();  // needs grid size to size the instance buffer
    m_renderer.create(m_mesh, m_grid.count());
    rebuildInstances();

    // Optional: start on a specific backend (0=Serial..3=Compute), for demos/tests.
    if (const char* bsel = std::getenv("FIREWILD_BACKEND")) {
        int i = std::atoi(bsel);
        if (i >= 0 && i < static_cast<int>(m_backends.size())) {
            m_backend = i;
            m_backends[i]->notifyStateChanged();
        }
    }
    (void)aspect;
    return true;
}

void App::buildWorld() {
    generate(m_grid, m_pendingW, m_pendingH, m_worldSeed);
    // Keep an unscaled copy of the heightfield so Q/E can rescale relief without
    // drift, and start each new world at natural relief.
    m_baseTerrain = m_grid.terrain;
    m_baseWaterLevel = m_grid.waterLevel;
    m_reliefScale = 1.0f;
    // Ground + water follow the freshly generated heightfield.
    m_terrain.upload(make_terrain(m_grid, m_spacing));
    m_water.upload(make_water(m_grid, m_spacing));
    // Centre the camera over the field and frame it.
    m_cam.target = glm::vec3(0, 1.0f, 0);
    m_cam.distance = std::max(m_pendingW, m_pendingH) * m_spacing * 0.6f;
    // Light the first fire at the centre so there's always something to watch.
    ignite(m_grid, m_pendingW / 2, m_pendingH / 2, m_params);
    m_stepAccum = 0.0;
    m_paused = (std::getenv("FIREWILD_AUTOPLAY") == nullptr);  // auto-run for demos/tests
    m_instancesDirty = true;
    for (auto& b : m_backends) b->notifyWorldChanged();  // GPU re-uploads static+state
    spawnAnimals();  // scatter a fresh herd over the new land
}

void App::rebuildInstances() {
    const int W = m_grid.W, H = m_grid.H;
    const float ox = (W - 1) * 0.5f * m_spacing;
    const float oz = (H - 1) * 0.5f * m_spacing;

    // GPU backend: build the instance buffer on-device and skip the CPU scan and
    // the host grid entirely (the step left the grid on the GPU).
    if (auto* gpu = dynamic_cast<ComputeSimulation*>(m_backends[m_backend].get())) {
        int count = gpu->buildInstances(m_grid, m_renderer.instanceBuffer(),
                                        m_renderer.capacity(), m_spacing, ox, oz, m_params);
        m_renderer.setCount(count);
        m_instancesDirty = false;
        return;
    }
#ifdef FIREWILD_HAS_CUDA
    if (auto* gpu = dynamic_cast<CudaSimulation*>(m_backends[m_backend].get())) {
        int count = gpu->buildInstances(m_grid, m_renderer.instanceBuffer(),
                                        m_renderer.capacity(), m_spacing, ox, oz, m_params);
        m_renderer.setCount(count);
        m_instancesDirty = false;
        return;
    }
#endif

    m_instances.clear();
    m_instances.reserve(m_grid.count());
    const uint8_t* st = m_grid.curState();
    const float* fu = m_grid.curFuel();
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const int i = m_grid.idx(x, y);
            if (static_cast<Cell>(st[i]) == Cell::Empty) continue;
            // Scatter each tree within its cell so the forest isn't a rigid
            // grid. Deterministic per cell and matched in the GPU/CUDA instance
            // builders, so the look is identical across backends.
            float jx = (rand01(x, y, 0u, 0x1234u) - 0.5f) * m_spacing * 0.8f;
            float jz = (rand01(x, y, 0u, 0x9abcu) - 0.5f) * m_spacing * 0.8f;
            InstanceData d;
            d.offset = glm::vec3(x * m_spacing - ox + jx, m_grid.terrain[i],
                                 y * m_spacing - oz + jz);
            d.scale = glm::vec2(m_grid.treeHeight[i], 0.55f);
            d.state = static_cast<float>(st[i]);
            float denom = ignite_fuel(m_grid, m_params, i);
            d.burn = denom > 0 ? std::min(fu[i] / denom, 1.0f) : 0.0f;
            m_instances.push_back(d);
        }
    }
    m_renderer.updateInstances(m_instances.data(), static_cast<int>(m_instances.size()));
    m_instancesDirty = false;
}

void App::applyRelief() {
    // Scale the stored heightfield into the live grid, then rebuild the ground
    // and water meshes. The sim reads terrain for slope, so steeper relief makes
    // fire climb faster; the GPU backend re-uploads its static terrain buffer
    // (notifyStaticChanged) while leaving any in-progress fire untouched.
    const int n = m_grid.count();
    for (int i = 0; i < n; ++i) m_grid.terrain[i] = m_baseTerrain[i] * m_reliefScale;
    m_grid.waterLevel = m_baseWaterLevel * m_reliefScale;
    m_terrain.upload(make_terrain(m_grid, m_spacing));
    m_water.upload(make_water(m_grid, m_spacing));
    for (auto& b : m_backends) b->notifyStaticChanged();
    m_instancesDirty = true;  // tree base heights follow the new terrain
}

float App::terrainHeightAt(float wx, float wz) const {
    // Inverse of the instance placement in rebuildInstances(): world XZ -> cell.
    const float ox = (m_grid.W - 1) * 0.5f * m_spacing;
    const float oz = (m_grid.H - 1) * 0.5f * m_spacing;
    int gx = static_cast<int>(std::lround((wx + ox) / m_spacing));
    int gz = static_cast<int>(std::lround((wz + oz) / m_spacing));
    gx = std::clamp(gx, 0, m_grid.W - 1);
    gz = std::clamp(gz, 0, m_grid.H - 1);
    float h = m_grid.terrain[m_grid.idx(gx, gz)];
    return std::max(h, m_grid.waterLevel);  // stand on the water surface, don't sink
}

void App::toggleWalk() {
    if (m_camMode == CamMode::Orbit) {
        // Drop in at the point the orbit camera was looking at, facing the fire.
        m_walkPos = glm::vec3(m_cam.target.x,
                              terrainHeightAt(m_cam.target.x, m_cam.target.z),
                              m_cam.target.z);
        m_walkYaw = m_cam.yaw;
        m_walkPitch = -0.1f;
        m_camMode = CamMode::Walk;
    } else {
        m_camMode = CamMode::Orbit;
    }
}

void App::dropPin() {
    glm::vec3 p;
    if (m_camMode == CamMode::Walk) {
        p = glm::vec3(m_walkPos.x, terrainHeightAt(m_walkPos.x, m_walkPos.z), m_walkPos.z);
    } else {
        p = glm::vec3(m_cam.target.x, terrainHeightAt(m_cam.target.x, m_cam.target.z),
                      m_cam.target.z);
    }
    m_pins.push_back(p);
    std::printf("[pin] dropped at (%.1f, %.1f, %.1f)  [%zu total]\n",
                p.x, p.y, p.z, m_pins.size());
}

void App::drawPins(const glm::mat4& viewProj, const glm::vec3& camRight) {
    if (m_pins.empty() || m_pinShader.id() == 0) return;
    m_pinShader.use();
    m_pinShader.setMat4("uViewProj", viewProj);
    m_pinShader.setVec3("uRight", camRight);
    m_pinShader.setFloat("uWidth", 0.9f);
    m_pinShader.setFloat("uHeight", 7.0f);
    m_pinShader.setFloat("uTime", m_time);
    m_pinShader.setVec3("uColor", glm::vec3(0.25f, 0.8f, 1.0f));  // cyan beacon

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);  // additive -> glows, feeds the bloom pass
    glDepthMask(GL_FALSE);              // read depth (occlude behind hills), no write
    glBindVertexArray(m_pinVao);
    for (const glm::vec3& p : m_pins) {
        m_pinShader.setVec3("uPinPos", p);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

bool App::igniteAtNDC(float ndcx, float ndcy) {
    if (!m_haveView) return false;

    // Clip -> a world ray (near and far points through the pixel).
    glm::mat4 inv = glm::inverse(m_lastViewProj);
    glm::vec4 pn = inv * glm::vec4(ndcx, ndcy, -1.0f, 1.0f);
    glm::vec4 pf = inv * glm::vec4(ndcx, ndcy, 1.0f, 1.0f);
    glm::vec3 origin = glm::vec3(pn) / pn.w;
    glm::vec3 dir = glm::normalize(glm::vec3(pf) / pf.w - origin);

    // Sphere-trace the heightfield from above: step by the gap to the ground.
    glm::vec3 p = origin;
    bool hit = false;
    float t = 0.0f;
    for (int i = 0; i < 256; ++i) {
        p = origin + dir * t;
        float gap = p.y - terrainHeightAt(p.x, p.z);
        if (gap < 0.1f) { hit = true; break; }
        t += std::max(0.4f, gap * 0.7f);
        if (t > 3000.0f) break;
    }
    if (!hit) return false;

    const float ox = (m_grid.W - 1) * 0.5f * m_spacing;
    const float oz = (m_grid.H - 1) * 0.5f * m_spacing;
    int gx = std::clamp(static_cast<int>(std::lround((p.x + ox) / m_spacing)), 0, m_grid.W - 1);
    int gz = std::clamp(static_cast<int>(std::lround((p.z + oz) / m_spacing)), 0, m_grid.H - 1);

    // Light a small brush around the hit (ignite() ignores water/out-of-bounds).
    m_backends[m_backend]->syncToHost(m_grid);  // onto the live fire state
    for (int dz = -m_burnBrush; dz <= m_burnBrush; ++dz)
        for (int dx = -m_burnBrush; dx <= m_burnBrush; ++dx)
            ignite(m_grid, gx + dx, gz + dz, m_params);
    for (auto& b : m_backends) b->notifyStateChanged();
    m_instancesDirty = true;
    return true;
}

void App::igniteAtCursor() {
    if (!m_haveView) return;
    double mx = 0.0, my = 0.0;
    glfwGetCursorPos(m_window, &mx, &my);
    int ww = 0, wh = 0;
    glfwGetWindowSize(m_window, &ww, &wh);
    if (ww <= 0 || wh <= 0) return;
    igniteAtNDC(2.0f * static_cast<float>(mx) / ww - 1.0f,
                1.0f - 2.0f * static_cast<float>(my) / wh);
}

void App::spawnAnimals() {
    m_animals.clear();
    if (m_animalCount <= 0 || m_grid.count() == 0) return;
    const float ox = (m_grid.W - 1) * 0.5f * m_spacing;
    const float oz = (m_grid.H - 1) * 0.5f * m_spacing;
    for (int i = 0; i < m_animalCount; ++i) {
        Animal a;
        // Pick a land cell (above the water line); a few tries, else fall back.
        int gx = m_grid.W / 2, gz = m_grid.H / 2;
        for (int t = 0; t < 16; ++t) {
            int cx = std::clamp(static_cast<int>(rand01(i * 8 + t, 1, 0u, m_worldSeed) * m_grid.W),
                                0, m_grid.W - 1);
            int cz = std::clamp(static_cast<int>(rand01(i * 8 + t, 2, 0u, m_worldSeed) * m_grid.H),
                                0, m_grid.H - 1);
            if (m_grid.terrain[m_grid.idx(cx, cz)] >= m_grid.waterLevel) { gx = cx; gz = cz; break; }
        }
        a.pos = glm::vec3(gx * m_spacing - ox, 0.0f, gz * m_spacing - oz);
        a.pos.y = terrainHeightAt(a.pos.x, a.pos.z);
        a.heading = rand01(i, 3, 0u, m_worldSeed) * 6.2831853f;
        a.phase = rand01(i, 4, 0u, m_worldSeed);
        a.scale = 0.9f + 0.5f * rand01(i, 5, 0u, m_worldSeed);
        float sh = 0.82f + 0.36f * rand01(i, 6, 0u, m_worldSeed);  // brown shade variety
        a.tint = glm::vec3(sh, sh * 0.96f, sh * 0.9f);
        a.speed = 2.5f;
        m_animals.push_back(a);
    }
    m_deerLost = 0;
}

void App::updateAnimals(float dt) {
    if (m_animals.empty()) return;
    const float ox = (m_grid.W - 1) * 0.5f * m_spacing;
    const float oz = (m_grid.H - 1) * 0.5f * m_spacing;
    const uint8_t* st = m_grid.curState();
    auto rawTerrain = [&](float wx, float wz) {
        int cx = std::clamp(static_cast<int>(std::lround((wx + ox) / m_spacing)), 0, m_grid.W - 1);
        int cz = std::clamp(static_cast<int>(std::lround((wz + oz) / m_spacing)), 0, m_grid.H - 1);
        return m_grid.terrain[m_grid.idx(cx, cz)];
    };
    auto burningAround = [&](int cx, int cz, int rad) {
        for (int dz = -rad; dz <= rad; ++dz)
            for (int dx = -rad; dx <= rad; ++dx) {
                int gx = cx + dx, gz = cz + dz;
                if (gx < 0 || gz < 0 || gx >= m_grid.W || gz >= m_grid.H) continue;
                if (static_cast<Cell>(st[m_grid.idx(gx, gz)]) == Cell::Burning) return true;
            }
        return false;
    };

    for (Animal& a : m_animals) {
        if (!a.alive) { a.deadT += dt; continue; }  // carcass: just age it

        int cx = std::clamp(static_cast<int>(std::lround((a.pos.x + ox) / m_spacing)), 0, m_grid.W - 1);
        int cz = std::clamp(static_cast<int>(std::lround((a.pos.z + oz) / m_spacing)), 0, m_grid.H - 1);

        // Scan the neighbourhood for fire; flee its centroid if any is near.
        const int R = 9;
        float sx = 0.0f, sz = 0.0f;
        int bn = 0;
        for (int dz = -R; dz <= R; ++dz)
            for (int dx = -R; dx <= R; ++dx) {
                int gx = cx + dx, gz = cz + dz;
                if (gx < 0 || gz < 0 || gx >= m_grid.W || gz >= m_grid.H) continue;
                if (static_cast<Cell>(st[m_grid.idx(gx, gz)]) == Cell::Burning) {
                    sx += gx; sz += gz; ++bn;
                }
            }

        float desired = a.heading, targetSpeed = 2.4f, turn = 1.6f;
        if (bn > 0) {
            float bxw = (sx / bn) * m_spacing - ox;
            float bzw = (sz / bn) * m_spacing - oz;
            glm::vec2 away(a.pos.x - bxw, a.pos.z - bzw);
            if (glm::length(away) > 1e-4f) away = glm::normalize(away);
            desired = std::atan2(away.y, away.x);
            targetSpeed = 10.0f;
            turn = 3.5f;
            a.fleeing = true;
        } else {
            a.heading += std::sin(m_time * 0.6f + a.phase * 6.2831853f) * 0.9f * dt;  // weave
            desired = a.heading;
            a.fleeing = false;
        }

        // Steer toward the desired heading by the shortest angle.
        float d = desired - a.heading;
        while (d > 3.14159265f) d -= 6.2831853f;
        while (d < -3.14159265f) d += 6.2831853f;
        a.heading += std::clamp(d, -turn * dt, turn * dt);
        a.speed += (targetSpeed - a.speed) * std::min(1.0f, dt * 3.0f);

        glm::vec3 fwd(std::cos(a.heading), 0.0f, std::sin(a.heading));
        glm::vec3 cand = a.pos + fwd * (a.speed * dt);
        cand.x = std::clamp(cand.x, -ox, ox);
        cand.z = std::clamp(cand.z, -oz, oz);
        if (rawTerrain(cand.x, cand.z) < m_grid.waterLevel)
            a.heading += 2.3f;  // shoreline -> turn back from the water
        else {
            a.pos.x = cand.x;
            a.pos.z = cand.z;
        }
        a.pos.y = terrainHeightAt(a.pos.x, a.pos.z);
        a.phase += dt;

        // Caught in the blaze: if fire reaches the deer's own cell, it dies.
        int ncx = std::clamp(static_cast<int>(std::lround((a.pos.x + ox) / m_spacing)), 0, m_grid.W - 1);
        int ncz = std::clamp(static_cast<int>(std::lround((a.pos.z + oz) / m_spacing)), 0, m_grid.H - 1);
        if (burningAround(ncx, ncz, 1)) {
            a.alive = false;
            a.deadT = 0.0f;
            a.speed = 0.0f;
            ++m_deerLost;
        }
    }

    // Remove carcasses once they have fully charred and sunk away.
    m_animals.erase(std::remove_if(m_animals.begin(), m_animals.end(),
                                   [](const Animal& a) { return !a.alive && a.deadT > 5.0f; }),
                    m_animals.end());
}

void App::drawAnimals(const glm::mat4& view, const glm::mat4& proj,
                      const glm::vec3& sun, const glm::vec3& camPos,
                      const glm::vec3& fog) {
    if (!m_showAnimals || m_animals.empty() || !m_animalRenderer.valid()) return;
    m_animalShader.use();
    m_animalShader.setMat4("uView", view);
    m_animalShader.setMat4("uProj", proj);
    m_animalShader.setVec3("uLightDir", sun);
    m_animalShader.setVec3("uCamPos", camPos);
    m_animalShader.setVec3("uFogColor", fog);
    for (const Animal& a : m_animals) {
        // Bob up and down a little while moving to fake a gait.
        float bob = a.alive ? std::sin(m_time * 8.0f + a.phase * 6.2831853f) * 0.05f *
                                  std::min(a.speed / 6.0f, 1.0f)
                            : 0.0f;
        float shrink = a.alive ? 1.0f : (1.0f - glm::smoothstep(4.0f, 5.0f, a.deadT));
        glm::mat4 M(1.0f);
        M = glm::translate(M, a.pos + glm::vec3(0.0f, bob, 0.0f));
        M = glm::rotate(M, -a.heading, glm::vec3(0, 1, 0));
        if (!a.alive) {
            float fall = std::min(a.deadT / 0.6f, 1.0f) * 1.45f;  // collapse onto its side
            M = glm::rotate(M, fall, glm::vec3(1, 0, 0));
        }
        M = glm::scale(M, glm::vec3(a.scale * shrink));
        m_animalShader.setMat4("uModel", M);

        // Dead deer char from their coat colour toward black.
        glm::vec3 tint = a.alive ? a.tint
                                 : glm::mix(a.tint, glm::vec3(0.09f, 0.07f, 0.06f),
                                            std::min(a.deadT * 1.6f, 1.0f));
        m_animalShader.setVec3("uTint", tint);
        m_animalRenderer.draw();
    }
}

void App::stepOnce() {
    auto* b = m_backends[m_backend].get();
    double t0 = now_ms();
    b->step(m_grid, m_params);
    double wall = now_ms() - t0;
    double dev = b->deviceStepMs();            // >= 0 for GPU backends
    double dt = dev >= 0.0 ? dev : wall;
    m_lastStepMs = dt;
    m_avgStepMs = m_avgStepMs == 0.0 ? dt : m_avgStepMs * 0.9 + dt * 0.1;
    m_instancesDirty = true;
}

void App::runBenchmark() {
    // Fair timing of the current backend on the live grid: non-destructive
    // (the scene is restored afterwards), warmed up, and averaged over trials
    // with a reported spread. See sim/benchmark.h for why each of those matters.
    auto* b = m_backends[m_backend].get();
    m_benchResult = benchmark_backend(*b, m_grid, m_params, m_bench);
    m_haveBenchResult = true;
    m_lastStepMs = m_benchResult.medianMs;
    m_avgStepMs = m_benchResult.medianMs;
    // The grid was restored to its pre-benchmark state; make sure the GPU device
    // copy and the rendered instances match it again.
    b->notifyStateChanged();
    m_instancesDirty = true;
}

void App::runVerify() {
    // Compare every backend against the serial reference on the live grid, from
    // an identical snapshot. Non-destructive: the scene is restored afterwards.
    std::vector<ISimulation*> sims;
    sims.reserve(m_backends.size());
    for (auto& b : m_backends) sims.push_back(b.get());
    m_verify = verify_backends(sims, m_grid, m_params, m_verifySteps);
    m_backends[m_backend]->notifyStateChanged();  // grid was restored to snapshot
    m_instancesDirty = true;
}

bool App::runEnvVerify() {
    const char* env = std::getenv("FIREWILD_VERIFY");
    if (!env) return false;

    int size = std::atoi(env);
    if (size < 8) size = 512;  // "1"/empty -> default

    // Build a throwaway world and prime a developed fire so the check exercises
    // real spread, then verify every backend against the serial reference.
    Grid g;
    generate(g, size, size, m_worldSeed);
    reset_state(g);
    ignite(g, size / 2, size / 2, m_params);
    SerialSimulation primer;
    for (int i = 0; i < 60; ++i) primer.step(g, m_params);

    std::vector<ISimulation*> sims;
    for (auto& b : m_backends) { b->notifyWorldChanged(); sims.push_back(b.get()); }
    auto rows = verify_backends(sims, g, m_params, m_verifySteps);

    std::printf("[verify] %d^2 grid, %d steps from a primed fire:\n", size, m_verifySteps);
    std::printf("%-22s %10s %14s %18s  %s\n",
                "backend", "diffCells", "maxFuelDiff", "checksum", "match");
    bool allMatch = true;
    for (const auto& r : rows) {
        std::printf("%-22s %10d %14.3g %18llx  %s\n",
                    r.backend.c_str(), r.diffCells, r.maxFuelDiff,
                    static_cast<unsigned long long>(r.checksum),
                    r.match ? "yes" : "NO");
        allMatch = allMatch && r.match;
    }
    std::printf("[verify] %s\n", allMatch
                    ? "all backends reproduce the serial reference exactly."
                    : "MISMATCH: a backend diverged from serial.");
    return true;
}

bool App::runEnvShot(int fbW, int fbH) {
    const char* env = std::getenv("FIREWILD_SHOT");
    if (!env) return false;
    std::string path = *env ? env : "shot.ppm";
    if (fbW <= 0 || fbH <= 0) { fbW = 1600; fbH = 900; }

    int steps = 90;
    if (const char* s = std::getenv("FIREWILD_SHOT_STEPS")) {
        int v = std::atoi(s);
        if (v >= 0) steps = v;
    }

    // Develop the fire so the frame is dramatic, then pick a lively flicker phase.
    for (int i = 0; i < steps; ++i) stepOnce();
    m_time = 1.7f;
    if (m_instancesDirty) rebuildInstances();

    const char* view = std::getenv("FIREWILD_SHOT_VIEW");
    if (view && std::string(view) == "walk") {
        // Stand on the land a little back from the fire and look toward it, with
        // a couple of pins dropped (one on the blaze, one just ahead).
        m_camMode = CamMode::Walk;
        m_walkPos = glm::vec3(4.0f, 0.0f, -34.0f);
        m_walkPos.y = terrainHeightAt(m_walkPos.x, m_walkPos.z);
        m_walkYaw = 1.5f;
        m_walkPitch = -0.06f;
        // Stage a few deer in view ahead of the camera for the screenshot.
        m_animals.clear();
        for (int k = 0; k < 4; ++k) {
            Animal a;
            a.pos = glm::vec3(-1.5f + k * 2.3f, 0.0f, -29.0f - (k % 2) * 1.5f);
            a.pos.y = terrainHeightAt(a.pos.x, a.pos.z);
            a.heading = 0.25f;  // near-broadside so the profile reads
            a.scale = 1.05f;
            a.phase = k * 0.4f;
            a.tint = glm::vec3(1.0f, 0.97f, 0.92f);
            m_animals.push_back(a);
        }
        m_pins.push_back(glm::vec3(0.0f, terrainHeightAt(0.0f, 0.0f), 0.0f));
        m_pins.push_back(glm::vec3(m_walkPos.x, terrainHeightAt(m_walkPos.x, m_walkPos.z + 9.0f),
                                   m_walkPos.z + 9.0f));
    } else {
        // A low, cinematic orbit angle looking across the burning front.
        m_cam.yaw = 0.85f;
        m_cam.pitch = 0.34f;
        m_cam.distance = std::max(m_grid.W, m_grid.H) * m_spacing * 0.55f;
        m_cam.target = glm::vec3(0.0f, 2.0f, 0.0f);
    }

    glViewport(0, 0, fbW, fbH);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    render(static_cast<float>(fbW) / static_cast<float>(fbH));
    glFinish();

    std::vector<unsigned char> px(static_cast<size_t>(fbW) * fbH * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, fbW, fbH, GL_RGB, GL_UNSIGNED_BYTE, px.data());

    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::fprintf(stderr, "[shot] cannot open %s\n", path.c_str()); return true; }
    std::fprintf(f, "P6\n%d %d\n255\n", fbW, fbH);
    for (int y = fbH - 1; y >= 0; --y)  // GL origin is bottom-left; flip to top-down
        std::fwrite(&px[static_cast<size_t>(y) * fbW * 3], 1,
                    static_cast<size_t>(fbW) * 3, f);
    std::fclose(f);
    std::printf("[shot] wrote %s (%dx%d)\n", path.c_str(), fbW, fbH);
    return true;
}

bool App::runEnvSweep() {
    const char* env = std::getenv("FIREWILD_SWEEP");
    if (!env) return false;

    // Parse an optional comma-separated size list; anything non-numeric (e.g.
    // "1") falls back to the default sizes.
    std::vector<int> sizes;
    const std::string s(env);
    size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find(',', i);
        if (j == std::string::npos) j = s.size();
        int v = std::atoi(s.substr(i, j - i).c_str());
        if (v >= 8) sizes.push_back(v);
        i = j + 1;
    }
    if (!sizes.empty()) m_sweepSizes = sizes;

    std::printf("[bench] FIREWILD_SWEEP: grid sizes");
    for (int sz : m_sweepSizes) std::printf(" %d", sz);
    std::printf(" | trials=%d steps/trial=%d warmup=%d prime=%d\n",
                m_bench.trials, m_bench.measureSteps, m_bench.warmupSteps,
                m_bench.primeSteps);
    runSweep();
    return true;
}

void App::runSweep() {
    // Compare every backend across a range of grid sizes on an identical, primed
    // fire, and write the result as CSV for scaling/efficiency plots. Runs on
    // throwaway grids, so the on-screen world is untouched.
    std::vector<ISimulation*> sims;
    sims.reserve(m_backends.size());
    for (auto& b : m_backends) sims.push_back(b.get());

    const std::string csv = "firewild_bench.csv";
    m_sweep = run_sweep(sims, m_sweepSizes, m_params, m_bench, m_worldSeed, csv);

    // The sweep resized the GPU backend's device buffers to the last swept grid;
    // re-sync every backend to our own world so rendering/stepping stays correct.
    for (auto& b : m_backends) b->notifyWorldChanged();
    m_instancesDirty = true;

    if (m_sweep.empty()) {
        m_sweepStatus = "sweep produced no rows";
    } else {
        m_sweepStatus = "wrote " + std::to_string(m_sweep.size()) + " rows to " + csv;
        std::printf("[bench] %s\n", m_sweepStatus.c_str());
        // Echo a compact table to stdout for logs/screenshots.
        std::printf("%-22s %6s %8s %8s %8s %8s %8s %9s\n",
                    "backend", "grid", "med_ms", "stddev", "Mcell/s", "GB/s",
                    "speedup", "imbalance");
        for (const auto& r : m_sweep) {
            std::printf("%-22s %6d %8.3f %8.3f %8.1f %8.1f %7.2fx",
                        r.backend.c_str(), r.width, r.medianMs, r.stddevMs,
                        r.mcellsPerSec, r.achievedGBs, r.speedup);
            if (r.imbalance > 0.0) std::printf(" %8.2fx\n", r.imbalance);
            else                   std::printf(" %9s\n", "-");
        }
    }
}

void App::handleInput(float dt, bool uiWantsMouse, double scroll) {
    // Sync wind params from UI each frame.
    float a = glm::radians(m_windAngleDeg);
    m_params.windX = std::cos(a) * m_windSpeed;
    m_params.windZ = std::sin(a) * m_windSpeed;

    // Keyboard. Skipped while ImGui is typing in a field so shortcuts don't fight
    // input. F toggles orbit <-> on-foot; P drops a pin (both edge-triggered).
    if (!ImGui::GetIO().WantCaptureKeyboard) {
        auto down = [&](int key) { return glfwGetKey(m_window, key) == GLFW_PRESS; };

        bool f = down(GLFW_KEY_F);
        if (f && !m_prevFKey) toggleWalk();
        m_prevFKey = f;
        bool p = down(GLFW_KEY_P);
        if (p && !m_prevPKey) dropPin();
        m_prevPKey = p;

        if (m_camMode == CamMode::Walk) {
            // First-person: WASD walks over the ground relative to the look yaw,
            // Shift runs. Height follows the terrain each step.
            glm::vec3 fwd = glm::normalize(glm::vec3(std::cos(m_walkYaw), 0.0f, std::sin(m_walkYaw)));
            glm::vec3 right = glm::normalize(glm::cross(fwd, glm::vec3(0, 1, 0)));
            float speed = (down(GLFW_KEY_LEFT_SHIFT) ? 26.0f : 11.0f) * dt;
            glm::vec3 move(0.0f);
            if (down(GLFW_KEY_W)) move += fwd;
            if (down(GLFW_KEY_S)) move -= fwd;
            if (down(GLFW_KEY_D)) move += right;
            if (down(GLFW_KEY_A)) move -= right;
            if (move != glm::vec3(0.0f)) {
                m_walkPos += glm::normalize(move) * speed;
                const float ox = (m_grid.W - 1) * 0.5f * m_spacing;
                const float oz = (m_grid.H - 1) * 0.5f * m_spacing;
                m_walkPos.x = std::clamp(m_walkPos.x, -ox, ox);
                m_walkPos.z = std::clamp(m_walkPos.z, -oz, oz);
            }
            m_walkPos.y = terrainHeightAt(m_walkPos.x, m_walkPos.z);
        } else {
            // Orbit: WASD pans the target, Q/E raise/lower relief.
            glm::vec3 fwd = m_cam.target - m_cam.eye();
            fwd.y = 0.0f;
            if (glm::length(fwd) > 1e-5f) {
                fwd = glm::normalize(fwd);
                glm::vec3 right = glm::normalize(glm::cross(fwd, glm::vec3(0, 1, 0)));
                float pan = m_cam.distance * 0.8f * dt;
                glm::vec3 move(0.0f);
                if (down(GLFW_KEY_W)) move += fwd;
                if (down(GLFW_KEY_S)) move -= fwd;
                if (down(GLFW_KEY_D)) move += right;
                if (down(GLFW_KEY_A)) move -= right;
                if (move != glm::vec3(0.0f)) m_cam.target += move * pan;
            }
            bool q = down(GLFW_KEY_Q), e = down(GLFW_KEY_E);
            if (q != e) {
                m_reliefScale = std::clamp(m_reliefScale + (q ? 1.0f : -1.0f) * 1.5f * dt,
                                           0.1f, 5.0f);
                applyRelief();
            }
        }
    }

    if (uiWantsMouse) {
        m_dragging = false;
        return;
    }

    // Right-click (hold and drag to paint) sets the world alight under the cursor.
    if (glfwGetMouseButton(m_window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS)
        igniteAtCursor();

    if (scroll != 0.0 && m_camMode == CamMode::Orbit)
        m_cam.zoom(std::pow(0.9f, static_cast<float>(scroll)));

    bool mdown = glfwGetMouseButton(m_window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    double mx, my;
    glfwGetCursorPos(m_window, &mx, &my);
    if (mdown && !m_dragging) {
        m_dragging = true;
        m_lastX = mx;
        m_lastY = my;
    } else if (mdown && m_dragging) {
        float dx = static_cast<float>(mx - m_lastX) * 0.005f;
        float dy = static_cast<float>(my - m_lastY) * 0.005f;
        if (m_camMode == CamMode::Walk) {
            m_walkYaw += dx;  // drag to look around
            m_walkPitch = std::clamp(m_walkPitch - dy, -1.4f, 1.4f);
        } else {
            m_cam.orbit(dx, dy);
        }
        m_lastX = mx;
        m_lastY = my;
    } else {
        m_dragging = false;
    }
}

void App::update(float dt) {
    m_time += dt;  // free-running clock for fire flicker and water animation
    if (!m_paused) {
        if (m_unlimited) {
            stepOnce();  // one step per frame, uncapped by a tick rate
        } else {
            m_stepAccum += dt;
            double interval = 1.0 / std::max(m_stepsPerSec, 0.1f);
            while (m_stepAccum >= interval) {
                stepOnce();
                m_stepAccum -= interval;
            }
        }
    }
    if (m_showAnimals) updateAnimals(dt);
    if (m_instancesDirty) rebuildInstances();
}

void App::render(float aspect) {
    // Use the real framebuffer size so the HDR bloom targets match it and the
    // aspect is correct even when the window was resized.
    int fbW = 0, fbH = 0;
    glfwGetFramebufferSize(m_window, &fbW, &fbH);
    if (fbW <= 0 || fbH <= 0) { fbW = 1600; fbH = 900; }
    aspect = static_cast<float>(fbW) / static_cast<float>(fbH);

    const bool useBloom = m_bloomOn && m_bloom.ok();
    if (useBloom) {
        m_bloom.resize(fbW, fbH);
        m_bloom.beginScene();  // draw the scene into the HDR target
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbW, fbH);
    }

    const glm::mat4 proj = m_cam.proj(aspect);
    glm::mat4 view;
    glm::vec3 camPos;
    if (m_camMode == CamMode::Walk) {
        camPos = m_walkPos + glm::vec3(0.0f, m_walkEyeH, 0.0f);
        float cp = std::cos(m_walkPitch);
        glm::vec3 dir(cp * std::cos(m_walkYaw), std::sin(m_walkPitch), cp * std::sin(m_walkYaw));
        view = glm::lookAt(camPos, camPos + dir, glm::vec3(0, 1, 0));
    } else {
        view = m_cam.view();
        camPos = m_cam.eye();
    }
    m_lastViewProj = proj * view;  // for right-click terrain picking next frame
    m_haveView = true;
    const glm::vec3 sun = glm::normalize(glm::vec3(0.5f, 0.72f, 0.35f));
    const glm::vec3 fog = glm::vec3(0.72f, 0.76f, 0.80f);
    const float fireGlow = 0.3f;  // warm wildfire haze on the horizon

    // 0) Sky dome: a fullscreen gradient + sun glow behind the scene. Depth test
    //    off so it always loses to real geometry drawn afterwards.
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    m_skyShader.use();
    m_skyShader.setMat4("uInvViewProj", glm::inverse(proj * view));
    m_skyShader.setVec3("uCamPos", camPos);
    m_skyShader.setVec3("uSunDir", sun);
    m_skyShader.setFloat("uFireGlow", fireGlow);
    glBindVertexArray(m_skyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);

    // 1) Ground (opaque).
    m_meshShader.use();
    m_meshShader.setMat4("uView", view);
    m_meshShader.setMat4("uProj", proj);
    m_meshShader.setVec3("uLightDir", sun);
    m_meshShader.setVec3("uCamPos", camPos);
    m_meshShader.setVec3("uFogColor", fog);
    m_meshShader.setFloat("uTime", m_time);
    m_meshShader.setFloat("uAlpha", 1.0f);
    m_meshShader.setInt("uIsWater", 0);
    m_terrain.draw();

    // 2) Trees (opaque, instanced).
    m_shader.use();
    m_shader.setMat4("uView", view);
    m_shader.setMat4("uProj", proj);
    m_shader.setVec3("uLightDir", sun);
    m_shader.setVec3("uCamPos", camPos);
    m_shader.setVec3("uFogColor", fog);
    m_shader.setFloat("uTime", m_time);
    m_renderer.draw();

    // 2b) Wildlife (opaque), drawn before translucent water.
    drawAnimals(view, proj, sun, camPos, fog);

    // 3) Water (translucent) last, without writing depth so submerged ground
    //    stays visible through it.
    if (m_showWater) {
        m_meshShader.use();
        m_meshShader.setFloat("uAlpha", 0.6f);
        m_meshShader.setInt("uIsWater", 1);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        m_water.draw();
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // 4) Dropped map pins (glowing beacons), billboarded toward the camera.
    drawPins(proj * view,
             glm::normalize(glm::vec3(view[0][0], view[1][0], view[2][0])));

    // Resolve the HDR scene through the bloom chain into the default framebuffer.
    if (useBloom) m_bloom.composite();
}

void App::ui() {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowSize(ImVec2(340, 0), ImGuiCond_FirstUseEver);
    ImGui::Begin("FireWild");

    ImGui::Text("%.1f FPS  (%.2f ms/frame)", io.Framerate, 1000.0f / io.Framerate);
    if (ImGui::Checkbox("VSync", &m_vsync))
        glfwSwapInterval(m_vsync ? 1 : 0);

    ImGui::SeparatorText("Backend");
    const char* cur = m_backends[m_backend]->name();
    if (ImGui::BeginCombo("Compute", cur)) {
        for (int i = 0; i < static_cast<int>(m_backends.size()); ++i) {
            bool sel = (i == m_backend);
            if (ImGui::Selectable(m_backends[i]->name(), sel)) {
                m_backends[m_backend]->syncToHost(m_grid);  // flush outgoing GPU state
                m_backend = i;
                m_backends[i]->notifyStateChanged();  // GPU resyncs host state on activation
            }
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    bool gpu = m_backends[m_backend]->deviceStepMs() >= 0.0;
    ImGui::Text("step: %.3f ms  (avg %.3f ms)%s", m_lastStepMs, m_avgStepMs,
                gpu ? "  [GPU kernel]" : "");
    double cells = static_cast<double>(m_grid.count());
    double cps = m_avgStepMs > 0 ? cells / (m_avgStepMs / 1000.0) : 0.0;
    ImGui::Text("throughput: %.1f M cells/s", cps / 1e6);
    ImGui::Text("grid: %d x %d = %d cells", m_grid.W, m_grid.H, m_grid.count());

    // For the manual thread pool, show how lopsided the static block split is:
    // the worker owning the fire-front stripe does most of the work, which is
    // why this backend trails OpenMP dynamic. imbalance = max/mean worker time.
    if (auto* th = dynamic_cast<ThreadedSimulation*>(m_backends[m_backend].get())) {
        auto ws = th->lastWorkerStats();
        ImGui::Text("worker busy: max %.3f / mean %.3f ms  -> %.2fx imbalance",
                    ws.maxMs, ws.meanMs, ws.imbalance);
        if (ws.imbalance > 1.5f)
            ImGui::TextDisabled("(static block split: the fire-front stripe dominates)");
    }

    ImGui::SeparatorText("Run");
    if (ImGui::Button(m_paused ? "Play" : "Pause")) m_paused = !m_paused;
    ImGui::SameLine();
    if (ImGui::Button("Step")) { stepOnce(); }
    ImGui::SameLine();
    if (ImGui::Button("Reset fire")) {
        reset_state(m_grid);
        ignite(m_grid, m_grid.W / 2, m_grid.H / 2, m_params);
        for (auto& b : m_backends) b->notifyStateChanged();
        m_instancesDirty = true;
    }
    ImGui::Checkbox("Unlimited (1 step/frame)", &m_unlimited);
    if (!m_unlimited) ImGui::SliderFloat("steps/sec", &m_stepsPerSec, 1.0f, 120.0f, "%.0f");

    ImGui::SeparatorText("Benchmark");
    ImGui::SliderInt("trials", &m_bench.trials, 1, 20);
    ImGui::SliderInt("steps/trial", &m_bench.measureSteps, 10, 500);
    if (ImGui::Button("Benchmark backend")) runBenchmark();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Fair timing of the current backend on the live grid:\n"
                          "primed start, warmup, %d trials. Non-destructive.",
                          m_bench.trials);
    if (m_haveBenchResult) {
        const BenchResult& r = m_benchResult;
        ImGui::Text("median %.3f ms  (+/- %.3f, min %.3f)%s",
                    r.medianMs, r.stddevMs, r.minMs, r.gpuTimed ? "  [GPU]" : "");
        ImGui::Text("%.1f M cells/s   %.1f GB/s (modeled)",
                    r.mcellsPerSec, r.achievedGBs);
        ImGui::Text("checksum %016llx", static_cast<unsigned long long>(r.checksum));
    }
    if (ImGui::Button("Sweep all backends -> CSV")) runSweep();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Every backend x {256,512,1024} on an identical primed\n"
                          "fire. Writes firewild_bench.csv (speedup + determinism\n"
                          "checksum per row). Takes a few seconds.");
    if (!m_sweepStatus.empty()) ImGui::TextWrapped("%s", m_sweepStatus.c_str());
    ImGui::SeparatorText("Determinism");
    ImGui::SliderInt("verify steps", &m_verifySteps, 10, 300);
    if (ImGui::Button("Verify all backends")) runVerify();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Run every backend %d steps from the live state and diff\n"
                          "against the serial reference. diff = 0 means identical.",
                          m_verifySteps);
    if (!m_verify.empty()) {
        if (ImGui::BeginTable("verify", 4,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("backend");
            ImGui::TableSetupColumn("diff cells");
            ImGui::TableSetupColumn("max fuel d");
            ImGui::TableSetupColumn("match");
            ImGui::TableHeadersRow();
            for (const auto& r : m_verify) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(r.backend.c_str());
                ImGui::TableNextColumn(); ImGui::Text("%d", r.diffCells);
                ImGui::TableNextColumn(); ImGui::Text("%.3g", r.maxFuelDiff);
                ImGui::TableNextColumn();
                if (r.match) ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), "yes");
                else         ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.4f, 1.0f), "NO");
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("diff = cells differing from serial; fuel d may be a"
                            " tiny GPU float delta");
    }

    if (!m_sweep.empty()) {
        // Compact results table; matching checksums across a size = agreement.
        if (ImGui::BeginTable("sweep", 4,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("backend");
            ImGui::TableSetupColumn("grid");
            ImGui::TableSetupColumn("ms/step");
            ImGui::TableSetupColumn("speedup");
            ImGui::TableHeadersRow();
            for (const auto& r : m_sweep) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(r.backend.c_str());
                ImGui::TableNextColumn(); ImGui::Text("%d", r.width);
                ImGui::TableNextColumn(); ImGui::Text("%.3f", r.medianMs);
                ImGui::TableNextColumn(); ImGui::Text("%.2fx", r.speedup);
            }
            ImGui::EndTable();
        }
    }

    ImGui::SeparatorText("Ignition");
    bool ignited = false;
    if (ImGui::Button("Ignite centre")) {
        m_backends[m_backend]->syncToHost(m_grid);  // ignite onto the live fire state
        ignite(m_grid, m_grid.W / 2, m_grid.H / 2, m_params);
        ignited = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Ignite random")) {
        m_backends[m_backend]->syncToHost(m_grid);
        int rx = static_cast<int>(rand01(m_grid.tick, 7, 3, m_worldSeed) * m_grid.W);
        int ry = static_cast<int>(rand01(11, m_grid.tick, 5, m_worldSeed) * m_grid.H);
        ignite(m_grid, rx, ry, m_params);
        ignited = true;
    }
    if (ignited) {
        for (auto& b : m_backends) b->notifyStateChanged();
        m_instancesDirty = true;
    }
    ImGui::TextDisabled("right-click the terrain to burn (hold + drag to paint)");
    ImGui::SliderInt("brush", &m_burnBrush, 0, 8);

    ImGui::SeparatorText("Model");
    ImGui::SliderFloat("wind dir (deg)", &m_windAngleDeg, 0.0f, 360.0f, "%.0f");
    ImGui::SliderFloat("wind speed", &m_windSpeed, 0.0f, 4.0f, "%.2f");
    ImGui::SliderFloat("base prob", &m_params.baseProb, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("slope gain", &m_params.slopeGain, 0.0f, 5.0f, "%.2f");
    ImGui::SliderFloat("burn time", &m_params.burnTime, 1.0f, 30.0f, "%.0f");
    ImGui::Checkbox("8-neighbourhood", &m_params.moore);

    ImGui::SeparatorText("Explore");
    bool walking = (m_camMode == CamMode::Walk);
    if (ImGui::Button(walking ? "Back to orbit (F)" : "Walk the land (F)")) toggleWalk();
    ImGui::SameLine();
    if (ImGui::Button("Drop pin (P)")) dropPin();
    if (walking)
        ImGui::TextDisabled("WASD walk  .  Shift run  .  drag to look  .  P pin");
    else
        ImGui::TextDisabled("orbit: drag/scroll  .  WASD pan  .  P pins the centre");
    if (!m_pins.empty()) {
        ImGui::Text("%zu pin%s dropped", m_pins.size(), m_pins.size() == 1 ? "" : "s");
        ImGui::SameLine();
        if (ImGui::SmallButton("clear")) m_pins.clear();
    }

    ImGui::SeparatorText("Wildlife");
    ImGui::Checkbox("show animals", &m_showAnimals);
    if (ImGui::SliderInt("herd size", &m_animalCount, 0, 200)) spawnAnimals();
    ImGui::SameLine();
    if (ImGui::SmallButton("respawn")) spawnAnimals();
    int fleeing = 0;
    for (const Animal& a : m_animals) if (a.alive && a.fleeing) ++fleeing;
    if (fleeing > 0)
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "%d fleeing the fire!", fleeing);
    if (m_deerLost > 0)
        ImGui::TextColored(ImVec4(0.55f, 0.55f, 0.55f, 1.0f), "%d perished in the fire", m_deerLost);

    ImGui::SeparatorText("World");
    ImGui::TextDisabled("Q/E relief (orbit)");
    if (ImGui::SliderFloat("relief", &m_reliefScale, 0.1f, 5.0f, "%.2fx")) applyRelief();
    ImGui::Checkbox("show water", &m_showWater);
    if (m_bloom.ok()) {
        ImGui::SameLine();
        ImGui::Checkbox("bloom", &m_bloomOn);
        if (m_bloomOn) ImGui::SliderFloat("glow", &m_bloom.intensity(), 0.0f, 2.5f, "%.2f");
    }
    ImGui::SliderInt("width", &m_pendingW, 32, 1024);
    ImGui::SliderInt("height", &m_pendingH, 32, 1024);
    if (ImGui::Button("Regenerate")) {
        // Fresh seed each time -> a different landscape and canopy every click.
        m_worldSeed = hash_u32(static_cast<uint32_t>(now_ms()) ^ (m_worldSeed * 2654435761u + 1u));
        buildWorld();
        m_renderer.create(m_mesh, m_grid.count());  // grid size changed -> resize buffers
        rebuildInstances();
    }

    ImGui::End();
}

} // namespace fw
