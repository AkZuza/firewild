#version 430 core

in vec3 vWorld;
in vec3 vNormal;
in vec3 vColor;

uniform vec3  uLightDir;  // points toward the light
uniform float uAlpha;     // 1.0 opaque (terrain), < 1.0 translucent (water)
uniform vec3  uCamPos;
uniform vec3  uFogColor;
uniform float uTime;
uniform int   uIsWater;

out vec4 FragColor;

float hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash(i), b = hash(i + vec2(1, 0));
    float c = hash(i + vec2(0, 1)), d = hash(i + vec2(1, 1));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorld);
    vec3 L = normalize(uLightDir);
    float alpha = uAlpha;
    vec3 lit;

    if (uIsWater == 1) {
        // Perturb the normal with two scrolling noise fields for ripples.
        vec2 uv = vWorld.xz * 0.15;
        float n1 = noise(uv + vec2(uTime * 0.25, uTime * 0.17));
        float n2 = noise(uv * 2.3 - vec2(uTime * 0.20, 0.0));
        vec3 Np = normalize(N + vec3((n1 - 0.5) * 0.4, 0.0, (n2 - 0.5) * 0.4));

        float fres = pow(1.0 - max(dot(Np, V), 0.0), 3.0);
        vec3 deep = vec3(0.03, 0.12, 0.20);
        vec3 shallow = vec3(0.10, 0.34, 0.44);
        vec3 water = mix(deep, shallow, 0.5 + 0.5 * Np.y);

        vec3 H = normalize(L + V);
        float spec = pow(max(dot(Np, H), 0.0), 120.0);

        lit = water + fres * vec3(0.5, 0.6, 0.72) + spec * vec3(1.0, 0.9, 0.7) * 1.3;
        alpha = mix(uAlpha, 0.95, fres);  // grazing angles read more opaque
    } else {
        float diff = max(dot(N, L), 0.0);
        float ambient = 0.32 + 0.18 * (N.y * 0.5 + 0.5);  // sky/ground hemisphere
        lit = vColor * (ambient + 0.75 * diff);
    }

    float dist = length(uCamPos - vWorld);
    float fog = 1.0 - exp(-dist * 0.0032);
    lit = mix(lit, uFogColor, clamp(fog, 0.0, 0.5));

    FragColor = vec4(lit, alpha);
}
