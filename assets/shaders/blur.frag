#version 430 core

// Separable 9-tap Gaussian. Run once horizontally then once vertically (uDir is
// a texel-sized step along one axis), repeated a few times for a wide glow.

in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uDir;   // (1/width, 0) or (0, 1/height)

out vec4 FragColor;

void main() {
    float w[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
    vec3 c = texture(uTex, vUV).rgb * w[0];
    for (int i = 1; i < 5; ++i) {
        c += texture(uTex, vUV + uDir * float(i)).rgb * w[i];
        c += texture(uTex, vUV - uDir * float(i)).rgb * w[i];
    }
    FragColor = vec4(c, 1.0);
}
