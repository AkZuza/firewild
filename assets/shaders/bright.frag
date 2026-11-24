#version 430 core

// Bright-pass: keep only the part of each pixel above the threshold, so bloom
// grows from the HDR fire emissive and not from the lit terrain (which is < 1).

in vec2 vUV;
uniform sampler2D uScene;
uniform float uThreshold;

out vec4 FragColor;

void main() {
    vec3 c = texture(uScene, vUV).rgb;
    float l = max(max(c.r, c.g), c.b);
    float k = max(l - uThreshold, 0.0) / max(l, 1e-4);  // soft knee
    FragColor = vec4(c * k, 1.0);
}
