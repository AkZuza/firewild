#include "render/bloom.h"

#include <algorithm>
#include <cstdio>

#include <glm/glm.hpp>

namespace fw {

namespace {
GLuint make_color_tex(int w, int h) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}
} // namespace

Bloom::~Bloom() {
    destroyTargets();
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
}

bool Bloom::init(const std::string& assetDir) {
    auto p = [&](const char* f) { return assetDir + "/" + f; };
    bool ok = m_bright.load(p("shaders/fullscreen.vert"), p("shaders/bright.frag")) &&
              m_blur.load(p("shaders/fullscreen.vert"), p("shaders/blur.frag")) &&
              m_composite.load(p("shaders/fullscreen.vert"), p("shaders/composite.frag"));
    glGenVertexArrays(1, &m_vao);
    if (!ok) std::fprintf(stderr, "[bloom] shader load failed\n");
    m_ready = ok;
    return ok;
}

void Bloom::destroyTargets() {
    if (m_sceneColor) glDeleteTextures(1, &m_sceneColor);
    if (m_sceneDepth) glDeleteRenderbuffers(1, &m_sceneDepth);
    if (m_sceneFbo)   glDeleteFramebuffers(1, &m_sceneFbo);
    for (int i = 0; i < 2; ++i) {
        if (m_blurTex[i]) glDeleteTextures(1, &m_blurTex[i]);
        if (m_blurFbo[i]) glDeleteFramebuffers(1, &m_blurFbo[i]);
    }
    m_sceneColor = m_sceneDepth = m_sceneFbo = 0;
    m_blurTex[0] = m_blurTex[1] = m_blurFbo[0] = m_blurFbo[1] = 0;
}

void Bloom::resize(int w, int h) {
    if (w == m_w && h == m_h && m_sceneFbo) return;
    if (w < 1 || h < 1) return;
    destroyTargets();
    m_w = w; m_h = h;
    m_bw = std::max(1, w / 2); m_bh = std::max(1, h / 2);

    // HDR scene target (float colour + depth).
    glGenFramebuffers(1, &m_sceneFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_sceneFbo);
    m_sceneColor = make_color_tex(w, h);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_sceneColor, 0);
    glGenRenderbuffers(1, &m_sceneDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, m_sceneDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_sceneDepth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        std::fprintf(stderr, "[bloom] scene FBO incomplete\n");

    // Half-res ping-pong blur targets.
    for (int i = 0; i < 2; ++i) {
        glGenFramebuffers(1, &m_blurFbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, m_blurFbo[i]);
        m_blurTex[i] = make_color_tex(m_bw, m_bh);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_blurTex[i], 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Bloom::beginScene() {
    glBindFramebuffer(GL_FRAMEBUFFER, m_sceneFbo);
    glViewport(0, 0, m_w, m_h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
}

void Bloom::composite() {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(m_vao);

    // Bright-pass: scene -> blurTex[0] (half res).
    glBindFramebuffer(GL_FRAMEBUFFER, m_blurFbo[0]);
    glViewport(0, 0, m_bw, m_bh);
    m_bright.use();
    m_bright.setInt("uScene", 0);
    m_bright.setFloat("uThreshold", m_threshold);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_sceneColor);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // Separable Gaussian, ping-ponging blurTex[0] <-> blurTex[1].
    m_blur.use();
    m_blur.setInt("uTex", 0);
    for (int i = 0; i < m_iterations; ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, m_blurFbo[1]);        // horizontal
        m_blur.setVec2("uDir", glm::vec2(1.0f / m_bw, 0.0f));
        glBindTexture(GL_TEXTURE_2D, m_blurTex[0]);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glBindFramebuffer(GL_FRAMEBUFFER, m_blurFbo[0]);        // vertical
        m_blur.setVec2("uDir", glm::vec2(0.0f, 1.0f / m_bh));
        glBindTexture(GL_TEXTURE_2D, m_blurTex[1]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    // Composite scene + bloom into the default framebuffer.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, m_w, m_h);
    m_composite.use();
    m_composite.setInt("uScene", 0);
    m_composite.setInt("uBloom", 1);
    m_composite.setFloat("uIntensity", m_intensity);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_sceneColor);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_blurTex[0]);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
}

} // namespace fw
