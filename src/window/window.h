#pragma once

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <string>
#include <stdint.h>

class Window
{
public:
    Window(const std::string& title, const uint32_t width, const uint32_t height);
    ~Window();
    void Run();

private:
    void OnStart();
    void OnUpdate(double delta);
    void onEnd();
    void LoadResources();

    uint32_t m_width, m_height;
    std::string m_title;
    GLFWwindow *m_glfwWindow = nullptr;
};
