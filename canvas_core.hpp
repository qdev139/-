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

// v1.81.1 THE KIT'S STEPPED EDGES (asked): a stretch of a panel's left (side -1) or right (side 1) edge, from y0 to y1 (points from the
// bottom), stands out by dx (dx > 0) or is cut in by -dx (dx < 0); the steps are softened so the border and the glow follow them
struct Step {
    int side;
    float y0, y1, dx;
};
// v1.81.2 (asked: curved, not blocky): the edge is bent, not cut: each stretch moves the edge out / in along a smooth S-curve at both ends,
// so the panel's outline flows in and out like the kit's
inline float edgeShift(float y, int side, std::vector<Step> const* steps) {
    float o = 0.f;
    for (auto const& st : *steps) {
        if (st.side != side) continue;
        float t = std::min(22.f, (st.y1 - st.y0) * 0.5f);
        o += st.dx * smooth(st.y0 - t, st.y0 + t, y) * (1.f - smooth(st.y1 - t, st.y1 + t, y));
    }
    return o;
}
inline float stepped(float d, float x, float y, float w, float h, float r, std::vector<Step> const* steps) {
    if (!steps || steps->empty()) return d;
    // the point is moved towards the panel by as much as its edge moved out there, then measured against the plain rounded box
    float sx = x < w * 0.5f ? x + edgeShift(y, -1, steps) : x - edgeShift(y, 1, steps);
    return sdRound(sx, y, 0.f, 0.f, w, h, r);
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
    auto rows = [&](int rowFrom, int rowTo) {
    for (int py = rowFrom; py < rowTo; ++py) {
        float y = (static_cast<float>(H - py) - 0.5f) / s - pad;
        float ty = std::clamp(1.f - y / std::max(1.f, h), 0.f, 1.f);
        for (int px = 0; px < W; ++px) {
            float x = (static_cast<float>(px) + 0.5f) / s - pad;
            float tx = std::clamp(x / std::max(1.f, w), 0.f, 1.f);
            RGBA out { 0.f, 0.f, 0.f, 0.f };
            float d = steps ? stepped(0.f, x, y, w, h, r, steps) : sdRound(x, y, 0.f, 0.f, w, h, r);
            float ds = steps ? stepped(0.f, x, y + 1.8f, w, h, r, steps) : sdRound(x, y + 1.8f, 0.6f, 0.f, w - 0.6f, h, r);
            // a soft drop shadow, and a purple glow around the edge
            out = over(out, { 0.f, 0.f, 0.f, (1.f - smooth(-1.5f, 5.f, ds)) * (button ? 0.40f : 0.30f) * aMul });
            if (d > 0.f) out = over(out, scale(button ? cMid : glowC, std::exp(-d / (button ? 3.0f : 3.6f)) * (button ? 0.46f : 0.32f) * aMul));
            float cover = std::clamp(0.5f - d / aa, 0.f, 1.f);
            if (cover > 0.f) {
                RGBA body;
                // the border's colour along the edge: pink (top left) -> violet -> cyan (bottom right)
                float along = std::clamp(tx * 0.55f + ty * 0.45f, 0.f, 1.f);
                RGBA edge = along < 0.6f ? lerp(gTopPink, gViolet, along / 0.6f) : lerp(gViolet, gCyan, (along - 0.6f) / 0.4f * 0.55f);
                if (button) {
                    float df = sdRound(x, y, 0.f, lip, w, h, r);
                    float faceCover = std::clamp(0.5f - df / aa, 0.f, 1.f);
                    float fy = std::clamp(1.f - (y - lip) / std::max(1.f, h - lip), 0.f, 1.f);
                    RGBA face = fy < 0.46f ? lerp(cTop, cMid, fy / 0.46f) : lerp(cMid, cBottom, (fy - 0.46f) / 0.54f);
                    // a soft diagonal sheen and a gloss on the upper half
                    float sheen = (1.f - smooth(0.f, 0.35f, std::abs(tx - fy * 0.6f - 0.15f))) * 0.07f;
                    float gloss = (1.f - smooth(0.04f, 0.52f, fy)) * 0.20f;
                    face = over(face, { gloss + sheen, gloss + sheen, gloss + sheen, gloss + sheen });
                    // a rim of light all round (brighter on top)
                    float rim = (1.f - smooth(0.f, 1.1f, std::abs(df + 0.8f))) * (0.30f + 0.35f * (1.f - fy));
                    face = over(face, { rim, rim, rim, rim });
                    body = lerp(cLip, face, faceCover);
                }
                else {
                    body = lerp(glassTop, glassBottom, ty);
                    // the glass: a faint veil, lighter at the top
                    float veil = (0.07f + (0.015f - 0.07f) * ty) * (pink ? 1.5f : 1.f);
                    body = over(body, { veil, veil, veil, veil });
                    // the gradient border (1.2 points) and a fine light just inside it
                    float border = 1.f - smooth(0.f, 1.2f, std::abs(d + 0.8f));
                    body = over(body, scale(edge, border * ((pink ? 0.90f : 0.84f) - 0.20f * ty)));
                    float inner = std::exp(-std::max(0.f, -d - 1.4f) / 5.f) * 0.10f * (1.f - ty * 0.6f);
                    body = over(body, scale(edge, inner));
                    // the liquid highlight: a soft curved band across the upper part (brighter to the left), like light on a wet surface
                    {
                        float bandY = 0.12f + 0.10f * (tx - 0.5f) * (tx - 0.5f) * 4.f;
                        float band = std::exp(-std::pow((ty - bandY) / 0.07f, 2.f)) * (0.10f + 0.06f * (1.f - tx));
                        body = over(body, { band, band, band, band });
                        // the light caught on the lower rim (a refraction), cyan-violet
                        float rim = (1.f - smooth(0.f, 2.6f, std::abs(d + 2.2f))) * smooth(0.65f, 1.f, ty) * 0.22f;
                        body = over(body, scale(gCyan, rim));
                    }
                    // a line of light under the top edge
                    if (y > h - 3.2f && x > r * 0.6f && x < w - r * 0.6f) {
                        float line = (1.f - smooth(0.f, 0.8f, std::abs(y - (h - 2.0f)))) * 0.20f * (1.f - std::abs(tx - 0.4f));
                        body = over(body, { line, line, line, line });
                    }
                    body = scale(body, aMul);
                }
                out = over(out, scale(body, cover));
            }
            uint8_t* p = &pixels[(static_cast<size_t>(py) * W + px) * 4];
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
