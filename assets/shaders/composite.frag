#version 430 core

// Final pass: add the blurred bloom onto the HDR scene. The scene was already
// graded in [0,1], so we leave midtones untouched (no global tonemap, which
// desaturates) and only apply a soft shoulder above ~0.8 so the hottest fire
// cores glow and roll off instead of flat-clipping to white.

in vec2 vUV;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform float uIntensity;

out vec4 FragColor;

void main() {
    vec3 scene = texture(uScene, vUV).rgb;
    vec3 bloom = texture(uBloom, vUV).rgb;
    vec3 col = scene + bloom * uIntensity;
    col = col / (1.0 + max(col - 0.8, vec3(0.0)));  // compress highlights only
    FragColor = vec4(col, 1.0);
}
