#pragma once

// MORE OF SORA'S SHADERS (v1.0.9): the scenes of the themes added after the hexagon redesign, one page change per kind of theme (WIPES), and the
// glass of the cards. The rules are the ones of sora_shaders.hpp: plain GLSL for OpenGL and OpenGL ES, no arrays, floats only.

namespace synca::shaders {

// ------------------------------------------------------------------ EVERLASTING ETERNITY: the picture breathing in the wind, petals and light
inline constexpr char const* BLOOM = R"GLSL(
uniform sampler2D uP;
vec3 pic(vec2 q) { q = clamp(q, 0.002, 0.998); return texture2D(uP, vec2(q.x, 1.0 - q.y)).rgb; }
float petal(vec2 p, float s) { p /= s; return smoothstep(0.08, -0.08, length(vec2(p.x * (1.7 + p.y * 0.9), p.y)) - 0.8); }
vec3 scene(vec2 uv, vec2 st) {
    float asp = uR.x / uR.y, own = 1.763;
    vec2 q = st - 0.5;
    if (asp > own) q.y *= own / asp; else q.x *= asp / own;
    q = q * (0.93 - 0.015 * sin(uT * 0.21)) + 0.5 + uM * vec2(0.012, 0.009);
    // the flowers and the cloth on the right move in the wind, the face stays calm
    float soft = smoothstep(0.42, 0.95, q.x) * 0.8 + 0.2 * smoothstep(0.75, 1.0, q.y);
    vec2 wind = vec2(sin(uT * 0.9 + q.y * 7.0) + 0.5 * sin(uT * 1.6 + q.y * 15.0 + q.x * 5.0), cos(uT * 0.8 + q.x * 8.0));
    q += wind * vec2(0.0050, 0.0042) * soft + uM * vec2(0.016, 0.010) * soft;
    vec3 col = pic(q);
    float l = dot(col, vec3(0.33));
    // the white paper becomes a soft sky
    float paper = smoothstep(0.90, 0.995, min(col.r, min(col.g, col.b)));
    vec3 sky = mix(mix(uB, vec3(1.0), 0.45), mix(uC, vec3(1.0), 0.50), smoothstep(-0.8, 0.9, uv.y + 0.4 * fbm(uv * 1.3 + uT * 0.05)));
    col = mix(col, sky, paper * 0.75);
    float beam = noise(vec2((uv.x + uv.y * 0.55) * 2.6 + uT * 0.07, 3.0)) * noise(vec2((uv.x + uv.y * 0.55) * 6.0 - uT * 0.05, 9.0));
    col += vec3(1.0, 0.97, 0.84) * pow(beam, 1.6) * 0.42 * smoothstep(-1.2, 1.0, uv.y);
    // petals in three depths, turning in the air
    for (int i = 0; i < 4; i++) {
        float f = float(i), sc = 1.5 + f * 0.75;
        vec2 e = uv * sc + uM * (0.30 - 0.06 * f) + vec2(-uT * (0.20 + 0.05 * f) + 0.3 * sin(uT * 0.5 + uv.y * 1.4 + f), uT * (0.17 + 0.05 * f));
        vec2 c = floor(e);
        float h = hash(c + f * 23.0), h2 = hash(c + f * 7.0 + 40.0);
        vec2 o = (vec2(h, h2) - 0.5) * 0.55;
        vec2 p = rot(uT * (0.5 + h) + h2 * 6.28) * (fract(e) - 0.5 - o);
        p.y /= 0.35 + 0.65 * abs(sin(uT * (0.8 + h2) + h * 9.0));
        float m = petal(p, 0.10 + 0.07 * h2) * step(0.62, h);
        vec3 t = h2 < 0.34 ? uA : (h2 < 0.67 ? uB : uC);
        col = mix(col, mix(t, vec3(1.0), 0.30 + 0.35 * smoothstep(-0.1, 0.1, p.y)), m * (0.90 - 0.14 * f));
    }
    return col * 0.98;
}
)GLSL";

// ------------------------------------------------------------------ ECHOES OF MEMORIA: a black moon, white ink turning round it, the picture before it
inline constexpr char const* ECHO = R"GLSL(
uniform sampler2D uP;
vec3 scene(vec2 uv, vec2 st) {
    vec2 mid = vec2(-0.02, 0.80) + uM * vec2(0.02, 0.015);
    vec2 d = uv - mid;
    float r = length(d), a = atan(d.y, d.x);
    // ink that winds round the moon: two turning pictures take turns, so it is never wound up
    float k = fract(uT / 14.0), k2 = fract(uT / 14.0 + 0.5), w = 1.0 - abs(2.0 * k - 1.0);
    vec2 q = rot(uT * 0.05 + 1.5 / (r + 0.5) * (k - 0.5)) * d, q2 = rot(uT * 0.05 + 1.5 / (r + 0.5) * (k2 - 0.5)) * d + 9.0;
    vec2 wa = vec2(fbm(q * 1.5), fbm(q * 1.5 + 5.0)), wb = vec2(fbm(q2 * 1.5), fbm(q2 * 1.5 + 5.0));
    float ink = mix(fbm(q2 * 1.7 + wb * 2.2), fbm(q * 1.7 + wa * 2.2), w);
    vec3 paper = mix(vec3(0.20, 0.20, 0.23), vec3(0.93, 0.93, 0.96), smoothstep(0.26, 0.66, ink));
    paper *= 0.72 + 0.28 * smoothstep(-1.2, 0.2, uv.y);
    vec3 moon = vec3(0.012, 0.012, 0.018) + stars(uv, 16.0) * 0.55 + stars(uv + 4.0, 31.0) * 0.30;
    // rings of an echo leave the middle of the moon
    float wave = fract(r * 1.15 - uT * 0.13);
    moon += vec3(0.85, 0.88, 1.0) * smoothstep(0.022, 0.0, abs(wave - 0.5)) * 0.18 * exp(-r * 0.6);
    float big = 1.02;
    vec3 col = mix(moon, paper, smoothstep(big - 0.004, big + 0.004, r));
    float lit = 0.55 + 0.45 * sin(a * 2.0 + uT * 0.5);
    col += vec3(0.95, 0.96, 1.0) * (smoothstep(0.010, 0.0, abs(r - big - 0.012)) * 0.9 + exp(-abs(r - big) * 16.0) * 0.20) * lit;
    // the picture stands in the middle, its sides melt into the ink
    vec2 p = (uv - uM * vec2(0.035, 0.02)) * 0.985;
    p.y += 0.008 * sin(uT * 0.8);
    if (abs(p.x) < 1.0 && abs(p.y) < 1.0) {
        vec2 t = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
        vec3 c = texture2D(uP, t).rgb;
        float edge = smoothstep(0.97, 0.66, abs(p.x));
        // only what is brighter than the moon or stands in front is kept near the sides
        float body = smoothstep(0.62, 0.30, abs(p.x + 0.02));
        col = mix(col, c, max(edge * 0.55, body) * edge);
        // the red eye glows
        float eye = length((p - vec2(0.060, 0.302)) * vec2(1.0, 1.2));
        col += vec3(1.0, 0.10, 0.16) * exp(-eye * eye * 900.0) * (0.45 + 0.35 * sin(uT * 2.2));
    }
    // thin threads of ink in front
    float th = abs(fbm(vec2(uv.x * 0.9 - uT * 0.06, uv.y * 0.8 + 3.0)) - 0.5);
    col = mix(col, vec3(0.97), smoothstep(0.010, 0.0, th) * 0.30 * smoothstep(0.3, 1.0, abs(uv.x)));
    for (int i = 0; i < 2; i++) {
        vec2 e = uv * (3.0 + 2.0 * float(i)) + vec2(uT * 0.05, uT * 0.10);
        float h = hash(floor(e) + float(i) * 9.0);
        col += vec3(0.95) * smoothstep(0.035, 0.0, length(fract(e) - 0.5 - (vec2(h, fract(h * 7.0)) - 0.5) * 0.7)) * step(0.80, h) * 0.6;
    }
    return col * 0.92;
}
)GLSL";

