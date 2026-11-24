#version 430 core

in vec2 vNdc;

uniform mat4  uInvViewProj;  // clip -> world, to get a view ray per pixel
uniform vec3  uCamPos;
uniform vec3  uSunDir;       // points toward the sun
uniform float uFireGlow;     // 0..1, how much the fire reddens the haze

out vec4 FragColor;

void main() {
    // Reconstruct the world-space ray through this pixel.
    vec4 far = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    vec3 dir = normalize(far.xyz / far.w - uCamPos);
    float h = clamp(dir.y * 0.5 + 0.5, 0.0, 1.0);  // 0 at nadir, 1 at zenith

    // Vertical gradient: hazy horizon up to a deeper zenith blue.
    vec3 zenith  = vec3(0.26, 0.45, 0.75);
    vec3 horizon = vec3(0.78, 0.82, 0.86);
    // Fire pushes a smoky orange into the horizon band when the world is burning.
    horizon = mix(horizon, vec3(0.62, 0.34, 0.20), uFireGlow * 0.7);
    vec3 col = mix(horizon, zenith, pow(h, 0.55));

    // Sun disc + broad glow along the sun direction.
    float s = max(dot(dir, normalize(uSunDir)), 0.0);
    col += vec3(1.0, 0.85, 0.6) * pow(s, 200.0) * 1.5;        // disc
    col += vec3(1.0, 0.75, 0.45) * pow(s, 6.0) * 0.25;         // halo

    FragColor = vec4(col, 1.0);
}
