#version 430 core

in vec2 vUV;              // x across the beam, y up the beam
uniform vec3  uColor;
uniform float uTime;

out vec4 FragColor;

void main() {
    // Bright thin core across the width, soft at the edges.
    float horiz = 1.0 - abs(vUV.x - 0.5) * 2.0;
    float core = pow(clamp(horiz, 0.0, 1.0), 2.0);

    // Dense and bright near the base, tapering toward the top; a gentle pulse.
    float up = 1.0 - vUV.y;
    float pulse = 0.85 + 0.15 * sin(uTime * 4.0 - vUV.y * 6.0);
    float alpha = core * (0.25 + 0.75 * up) * pulse;

    // HDR so the bloom pass blooms it into a glowing beacon.
    vec3 col = uColor * (1.6 + 1.8 * up);
    FragColor = vec4(col, alpha);
}