// ------------------------------------------------------------------ AFTERFLOW: near black, slow violet ribbons of light, a soft grid
inline constexpr char const* FLOW = R"GLSL(
vec3 scene(vec2 uv, vec2 st) {
    vec3 ink = vec3(0.066, 0.064, 0.078);
    vec3 col = ink * (1.05 - 0.25 * length(uv) * 0.5);
    vec2 g = abs(fract(uv * 5.0 + uM * 0.06) - 0.5);
    col += uA * smoothstep(0.485, 0.5, max(g.x, g.y)) * 0.030;
    for (int i = 0; i < 6; i++) {
        float f = float(i);
        float y = 0.34 * sin(uv.x * (0.9 + 0.13 * f) + uT * (0.26 + 0.05 * f) + f * 0.55) + 0.16 * sin(uv.x * 2.1 - uT * 0.33 + f * 1.3);
        y += -0.42 + 0.10 * f + uM.y * 0.05 * f;
        float d = uv.y - y;
        float side = smoothstep(-2.0, 0.2, uv.x) * smoothstep(2.2, 0.4, uv.x);
        vec3 t = mix(uB, uA, f / 5.0);
        // a folded ribbon: a sharp lit edge above, the light falling away under it
        col += t * (exp(-abs(d) * 95.0) * 0.80 + exp(-max(-d, 0.0) * 7.0) * step(d, 0.0) * 0.15 + exp(-abs(d) * 16.0) * 0.11) * (0.35 + 0.65 * side);
    }
    vec2 e = uv * 3.2 + vec2(uT * 0.05, uT * 0.08);
    float h = hash(floor(e));
    col += uC * smoothstep(0.030, 0.0, length(fract(e) - 0.5 - (vec2(h, fract(h * 7.0)) - 0.5) * 0.7)) * step(0.72, h) * 0.55 * (0.5 + 0.5 * sin(uT + h * 40.0));
    return col;
}
)GLSL";

// ------------------------------------------------------------------ NIGHT STAR: a heavy metal star turning slowly before a cold light, pillars round it
inline constexpr char const* STAR = R"GLSL(
float gE;
float tri(vec2 p, float r) { return max(abs(p.x) * 0.8660254 + p.y * 0.5, -p.y) - r * 0.5; }
float frame(vec2 p, float r, float w) { return abs(tri(p, r)) - w; }
float map(vec3 p) {
    vec3 q = p;
    q.xz = rot(0.75 * sin(uT * 0.32) + uM.x * 0.35) * q.xz;
    q.yz = rot(0.22 * cos(uT * 0.27) - uM.y * 0.20) * q.yz;
    float a = frame(q.xy, 1.02, 0.060), b = frame(-q.xy, 1.02, 0.060);
    float d2 = min(a, b);
    vec2 e = vec2(d2, abs(q.z + (a < b ? 0.035 : -0.035)) - 0.085);
    gE = abs(min(e.x, e.y));
    float d = min(max(e.x, e.y), 0.0) + length(max(e, 0.0)) - 0.007;
    vec3 k = p;
    k.xz = rot(-uT * 0.24) * k.xz;
    k.xy = rot(uT * 0.10) * k.xy;
    vec2 t = vec2(abs(length(k.xy) - 1.24) - 0.018, abs(k.z) - 0.035);
    float ring = min(max(t.x, t.y), 0.0) + length(max(t, 0.0)) - 0.004;
    if (ring < d) { d = ring; gE = abs(min(t.x, t.y)); }
    return d;
}
vec3 scene(vec2 uv, vec2 st) {
    float r = length(uv);
    vec2 dir = uv / max(r, 0.001);
    float rays = pow(0.55 * noise(dir * 5.0 + vec2(uT * 0.10, 2.0)) + 0.45 * noise(dir * 14.0 + vec2(5.0, -uT * 0.08)), 2.6);
    vec3 col = uB * 0.05 + mix(uB, uA, 0.5) * rays * exp(-r * 0.75) * 1.45 + uA * 0.22 * exp(-r * r * 2.6);
    float pl = abs(fract(uv.x * 0.8 + uM.x * 0.05 + 0.5) - 0.5);
    float pillar = smoothstep(0.17, 0.15, pl) * smoothstep(0.75, 1.0, abs(uv.x));
    col = mix(col, uB * (0.015 + 0.10 * smoothstep(0.05, 0.15, pl)) + uA * 0.16 * smoothstep(0.012, 0.0, abs(pl - 0.155)), pillar * 0.9);
    vec3 ro = vec3(uM.x * 0.25, uM.y * 0.15, 3.7), rd = normalize(vec3(uv * 0.62 - ro.xy * 0.10, -1.5));
    float t = 1.4, glow = 0.0, hit = 0.0;
    vec3 p = ro;
    for (int i = 0; i < 60; i++) {
        p = ro + rd * t;
        float d = map(p);
        glow += 0.012 / (0.03 + d * d * 30.0);
        if (d < 0.0018 * t) { hit = 1.0; break; }
        t += d * 0.9;
        if (t > 7.0) break;
    }
    if (hit > 0.5) {
        float edge = gE;
        vec2 e = vec2(0.003, 0.0);
        float d0 = map(p);
        vec3 n = normalize(vec3(map(p + e.xyy), map(p + e.yxy), map(p + e.yyx)) - d0);
        vec3 l = normalize(vec3(-0.4, 0.8, 0.6)), rf = reflect(rd, n);
        float fre = pow(1.0 - max(dot(n, -rd), 0.0), 3.0);
        vec3 m = uB * 0.08 + uA * (0.05 + 0.30 * max(dot(n, l), 0.0)) * (0.7 + 0.3 * noise(p.xy * 26.0));
        m += uC * pow(max(dot(rf, l), 0.0), 18.0) * 0.9 + uA * smoothstep(0.75, 1.0, sin(rf.x * 5.0 + rf.y * 4.0)) * 0.35;
        m += uC * smoothstep(0.022, 0.0, edge) * 0.60 + uA * fre * 0.55;
        col = m;
    }
    col += uA * glow * 0.045;
    // splinters of stone hang in the air
    for (int i = 0; i < 3; i++) {
        float f = float(i);
        vec2 s = uv * (1.7 + f * 0.9) + uM * (0.22 - 0.05 * f) + vec2(uT * 0.03 * (f + 1.0), uT * 0.05);
        vec2 c = floor(s);
        float h = hash(c + f * 31.0);
        vec2 o = rot(uT * (h - 0.5) * 1.6 + h * 20.0) * (fract(s) - 0.5 - (vec2(h, fract(h * 9.0)) - 0.5) * 0.6);
        float sh = max(abs(o.x) * 1.5 + o.y * 0.45, -o.y) - (0.025 + 0.045 * fract(h * 5.0));
        col = mix(col, uB * 0.10 + uC * smoothstep(-0.02, 0.0, sh) * 0.45, smoothstep(0.008, -0.004, sh) * step(0.58, h) * smoothstep(0.35, 0.9, r));
    }
    return col * (1.0 - 0.30 * smoothstep(0.9, 2.0, r));
}
)GLSL";

// ================================================================================================================ the page changes
// Every kind of theme has its own. A wipe says WHEN a place of the screen is reached and WHAT it looks like while the new page is built:
//   float order(vec2 uv, vec2 st)          0 = reached first .. 1 = last
//   vec4  body(vec2 uv, vec2 st, float e)  its colour, and how bright the edge is; e = how long ago the edge went by (0 = now)
// globals: gT 0..1 inside this half, gO 0 = it covers the page, 1 = it opens over the new one; uM.x = the theme's variant (0, 1, 2)
inline constexpr char const* WIPE_HEAD = R"GLSL(
uniform sampler2D uS;
float gT;
float gO;
float gA;
vec3 page(vec2 st) { return texture2D(uS, clamp(st, 0.001, 0.999)).rgb; }
float seg(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    return length(pa - ba * clamp(dot(pa, ba) / max(dot(ba, ba), 0.0001), 0.0, 1.0));
}
vec3 cells(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    float d1 = 9.0, d2 = 9.0, id = 0.0;
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        vec2 g = vec2(float(x), float(y));
        vec2 o = vec2(hash(i + g), hash(i + g + 31.7)) * 0.86 + 0.07;
        float d = length(g + o - f);
        if (d < d1) { d2 = d1; d1 = d; id = hash(i + g + 5.0); }
        else if (d < d2) d2 = d;
    }
    return vec3(d2 - d1, id, d1);
}
)GLSL";

