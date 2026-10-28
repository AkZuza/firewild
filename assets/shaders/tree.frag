#version 430 core

in vec3  vNormal;
in vec3  vColor;
in float vFoliage;
in float vState;   // 0 unburnt, 1 burning, 2 burnt
in float vBurn;    // 0..1

uniform vec3 uLightDir;  // points toward the light

out vec4 FragColor;

void main() {
    vec3 base = vColor;
    vec3 emissive = vec3(0.0);

    // Only the leaves change colour with fire state; the trunk keeps its wood.
    if (vFoliage > 0.5) {
        vec3 green = vColor;
        vec3 fire  = mix(vec3(1.0, 0.55, 0.05), vec3(1.0, 0.18, 0.0), vBurn); // orange->red
        vec3 charr = vec3(0.05, 0.045, 0.04);

        if (vState < 0.5) {
            base = green;                                   // unburnt
        } else if (vState < 1.5) {
            base = mix(green, fire, clamp(vBurn * 1.4, 0.0, 1.0)); // burning
            emissive = fire * vBurn * 0.9;                  // glow
        } else {
            base = charr;                                   // burnt
        }
    }

    vec3 N = normalize(vNormal);
    float diff = max(dot(N, normalize(uLightDir)), 0.0);
    vec3 lit = base * (0.35 + 0.75 * diff) + emissive;

    FragColor = vec4(lit, 1.0);
}
