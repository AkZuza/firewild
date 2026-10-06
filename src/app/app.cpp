#include "app.h"

App::App()
{
}

App::~App()
{
}

void App::Load()
{
    m_triangle_shader.AddFromFile("shaders/shaders.vert", ShaderType::VertexShader);
    m_triangle_shader.AddFromFile("shaders/Shaders.frag", ShaderType::FragmentShader);
    m_triangle_shader.Compile();
}

void App::OnUpdate(double elapsed)
{
}

void App::OnRender(double elapsed)
{
}
