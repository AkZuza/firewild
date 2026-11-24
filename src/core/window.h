#pragma once

#include <cstdint>
#include <string>

struct GLFWwindow;

namespace fw {

// Owns the GLFW window, the GL 4.3 core context, glad loading, and the Dear
// ImGui lifecycle. The app logic lives in App; Window just brackets each frame.
class Window {
public:
    Window(const std::string& title, int width, int height);
    ~Window();

    bool ok() const { return m_window != nullptr; }
    bool running() const;

    void beginFrame();  // poll events, start ImGui frame, clear
    void endFrame();    // render ImGui, swap buffers
    void poll();        // just pump the event queue (no ImGui frame)

    void setVSync(bool on);
    void framebufferSize(int& w, int& h) const;
    float aspect() const;

    GLFWwindow* handle() const { return m_window; }
    double consumeScroll();  // accumulated scroll since last call

private:
    using ScrollFn = void (*)(GLFWwindow*, double, double);

    GLFWwindow* m_window = nullptr;
    ScrollFn m_prevScroll = nullptr;  // ImGui's scroll callback, chained from ours
    double m_scroll = 0.0;
    bool m_vsync = true;

    friend void fw_scroll_cb(GLFWwindow*, double, double);
};

} // namespace fw
