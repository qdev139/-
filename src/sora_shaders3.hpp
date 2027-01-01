#pragma once

// ALYA (v1.0.40): her page change. The rules are the ones of sora_shaders2.hpp.

namespace synca::shaders {

// the parts of it: a lollipop, hearts, sprinkles, wrapped sweets, the word "chu"
inline constexpr char const* CANDY_PARTS = R"GLSL(
float bar(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    return length(pa - ba * clamp(dot(pa, ba) / max(dot(ba, ba), 0.0001), 0.0, 1.0));
}
float love(vec2 p) {
    p.y += 0.5;
    p.x = abs(p.x);
    if (p.y + p.x > 1.0) return length(p - vec2(0.25, 0.75)) - 0.3535534;
    vec2 q = p - vec2(0.0, 1.0);
    vec2 w = p - 0.5 * max(p.x + p.y, 0.0);
    return sqrt(min(dot(q, q), dot(w, w))) * sign(p.x - p.y);
}
// the sugar of a lollipop at p (1 = its edge): white, pink and rose winding out of the middle
vec3 sugar(vec2 p, float turn) {
    float r = length(p), a = atan(p.y, p.x);
    float s = sin(a * 2.0 + 11.0 * sqrt(r + 0.02) - turn), t = sin(a * 2.0 + 11.0 * sqrt(r + 0.02) - turn + 1.15);
    vec3 c = mix(vec3(1.0, 0.95, 0.965), mix(uA, vec3(1.0), 0.18), smoothstep(-0.10, 0.10, s));
    c = mix(c, uA * vec3(0.93, 0.66, 0.80), smoothstep(0.80, 0.90, t));
    return c;
}
vec4 lolly(vec2 p, float r, float turn) {
    float l = length(p) / r, px = 0.006 / r;
    vec2 s = rot(-0.62) * p;
    float stick = smoothstep(0.012, 0.0, max(abs(s.x) - r * 0.060, max(s.y, -s.y - r * 2.5)));
    vec4 o = vec4(mix(vec3(0.99, 0.97, 0.98), vec3(0.82, 0.76, 0.84), smoothstep(-0.03, 0.05, s.x / r)), stick);
    vec3 c = sugar(p / r, turn) * (1.0 - 0.28 * smoothstep(0.62, 1.0, l));
    vec2 g = p / r - vec2(-0.34, 0.42);
    c = mix(c, vec3(1.0), 0.60 * smoothstep(0.20, 0.0, length(rot(0.8) * g * vec2(0.55, 1.7))));
    c = mix(c, vec3(1.0), 0.45 * smoothstep(0.05, 0.0, abs(l - 0.90)) * smoothstep(0.1, 0.9, p.y / r));
    return mix(o, vec4(c, 1.0), smoothstep(1.0 + px, 1.0 - px, l));
}
// c, h and u as strokes; the distance to them
float chu(vec2 p) {
    vec2 c = p + vec2(0.78, 0.0);
    float a = atan(c.y, c.x);
    float d = abs(a) > 0.72 ? abs(length(c) - 0.25) : min(length(c - 0.25 * vec2(cos(0.72), sin(0.72))), length(c - 0.25 * vec2(cos(0.72), -sin(0.72))));
    vec2 h = p;
    d = min(d, bar(h, vec2(-0.20, 0.55), vec2(-0.20, -0.25)));
    d = min(d, h.y > 0.05 ? abs(length(h - vec2(0.0, 0.05)) - 0.20) : 9.0);
    d = min(d, bar(h, vec2(0.20, 0.05), vec2(0.20, -0.25)));
    vec2 u = p - vec2(0.78, 0.0);
    d = min(d, bar(u, vec2(-0.20, 0.25), vec2(-0.20, -0.05)));
    d = min(d, u.y < -0.05 ? abs(length(u - vec2(0.0, -0.05)) - 0.20) : 9.0);
    d = min(d, bar(u, vec2(0.20, 0.25), vec2(0.20, -0.25)));
    return d;
}
vec3 letters(vec3 col, vec2 p, float much) {
    float d = chu(p);
    col = mix(col, uA * vec3(0.94, 0.62, 0.78), smoothstep(0.158, 0.143, d) * 0.80 * much);
    col = mix(col, mix(uA, vec3(1.0), 0.50), smoothstep(0.105, 0.085, d) * 0.80 * much);
    col = mix(col, vec3(1.0), smoothstep(0.022, 0.010, abs(d - 0.098)) * much);
    return col + vec3(1.0, 0.75, 0.86) * exp(-max(d - 0.10, 0.0) * 22.0) * 0.16 * much;
}
// sugar strands strewn in cells
float patches(vec2 p) { return noise(p) * 0.62 + noise(p * 2.1 + 7.3) * 0.38; }
vec3 strewn(vec3 col, vec2 p, float much) {
    vec2 c = floor(p), f = fract(p) - 0.5;
    float h = hash(c), h2 = hash(c + 17.0);
    vec2 q = rot(h * 6.28 + uT * (h2 - 0.5) * 0.8) * (f - (vec2(h2, h) - 0.5) * 0.4);
    float d = bar(q, vec2(-0.13, 0.0), vec2(0.13, 0.0)) - 0.045;
    vec3 t = h2 < 0.35 ? uA : (h2 < 0.65 ? uB : (h2 < 0.85 ? vec3(1.0, 0.84, 0.42) : vec3(0.62, 0.38, 0.42)));
    return mix(col, t, smoothstep(0.025, 0.0, d) * step(0.56, h) * much);
}
)GLSL";