inline constexpr char const* WIPE_MAIN = R"GLSL(
void main() {
    vec2 st = gl_FragCoord.xy / uR;
    vec2 uv = (gl_FragCoord.xy * 2.0 - uR) / uR.y;
    gA = uR.x / uR.y;
    float k = clamp(uT, 0.0, 1.0);
    gO = step(0.5, k);
    gT = gO > 0.5 ? (k - 0.5) * 2.0 : k * 2.0;
    gT = mix(gT, gT * gT * (3.0 - 2.0 * gT), 0.55);
    float e = gT * 1.24 - 0.12 - clamp(order(uv, st), 0.0, 1.0);
    float went = smoothstep(0.0, 0.022, e);
    float a = gO > 0.5 ? 1.0 - went : went;
    vec4 b = body(uv, st, e);
    float rim = exp(-abs(e - 0.01) * 46.0) * b.a;
    vec3 col = b.rgb + mix(uA, vec3(1.0), 0.62) * rim;
    a = clamp(max(a, rim * 0.92), 0.0, 1.0);
    gl_FragColor = vec4(min(max(col, 0.0), 1.0) * a, a);
}
)GLSL";

// the ocean: a wave runs over the page from left to right, the page bends under its water; then it runs out to the right again
inline constexpr char const* W_WAVE = R"GLSL(
float crest(vec2 uv) { return 0.10 * sin(uv.y * 3.1 + gT * 7.0) + 0.05 * sin(uv.y * 7.3 - gT * 11.0) + 0.09 * (fbm(vec2(uv.y * 2.4, gT * 3.0)) - 0.5); }
float order(vec2 uv, vec2 st) { return clamp((st.x + (crest(uv) - 0.16 * (st.y - 0.5) * (st.y - 0.5) * 4.0) * 0.55 + 0.10) / 1.20, 0.0, 1.0); }
vec4 body(vec2 uv, vec2 st, float e) {
    float t = gT * 2.0 + gO * 2.0;
    vec2 w = vec2(fbm(uv * 2.2 + vec2(-t * 1.6, t * 0.3)), fbm(uv * 2.2 + vec2(4.0 - t * 1.4, 7.0)));
    float deep = smoothstep(0.0, 0.55, e);
    vec3 under = page(st + (w - 0.5) * 0.11 * (0.3 + deep));
    vec3 sea = mix(uB * 0.50, uB * 0.16, st.y * 0.4 + deep * 0.6);
    float caust = pow(1.0 - abs(2.0 * noise(uv * 4.5 + w * 3.0 + vec2(-t * 2.0, 0.0)) - 1.0), 6.0);
    vec3 col = mix(mix(under, sea, gO > 0.5 ? 1.0 : 0.42 + 0.58 * smoothstep(0.02, 0.40, e)), uA, 0.10) + uA * caust * 0.28;
    float foam = smoothstep(0.17, 0.0, abs(e)) * smoothstep(0.42, 0.72, noise(uv * vec2(9.0, 15.0) + vec2(-t * 7.0, 0.0)) * 0.65 + 0.5 * exp(-abs(e) * 14.0));
    col = mix(col, vec3(0.94, 0.98, 1.0), clamp(foam, 0.0, 1.0) * 0.92);
    vec2 bub = uv * 7.0 + vec2(-t, -t * 2.4);
    float h = hash(floor(bub));
    vec2 bo = (vec2(fract(h * 17.0), fract(h * 41.0)) - 0.5) * 0.55;
    float br = 0.03 + 0.15 * fract(h * 73.0);
    col += vec3(0.8, 0.95, 1.0) * smoothstep(0.035, 0.0, abs(length(fract(bub) - 0.5 - bo) - br)) * step(0.72, h) * 0.45;
    return vec4(col, 0.75);
}
)GLSL";

// a black hole in the middle pulls the whole page in; then the darkness itself falls into the point and the new page is there
inline constexpr char const* W_HOLE = R"GLSL(
float order(vec2 uv, vec2 st) {
    float r = length(uv) / length(vec2(gA, 1.0));
    if (gO < 0.5) return -1.0;
    float a = atan(uv.y, uv.x);
    return 1.0 - r + 0.035 * sin(a * 3.0 + r * 9.0 + gT * 8.0);
}
vec4 body(vec2 uv, vec2 st, float e) {
    float r = length(uv), k = gO > 0.5 ? 1.0 : gT;
    float pull = k * k;
    float hr = 0.02 + 0.62 * pull * (gO > 0.5 ? 1.0 - 0.65 * gT : 1.0);
    // where this place of the page stood before it was pulled here: further out, and turned round the middle
    float from = r + pull * (0.20 + 2.4 * pull) / (r + 0.22);
    float turn = 2.6 * pull / (r + 0.25);
    vec2 q = rot(turn) * (uv / max(r, 0.001)) * from;
    vec2 qs = vec2(q.x / gA, q.y) * 0.5 + 0.5;
    float in1 = step(0.0, qs.x) * step(qs.x, 1.0) * step(0.0, qs.y) * step(qs.y, 1.0);
    vec3 col = page(qs) * in1 * (1.0 - smoothstep(0.62, 1.0, k)) * smoothstep(hr, hr + 0.22, r);
    float a = atan(uv.y, uv.x);
    float sp = a + 3.2 * log(r + 0.12) + uT * 9.0;
    float sw = fbm(vec2(cos(sp), sin(sp)) * 2.6 + vec2(r * 2.0, -uT * 3.0));
    sw = mix(sw, fbm(vec2(cos(a) * 2.0 + r * 3.0 + uT * 5.0, sin(a) * 2.0 - uT * 6.0)), 0.5);
    float disc = exp(-abs(r - hr - 0.10) * 6.5) * smoothstep(hr * 0.98, hr + 0.03, r);
    col += mix(uA, uC, smoothstep(0.35, 0.0, r - hr)) * pow(sw, 1.7) * disc * 4.2 * smoothstep(0.0, 0.25, k);
    col += uC * smoothstep(0.022, 0.0, abs(r - hr - 0.012)) * 1.3 * smoothstep(0.02, 0.2, k);
    col *= smoothstep(hr - 0.012, hr + 0.004, r);
    return vec4(col, gO > 0.5 ? 0.9 : 0.0);
}
)GLSL";

// a galaxy: two arms of stars sweep round and leave the sky behind them
inline constexpr char const* W_SPIRAL = R"GLSL(
float order(vec2 uv, vec2 st) {
    float r = length(uv) / length(vec2(gA, 1.0)), a = atan(uv.y, uv.x), s = uM.x > 0.5 ? -1.0 : 1.0;
    float arm = fract((a * s / 6.2831853 + 0.75 * log(r + 0.07)) * 2.0);
    return arm * 0.80 + r * 0.20 + 0.05 * (hash(floor(uv * 60.0)) - 0.5);
}
vec4 body(vec2 uv, vec2 st, float e) {
    float t = gT + gO;
    vec2 q = rot(t * 1.6) * uv;
    float n = fbm(q * 1.7 + 3.0), m = fbm(q * 3.6 - 5.0);
    vec3 col = vec3(0.012, 0.008, 0.028) + uB * n * n * 0.75 + uA * m * m * 0.45;
    col += stars(q, 11.0) * 1.1 + stars(q + 3.0, 23.0) * 0.8;
    float dust = step(0.80, hash(floor(uv * 90.0))) * exp(-abs(e) * 13.0);
    col += mix(uC, vec3(1.0), 0.4) * dust * 1.3 + uC * exp(-dot(uv, uv) * 9.0) * 0.8;
    return vec4(col, 0.85);
}
)GLSL";

// falling code: every column comes down at its own speed
inline constexpr char const* W_CODE = R"GLSL(
float order(vec2 uv, vec2 st) {
    float c = floor(st.x * 46.0);
    float cell = floor(st.y * 27.0) / 27.0;
    return (1.0 - cell) * 0.52 + hash1(c + gO * 71.0) * 0.48;
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec2 g = st * vec2(46.0, 27.0), c = floor(g), f = fract(g);
    float s = hash(c + floor(uT * 34.0) * step(0.70, hash(c + 9.0)) * 0.37);
    vec2 b = floor(f * vec2(4.0, 5.0));
    float on = step(0.48, hash(vec2(b.x > 1.5 ? 3.0 - b.x : b.x, b.y) + s * 17.0));
    on *= step(0.08, f.x) * step(f.x, 0.92) * step(0.06, f.y) * step(f.y, 0.94);
    float head = exp(-abs(e - 0.02) * 26.0);
    vec3 col = uB * 0.05 + (uA * (0.16 + 0.70 * exp(-max(e, 0.0) * 4.5)) + mix(uC, vec3(1.0), 0.7) * head) * on;
    return vec4(col, 0.25);
}
)GLSL";

