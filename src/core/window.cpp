#include "core/window.h"

#include <cstdio>
#include <cstdlib>

#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>

namespace fw {

void fw_scroll_cb(GLFWwindow* w, double x, double y) {
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(w));
    if (self) {
        self->m_scroll += y;
        if (self->m_prevScroll) self->m_prevScroll(w, x, y);  // forward to ImGui
    }
}

Window::Window(const std::string& title, int width, int height) {
    // On hybrid-graphics (Optimus) systems the GL context defaults to the
    // integrated GPU. Request NVIDIA PRIME render offload so FireWild runs on
    // the discrete GPU. These must be set before the GLX vendor library is
    // selected (i.e. before glfwInit/context creation). overwrite=0 keeps any
    // value already set in the environment, so the choice can still be forced
    // from the shell (e.g. __GLX_VENDOR_LIBRARY_NAME=mesa to use the iGPU).
    setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 0);
    setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 0);

    if (!glfwInit()) {
        std::fprintf(stderr, "[window] glfwInit failed\n");
        return;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    m_window = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!m_window) {
        std::fprintf(stderr, "[window] window creation failed\n");
        glfwTerminate();
        return;
    }
    glfwMakeContextCurrent(m_window);
    glfwSetWindowUserPointer(m_window, this);

    if (!gladLoadGL((GLADloadfunc)glfwGetProcAddress)) {
        std::fprintf(stderr, "[window] gladLoadGL failed\n");
        glfwDestroyWindow(m_window);
        m_window = nullptr;
        glfwTerminate();
        return;
    }
    std::printf("[window] GL %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    setVSync(true);
    glEnable(GL_DEPTH_TEST);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(m_window, true);
    ImGui_ImplOpenGL3_Init("#version 430");

    // Install our scroll callback *after* ImGui and chain to the one it set, so
    // both get the event with no re-entrant recursion.
    m_prevScroll = glfwSetScrollCallback(m_window, fw_scroll_cb);
}

Window::~Window() {
    if (m_window) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(m_window);
    }
    glfwTerminate();
}

bool Window::running() const {
    return m_window && !glfwWindowShouldClose(m_window);
}

void Window::setVSync(bool on) {
    m_vsync = on;
    glfwSwapInterval(on ? 1 : 0);
}

void Window::framebufferSize(int& w, int& h) const {
    glfwGetFramebufferSize(m_window, &w, &h);
}

float Window::aspect() const {
    int w = 0, h = 0;
    glfwGetFramebufferSize(m_window, &w, &h);
    return h > 0 ? static_cast<float>(w) / h : 1.0f;
}

double Window::consumeScroll() {
    double s = m_scroll;
    m_scroll = 0.0;
    return s;
}

void Window::poll() {
    glfwPollEvents();
}

void Window::beginFrame() {
    glfwPollEvents();
    int w = 0, h = 0;
    glfwGetFramebufferSize(m_window, &w, &h);
    glViewport(0, 0, w, h);
    glClearColor(0.53f, 0.70f, 0.86f, 1.0f);  // sky
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void Window::endFrame() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(m_window);
}

} // namespace fw
