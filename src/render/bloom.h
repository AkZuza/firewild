#pragma once

#include <string>

#include <glad/gl.h>

#include "render/gl_shader.h"

namespace fw {

// HDR bloom post-process. The scene is drawn into a floating-point colour target
// so the fire emissive can exceed 1.0; a bright-pass extracts those highlights,
// a separable Gaussian blurs them (ping-pong, at half resolution), and a final
// pass adds the glow back over the tonemapped scene. This is what turns the
// fire from bright pixels into light that bleeds into the air around it.
//
// Usage per frame:
//   bloom.resize(w, h);     // no-op unless the size changed
//   bloom.beginScene();     // bind the HDR target; draw the 3D scene
//   bloom.composite();      // bright -> blur -> composite into framebuffer 0
class Bloom {
public:
    ~Bloom();

    bool init(const std::string& assetDir);
    bool ok() const { return m_ready; }

    void resize(int w, int h);
    void beginScene();   // bind HDR scene FBO, set viewport, clear
    void composite();    // run the chain, output to the default framebuffer

    float& threshold() { return m_threshold; }
    float& intensity() { return m_intensity; }

private:
    void destroyTargets();

    bool m_ready = false;
    int m_w = 0, m_h = 0;    // scene target size
    int m_bw = 0, m_bh = 0;  // blur (half) size

    GLuint m_vao = 0;                    // empty VAO for the fullscreen triangle
    GLuint m_sceneFbo = 0, m_sceneColor = 0, m_sceneDepth = 0;
    GLuint m_blurFbo[2] = {0, 0}, m_blurTex[2] = {0, 0};

    Shader m_bright, m_blur, m_composite;
    float m_threshold = 1.0f;
    float m_intensity = 1.1f;
    int m_iterations = 5;  // blur passes (each is one H + one V)
};

} // namespace fw