// the lollipop grows over the page with its stick, "chu" pops up in the middle, then it is eaten along its own spiral
inline constexpr char const* W_CANDY = R"GLSL(
float disc(vec2 uv) { return length(uv - vec2(0.0, 0.10) * (1.0 - gT)) / 2.12; }
float order(vec2 uv, vec2 st) {
    float r = length(uv), a = atan(uv.y, uv.x);
    if (gO > 0.5) return clamp((r + 0.30 * fract((a + 9.0 * sqrt(r + 0.02) + 4.0 * gT) / 6.2831853)) / 2.35, 0.0, 1.0);
    vec2 s = rot(-0.62) * uv;
    float stick = abs(s.x) < 0.05 + 0.03 * gT && s.y < 0.0 ? (-s.y - 1.15) / 2.12 : 2.0;
    return clamp(min(disc(uv), stick), 0.0, 1.0);
}
vec4 body(vec2 uv, vec2 st, float e) {
    float r = length(uv), now = gT * 1.24 - 0.12;
    if (gO < 0.5 && now - disc(uv) < 0.0) return vec4(mix(vec3(1.0, 0.98, 0.99), vec3(0.84, 0.77, 0.86), smoothstep(-0.05, 0.06, (rot(-0.62) * uv).x)), 0.35);
    float size = gO > 0.5 ? 2.12 : max(now, 0.02) * 2.12;
    vec3 col = sugar(uv / mix(size, 2.12, 0.5), uT * 15.0);
    col *= gO > 0.5 ? 1.0 : 1.0 - 0.25 * smoothstep(0.10, 0.0, e);
    col = mix(col, vec3(1.0), 0.30 * smoothstep(0.55, 0.0, abs(uv.x + uv.y * 0.5 + 0.7)) * smoothstep(-0.4, 1.0, uv.y));
    col = strewn(col, uv * 3.0 + vec2(0.0, uT * 2.0), 0.9);
    vec2 g = uv * 2.4 + vec2(0.0, -uT * 3.0);
    float h = hash(floor(g));
    col = mix(col, mix(uB, vec3(1.0), 0.08), smoothstep(0.06, -0.03, love(rot(h * 5.0) * (fract(g) - 0.5 - 0.36 * (vec2(hash(floor(g) + 51.0), hash(floor(g) + 77.0)) - 0.5)) * (2.8 + 2.0 * h))) * step(0.72, h));
    float pop = smoothstep(0.30, 0.46, uT) * (1.0 - smoothstep(0.60, 0.72, uT));
    if (pop > 0.01) col = letters(col, rot(0.22) * uv * (1.45 - 0.35 * pop - 0.10 * sin(pop * 3.14)), pop);
    return vec4(col, 0.55);
}
)GLSL";

}