// fire: the page burns away from below; the new one shows through the ash
inline constexpr char const* W_FIRE = R"GLSL(
float order(vec2 uv, vec2 st) {
    float t = uT * 2.4;
    return st.y * 0.60 + 0.52 * fbm(uv * vec2(2.3, 1.7) + vec2(gO * 9.0, -t * 1.2)) - 0.06;
}
vec4 body(vec2 uv, vec2 st, float e) {
    float t = uT * 5.0;
    vec2 q = vec2(fbm(uv * 2.4 + vec2(0.0, -t)), fbm(uv * 2.4 + vec2(5.2, -t * 1.2)));
    float n = fbm(uv * 2.8 + q * 1.7 + vec2(0.0, -t * 1.6));
    float hot = exp(-max(e, 0.0) * 5.5);
    float g = clamp(n * 1.6 - 0.45 + hot * 0.65 - st.y * 0.25, 0.0, 1.3);
    vec3 col = vec3(0.020, 0.010, 0.008) + uB * smoothstep(0.05, 0.50, g) * 0.85;
    col = mix(col, uA * 1.05, smoothstep(0.35, 0.80, g));
    col = mix(col, mix(uC, vec3(1.0), 0.4) * 1.2, smoothstep(0.75, 1.15, g));
    vec2 s = uv * 6.0 + vec2(sin(uv.y * 4.0 + t) * 0.4, -t * 1.5);
    float h = hash(floor(s));
    col += uC * smoothstep(0.09, 0.0, length(fract(s) - 0.5)) * step(0.80, h) * 1.2;
    return vec4(col, 1.0);
}
)GLSL";

// tiles that turn over one after the other, their frames lit: from the middle outwards, or in rows (variant 1)
inline constexpr char const* W_CUBE = R"GLSL(
float order(vec2 uv, vec2 st) {
    vec2 c = floor(uv * 3.0);
    vec2 m = (c + 0.5) / 3.0;
    float far1 = uM.x > 0.5 ? (m.x / gA * 0.5 + 0.5) * 0.7 + (0.5 - m.y * 0.5) * 0.3 : max(abs(m.x) / gA, abs(m.y));
    vec2 f = abs(fract(uv * 3.0) - 0.5);
    return far1 * 0.62 + 0.14 * hash(c + gO * 5.0) + (0.5 - max(f.x, f.y)) * 0.34;
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec2 c = floor(uv * 3.0), f = fract(uv * 3.0) - 0.5;
    float b = max(abs(f.x), abs(f.y)), t = uT * 3.0;
    vec3 col = uB * (0.05 + 0.10 * hash(c));
    for (int i = 0; i < 4; i++) {
        float z = fract(float(i) / 4.0 + t * 0.35);
        col += mix(uB, uA, z) * smoothstep(0.022, 0.0, abs(b - z * 0.5)) * 0.65 * (1.0 - z);
    }
    float x = min(abs(f.x - f.y), abs(f.x + f.y));
    col += uA * smoothstep(0.016, 0.0, x) * 0.28 + mix(uA, vec3(1.0), 0.5) * smoothstep(0.47, 0.5, b) * 0.65;
    return vec4(col, 0.8);
}
)GLSL";

// two tall doors with arches close before the page, light behind them, and open again
inline constexpr char const* W_GATE = R"GLSL(
float order(vec2 uv, vec2 st) {
    float x = abs(uv.x) / gA;
    return gO > 0.5 ? x : 1.0 - x;
}
vec4 body(vec2 uv, vec2 st, float e) {
    // the wood goes with its door
    float open = gO > 0.5 ? gT : 1.0 - gT;
    vec2 p = vec2((abs(uv.x) - open * gA) * 1.6, uv.y);
    float w = p.x;
    vec2 q = vec2(fract(w * 1.15) - 0.5, p.y);
    float ar = q.y < 0.25 ? abs(q.x) - 0.36 : length(vec2(abs(q.x) + 0.20, q.y - 0.25)) - 0.56;
    float grain = noise(vec2(w * 26.0, uv.y * 2.0)) * 0.5 + noise(vec2(w * 70.0, uv.y * 4.0)) * 0.5;
    vec3 col = mix(uB, uA, 0.40) * (0.10 + 0.13 * grain);
    col *= 0.75 + 0.45 * smoothstep(0.02, -0.06, ar);
    col += mix(uA, uC, 0.5) * smoothstep(0.018, 0.0, abs(ar)) * 0.75 + mix(uA, uC, 0.4) * smoothstep(0.010, 0.0, abs(ar + 0.09)) * 0.35;
    float bar = abs(fract(uv.y * 1.2 + 0.5) - 0.5);
    col = mix(col, mix(uB, uC, 0.35) * 0.35, smoothstep(0.05, 0.04, bar) * 0.8);
    vec2 nail = vec2(fract(w * 4.6) - 0.5, (fract(uv.y * 1.2 + 0.5) - 0.5) * 3.8);
    col += uC * smoothstep(0.10, 0.04, length(nail)) * 0.35;
    float r = length(uv - vec2(0.0, 0.05));
    col += mix(uA, uC, 0.6) * (smoothstep(0.02, 0.0, abs(r - 0.34)) + smoothstep(0.02, 0.0, abs(r - 0.27)) * 0.6) * (1.0 - open);
    col += uC * exp(-abs(uv.x) * 26.0) * (1.0 - open) * 0.9;
    return vec4(col, 0.9);
}
)GLSL";

// a wash of light over soft clouds, from above (variant 1: from both sides)
inline constexpr char const* W_CLOUD = R"GLSL(
float order(vec2 uv, vec2 st) {
    float n = fbm(uv * 1.9 + vec2(uT * 1.2 + gO * 7.0, 0.0));
    float d = uM.x > 0.5 ? (gO > 0.5 ? abs(uv.x) / gA : 1.0 - abs(uv.x) / gA) : (gO > 0.5 ? length(uv) / length(vec2(gA, 1.0)) : 1.0 - st.y);
    return d * 0.66 + n * 0.55 - 0.10;
}
vec4 body(vec2 uv, vec2 st, float e) {
    float t = uT * 1.3;
    float n = fbm(uv * 1.6 + 0.8 * vec2(fbm(uv * 2.0 + t), fbm(uv * 2.0 + 4.0 - t)));
    vec3 col = mix(mix(uB, vec3(1.0), 0.42), mix(uC, vec3(1.0), 0.62), smoothstep(0.25, 0.68, n));
    vec2 d = uv - vec2(0.0, 0.5);
    float r = length(d);
    float ray = noise(d / max(r, 0.001) * 7.0 + vec2(t, 3.0));
    col += vec3(1.0, 0.95, 0.82) * pow(ray, 2.0) * exp(-r * 0.8) * 0.45;
    col = mix(col, vec3(1.0), exp(-abs(e) * 16.0) * 0.4);
    return vec4(col * 0.93, 0.45);
}
)GLSL";

// porcelain: the page breaks into white shards mended with metal; variant 1 = coloured glass
inline constexpr char const* W_SHARD = R"GLSL(
float order(vec2 uv, vec2 st) {
    vec3 k = cells(uv * 2.3 + 7.0 + gO * 3.0);
    float r = length(uv - vec2(-0.5, 0.3)) / 2.6;
    return r * 0.52 + k.y * 0.34 + (1.0 - clamp(k.x * 1.6, 0.0, 1.0)) * 0.14;
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec3 k = cells(uv * 2.3 + 7.0 + gO * 3.0);
    float shine = 0.5 + 0.5 * sin(k.y * 40.0 + uv.x * 3.0 + uv.y * 2.0 + uT * 9.0);
    vec3 white = mix(vec3(0.84, 0.84, 0.90), vec3(0.98), 0.4 + 0.6 * shine);
    if (uM.x > 0.5) white = mix(page(st + (k.y - 0.5) * 0.10) * (gO > 0.5 ? 0.0 : 1.0), mix(uB, uA, k.y), 0.45) + 0.16 * shine;
    white = mix(white, mix(uB, uA, 0.3), 0.55 * smoothstep(0.035, 0.0, abs(k.z - 0.30 - 0.05 * sin(k.y * 30.0))));
    vec3 metal = mix(uA, mix(uC, vec3(1.0), 0.5), shine);
    return vec4(mix(white, metal, smoothstep(0.085, 0.045, k.x)), 0.35);
}
)GLSL";

