#include <chrono>
#include <cstdlib>

#include <imgui.h>

#include "core/app.h"
#include "core/window.h"

int main() {
    fw::Window window("FireWild - wildfire spread", 1600, 900);
    if (!window.ok()) return 1;

    fw::App app;
    if (!app.init(window.handle(), window.aspect())) return 1;

    // Headless modes: run the benchmark sweep or determinism check and exit.
    if (app.runEnvSweep()) return 0;
    if (app.runEnvVerify()) return 0;

    // Screenshot mode: let the surface configure, then capture one frame and exit.
    if (std::getenv("FIREWILD_SHOT")) {
        for (int i = 0; i < 3; ++i) window.poll();
        int sw = 0, sh = 0;
        window.framebufferSize(sw, sh);
        app.runEnvShot(sw, sh);
        return 0;
    }

    auto last = std::chrono::steady_clock::now();
    while (window.running()) {
        window.beginFrame();

        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - last).count();
        last = now;

        const bool uiMouse = ImGui::GetIO().WantCaptureMouse;
        app.handleInput(dt, uiMouse, window.consumeScroll());
        app.update(dt);
        app.render(window.aspect());
        app.ui();

        window.endFrame();
    }
    return 0;
}
