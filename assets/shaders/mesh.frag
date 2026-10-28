#version 430 core

in vec3 vNormal;
in vec3 vColor;

uniform vec3 uLightDir;  // points toward the light
uniform float uAlpha;    // 1.0 opaque (terrain), < 1.0 translucent (water)

out vec4 FragColor;

void main() {
    vec3 N = normalize(vNormal);
    float diff = max(dot(N, normalize(uLightDir)), 0.0);
    vec3 lit = vColor * (0.4 + 0.7 * diff);
    FragColor = vec4(lit, uAlpha);
}