// a prism: slanted beams of every colour cross the page
inline constexpr char const* W_PRISM = R"GLSL(
vec3 spec(float x) { return clamp(1.5 - abs(4.0 * x - vec3(1.0, 2.0, 3.0)), 0.0, 1.0); }
float order(vec2 uv, vec2 st) {
    float s = st.x * 0.82 + st.y * 0.18;
    float band = floor(s * 9.0), f = fract(s * 9.0);
    return (band + (mod(band, 2.0) > 0.5 ? 1.0 - st.y : st.y) * 0.9 + f * 0.1) / 9.0 * 0.55 + 0.40 * (mod(band, 2.0) > 0.5 ? 1.0 - st.y : st.y);
}
vec4 body(vec2 uv, vec2 st, float e) {
    float s = st.x * 0.82 + st.y * 0.18;
    float band = floor(s * 9.0), f = fract(s * 9.0);
    vec3 c = mix(spec(fract(band / 9.0 + 0.08 + f * 0.11)), mix(uA, uB, band / 9.0), 0.35);
    vec3 col = c * (0.35 + 0.45 * f) + vec3(1.0) * smoothstep(0.06, 0.0, f) * 0.6;
    if (gO < 0.5) col = mix(col, page(st + vec2(0.05 * (f - 0.5), 0.0)), 0.30 * (1.0 - gT));
    col += vec3(1.0) * pow(max(0.0, sin(uv.y * 2.0 - uT * 9.0 + band)), 12.0) * 0.22;
    return vec4(col, 1.0);
}
)GLSL";

// rain: water runs down the page in long fingers
inline constexpr char const* W_RAIN = R"GLSL(
float order(vec2 uv, vec2 st) {
    float a = noise(vec2(uv.x * 5.0 + gO * 9.0, 1.0)), b = noise(vec2(uv.x * 17.0, 7.0 + gO));
    return (1.0 - st.y) * 0.62 + a * 0.28 + b * 0.12;
}
vec4 body(vec2 uv, vec2 st, float e) {
    float t = uT * 5.0;
    vec2 g = vec2(uv.x * 9.0, uv.y * 1.6 + t * (1.0 + hash1(floor(uv.x * 9.0))));
    float h = hash(floor(g));
    vec2 f = fract(g) - 0.5;
    float drop = smoothstep(0.28, 0.0, length(f * vec2(1.0, 0.45) - vec2((h - 0.5) * 0.5, 0.0)));
    vec2 off = vec2(f.x, f.y * 0.3) * drop * 0.10 + vec2((noise(vec2(uv.x * 14.0, uv.y * 2.0 + t)) - 0.5) * 0.030, 0.02);
    vec3 col = mix(page(st + off), uB * 0.20, gO > 0.5 ? 1.0 : 0.30 + 0.70 * smoothstep(0.05, 0.6, e));
    float n = noise(vec2(uv.x * 2.4, uv.y * 0.6 + t * 0.1));
    col += mix(uB, uA, step(0.5, n)) * n * n * 0.26 + mix(uA, vec3(1.0), 0.6) * drop * 0.24;
    col += vec3(0.8, 0.9, 1.0) * smoothstep(0.975, 1.0, noise(vec2(uv.x * 70.0 + uv.y * 5.0, uv.y * 1.5 + t * 3.0))) * 0.30;
    return vec4(col, 0.5);
}
)GLSL";

// a storm of petals blows across
inline constexpr char const* W_PETAL = R"GLSL(
float order(vec2 uv, vec2 st) { return st.x * 0.55 + (1.0 - st.y) * 0.25 + 0.36 * fbm(uv * 1.7 + vec2(-uT * 4.0, gO * 5.0)) - 0.06; }
vec4 body(vec2 uv, vec2 st, float e) {
    float t = uT * 3.4;
    vec3 col = mix(uB * 0.38, uA * 0.62, clamp(st.y + 0.5 * (fbm(uv * 1.4 + vec2(-t, 0.0)) - 0.5), 0.0, 1.0));
    for (int i = 0; i < 6; i++) {
        float f = float(i), sc = 5.2 - f * 0.62;
        vec2 g = uv * sc + vec2(-t * (1.2 + 0.25 * f), t * (0.35 + 0.08 * f) + sin(uv.x * 1.5 + f + t) * 0.35);
        vec2 c = floor(g);
        float h = hash(c + f * 17.0), h2 = hash(c + f * 5.0 + 30.0);
        vec2 p = rot(h * 6.28 + t * (1.0 + h2)) * (fract(g) - 0.5 - (vec2(h, h2) - 0.5) * 0.45);
        p.y /= 0.40 + 0.60 * abs(sin(t * (1.0 + h) + h2 * 9.0));
        float notch = smoothstep(0.0, 0.05, abs(p.x) + 0.25 - p.y);
        float m = smoothstep(0.03, -0.03, length(vec2(p.x * (1.8 + p.y * 1.6), p.y)) - 0.27) * notch * step(0.28, h);
        col = mix(col, mix(mix(uA, vec3(1.0), 0.30 + 0.45 * h2), uC, 0.35) * (0.70 + 0.30 * smoothstep(-0.2, 0.25, p.y)), m);
    }
    return vec4(col, 0.10);
}
)GLSL";

// flowers open all over the page
inline constexpr char const* W_BLOOM = R"GLSL(
float order(vec2 uv, vec2 st) {
    vec3 k = cells(uv * 1.7 + 4.0 + gO * 9.0);
    return k.y * 0.42 + clamp(k.z, 0.0, 1.0) * 0.62;
}
vec4 body(vec2 uv, vec2 st, float e) {
    float s = 1.7;
    vec2 p = uv * s + 4.0 + gO * 9.0, i = floor(p), f = fract(p);
    float best = 9.0, id = 0.0;
    vec2 v = vec2(0.0);
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        vec2 g = vec2(float(x), float(y));
        vec2 o = vec2(hash(i + g), hash(i + g + 31.7)) * 0.86 + 0.07;
        vec2 d = g + o - f;
        if (dot(d, d) < best) { best = dot(d, d); id = hash(i + g + 5.0); v = d; }
    }
    float r = sqrt(best), a = atan(v.y, v.x) + id * 6.28 + uT * 1.8 * (id - 0.5);
    vec3 tint = id < 0.34 ? uA : (id < 0.67 ? uB : uC);
    vec3 col = mix(tint, vec3(1.0), 0.15);
    for (int j = 0; j < 4; j++) {
        float q = float(j), n = 5.0 + floor(id * 4.0);
        float pt = (0.95 - 0.21 * q) * (0.60 + 0.40 * abs(cos((a + q * 0.4) * n * 0.5)));
        col = mix(col, mix(tint, vec3(1.0), 0.18 + 0.19 * q) * (0.72 + 0.40 * r / max(pt, 0.01)), smoothstep(0.02, -0.02, r - pt));
        col += vec3(1.0) * smoothstep(0.018, 0.0, abs(r - pt)) * 0.18;
    }
    col = mix(col, mix(uC, vec3(1.0, 0.92, 0.5), 0.6), smoothstep(0.13, 0.09, r));
    return vec4(col, 0.25);
}
)GLSL";

// ink: a black drop spreads over the paper and is drawn back in (variant 1: white ink on black)
inline constexpr char const* W_INK = R"GLSL(
float order(vec2 uv, vec2 st) {
    vec2 w = vec2(fbm(uv * 1.8 + gO * 4.0), fbm(uv * 1.8 + 6.0));
    float n = fbm(uv * 2.6 + w * 2.6);
    float r = length(uv - vec2(0.25, 0.1) * (1.0 - gO)) / 2.05;
    return (gO > 0.5 ? 1.0 - r : r) * 0.66 + n * 0.62 - 0.14;
}
vec4 body(vec2 uv, vec2 st, float e) {
    float t = uT * 1.6;
    vec2 q = rot(1.2 * t / (length(uv) + 0.6)) * uv;
    vec2 w = vec2(fbm(q * 1.6 + t), fbm(q * 1.6 + 5.0 - t));
    float n = fbm(q * 1.9 + w * 2.4);
    vec3 dark = vec3(0.020, 0.020, 0.028) + 0.16 * smoothstep(0.50, 0.75, n), light = mix(vec3(0.62), vec3(0.97), smoothstep(0.30, 0.62, n));
    vec3 col = uM.x > 0.5 ? mix(dark, light, smoothstep(0.52, 0.60, n)) : dark;
    col += vec3(0.95) * smoothstep(0.012, 0.0, abs(n - 0.55)) * 0.45;
    return vec4(col, uM.x > 0.5 ? 0.5 : 0.10);
}
)GLSL";

