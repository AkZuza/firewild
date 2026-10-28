#include "render/camera.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace fw {

void OrbitCamera::orbit(float dYaw, float dPitch) {
    yaw += dYaw;
    pitch += dPitch;
    const float lim = glm::radians(89.0f);
    pitch = std::clamp(pitch, glm::radians(5.0f), lim);
}

void OrbitCamera::zoom(float factor) {
    distance = std::clamp(distance * factor, 2.0f, 1000.0f);
}

glm::vec3 OrbitCamera::eye() const {
    float cp = std::cos(pitch);
    return target + distance * glm::vec3(cp * std::cos(yaw), std::sin(pitch), cp * std::sin(yaw));
}

glm::mat4 OrbitCamera::view() const {
    return glm::lookAt(eye(), target, glm::vec3(0, 1, 0));
}

glm::mat4 OrbitCamera::proj(float aspect) const {
    return glm::perspective(fovY, aspect > 0 ? aspect : 1.0f, 0.1f, 2000.0f);
}

} // namespace fw
