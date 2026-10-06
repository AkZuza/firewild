#pragma once

#include <shaders/shaders.h>

class App 
{
public:
    App();
    ~App();

    void Load();
    void OnUpdate(double);
    void OnRender(double);

private:
    Shader m_triangle_shader;
};
