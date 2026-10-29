#pragma once

#include <memory>
#include <vector>

#include "render/camera.h"
#include "render/gl_shader.h"
#include "render/instance_renderer.h"
#include "render/mesh_renderer.h"
#include "sim/grid.h"
#include "sim/simulation.h"

struct GLFWwindow;

namespace fw {

// Owns the whole FireWild scene: the grid, the swappable simulation backends,
// the instanced tree renderer, the camera, and the ImGui control/benchmark UI.
class App {
public:
    bool init(GLFWwindow* window, float aspect);
    void handleInput(float dt, bool uiWantsMouse, double scroll);
    void update(float dt);
    void render(float aspect);
    void ui();

private:
    void buildWorld();        // (re)generate terrain + trees, reset fire
    void rebuildInstances();  // grid state -> per-instance buffer
    void applyRelief();       // rescale terrain height by m_reliefScale (Q/E)
    void stepOnce();          // one timed simulation tick
    void runBenchmark(int steps);

    GLFWwindow* m_window = nullptr;

    Grid m_grid;
    SimParams m_params;
    std::vector<std::unique_ptr<ISimulation>> m_backends;
    int m_backend = 0;

    InstanceRenderer m_renderer;
    Shader m_shader;       // instanced trees
    Shader m_meshShader;   // terrain + water
    MeshRenderer m_terrain;
    MeshRenderer m_water;
    OrbitCamera m_cam;
    MeshData m_mesh;  // tree geometry (procedural or loaded), reused on regen
    std::vector<InstanceData> m_instances;
    bool m_showWater = true;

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

    // Mouse drag state.
    bool m_dragging = false;
    double m_lastX = 0.0, m_lastY = 0.0;

    bool m_instancesDirty = true;
};

} // namespace fw
