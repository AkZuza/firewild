#include "window.h"

#include <GLFW/glfw3.h>
#include <glad/gl.h>
#include <chrono>
#include <iostream>

Window::Window(const std::string& title, const uint32_t width, const uint32_t height)
    : m_title(title), m_width(width), m_height(height)
{
    if (!glfwInit())
        return;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    m_glfwWindow = glfwCreateWindow(
            m_width, m_height, 
            m_title.c_str(), 
            nullptr, nullptr
    );

    if (m_glfwWindow == nullptr) 
        return;

    glfwMakeContextCurrent(m_glfwWindow);
    glfwSwapInterval(1);

    gladLoadGL((GLADloadfunc)glfwGetProcAddress);   
}

void Window::OnStart()
{
}

void Window::OnUpdate(double delta)
{
    glClearColor(0.4f, 0.3f, 0.9f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    std::cout << "Delta time: " << delta << std::endl;
}

void Window::onEnd()
{
}

Window::~Window()
{
    glfwDestroyWindow(m_glfwWindow);
    glfwTerminate();
}

void Window::Run()
{
    OnStart();

    auto last_time = std::chrono::steady_clock::now();
    while(!glfwWindowShouldClose(m_glfwWindow))
    {
        auto now_time = std::chrono::steady_clock::now();
        std::chrono::milliseconds delta = std::chrono::duration_cast<std::chrono::milliseconds>(now_time - last_time);
        last_time = now_time;
       
        double elapsedTime = delta.count();
        OnUpdate(elapsedTime);

        glfwPollEvents();
        glfwSwapBuffers(m_glfwWindow);
    }

    onEnd();
}

void Window::LoadResources()
{
}
