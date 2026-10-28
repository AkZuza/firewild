#pragma once

#include <string>

#include <glad/gl.h>
#include <glm/glm.hpp>

namespace fw {

// Minimal shader-program wrapper. Compiles a vertex+fragment program from files
// and logs compile/link errors. (Compute support will be added for the GPU
// backend later.)
class Shader {
public:
    Shader() = default;
    ~Shader();

    bool load(const std::string& vertPath, const std::string& fragPath);
    bool loadCompute(const std::string& compPath);
    void use() const { glUseProgram(m_program); }

    void setMat4(const char* name, const glm::mat4& m) const;
    void setVec3(const char* name, const glm::vec3& v) const;
    void setVec2(const char* name, const glm::vec2& v) const;
    void setFloat(const char* name, float v) const;
    void setInt(const char* name, int v) const;
    void setUint(const char* name, unsigned v) const;

    GLuint id() const { return m_program; }

private:
    GLuint m_program = 0;
};

} // namespace fw
