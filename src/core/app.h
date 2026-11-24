#pragma once

#include <memory>
#include <vector>

#include <string>

#include "render/bloom.h"
#include "render/camera.h"
#include "render/gl_shader.h"
#include "render/instance_renderer.h"
#include "render/mesh_renderer.h"
#include "sim/benchmark.h"
#include "sim/grid.h"
#include "sim/simulation.h"

struct GLFWwindow;

namespace fw {

// Owns the whole FireWild scene: the grid, the swappable simulation backends,
// the instanced tree renderer, the camera, and the ImGui control/benchmark UI.
class App {
public:
    bool init(GLFWwindow* window, float aspect);

    // If FIREWILD_SWEEP is set, run the benchmark sweep once (writing CSV) and
    // return true so the caller can exit without entering the interactive loop.
    // The value may be a comma-separated list of grid sizes, e.g.
    // FIREWILD_SWEEP=256,512,1024; "1" uses the default sizes.
    bool runEnvSweep();

    // If FIREWILD_VERIFY is set (optionally a grid size, e.g. =512), run the
    // cross-backend determinism check once, print the result, and return true so
    // the caller can exit. A reproducible pass/fail for scripts and CI.
    bool runEnvVerify();

    // If FIREWILD_SHOT is set (a path, default shot.ppm), develop the fire a few
    // steps, render one frame, write it as a PPM, and return true so the caller
    // can exit. Used to capture the hero screenshot deterministically.
    bool runEnvShot(int fbW, int fbH);

    void handleInput(float dt, bool uiWantsMouse, double scroll);
    void update(float dt);
    void render(float aspect);
    void ui();

private:
    void buildWorld();        // (re)generate terrain + trees, reset fire
    void rebuildInstances();  // grid state -> per-instance buffer
    void applyRelief();       // rescale terrain height by m_reliefScale (Q/E)
    float terrainHeightAt(float wx, float wz) const;  // ground height in world XZ
    void toggleWalk();        // switch between orbit and on-foot exploration
    void dropPin();           // drop a marker at the current ground position
    void drawPins(const glm::mat4& viewProj, const glm::vec3& camRight);
    void igniteAtCursor();    // right-click: raycast to the terrain and light it
    bool igniteAtNDC(float ndcx, float ndcy);  // ignite where a screen ray hits
    void spawnAnimals();      // scatter the herd across the land
    void updateAnimals(float dt);  // wander + flee the fire + follow the ground
    void drawAnimals(const glm::mat4& view, const glm::mat4& proj,
                     const glm::vec3& sun, const glm::vec3& camPos,
                     const glm::vec3& fog);
    void stepOnce();          // one timed simulation tick
    void runBenchmark();      // fair, non-destructive timing of the current backend
    void runSweep();          // all backends x grid sizes -> CSV + speedup table
    void runVerify();         // cross-backend determinism check on the live grid

    GLFWwindow* m_window = nullptr;

    Grid m_grid;
    SimParams m_params;
    std::vector<std::unique_ptr<ISimulation>> m_backends;
    int m_backend = 0;

    InstanceRenderer m_renderer;
    Shader m_shader;       // instanced trees
    Shader m_meshShader;   // terrain + water
    Shader m_skyShader;    // fullscreen gradient sky + sun glow
    unsigned int m_skyVao = 0;  // empty VAO for the attributeless sky triangle
    Bloom m_bloom;         // HDR bloom post-process
    bool m_bloomOn = true;
    MeshRenderer m_terrain;
    MeshRenderer m_water;
    OrbitCamera m_cam;
    MeshData m_mesh;  // tree geometry (procedural or loaded), reused on regen
    std::vector<InstanceData> m_instances;
    bool m_showWater = true;

    // On-foot exploration: a first-person walk mode over the terrain, plus
    // map-style pins the user drops with P.
    enum class CamMode { Orbit, Walk };
    CamMode m_camMode = CamMode::Orbit;
    glm::vec3 m_walkPos{0.0f};   // feet position on the ground
    float m_walkYaw = 0.0f;      // look yaw (radians)
    float m_walkPitch = 0.0f;    // look pitch (radians)
    float m_walkEyeH = 1.8f;     // eye height above the ground
    bool m_prevPKey = false;     // edge-detect the P key
    bool m_prevFKey = false;     // edge-detect the F (mode toggle) key
    std::vector<glm::vec3> m_pins;
    Shader m_pinShader;
    unsigned int m_pinVao = 0;

    // Wildlife: a herd of deer that wander the terrain and flee the fire.
    struct Animal {
        glm::vec3 pos{0.0f};
        float heading = 0.0f;   // yaw (radians)
        float speed = 0.0f;
        float phase = 0.0f;     // gait/wander phase, unique per animal
        float scale = 1.0f;
        glm::vec3 tint{1.0f};   // per-animal colour multiplier
        bool fleeing = false;
        bool alive = true;
        float deadT = 0.0f;     // seconds since caught by the fire
    };
    std::vector<Animal> m_animals;
    MeshData m_animalMesh;
    MeshRenderer m_animalRenderer;
    Shader m_animalShader;
    bool m_showAnimals = true;
    int m_animalCount = 40;
    int m_deerLost = 0;         // how many have perished in the current herd

    // World / generation controls.
    int m_pendingW = 256;
    int m_pendingH = 256;
    float m_spacing = 1.0f;
    uint32_t m_worldSeed = 1337u;

    // Terrain relief control (Q/E). m_baseTerrain holds the unscaled heightfield
    // so repeated rescaling never drifts; m_reliefScale multiplies it.
    std::vector<float> m_baseTerrain;
    float m_baseWaterLevel = 0.0f;
    float m_reliefScale = 1.0f;

    // Wind UI (polar) -> SimParams.windX/windZ.
    float m_windAngleDeg = 0.0f;
    float m_windSpeed = 1.0f;

    // Run control.
    bool m_paused = true;
    bool m_unlimited = false;   // step as fast as the frame allows
    float m_stepsPerSec = 8.0f;
    double m_stepAccum = 0.0;

    // Timing.
    double m_lastStepMs = 0.0;
    double m_avgStepMs = 0.0;   // exponential moving average
    bool m_vsync = true;
    float m_time = 0.0f;        // seconds, drives fire flicker / water ripples

    // Last frame's camera transform, kept so right-click picking can cast a ray
    // from the cursor without recomputing the matrices.
    glm::mat4 m_lastViewProj{1.0f};
    bool m_haveView = false;
    int m_burnBrush = 2;        // ignition brush radius in cells

    // Benchmarking (fair: primed, warmed up, multi-trial; see sim/benchmark.h).
    BenchConfig m_bench;
    BenchResult m_benchResult;            // last single-backend benchmark
    bool m_haveBenchResult = false;
    std::vector<BenchResult> m_sweep;     // last full sweep
    std::string m_sweepStatus;            // UI line (CSV path / error)
    std::vector<int> m_sweepSizes = {256, 512, 1024};
    std::vector<VerifyResult> m_verify;   // last determinism check
    int m_verifySteps = 50;

    // Mouse drag state.
    bool m_dragging = false;
    double m_lastX = 0.0, m_lastY = 0.0;

    bool m_instancesDirty = true;
};

} // namespace fw