// a broken picture: slices of the page jump aside, blocks and lines of red and pink fill the screen
inline constexpr char const* W_GLITCH = R"GLSL(
float order(vec2 uv, vec2 st) {
    float s = floor(uT * 22.0);
    float row = floor(st.y * 23.0), h = hash(vec2(row, gO * 3.0));
    float col1 = floor(st.x * (3.0 + 10.0 * hash(vec2(row, 5.0))));
    return h * 0.62 + 0.38 * hash(vec2(col1, row) + gO) + 0.04 * (hash(vec2(row, s)) - 0.5);
}
vec4 body(vec2 uv, vec2 st, float e) {
    float s = floor(uT * 20.0);
    float row = floor(st.y * 31.0), h = hash(vec2(row, s));
    float jump = (h - 0.5) * 0.5 * step(0.45, hash(vec2(row, s + 9.0)));
    vec3 src = vec3(page(st + vec2(jump + 0.012, 0.0)).r, page(st + vec2(jump, 0.0)).g, page(st + vec2(jump - 0.012, 0.0)).b);
    vec2 c = floor((uv + vec2(jump, 0.0)) * vec2(3.0, 6.0));
    float b = hash(c + s * 0.31);
    vec3 col = b < 0.34 ? vec3(0.015, 0.010, 0.020) : (b < 0.62 ? uA : (b < 0.80 ? uB : (b < 0.90 ? vec3(0.96) : vec3(0.02))));
    float check = mod(floor(uv.x * 14.0 + jump * 9.0) + floor(uv.y * 14.0), 2.0);
    if (b > 0.90) col = mix(vec3(0.02), vec3(0.93), check);
    float bars = step(0.55, fract(st.x * 60.0 + h * 9.0)) * step(0.80, hash(vec2(floor(st.y * 9.0), s)));
    col = mix(col, vec3(0.02), bars);
    col = mix(src, col, gO > 0.5 ? 1.0 : smoothstep(0.0, 0.30, e));
    col *= 0.82 + 0.18 * step(0.5, fract(st.y * uR.y * 0.25));
    return vec4(col, 0.0);
}
)GLSL";

// smooth violet panels glide in one behind the other and out at the other side
inline constexpr char const* W_FLOW = R"GLSL(
float order(vec2 uv, vec2 st) {
    float s = uM.x > 0.5 ? 1.0 - st.x : st.x;
    return clamp((s + 0.085 * sin(st.y * 3.1415926) * (gO > 0.5 ? -1.0 : 1.0) + 0.05) / 1.10, 0.0, 1.0);
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec3 ink = vec3(0.075, 0.072, 0.092);
    float g = exp(-max(e, 0.0) * 5.0);
    vec3 col = mix(ink, uB, g * 0.80);
    col = mix(col, uA, exp(-max(e, 0.0) * 13.0) * 0.85);
    col += uA * smoothstep(0.012, 0.0, abs(e - 0.20)) * 0.55 + uC * smoothstep(0.008, 0.0, abs(e - 0.34)) * 0.40;
    float r = length(uv);
    float ring = abs(max(abs(uv.x), abs(uv.y)) - 0.17 - 0.03 * sin(uT * 20.0)) - 0.004;
    col += uC * smoothstep(0.012, 0.0, ring) * 0.55 * smoothstep(0.55, 1.0, gO > 0.5 ? 1.0 - gT : gT) + uA * exp(-r * r * 9.0) * 0.10;
    return vec4(col, 0.8);
}
)GLSL";

// neon tubes: lines of light switch on one by one and fill up; variant 1 = upright, like the signs of a street
inline constexpr char const* W_NEON = R"GLSL(
float order(vec2 uv, vec2 st) {
    float n = uM.x > 0.5 ? 18.0 : 11.0, x = uM.x > 0.5 ? st.x : st.y, y = uM.x > 0.5 ? st.y : st.x;
    float row = floor(x * n), f = abs(fract(x * n) - 0.5) * 2.0;
    float dir = mod(row, 2.0) > 0.5 ? y : 1.0 - y;
    return dir * 0.46 + f * 0.34 + 0.20 * hash1(row + 3.0 + gO * 11.0);
}
vec4 body(vec2 uv, vec2 st, float e) {
    float n = uM.x > 0.5 ? 18.0 : 11.0, x = uM.x > 0.5 ? st.x : st.y;
    float row = floor(x * n), f = abs(fract(x * n) - 0.5) * 2.0;
    vec3 t = mod(row, 3.0) < 0.5 ? uA : (mod(row, 3.0) < 1.5 ? uB : uC);
    float blink = step(0.12, hash(vec2(row, floor(uT * 26.0))));
    vec3 col = vec3(0.014, 0.008, 0.026) + t * (0.10 / (f + 0.12) * 0.55 + smoothstep(0.16, 0.05, f)) * (0.35 + 0.65 * blink) + vec3(1.0) * smoothstep(0.07, 0.0, f) * 0.6 * blink;
    return vec4(col, 0.5);
}
)GLSL";

// frost grows in from the edges, then the middle melts free
inline constexpr char const* W_FROST = R"GLSL(
float order(vec2 uv, vec2 st) {
    vec2 b = vec2(1.0 - abs(uv.x) / gA, 1.0 - abs(uv.y));
    float in1 = min(b.x * gA, b.y);
    float r = length(uv) / length(vec2(gA, 1.0));
    float a = noise(uv * 9.0 + 3.0) * 0.5 + 0.5 * abs(sin(atan(uv.y, uv.x) * 14.0 + noise(uv * 5.0) * 5.0));
    return gO > 0.5 ? r * 0.75 + 0.30 * noise(uv * 6.0) - 0.05 : in1 * 0.62 + a * 0.36;
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec3 k = cells(uv * 5.0), m = cells(uv * 13.0 + 3.0);
    vec3 col = mix(mix(uB, vec3(1.0), 0.55), vec3(0.96, 0.98, 1.0), 0.35 + 0.45 * k.y);
    if (gO < 0.5) col = mix(page(st + (k.y - 0.5) * 0.03), col, 0.45 + 0.55 * smoothstep(0.0, 0.5, e));
    col += vec3(1.0) * (smoothstep(0.05, 0.0, k.x) * 0.45 + smoothstep(0.06, 0.0, m.x) * 0.20);
    vec2 g = uv * 5.0 + vec2(0.4 * sin(uT * 9.0 + uv.y * 3.0), uT * 7.0);
    float h = hash(floor(g));
    vec2 f = fract(g) - 0.5;
    float a = atan(f.y, f.x), r = length(f);
    float flake = smoothstep(0.04, 0.0, abs(sin(a * 3.0)) * r - 0.012) * smoothstep(0.30, 0.26, r) * step(0.66, h);
    col = mix(col, vec3(1.0), flake * 0.9);
    return vec4(col * 0.95, 0.4);
}
)GLSL";

// shooting stars draw long slanted strokes until the night covers the page
inline constexpr char const* W_STARS = R"GLSL(
float order(vec2 uv, vec2 st) {
    vec2 p = rot(0.52) * uv;
    float row = floor(p.y * 13.0), h = hash1(row + 40.0 + gO * 17.0);
    return clamp((1.0 - (p.x / (gA + 0.6) * 0.5 + 0.5)) * 0.55 + h * 0.45, 0.0, 1.0);
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec2 p = rot(0.52) * uv;
    float f = abs(fract(p.y * 13.0) - 0.5) * 2.0;
    vec3 col = mix(uB * 0.10, uB * 0.30, 1.0 - st.y) + vec3(0.008, 0.008, 0.022);
    col += stars(uv, 13.0) * 1.0 + stars(uv + 7.0, 27.0) * 0.7;
    col += mix(uA, vec3(1.0), 0.45) * exp(-max(e, 0.0) * 8.0) * exp(-f * 2.6) * 1.2;
    return vec4(col, 1.0);
}
)GLSL";

// northern lights: curtains fall over the page and fade upwards
inline constexpr char const* W_AURORA = R"GLSL(
float order(vec2 uv, vec2 st) {
    float c = fbm(vec2(uv.x * 1.6 + uT * 1.5, gO * 6.0)), d = noise(vec2(uv.x * 9.0 - uT * 2.0, 3.0));
    return (gO > 0.5 ? st.y : 1.0 - st.y) * 0.58 + c * 0.42 + d * 0.12 - 0.06;
}
vec4 body(vec2 uv, vec2 st, float e) {
    float t = uT * 2.0;
    vec3 col = vec3(0.008, 0.016, 0.040) + stars(uv, 15.0) * 0.7;
    for (int i = 0; i < 4; i++) {
        float f = float(i);
        float x = uv.x + 0.35 * sin(uv.y * 1.3 + t + f * 1.7) + 0.20 * noise(vec2(uv.y * 2.0, t + f));
        float curtain = pow(noise(vec2(x * (2.2 + f) + f * 9.0, t * 0.5)), 2.0) * (0.55 + 0.45 * noise(vec2(x * 24.0, uv.y * 0.8 + t)));
        col += mix(mix(uA, uC, 0.3), uB, clamp(uv.y * 0.5 + 0.5 - 0.1 * f, 0.0, 1.0)) * curtain * 1.0 * smoothstep(-1.3, 0.2, uv.y + 0.3 * f);
    }
    return vec4(col, 0.7);
}
)GLSL";

