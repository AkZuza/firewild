#include "shaders.h"
#include <iostream>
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

    GLint compile_status;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compile_status);

    if (compile_status == GL_FALSE)
    {
        std::string shader_type_string = type == ShaderType::VertexShader ? "Vertex Shader" : "Fragment Shader";
        std::cerr << shader_type_string << " : " << m_shaders.size()+1 << "Compilation Failed\n";
        std::cerr << "Compile Log\n";

        GLint log_length;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &log_length);
        std::string log;
        log.reserve(log_length);
        
        GLsizei written = 0;
        glGetShaderInfoLog(shader, log_length, &written, (GLchar*)log.data()); 
        
        std::cerr << log << std::endl;
        glDeleteShader(shader);

        return;
    }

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
