#pragma once

#include <vector>
#include <filesystem>
#include <glad/gl.h>

enum class ShaderType {
    VertexShader,
    FragmentShader
};

class Shader 
{
public:
    Shader();
    ~Shader();
    void AddFromBytes(const std::vector<char>& vertex_shader, ShaderType type);
    void AddFromFile(const std::filesystem::path path, ShaderType type);
    void Compile();
    void Bind();
    void Unbind();

private:
    GLuint m_shader_program;
    std::vector<GLuint> m_shaders;
};