// spirits: glowing circles swell among the leaves until they meet (variant 1: soap bubbles, 2: soft candy colours)
inline constexpr char const* W_BUBBLE = R"GLSL(
float order(vec2 uv, vec2 st) {
    vec3 k = cells(uv * 2.0 + vec2(1.0 + gO * 5.0, -uT * 0.5));
    return k.z * 0.66 + k.y * 0.30;
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec3 k = cells(uv * 2.0 + vec2(1.0 + gO * 5.0, -uT * 0.5));
    float rim = smoothstep(0.10, 0.0, k.x), f = k.z;
    vec3 a = mix(uB, uA, k.y);
    vec3 col = uM.x < 0.5 ? a * (0.10 + 0.55 * exp(-f * 3.6)) + mix(uA, vec3(1.0), 0.6) * exp(-f * f * 60.0)
        : mix(mix(a, uC, k.y * k.y), vec3(1.0), uM.x > 1.5 ? 0.55 : 0.30) * (0.78 + 0.26 * f);
    vec3 film = 0.5 + 0.5 * cos(6.28 * (k.x * 1.4 + k.y + vec3(0.0, 0.33, 0.67)));
    col += (uM.x < 0.5 ? uA * 0.30 : mix(film, vec3(1.0), 0.4) * 0.42) * rim;
    return vec4(col, 0.6);
}
)GLSL";

// fireworks: three bursts of sparks open over the page
inline constexpr char const* W_SPARK = R"GLSL(
float burst(vec2 p, float s) {
    float a = atan(p.y, p.x), r = length(p), n = 26.0;
    float h = hash1(floor((a / 6.2831853 + 0.5) * n) + s);
    return r * (0.72 + 0.56 * h);
}
float order(vec2 uv, vec2 st) {
    float a = burst(uv - vec2(-0.85, 0.35), 1.0 + gO), b = burst(uv - vec2(0.80, 0.45), 40.0 + gO) + 0.35, c = burst(uv - vec2(0.05, -0.30), 90.0 + gO) + 0.15;
    return min(a, min(b, c)) * 0.62;
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec3 col = vec3(0.020, 0.010, 0.035) + uB * 0.10 * (1.0 - st.y);
    float glow = exp(-max(e, 0.0) * 6.0);
    vec2 g = uv * 22.0;
    float h = hash(floor(g)), sp = smoothstep(0.32, 0.0, length(fract(g) - 0.5)) * step(0.45, h);
    vec3 t = h < 0.63 ? uA : (h < 0.82 ? uC : uB);
    col += t * sp * (glow * 1.7 + 0.28 * step(0.75, hash(floor(g) + floor(uT * 20.0))));
    col += mix(uA, uC, h) * glow * 0.40;
    return vec4(col, 0.9);
}
)GLSL";

// love letter: a heart grows until it is all there is; then a heart opens onto the new page
inline constexpr char const* W_HEART = R"GLSL(
float heart(vec2 p) {
    p.y += 0.25;
    p.x = abs(p.x);
    if (p.y + p.x > 1.0) return length(p - vec2(0.25, 0.75)) - 0.3535534;
    vec2 q = p - vec2(0.0, 1.0);
    float m = 0.5 * max(p.x + p.y, 0.0);
    vec2 w = p - m;
    return sqrt(min(dot(q, q), dot(w, w))) * sign(p.x - p.y);
}
float order(vec2 uv, vec2 st) { return clamp((heart(uv * 0.62 + vec2(0.0, 0.18)) + 0.36) / 1.55, 0.0, 1.0); }
vec4 body(vec2 uv, vec2 st, float e) {
    vec3 col = mix(uB * 0.75, uA, 0.35 + 0.35 * st.y);
    float d = heart(uv * 0.62 + vec2(0.0, 0.18));
    float w = fract(d * 5.0 - uT * 5.0);
    col = mix(col, mix(uA, vec3(1.0), 0.35), smoothstep(0.55, 0.60, w) * 0.40);
    vec2 g = uv * 3.0 + vec2(0.3 * sin(uT * 6.0 + uv.y * 2.0), -uT * 4.0);
    float h = hash(floor(g));
    float s = heart((fract(g) - 0.5) * (3.0 + 2.5 * h) + vec2(0.0, 0.2));
    col = mix(col, vec3(1.0, 0.93, 0.96), smoothstep(0.05, -0.05, s) * step(0.55, h) * 0.85);
    return vec4(col, 0.8);
}
)GLSL";

// minimal: thin lines, a plain panel, nothing else
inline constexpr char const* W_PLAIN = R"GLSL(
float order(vec2 uv, vec2 st) { return gO > 0.5 ? 1.0 - abs(uv.y) : abs(uv.y); }
vec4 body(vec2 uv, vec2 st, float e) {
    vec2 g = abs(fract(uv * 9.0) - 0.5);
    vec3 col = vec3(0.060, 0.060, 0.066) + 0.05 * smoothstep(0.06, 0.0, length(fract(uv * 9.0) - 0.5));
    return vec4(col, 0.9);
}
)GLSL";

// my picture: the blades of a camera close and open
inline constexpr char const* W_SHUTTER = R"GLSL(
float order(vec2 uv, vec2 st) {
    float r = length(uv), a = atan(uv.y, uv.x) + 0.9 * (gO > 0.5 ? 1.0 - gT : gT);
    float s = 6.2831853 / 7.0, q = mod(a, s) - s * 0.5;
    float d = r * cos(q) / 2.05;
    return clamp(gO > 0.5 ? d : 1.0 - d, 0.0, 1.0);
}
vec4 body(vec2 uv, vec2 st, float e) {
    float a = atan(uv.y, uv.x) + 0.9 * (gO > 0.5 ? 1.0 - gT : gT);
    float s = 6.2831853 / 7.0, id = floor(a / s), q = mod(a, s) / s;
    vec3 col = mix(vec3(0.05), vec3(0.17), q) * (0.8 + 0.2 * hash1(id)) + mix(uA, uB, q) * 0.10;
    col += vec3(0.75) * smoothstep(0.030, 0.0, q) * 0.35;
    return vec4(col, 0.7);
}
)GLSL";

// a star of metal: its six points fold in over the page, light between them
inline constexpr char const* W_STAR = R"GLSL(
float tri(vec2 p) { return max(abs(p.x) * 0.8660254 + p.y * 0.5, -p.y); }
float order(vec2 uv, vec2 st) {
    vec2 p = rot((gO > 0.5 ? gT : 1.0 - gT) * 0.9) * uv;
    float d = min(tri(p), tri(-p)) / 1.75;
    return clamp(gO > 0.5 ? d : 1.0 - d, 0.0, 1.0);
}
vec4 body(vec2 uv, vec2 st, float e) {
    vec2 p = rot((gO > 0.5 ? gT : 1.0 - gT) * 0.9) * uv;
    float a = tri(p), b = tri(-p), d = min(a, b), f = fract(d * 5.0 - uT * 3.0);
    vec3 col = uB * 0.08 + mix(uB, uA, 0.6) * (0.05 + 0.16 * f) * (0.7 + 0.3 * noise(uv * 30.0));
    col += uC * smoothstep(0.93, 1.0, f) * 0.45 + uA * smoothstep(0.02, 0.0, abs(a - b)) * 0.35;
    float r = length(uv);
    col += uC * pow(noise(uv / max(r, 0.001) * 9.0 + uT * 3.0), 3.0) * exp(-r) * 0.8;
    return vec4(col, 0.95);
}
)GLSL";

// ================================================================================================================ the glass of the cards
// uK 1 = liquid glass, 2 = frosted ice; uZ the card's size in points; uV the screen's place and size in pixels; uS the picture behind the cards,
// uQ the same one small and soft; uH 1 = that picture is there
inline constexpr char const* GLASS_VERTEX = R"GLSL(
attribute vec4 a_position;
attribute vec2 a_texCoord;
attribute vec4 a_color;
#ifdef GL_ES
varying highp vec2 vP;
varying highp vec4 vC;
#else
varying vec2 vP;
varying vec4 vC;
#endif
void main() { gl_Position = CC_MVPMatrix * a_position; vP = a_texCoord; vC = a_color; }
)GLSL";

