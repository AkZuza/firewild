#include "shaders.h"
#include <fstream>
#include <sstream>
#include <string>

Shader::Shader()
{
    m_shader_program = glCreateProgram();
}

Shader::~Shader()
{
    Unbind();
    for (auto shader : m_shaders)
        glDeleteShader(shader);
    glDeleteProgram(m_shader_program);
}

void Shader::AddFromBytes(const std::vector<char> &bytes, ShaderType type)
{
    GLuint shader_type = 0;
    switch(type)
    {
        case ShaderType::VertexShader:
            shader_type = GL_VERTEX_SHADER;
            break;

        case ShaderType::FragmentShader:
            shader_type = GL_FRAGMENT_SHADER;
            break;
    }

    GLuint shader = glCreateShader(shader_type);
    
    const char *source = bytes.data();
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    m_shaders.push_back(shader);
}

void Shader::AddFromFile(const std::filesystem::path path, ShaderType type)
{
    std::ifstream file(path);
    if (!file.is_open()) return;

    std::stringstream strings;
    std::string line;

    while(std::getline(file, line))
    {
        strings << line << "\n";
    }

    line = strings.str();
    std::vector<char> bytes(line.begin(), line.end());

    AddFromBytes(bytes, type);
}

void Shader::Compile()
{
    for (auto shader : m_shaders)
        glAttachShader(m_shader_program, shader);

    glLinkProgram(m_shader_program);
}

void Shader::Bind()
{
    glUseProgram(m_shader_program);
}

void Shader::Unbind()
{
    glUseProgram(m_shader_program);
}
