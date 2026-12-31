#pragma once

// The canvas painter's pixel math (plain C++, no cocos): used by canvas.cpp and by tools/paintpreview.cpp, which writes the same
// pictures to a PNG so the look can be checked without the game.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

namespace canvas_core {

enum Kind { DARK = 0, PINK = 1, BUTTON = 2 };

struct C3 {
    uint8_t r, g, b;
};

using Theme = std::function<C3(C3)>;

struct RGBA {
    float r, g, b, a;   // premultiplied
};

inline RGBA over(RGBA d, RGBA s) {
    float k = 1.f - s.a;
    return { s.r + d.r * k, s.g + d.g * k, s.b + d.b * k, s.a + d.a * k };
}
inline RGBA lerp(RGBA a, RGBA b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t };
}
inline RGBA scale(RGBA c, float k) { return { c.r * k, c.g * k, c.b * k, c.a * k }; }
inline float smooth(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / (e1 - e0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
inline float sdRound(float x, float y, float x0, float y0, float x1, float y1, float r) {
    float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    float hx = (x1 - x0) * 0.5f - r, hy = (y1 - y0) * 0.5f - r;
    float qx = std::abs(x - cx) - hx, qy = std::abs(y - cy) - hy;
    return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
}
inline C3 mix(C3 a, C3 b, float t) {
    return { static_cast<uint8_t>(a.r + (b.r - a.r) * t + 0.5f), static_cast<uint8_t>(a.g + (b.g - a.g) * t + 0.5f),
        static_cast<uint8_t>(a.b + (b.b - a.b) * t + 0.5f) };
}

constexpr float PAD = 8.f;

// THE HEXAGON SHAPES (the hexagon redesign): every surface of the menus is one of two shapes. HEXED = a bar whose two ends come to a point,
// like a stretched hexagon (buttons, tabs, value boxes); CUT = a panel with its top left and bottom right corners cut off at 45 degrees
struct Step {   // kept for the callers: the stepped edges of the old look are not drawn any more
    int side;
    float y0, y1, dx;
};
inline bool isHexed(float w, float h, bool button) { return h <= 34.f || (button && h <= 60.f) || w < 26.f; }
inline float hexEnd(float w, float h) { return std::min(h * 0.5f * 0.57735f, w * 0.30f); }
inline float cutSize(float w, float h, float r) { return std::clamp(std::max(r * 1.15f, std::min(w, h) * 0.10f), 6.f, std::min(18.f, std::min(w, h) * 0.32f)); }
inline float shapeDist(float x, float y, float w, float h, float r, bool hexed) {
    if (hexed) {
        float hh = h * 0.5f, e = hexEnd(w, h);
        float ay = std::abs(y - hh), ax = std::abs(x - w * 0.5f);
        float len = std::hypot(hh, e);
        // the slanted end from (w / 2, 0) to (w / 2 - e, hh), and the flat top / bottom
        float slant = ((ax - w * 0.5f) * hh + ay * e) / std::max(1e-3f, len);
        return std::max(slant, ay - hh);
    }
    float d = sdRound(x, y, 0.f, 0.f, w, h, std::min(3.f, r));
    float c = cutSize(w, h, r);
    d = std::max(d, (c - x + (y - h)) * 0.70710678f);
    return std::max(d, ((x - w) - y + c) * 0.70710678f);
}
// paints a w x h panel (points) at s pixels per point into W x H straight-alpha RGBA, row 0 at the top
inline void paint(std::vector<uint8_t>& pixels, int W, int H, float s, float w, float h, float r, Kind kind, uint8_t const base[4], float alphaMul,
    Theme const& theme, std::vector<Step> const* steps = nullptr, float pad = PAD) {
    auto col = [&](C3 c, float a) {
        C3 t = theme(c);
        a = std::clamp(a, 0.f, 1.f);
        return RGBA { t.r / 255.f * a, t.g / 255.f * a, t.b / 255.f * a, a };
    };
    float aa = 1.f / s;
    bool button = kind == BUTTON;
    bool pink = kind == PINK;
    float lip = button ? std::clamp(h * 0.11f, 2.f, 4.f) : 0.f;
    C3 b3 { base[0], base[1], base[2] };
    bool sitePink = base[0] > 190 && base[1] < 120 && base[2] > 120;
    C3 top = sitePink ? C3 { 255, 127, 210 } : mix(b3, { 255, 255, 255 }, 0.28f);
    C3 mid = sitePink ? C3 { 255, 46, 166 } : b3;
    C3 bottom = sitePink ? C3 { 196, 20, 127 } : mix(b3, { 0, 0, 0 }, 0.28f);
    C3 lipC = sitePink ? C3 { 125, 11, 80 } : mix(b3, { 0, 0, 0 }, 0.55f);
    float aMul = (base[3] < 250 ? std::max(0.35f, base[3] / 255.f) : 1.f) * alphaMul;
    pixels.assign(static_cast<size_t>(W) * H * 4, 0);
    // v1.53.0: every colour is themed ONCE here (the theme mapping per pixel made a theme switch take seconds)
    RGBA cTop = col(top, 1.f), cMid = col(mid, 1.f), cBottom = col(bottom, 1.f), cLip = col(lipC, 1.f);
    // v1.66.0 THE NEW LOOK: glass panels (a violet gradient you can half see through), a gradient border (pink at the top left, violet,
    // a touch of cyan at the bottom right) with a soft purple glow outside and a fine light inside; buttons a glossy purple-pink gradient
    // with a rim of light and their own glow
    RGBA gTopPink = col({ 255, 150, 232 }, 1.f), gViolet = col({ 206, 112, 255 }, 1.f), gCyan = col({ 170, 150, 255 }, 1.f);
    // v1.79.0 SAKURA GLASS (the owner's reference): the glow round a panel is pink-magenta, brighter and wider
    RGBA glowC = col({ 255, 92, 222 }, 1.f);
    // v1.66.2 LIQUID GLASS: more see-through (the scene shows), a curved highlight over the top, a light caught on the lower rim
    RGBA glassTop = pink ? col({ 118, 50, 150 }, 0.72f) : col({ 74, 30, 106 }, 0.70f);
    RGBA glassBottom = pink ? col({ 74, 28, 104 }, 0.66f) : col({ 38, 13, 62 }, 0.66f);
    if (button && sitePink) {
        // v1.79.0: the hot pink glossy pill of the reference's MACRO button
        cTop = col({ 255, 168, 236 }, 1.f);
        cMid = col({ 255, 76, 196 }, 1.f);
        cBottom = col({ 214, 38, 166 }, 1.f);
        cLip = col({ 128, 20, 98 }, 1.f);
    }
    // THE NEW SKIN. Buttons: a flat magenta -> purple sweep (their own colour when they are not pink) with a bright hairline; panels: dark
    // ink glass with a thin pink-white line that is brightest at the two cut corners.
    bool hexed = isHexed(w, h, button);
    RGBA white = { 1.f, 1.f, 1.f, 1.f };
    RGBA bLeft, bRight;
    if (sitePink) {
        bLeft = col({ 255, 74, 178 }, 1.f);
        bRight = col({ 158, 74, 255 }, 1.f);
    }
    else {
        bLeft = col(mix(b3, { 255, 255, 255 }, 0.16f), 1.f);
        bRight = col(mix(b3, { 40, 0, 90 }, 0.30f), 1.f);
    }
    RGBA inkTop = pink ? col({ 126, 34, 120 }, 0.62f) : col({ 30, 12, 46 }, 0.74f);
    RGBA inkBottom = pink ? col({ 74, 26, 112 }, 0.58f) : col({ 13, 5, 24 }, 0.80f);
    RGBA lineC = col({ 255, 186, 236 }, 1.f);
    (void)cTop; (void)cMid; (void)cBottom; (void)cLip; (void)gTopPink; (void)gViolet; (void)gCyan; (void)glassTop; (void)glassBottom; (void)lip;
    auto rows = [&](int rowFrom, int rowTo) {
    for (int py = rowFrom; py < rowTo; ++py) {
        float y = (static_cast<float>(H - py) - 0.5f) / s - pad;
        float ty = std::clamp(1.f - y / std::max(1.f, h), 0.f, 1.f);
        for (int px = 0; px < W; ++px) {
            float x = (static_cast<float>(px) + 0.5f) / s - pad;
            float tx = std::clamp(x / std::max(1.f, w), 0.f, 1.f);
            RGBA out { 0.f, 0.f, 0.f, 0.f };
            float d = shapeDist(x, y, w, h, r, hexed);
            float ds = shapeDist(x, y + 1.6f, w, h, r, hexed);
            out = over(out, { 0.f, 0.f, 0.f, (1.f - smooth(-1.5f, 5.f, ds)) * (button ? 0.34f : 0.28f) * aMul });
            if (d > 0.f) out = over(out, scale(button ? lerp(bLeft, bRight, tx) : glowC, std::exp(-d / (button ? 2.8f : 3.2f)) * (button ? 0.40f : 0.13f) * aMul));
            float cover = std::clamp(0.5f - d / aa, 0.f, 1.f);
            if (cover > 0.f) {
                RGBA body;
                if (button) {
                    body = lerp(bLeft, bRight, std::clamp(tx * 0.85f + ty * 0.25f - 0.05f, 0.f, 1.f));
                    float gloss = (1.f - smooth(0.02f, 0.62f, ty)) * 0.17f;
                    body = over(body, scale(white, gloss));
                    float dark = smooth(0.55f, 1.f, ty) * 0.16f;
                    body = over(body, { 0.f, 0.f, 0.f, dark });
                    float rim = (1.f - smooth(0.f, 0.95f, std::abs(d + 0.75f))) * (0.62f - 0.30f * ty);
                    body = over(body, scale(white, rim));
                    body = scale(body, std::min(1.f, aMul * 1.15f));
                }
                else {
                    body = lerp(inkTop, inkBottom, ty);
                    // light falling in from the two cut corners
                    float corner = std::exp(-std::hypot(x, y - h) / 70.f) + std::exp(-std::hypot(x - w, y) / 70.f);
                    body = over(body, scale(glowC, std::min(1.f, corner) * (pink ? 0.16f : 0.11f)));
                    float bright = std::min(1.f, std::exp(-std::hypot(x, y - h) / 120.f) + std::exp(-std::hypot(x - w, y) / 120.f));
                    float line = 1.f - smooth(0.f, 0.85f, std::abs(d + 0.7f));
                    body = over(body, scale(lineC, line * ((pink ? 0.52f : 0.30f) + 0.50f * bright)));
                    if (h > 60.f) {
                        // a second, very faint line a little inside it
                        float line2 = 1.f - smooth(0.f, 0.7f, std::abs(d + 4.6f));
                        body = over(body, scale(lineC, line2 * (0.05f + 0.16f * bright)));
                    }
                    body = scale(body, aMul);
                }
                out = over(out, scale(body, cover));
            }            uint8_t* p = &pixels[(static_cast<size_t>(py) * W + px) * 4];
            float a = std::clamp(out.a, 0.f, 1.f);
            float inv = a > 1e-4f ? 1.f / a : 0.f;
            p[0] = static_cast<uint8_t>(std::clamp(out.r * inv, 0.f, 1.f) * 255.f + 0.5f);
            p[1] = static_cast<uint8_t>(std::clamp(out.g * inv, 0.f, 1.f) * 255.f + 0.5f);
            p[2] = static_cast<uint8_t>(std::clamp(out.b * inv, 0.f, 1.f) * 255.f + 0.5f);
            p[3] = static_cast<uint8_t>(a * 255.f + 0.5f);
        }
    }
    };    // big panels: the rows are split over the CPU's cores (the pixels of a row depend on nothing else)
    size_t work = static_cast<size_t>(W) * H;
    int threads = work > 60000 ? std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 8) : 1;
    if (threads <= 1) {
        rows(0, H);
        return;
    }
    std::vector<std::thread> pool;
    int chunk = (H + threads - 1) / threads;
    for (int i = 1; i < threads; ++i) {
        int a0 = i * chunk, a1 = std::min(H, a0 + chunk);
        if (a0 < a1) pool.emplace_back(rows, a0, a1);
    }
    rows(0, std::min(H, chunk));
    for (auto& th : pool) th.join();
}

}
