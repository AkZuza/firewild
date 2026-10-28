#pragma once

#include <glm/glm.hpp>

namespace fw {

// Simple orbit camera: spins around a target, scroll to zoom. Driven directly
// from GLFW input in App (while ImGui isn't capturing the mouse).
class OrbitCamera {
public:
    glm::vec3 target{0, 0, 0};
    float distance = 40.0f;
    float yaw = 0.7f;     // radians
    float pitch = 0.7f;   // radians
    float fovY = glm::radians(50.0f);

    void orbit(float dYaw, float dPitch);
    void zoom(float factor);

    glm::vec3 eye() const;
    glm::mat4 view() const;
    glm::mat4 proj(float aspect) const;
};

} // namespace fw
