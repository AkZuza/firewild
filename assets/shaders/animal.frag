#version 430 core

in vec3 vWorld;
in vec3 vNormal;
in vec3 vColor;

uniform vec3  uLightDir;
uniform vec3  uCamPos;
uniform vec3  uFogColor;
uniform vec3  uTint;     // per-animal colour multiplier

out vec4 FragColor;

void main() {
    vec3 N = normalize(vNormal);
    float diff = max(dot(N, normalize(uLightDir)), 0.0);
    float ambient = 0.35 + 0.15 * (N.y * 0.5 + 0.5);
    vec3 lit = vColor * uTint * (ambient + 0.8 * diff);

    float dist = length(uCamPos - vWorld);
    float fog = 1.0 - exp(-dist * 0.0032);
    lit = mix(lit, uFogColor, clamp(fog, 0.0, 0.5));

    FragColor = vec4(lit, 1.0);
}
