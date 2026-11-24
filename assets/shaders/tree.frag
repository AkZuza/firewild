#version 430 core

in vec3  vWorld;
in vec3  vNormal;
in vec3  vColor;
in float vFoliage;
in float vState;   // 0 unburnt, 1 burning, 2 burnt
in float vBurn;    // 0..1 (1 = freshly lit / hottest, 0 = burning out)
in float vLocalH;  // 0 base .. 1 crown

uniform vec3  uLightDir;   // points toward the light
uniform vec3  uCamPos;
uniform vec3  uFogColor;
uniform float uTime;

out vec4 FragColor;

// Cheap value noise for flame flicker.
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
    vec3 base = vColor;
    vec3 emissive = vec3(0.0);
    float burning = 0.0;  // 1 while actively on fire, for rim/fog tinting

    if (vFoliage > 0.5) {
        // The loaded model's leaves are teal; steer foliage to a forest green,
        // with subtle per-tree variation from the model colour's luminance.
        float lv = dot(vColor, vec3(0.299, 0.587, 0.114));
        vec3 green = mix(vec3(0.11, 0.30, 0.09), vec3(0.27, 0.52, 0.17), lv);
        green *= 0.85 + 0.3 * vLocalH;  // darker in the shaded interior canopy
        vec3 charr = vec3(0.05, 0.043, 0.04);

        if (vState < 0.5) {
            base = green;                                   // unburnt
        } else if (vState < 1.5) {
            burning = 1.0;
            // Flicker: two scrolling noise fields, faster near the crown.
            float n = noise(vWorld.xz * 2.5 + vec2(0.0, uTime * 5.0)) * 0.6
                    + noise(vWorld.xz * 7.0 - vec2(uTime * 9.0, 0.0)) * 0.4;
            float flick = mix(0.6, 1.25, n) * (0.7 + 0.6 * vLocalH);

            // Heat ramp: embers (deep red) -> orange -> hot amber core.
            vec3 ember = vec3(0.70, 0.07, 0.015);
            vec3 mid   = vec3(1.0, 0.33, 0.05);
            vec3 hot   = vec3(1.0, 0.72, 0.28);
            float heat = clamp(vBurn * flick, 0.0, 1.0);
            vec3 fire = heat > 0.5 ? mix(mid, hot, (heat - 0.5) * 2.0)
                                   : mix(ember, mid, heat * 2.0);

            base = mix(green * 0.3, fire, clamp(vBurn * 1.5, 0.2, 1.0));
            emissive = fire * flick * (0.4 + 1.1 * vBurn);  // bright, glowing
        } else {
            // Burnt: charred, with a faint dying-ember shimmer in the crevices.
            float e = noise(vWorld.xz * 6.0 + uTime * 0.5);
            base = charr;
            emissive = vec3(0.25, 0.06, 0.01) * smoothstep(0.75, 1.0, e) * 0.5;
        }
    }

    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorld);
    float diff = max(dot(N, normalize(uLightDir)), 0.0);
    float ambient = 0.33 + 0.17 * (N.y * 0.5 + 0.5);   // sky-ground hemisphere
    vec3 lit = base * (ambient + 0.8 * diff) + emissive;

    // Rim light: very subtle sky tint on living trees, strong fiery halo on
    // burning ones (keeps green trees from glowing cyan at grazing angles).
    float rim = pow(1.0 - max(dot(N, V), 0.0), 3.5);
    vec3 rimCol = mix(vec3(0.30, 0.42, 0.30), vec3(1.0, 0.5, 0.15), burning);
    lit += rim * rimCol * (0.08 + 1.1 * burning);

    // Distance haze (subtle -- just enough to give depth, not drown the scene).
    float dist = length(uCamPos - vWorld);
    float fog = 1.0 - exp(-dist * 0.0032);
    lit = mix(lit, uFogColor, clamp(fog, 0.0, 0.5));

    FragColor = vec4(lit, 1.0);
}