inline constexpr char const* GLASS_FRAGMENT = R"GLSL(
#ifdef GL_ES
precision highp float;
#endif
varying vec2 vP;
varying vec4 vC;
uniform sampler2D uS;
uniform sampler2D uQ;
uniform vec2 uZ;
uniform vec4 uV;
uniform vec4 uX;
uniform float uK;
uniform float uH;
uniform float uT;
uniform vec3 uA;
uniform vec3 uI;
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
vec3 cells(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    float d1 = 9.0, d2 = 9.0, id = 0.0;
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        vec2 g = vec2(float(x), float(y));
        vec2 o = vec2(hash(i + g), hash(i + g + 31.7)) * 0.86 + 0.07;
        float d = length(g + o - f);
        if (d < d1) { d2 = d1; d1 = d; id = hash(i + g + 5.0); }
        else if (d < d2) d2 = d;
    }
    return vec3(d2 - d1, id, d1);
}
float box(vec2 p, vec2 b, float r) { vec2 q = abs(p) - b + r; return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r; }
float cut(vec2 p, vec2 b, float c) {
    float d = box(p, b, 2.0);
    d = max(d, (p.y - p.x - (b.x + b.y - c)) * 0.7071);
    return max(d, (p.x - p.y - (b.x + b.y - c)) * 0.7071);
}
void main() {
    vec2 b = uZ * 0.5, p = vP - b;
    float r = min(22.0, min(b.x, b.y));
    float d = uK < 1.5 ? box(p, b, r) : cut(p, b, 15.0);
    float px = 0.75;
    float in1 = smoothstep(px, -px, d);
    vec2 at = (gl_FragCoord.xy - uV.xy) / uV.zw;
    vec4 o = vec4(0.0);
    // its shadow
    float sh = uK < 1.5 ? box(p + vec2(0.0, 4.0), b, r) : cut(p + vec2(0.0, 3.0), b, 15.0);
    o.a = exp(-max(sh, 0.0) / 6.0) * 0.30 * (1.0 - in1);
    if (in1 > 0.0) {
        vec2 e = vec2(1.0, 0.0);
        vec2 n = uK < 1.5 ? vec2(box(p + e.xy, b, r) - box(p - e.xy, b, r), box(p + e.yx, b, r) - box(p - e.yx, b, r)) * 0.5
            : vec2(cut(p + e.xy, b, 15.0) - cut(p - e.xy, b, 15.0), cut(p + e.yx, b, 15.0) - cut(p - e.yx, b, 15.0)) * 0.5;
        vec3 col;
        float al = 1.0;
        if (uK < 1.5) {
            // liquid glass: thick at its rim, so the picture behind bends there; clear in the middle
            float t = clamp(-d / 24.0, 0.0, 1.0), bend = pow(1.0 - t, 2.4);
            vec2 off = -n * bend * 34.0 / uX.xy + vec2(noise(p * 0.012 + uT * 0.10) - 0.5, noise(p * 0.012 + 9.0) - 0.5) * 5.0 / uX.xy;
            vec3 soft = texture2D(uQ, at + off).rgb;
            vec3 sharp = vec3(texture2D(uS, at + off * 1.10).r, texture2D(uS, at + off).g, texture2D(uS, at + off * 0.90).b);
            col = mix(sharp, soft, 0.72 - 0.35 * bend);
            float l = dot(col, vec3(0.30, 0.59, 0.11));
            col = mix(vec3(l), col, 1.28);
            // dark enough for white words, whatever stands behind
            col = mix(col, uI, 0.50 + 0.30 * smoothstep(0.30, 0.95, l));
            float up = clamp(n.y * 0.80 - n.x * 0.60, -1.0, 1.0);
            float rim = smoothstep(2.4, 0.4, abs(d + 1.1));
            col += vec3(1.0) * rim * (0.16 + 0.80 * pow(max(up, 0.0), 1.6) + 0.42 * pow(max(-up, 0.0), 2.0));
            col += mix(uA, vec3(1.0), 0.6) * bend * (0.10 + 0.12 * max(up, 0.0));
            float shine = exp(-pow((p.x * 0.55 + p.y - b.y * 0.95 + 26.0 * sin(uT * 0.33)) / 34.0, 2.0));
            col += vec3(1.0) * shine * 0.045;
            if (uH < 0.5) { col = uI + vec3(1.0) * rim * 0.4; al = 0.80; }
        }
        else {
            // ice: the picture behind is milky, every splinter turns it a little, fine cracks run through
            vec2 w = p + 9.0 * vec2(noise(p * 0.03), noise(p * 0.03 + 7.0));
            vec3 k = cells(w * 0.0105 + 5.0), m = cells(w * 0.031 + 11.0);
            float grain = noise(p * 1.1) - 0.5;
            vec2 off = (vec2(k.y, fract(k.y * 7.0)) - 0.5) * 30.0 / uX.xy + vec2(grain, noise(p * 1.1 + 5.0) - 0.5) * 7.0 / uX.xy;
            col = texture2D(uQ, at + off).rgb;
            float l = dot(col, vec3(0.30, 0.59, 0.11));
            col = mix(col, vec3(l) * vec3(0.86, 0.95, 1.08), 0.35);
            col = mix(col, uI * vec3(0.95, 1.05, 1.20), 0.52 + 0.26 * smoothstep(0.30, 0.95, l));
            vec3 ice = vec3(0.86, 0.95, 1.0);
            col += ice * (0.030 + 0.030 * k.y + 0.022 * grain);
            // the cracks: long ones that come and go along their way, and a net of finer ones near the edges
            float way = smoothstep(0.40, 0.66, noise(p * 0.013 + 2.0)), edge = smoothstep(46.0, 0.0, -d);
            col += ice * smoothstep(0.022, 0.004, k.x) * (0.10 + 0.26 * way);
            col -= vec3(0.05) * smoothstep(0.040, 0.020, k.x) * smoothstep(0.012, 0.024, k.x) * way;
            col += ice * smoothstep(0.040, 0.008, m.x) * (0.05 * way + 0.20 * edge * noise(p * 0.05));
            // hoarfrost at the rim, a few crystals that glitter
            float hoar = smoothstep(20.0 + 26.0 * noise(p * 0.045), 0.0, -d);
            col = mix(col, ice * 0.80, hoar * (0.16 + 0.30 * noise(p * 0.55)) * smoothstep(0.1, 1.0, hoar + 0.3));
            float g = hash(floor(p * 0.5));
            col += vec3(1.0) * step(0.9965, g) * (0.25 + 0.45 * pow(0.5 + 0.5 * sin(uT * 1.7 + g * 9000.0), 4.0));
            col += ice * smoothstep(2.0, 0.3, abs(d + 0.9)) * (0.42 + 0.30 * max(n.y, 0.0)) + mix(uA, ice, 0.5) * exp(d / 7.0) * 0.10;
            if (uH < 0.5) al = 0.86;
        }
        o = vec4(mix(vec3(0.0), clamp(col, 0.0, 1.0), in1), max(o.a, in1 * al));
    }
    gl_FragColor = vec4(o.rgb, o.a * vC.a);
}
)GLSL";

// the picture behind the cards, small and soft (13 x 13 points in two passes)
inline constexpr char const* SOFT_MAIN = R"GLSL(
uniform sampler2D uS;
void main() {
    vec2 st = gl_FragCoord.xy / uR, s = uM / uR;
    vec3 c = texture2D(uS, st).rgb * 0.150;
    c += (texture2D(uS, st + s * 1.3).rgb + texture2D(uS, st - s * 1.3).rgb) * 0.140;
    c += (texture2D(uS, st + s * 3.2).rgb + texture2D(uS, st - s * 3.2).rgb) * 0.115;
    c += (texture2D(uS, st + s * 5.1).rgb + texture2D(uS, st - s * 5.1).rgb) * 0.080;
    c += (texture2D(uS, st + s * 7.0).rgb + texture2D(uS, st - s * 7.0).rgb) * 0.055;
    c += (texture2D(uS, st + s * 9.0).rgb + texture2D(uS, st - s * 9.0).rgb) * 0.035;
    gl_FragColor = vec4(c, 1.0);
}
)GLSL";

}
