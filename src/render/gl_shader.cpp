#include "render/gl_shader.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

namespace fw {

namespace {

bool read_file(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "[shader] cannot open %s\n", path.c_str());
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

GLuint compile(GLenum type, const std::string& src, const char* tag) {
    GLuint s = glCreateShader(type);
    const char* p = src.c_str();
    glShaderSource(s, 1, &p, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(len > 1 ? len : 1);
        glGetShaderInfoLog(s, len, nullptr, log.data());
        std::fprintf(stderr, "[shader] %s compile error:\n%s\n", tag, log.data());
        glDeleteShader(s);
        return 0;
    }
    return s;
}

} // namespace

Shader::~Shader() {
    if (m_program) glDeleteProgram(m_program);
}

bool Shader::load(const std::string& vertPath, const std::string& fragPath) {
    std::string vsrc, fsrc;
    if (!read_file(vertPath, vsrc) || !read_file(fragPath, fsrc)) return false;

    GLuint vs = compile(GL_VERTEX_SHADER, vsrc, "vertex");
    GLuint fs = compile(GL_FRAGMENT_SHADER, fsrc, "fragment");
    if (!vs || !fs) return false;

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[shader] link error:\n%s\n", log);
        glDeleteProgram(prog);
        return false;
    }

    if (m_program) glDeleteProgram(m_program);
    m_program = prog;
    return true;
}

bool Shader::loadCompute(const std::string& compPath) {
    std::string csrc;
    if (!read_file(compPath, csrc)) return false;
    GLuint cs = compile(GL_COMPUTE_SHADER, csrc, "compute");
    if (!cs) return false;

    GLuint prog = glCreateProgram();
    glAttachShader(prog, cs);
    glLinkProgram(prog);
    glDeleteShader(cs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[shader] compute link error:\n%s\n", log);
        glDeleteProgram(prog);
        return false;
    }
    if (m_program) glDeleteProgram(m_program);
    m_program = prog;
    return true;
}

void Shader::setMat4(const char* name, const glm::mat4& m) const {
    glUniformMatrix4fv(glGetUniformLocation(m_program, name), 1, GL_FALSE, glm::value_ptr(m));
}
void Shader::setVec3(const char* name, const glm::vec3& v) const {
    glUniform3fv(glGetUniformLocation(m_program, name), 1, glm::value_ptr(v));
}
void Shader::setVec2(const char* name, const glm::vec2& v) const {
    glUniform2fv(glGetUniformLocation(m_program, name), 1, glm::value_ptr(v));
}
void Shader::setFloat(const char* name, float v) const {
    glUniform1f(glGetUniformLocation(m_program, name), v);
}
void Shader::setInt(const char* name, int v) const {
    glUniform1i(glGetUniformLocation(m_program, name), v);
}
void Shader::setUint(const char* name, unsigned v) const {
    glUniform1ui(glGetUniformLocation(m_program, name), v);
}

} // namespace fw
