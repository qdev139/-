// SAKURA ART (v1.79.0): paints the redesign's art into resources/ (fxart-*.png) on the canvas, from the illustrated art already in the mod
// (the flower, the petal, the sakura scene) plus painted twigs, glows and sparkles. No vector shapes in the game: these are sprites.
//   build: cl /nologo /EHsc /O2 /std:c++20 tools\sakuraart.cpp /Fe:sakuraart.exe /link windowscodecs.lib ole32.lib
//   run:   sakuraart.exe <resources dir> [preview.png]
//     writes fxart-sakura-corner.png, fxart-sparkle-star.png, fxart-play-disc.png, fxart-tutorial-art.png,
//     fxart-glass-glow.png and, when a second path is given, a preview of all of them on a sakura glass mock-up
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace {
constexpr float PI = 3.14159265f;

struct Px {
    float r = 0, g = 0, b = 0, a = 0;   // premultiplied
};
struct Img {
    int w = 0, h = 0;
    std::vector<Px> p;
    Img() = default;
    Img(int W, int H) : w(W), h(H), p(static_cast<size_t>(W) * H) {}
    Px& at(int x, int y) { return p[static_cast<size_t>(y) * w + x]; }
    Px get(int x, int y) const {
        if (x < 0 || y < 0 || x >= w || y >= h) return {};
        return p[static_cast<size_t>(y) * w + x];
    }
    Px sample(float x, float y) const {   // bilinear, pixel centres at +0.5
        x -= 0.5f;
        y -= 0.5f;
        int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
        float fx = x - x0, fy = y - y0;
        Px a = get(x0, y0), b = get(x0 + 1, y0), c = get(x0, y0 + 1), d = get(x0 + 1, y0 + 1);
        auto L = [](Px u, Px v, float t) { return Px { u.r + (v.r - u.r) * t, u.g + (v.g - u.g) * t, u.b + (v.b - u.b) * t, u.a + (v.a - u.a) * t }; };
        return L(L(a, b, fx), L(c, d, fx), fy);
    }
    // straight colour c (0..1) with coverage a, source-over
    void put(int x, int y, float r, float g, float b, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.f) return;
        a = std::min(a, 1.f);
        Px& d = at(x, y);
        float k = 1.f - a;
        d = { r * a + d.r * k, g * a + d.g * k, b * a + d.b * k, a + d.a * k };
    }
    void over(int x, int y, Px s) {
        if (x < 0 || y < 0 || x >= w || y >= h || s.a <= 0.f) return;
        Px& d = at(x, y);
        float k = 1.f - std::min(1.f, s.a);
        d = { s.r + d.r * k, s.g + d.g * k, s.b + d.b * k, std::min(1.f, s.a + d.a * k) };
    }
    // light added (screen-like): adds colour and a little alpha (glows over transparency stay visible)
    void add(int x, int y, float r, float g, float b, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.f) return;
        Px& d = at(x, y);
        d.r = std::min(1.f, d.r + r * a);
        d.g = std::min(1.f, d.g + g * a);
        d.b = std::min(1.f, d.b + b * a);
        d.a = std::min(1.f, d.a + a * (1.f - d.a));
        d.r = std::min(d.r, d.a);
        d.g = std::min(d.g, d.a);
        d.b = std::min(d.b, d.a);
    }
};

float smooth(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / (e1 - e0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// ---- WIC ----
IWICImagingFactory* wic() {
    static IWICImagingFactory* f = nullptr;
    if (!f) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    }
    return f;
}
bool load(std::wstring const& path, Img& out) {
    IWICBitmapDecoder* dec = nullptr;
    if (FAILED(wic()->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return false;
    IWICBitmapFrameDecode* frame = nullptr;
    dec->GetFrame(0, &frame);
    IWICFormatConverter* conv = nullptr;
    wic()->CreateFormatConverter(&conv);
    conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom);
    UINT w = 0, h = 0;
    conv->GetSize(&w, &h);
    std::vector<uint8_t> raw(static_cast<size_t>(w) * h * 4);
    conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(raw.size()), raw.data());
    out = Img(static_cast<int>(w), static_cast<int>(h));
    for (size_t i = 0; i < out.p.size(); ++i) {
        float a = raw[i * 4 + 3] / 255.f;
        out.p[i] = { raw[i * 4] / 255.f * a, raw[i * 4 + 1] / 255.f * a, raw[i * 4 + 2] / 255.f * a, a };
    }
    conv->Release();
    frame->Release();
    dec->Release();
    return true;
}
bool save(std::wstring const& path, Img const& img) {
    std::vector<uint8_t> px(static_cast<size_t>(img.w) * img.h * 4);
    for (size_t i = 0; i < img.p.size(); ++i) {
        Px c = img.p[i];
        float a = std::clamp(c.a, 0.f, 1.f), inv = a > 1e-4f ? 1.f / a : 0.f;
        px[i * 4 + 0] = static_cast<uint8_t>(std::clamp(c.b * inv, 0.f, 1.f) * 255.f + 0.5f);
        px[i * 4 + 1] = static_cast<uint8_t>(std::clamp(c.g * inv, 0.f, 1.f) * 255.f + 0.5f);
        px[i * 4 + 2] = static_cast<uint8_t>(std::clamp(c.r * inv, 0.f, 1.f) * 255.f + 0.5f);
        px[i * 4 + 3] = static_cast<uint8_t>(a * 255.f + 0.5f);
    }
    IWICStream* s = nullptr;
    wic()->CreateStream(&s);
    if (FAILED(s->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    IWICBitmapEncoder* e = nullptr;
    wic()->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e);
    e->Initialize(s, WICBitmapEncoderNoCache);
    IWICBitmapFrameEncode* f = nullptr;
    e->CreateNewFrame(&f, nullptr);
    f->Initialize(nullptr);
    f->SetSize(img.w, img.h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    f->SetPixelFormat(&fmt);
    f->WritePixels(img.h, img.w * 4, static_cast<UINT>(px.size()), px.data());
    f->Commit();
    e->Commit();
    f->Release();
    e->Release();
    s->Release();
    return true;
}

// ---- painting ----
// a picture drawn centred at (cx, cy), `size` pixels wide, turned by `deg`, its colours multiplied by tint, opacity `alpha`
void drawImage(Img& dst, Img const& src, float cx, float cy, float size, float deg, float alpha = 1.f, float tr = 1, float tg = 1, float tb = 1) {
    float s = size / src.w;
    float hw = src.w * s * 0.5f, hh = src.h * s * 0.5f;
    float rad = std::hypot(hw, hh);
    float c = std::cos(deg * PI / 180.f), sn = std::sin(deg * PI / 180.f);
    for (int y = static_cast<int>(cy - rad) - 1; y <= static_cast<int>(cy + rad) + 1; ++y)
        for (int x = static_cast<int>(cx - rad) - 1; x <= static_cast<int>(cx + rad) + 1; ++x) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float u = (dx * c + dy * sn) / s + src.w * 0.5f, v = (-dx * sn + dy * c) / s + src.h * 0.5f;
            if (u < -1 || v < -1 || u > src.w + 1 || v > src.h + 1) continue;
            Px p = src.sample(u, v);
            if (p.a <= 0.002f) continue;
            dst.over(x, y, { p.r * tr * alpha, p.g * tg * alpha, p.b * tb * alpha, p.a * alpha });
        }
}

void glow(Img& d, float cx, float cy, float radius, float r, float g, float b, float strength, float power = 2.f) {
    for (int y = static_cast<int>(cy - radius); y <= static_cast<int>(cy + radius); ++y)
        for (int x = static_cast<int>(cx - radius); x <= static_cast<int>(cx + radius); ++x) {
            float t = std::hypot(x + 0.5f - cx, y + 0.5f - cy) / radius;
            if (t >= 1.f) continue;
            d.add(x, y, r, g, b, std::pow(1.f - t, power) * strength);
        }
}

// a four-point star: thin rays along the axes (turned by deg), a soft core and a glow
void star(Img& d, float cx, float cy, float len, float deg, float strength, float r = 1.f, float g = 0.86f, float b = 0.98f) {
    float c = std::cos(deg * PI / 180.f), s = std::sin(deg * PI / 180.f);
    int R = static_cast<int>(len) + 2;
    for (int y = static_cast<int>(cy) - R; y <= static_cast<int>(cy) + R; ++y)
        for (int x = static_cast<int>(cx) - R; x <= static_cast<int>(cx) + R; ++x) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float u = std::abs(dx * c + dy * s), v = std::abs(-dx * s + dy * c);
            float dist = std::hypot(u, v) / len;
            if (dist >= 1.f) continue;
            // a ray: its width narrows from the centre outwards
            auto ray = [&](float along, float across) {
                float t = along / len;
                if (t >= 1.f) return 0.f;
                float w = len * 0.075f * (1.f - t) * (1.f - t) + 0.35f;
                return std::exp(-across * across / (w * w)) * (1.f - t);
            };
            float k = std::max(ray(u, v), ray(v, u));
            float core = std::exp(-dist * dist * 40.f);
            float halo = std::pow(1.f - dist, 3.f) * 0.35f;
            float white = std::clamp(k * 1.2f + core, 0.f, 1.f);
            // white at the centre of the rays, pink in the halo
            d.add(x, y, 1.f, 1.f, 1.f, white * strength);
            d.add(x, y, r, g * 0.55f, b, halo * strength);
        }
}

struct V2 {
    float x, y;
};
V2 bez(V2 a, V2 b, V2 c, V2 e, float t) {
    float u = 1 - t;
    return { u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * e.x, u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * e.y };
}

// a twig: a tapered stroke along a cubic curve, bark shaded (light on its upper side), a fine pink rim of light
void twig(Img& d, V2 a, V2 b, V2 c, V2 e, float w0, float w1, std::mt19937& rng) {
    std::uniform_real_distribution<float> U(0.f, 1.f);
    int steps = 420;
    std::vector<V2> pts;
    for (int i = 0; i <= steps; ++i) pts.push_back(bez(a, b, c, e, static_cast<float>(i) / steps));
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (auto& p : pts) {
        minX = std::min(minX, p.x); minY = std::min(minY, p.y); maxX = std::max(maxX, p.x); maxY = std::max(maxY, p.y);
    }
    float pad = w0 + 3.f;
    // bark knots: noise along the twig
    std::vector<float> knot(steps + 1);
    for (auto& k : knot) k = U(rng);
    for (int y = static_cast<int>(minY - pad); y <= static_cast<int>(maxY + pad); ++y)
        for (int x = static_cast<int>(minX - pad); x <= static_cast<int>(maxX + pad); ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float best = 1e9f;
            int bi = 0;
            float side = 0.f;
            for (int i = 0; i < steps; i += 2) {
                float dx = px - pts[i].x, dy = py - pts[i].y;
                float dd = dx * dx + dy * dy;
                if (dd < best) {
                    best = dd;
                    bi = i;
                }
            }
            float t = static_cast<float>(bi) / steps;
            float wdt = (w0 + (w1 - w0) * std::pow(t, 0.8f)) * 0.5f;
            float dist = std::sqrt(best);
            float cover = std::clamp(wdt - dist + 0.5f, 0.f, 1.f);
            if (cover <= 0.f) continue;
            // the side of the curve: the normal's direction (light comes from the upper left)
            V2 p0 = pts[std::max(0, bi - 2)], p1 = pts[std::min(steps, bi + 2)];
            float tx = p1.x - p0.x, ty = p1.y - p0.y, tl = std::max(0.001f, std::hypot(tx, ty));
            float nx = -ty / tl, ny = tx / tl;
            side = ((px - pts[bi].x) * nx + (py - pts[bi].y) * ny) / std::max(0.5f, wdt);   // -1 .. 1
            if (nx * -0.6f + ny * -0.8f < 0.f) side = -side;   // + = the lit side
            float lit = std::clamp(0.5f + side * 0.5f, 0.f, 1.f);
            float bark = 0.85f + 0.3f * knot[bi] * (std::abs(side) < 0.6f ? 1.f : 0.5f);
            float r = (0.20f + 0.26f * lit) * bark, g = (0.08f + 0.12f * lit) * bark, b = (0.15f + 0.20f * lit) * bark;
            // a rim of pink light on the lit edge
            float rim = smooth(0.55f, 0.95f, side) * 0.55f;
            r += rim * 0.9f;
            g += rim * 0.45f;
            b += rim * 0.75f;
            d.put(x, y, std::min(r, 1.f), std::min(g, 1.f), std::min(b, 1.f), cover);
        }
}

// a bud: a small pink oval with a dark calyx at its base
void bud(Img& d, float cx, float cy, float size, float deg) {
    float c = std::cos(deg * PI / 180.f), s = std::sin(deg * PI / 180.f);
    int R = static_cast<int>(size * 1.4f) + 2;
    for (int y = static_cast<int>(cy) - R; y <= static_cast<int>(cy) + R; ++y)
        for (int x = static_cast<int>(cx) - R; x <= static_cast<int>(cx) + R; ++x) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float u = dx * c + dy * s, v = -dx * s + dy * c;   // u along the bud
            float e = std::hypot(u / (size * 0.62f), v / (size * 0.42f));
            float cover = std::clamp((1.f - e) * size * 0.4f + 0.5f, 0.f, 1.f);
            if (cover > 0.f) {
                float lit = std::clamp(0.5f - v / size + u / (size * 2.f), 0.f, 1.f);
                d.put(x, y, 0.93f + 0.07f * lit, 0.42f + 0.4f * lit, 0.66f + 0.25f * lit, cover);
            }
            float ec = std::hypot((u + size * 0.55f) / (size * 0.3f), v / (size * 0.34f));
            float cc = std::clamp((1.f - ec) * size * 0.3f + 0.5f, 0.f, 1.f);
            if (cc > 0.f) d.put(x, y, 0.35f, 0.12f, 0.24f, cc);
        }
}

Img sakuraCorner(Img const& flower) {
    // the panel's corner is at C (y down); twigs run along its top edge (to the right) and its left edge (down)
    Img d(512, 512);
    std::mt19937 rng(7);
    V2 C { 128.f, 128.f };
    glow(d, C.x, C.y, 190.f, 1.f, 0.45f, 0.85f, 0.55f, 2.2f);
    glow(d, C.x, C.y, 90.f, 1.f, 0.7f, 0.95f, 0.45f, 2.f);
    // the two main twigs, and short side twigs that end in buds
    twig(d, { C.x - 18, C.y + 6 }, { 220, 96 }, { 330, 160 }, { 500, 100 }, 22.f, 5.f, rng);
    twig(d, { C.x + 8, C.y - 16 }, { 96, 220 }, { 162, 330 }, { 100, 498 }, 20.f, 5.f, rng);
    twig(d, { 300, 136 }, { 320, 112 }, { 340, 90 }, { 372, 72 }, 8.f, 3.f, rng);
    twig(d, { 410, 122 }, { 425, 136 }, { 440, 150 }, { 462, 160 }, 7.f, 2.6f, rng);
    twig(d, { 118, 300 }, { 98, 318 }, { 84, 338 }, { 70, 366 }, 8.f, 3.f, rng);
    twig(d, { 128, 410 }, { 140, 428 }, { 148, 440 }, { 160, 456 }, 7.f, 2.6f, rng);
    bud(d, 374, 70, 9.f, -40.f);
    bud(d, 466, 162, 8.f, 30.f);
    bud(d, 503, 102, 7.f, -20.f);
    bud(d, 68, 370, 9.f, 115.f);
    bud(d, 162, 459, 8.f, 55.f);
    bud(d, 100, 502, 7.f, 100.f);
    // the flowers: one big on the corner, middle ones on the twigs, small ones near the ends (the illustrated flower, turned)
    drawImage(d, flower, 270, 118, 104.f, 25.f, 1.f, 1.f, 0.96f, 1.f);
    drawImage(d, flower, 118, 270, 98.f, -35.f, 1.f, 1.f, 0.96f, 1.f);
    drawImage(d, flower, 420, 112, 70.f, 60.f, 0.95f, 1.f, 0.92f, 1.f);
    drawImage(d, flower, 112, 420, 66.f, 10.f, 0.95f, 1.f, 0.92f, 1.f);
    drawImage(d, flower, 352, 132, 58.f, 40.f, 0.95f, 1.f, 0.9f, 1.f);
    drawImage(d, flower, 132, 352, 54.f, -20.f, 0.95f, 1.f, 0.9f, 1.f);
    drawImage(d, flower, 182, 168, 78.f, 80.f, 1.f, 1.f, 0.94f, 1.f);
    drawImage(d, flower, 118, 112, 178.f, 8.f, 1.f, 1.f, 1.f, 1.f);
    // light: sparkles round the corner
    star(d, 60, 44, 30.f, 0.f, 0.95f);
    star(d, 232, 58, 18.f, 45.f, 0.8f);
    star(d, 48, 206, 16.f, 0.f, 0.8f);
    star(d, 330, 182, 12.f, 0.f, 0.7f);
    star(d, 186, 340, 11.f, 45.f, 0.7f);
    return d;
}

Img sparkleStar() {
    Img d(128, 128);
    glow(d, 64, 64, 60.f, 1.f, 0.45f, 0.9f, 0.35f, 2.5f);
    star(d, 64, 64, 62.f, 0.f, 1.f);
    star(d, 64, 64, 26.f, 45.f, 0.45f);
    return d;
}

float sdSegment(float px, float py, V2 a, V2 b) {
    float bx = b.x - a.x, by = b.y - a.y, qx = px - a.x, qy = py - a.y;
    float t = std::clamp((qx * bx + qy * by) / (bx * bx + by * by), 0.f, 1.f);
    return std::hypot(qx - bx * t, qy - by * t);
}

Img playDisc() {
    constexpr int S = 192;
    Img d(S, S);
    float c = S * 0.5f, R = 70.f;
    glow(d, c, c + 4, 94.f, 1.f, 0.3f, 0.75f, 0.55f, 2.f);
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            float px = x + 0.5f - c, py = y + 0.5f - c;
            float r = std::hypot(px, py);
            float cover = std::clamp(R - r + 0.5f, 0.f, 1.f);
            if (cover <= 0.f) continue;
            float ty = (py + R) / (2 * R);
            // white glossy disc, pinkish to the bottom, a light rim
            float g = 0.97f - 0.12f * ty, b = 0.99f - 0.05f * ty;
            float rim = std::exp(-std::pow((r - R + 2.f) / 2.f, 2.f)) * 0.6f;
            float shade = 1.f - 0.10f * smooth(0.5f, 1.f, r / R) * ty;
            d.put(x, y, std::min(1.f, 1.f * shade + rim), std::min(1.f, g * shade), std::min(1.f, b * shade + rim * 0.3f), cover);
            // the play triangle (rounded): its points
            float tx = px + 6.f, tyy = py;
            V2 A { -22, -30 }, B { 34, 0 }, Cc { -22, 30 };
            float e1 = sdSegment(tx, tyy, A, B), e2 = sdSegment(tx, tyy, B, Cc), e3 = sdSegment(tx, tyy, Cc, A);
            bool inside = (tx > -22.f) && (tyy > -30.f + (tx + 22.f) * (30.f / 56.f)) && (tyy < 30.f - (tx + 22.f) * (30.f / 56.f));
            float de = std::min({ e1, e2, e3 });
            float sd = (inside ? -de : de) - 5.f;   // rounded by 5 px
            float tc = std::clamp(0.5f - sd, 0.f, 1.f);
            if (sd < 8.f && sd > 0.f) d.put(x, y, 0.85f, 0.25f, 0.6f, (1.f - sd / 8.f) * 0.18f * cover);
            if (tc > 0.f) {
                float t = std::clamp((tyy + 30.f) / 60.f, 0.f, 1.f);
                d.put(x, y, 1.f, 0.36f - 0.16f * t, 0.78f - 0.1f * t, tc * cover);
                float hl = std::clamp(1.f - std::abs(sd + 3.f) / 2.f, 0.f, 1.f) * (1.f - t) * 0.45f;
                d.add(x, y, 1.f, 0.8f, 0.95f, hl * tc);
            }
        }
    // the gloss over the top half
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            float px = x + 0.5f - c, py = y + 0.5f - c + 26.f;
            float e = std::hypot(px / (R * 0.8f), py / (R * 0.55f));
            if (e < 1.f && y + 0.5f - c < -6.f) d.add(x, y, 1.f, 1.f, 1.f, (1.f - e) * 0.18f);
        }
    return d;
}

// a part of the sakura scene with rounded corners, a pink glowing border and a soft light inside the edge (the tutorial's picture)
Img tutorialArt(Img const& scene) {
    constexpr int W = 240, H = 300;
    Img d(W, H);
    // the crop: the big tree at the left with petals, the moon reaching in at the top right
    float sx0 = 230.f, sy0 = 20.f, sw = 640.f, sh = sw * H / W;
    float rr = 26.f, inset = 6.f;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            // rounded box distance
            float qx = std::abs(px - W * 0.5f) - (W * 0.5f - inset - rr), qy = std::abs(py - H * 0.5f) - (H * 0.5f - inset - rr);
            float dd = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - rr;
            if (dd > 0.f) {
                d.add(x, y, 1.f, 0.4f, 0.88f, std::exp(-dd / 3.f) * 0.8f);
                continue;
            }
            float cover = std::clamp(0.5f - dd, 0.f, 1.f);
            Px p = scene.sample(sx0 + px / W * sw, sy0 + py / H * sh);
            // a pink-violet grade, so it sits in the menu's colours
            float r = p.r * 0.92f + 0.06f, g = p.g * 0.82f, b = p.b * 0.95f + 0.05f;
            float edge = std::exp(-std::pow((dd + 1.6f) / 1.3f, 2.f)) * 0.95f + std::exp(-(-dd) / 9.f) * 0.18f;
            r = std::min(1.f, r + edge * 1.0f);
            g = std::min(1.f, g + edge * 0.6f);
            b = std::min(1.f, b + edge * 0.95f);
            d.put(x, y, r, g, b, cover);
        }
    star(d, 40, 34, 18.f, 0.f, 0.9f);
    star(d, 200, 250, 12.f, 45.f, 0.7f);
    return d;
}

Img glassGlow() {
    Img d(256, 256);
    glow(d, 128, 128, 127.f, 1.f, 1.f, 1.f, 1.f, 2.4f);
    return d;
}

// ================= v1.80.0 THE KIT'S PIECES =================
// a neon stroke along a polyline: a white-pink core and a pink glow (light added), `on` per segment (false = a break in the line)
void neon(Img& d, std::vector<V2> const& pts, std::vector<float> const& gain, float core, float sigma, float strength) {
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (auto& p : pts) {
        minX = std::min(minX, p.x); minY = std::min(minY, p.y); maxX = std::max(maxX, p.x); maxY = std::max(maxY, p.y);
    }
    float pad = sigma * 5.f + core + 2.f;
    for (int y = std::max(0, static_cast<int>(minY - pad)); y <= std::min(d.h - 1, static_cast<int>(maxY + pad)); ++y)
        for (int x = std::max(0, static_cast<int>(minX - pad)); x <= std::min(d.w - 1, static_cast<int>(maxX + pad)); ++x) {
            float px = x + 0.5f, py = y + 0.5f, best = 1e9f, g = 0.f;
            for (size_t i = 0; i + 1 < pts.size(); ++i) {
                float k = gain.empty() ? 1.f : gain[i];
                if (k <= 0.f) continue;
                float bx = pts[i + 1].x - pts[i].x, by = pts[i + 1].y - pts[i].y, qx = px - pts[i].x, qy = py - pts[i].y;
                float t = std::clamp((qx * bx + qy * by) / std::max(1e-4f, bx * bx + by * by), 0.f, 1.f);
                float dd = std::hypot(qx - bx * t, qy - by * t);
                if (dd < best) {
                    best = dd;
                    g = k;
                }
            }
            if (best > pad) continue;
            float c = std::clamp(core - best + 0.5f, 0.f, 1.f) * g;
            float gl = std::exp(-best * best / (2.f * sigma * sigma)) * 0.75f * g + std::exp(-best / (sigma * 2.2f)) * 0.22f * g;
            d.add(x, y, 1.f, 0.34f, 0.86f, gl * strength);
            d.add(x, y, 1.f, 0.88f, 0.98f, c * strength);
        }
}
void arcPts(std::vector<V2>& out, float cx, float cy, float r, float a0, float a1, int n) {
    for (int i = 0; i <= n; ++i) {
        float a = (a0 + (a1 - a0) * i / n) * PI / 180.f;
        out.push_back({ cx + std::cos(a) * r, cy + std::sin(a) * r });
    }
}

// THE KIT FRAME (nine slices, 120 px caps): a neon outline whose four corners differ like the kit's hand-drawn frames: the top left round
// with a brush stroke running past it, the top right cut on a slant with a second short line inside, the bottom right round and tight with
// a stroke overshooting down, the bottom left broken (a gap before the corner, a loose arc), stars on two corners. The straight middles
// are plain, so the frame stretches to any size.
Img kitFrame() {
    constexpr int S = 384;
    constexpr float M = 44.f;   // the line's distance from the picture's edge
    Img d(S, S);
    float L = M, T = M, R = S - M, B = S - M;
    // the main outline, clockwise from the top left corner's end
    std::vector<V2> p;
    std::vector<float> g;
    auto seg = [&](std::vector<V2> const& pts, float gain) {
        for (size_t i = 0; i < pts.size(); ++i) {
            if (!p.empty() && i == 0) g.push_back(gain);   // joins the previous point
            p.push_back(pts[i]);
            if (i + 1 < pts.size()) g.push_back(gain);
        }
    };
    std::vector<V2> a;
    arcPts(a, L + 46, T + 46, 46, 180, 270, 18);            // top left: round
    seg(a, 1.f);
    seg({ { R - 30, T } }, 1.f);                             // top edge
    seg({ { R, T + 30 } }, 1.f);                             // top right: cut
    seg({ { R, B - 22 } }, 1.f);                             // right edge
    a.clear();
    arcPts(a, R - 22, B - 22, 22, 0, 90, 10);               // bottom right: tight round
    seg(a, 1.f);
    seg({ { L + 84, B } }, 1.f);                             // bottom edge, up to the break
    seg({ { L + 62, B } }, 0.f);                             // the gap
    a.clear();
    arcPts(a, L + 34, B - 34, 34, 90, 160, 8);              // a loose piece of the bottom left arc
    seg(a, 0.85f);
    seg({ { L, B - 40 } }, 0.f);                             // a small gap
    seg({ { L, T + 46 } }, 1.f);                             // left edge, back to the start
    neon(d, p, g, 1.3f, 3.2f, 1.f);
    // extra strokes: the brush running past the top left, the overshoot at the bottom right, a second line inside the cut corner,
    // a short second line along the left edge near the top
    neon(d, { { L - 26, T + 9 }, { L + 6, T + 2 }, { L + 40, T - 2 } }, {}, 0.8f, 2.4f, 0.75f);
    neon(d, { { R + 3, B - 70 }, { R + 4, B - 10 }, { R + 2, B + 24 } }, {}, 0.7f, 2.2f, 0.6f);
    neon(d, { { R - 70, T + 6 }, { R - 30, T + 6 }, { R - 6, T + 30 }, { R - 6, T + 70 } }, {}, 0.6f, 1.8f, 0.45f);
    neon(d, { { L + 5, T + 70 }, { L + 5, T + 110 } }, {}, 0.6f, 1.8f, 0.4f);
    neon(d, { { L + 30, B + 6 }, { L + 50, B + 3 } }, {}, 0.6f, 1.8f, 0.5f);
    star(d, L + 4, T + 4, 24.f, 0.f, 0.95f);
    star(d, R - 2, B - 2, 18.f, 45.f, 0.85f);
    star(d, R - 18, T + 12, 9.f, 0.f, 0.6f);
    return d;
}

// the pointed end of a bottom-bar pill: an arrow tip of light (a chevron), a star on its point, a small diamond before it
Img barCap() {
    Img d(96, 96);
    neon(d, { { 70, 18 }, { 34, 48 }, { 70, 78 } }, {}, 1.2f, 3.f, 1.f);
    neon(d, { { 84, 30 }, { 58, 48 }, { 84, 66 } }, {}, 0.7f, 2.f, 0.55f);
    star(d, 30, 48, 26.f, 0.f, 1.f);
    glow(d, 30, 48, 30.f, 1.f, 0.4f, 0.9f, 0.4f, 2.f);
    return d;
}

// the ornament line over the bottom bar: a line of light that fades at its ends, stars along it, diamonds between
Img divider() {
    Img d(1024, 48);
    std::vector<float> g;
    neon(d, { { 30, 24 }, { 994, 24 } }, {}, 0.7f, 2.2f, 0.75f);
    // the ends fade: dim the outer parts
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            float t = std::min(x, d.w - 1 - x) / 160.f;
            float k = std::clamp(t, 0.f, 1.f);
            Px& p = d.at(x, y);
            p = { p.r * k, p.g * k, p.b * k, p.a * k };
        }
    for (float x : { 120.f, 512.f, 904.f }) star(d, x, 24, 22.f, 0.f, 1.f);
    for (float x : { 316.f, 708.f }) star(d, x, 24, 14.f, 45.f, 0.8f);
    return d;
}

// the tutorial's curved arrow: a white stroke bending up to an arrow head, with a pink glow
Img curveArrow() {
    Img d(160, 160);
    std::vector<V2> p;
    for (int i = 0; i <= 30; ++i) {
        float t = i / 30.f;
        p.push_back(bez({ 18, 140 }, { 80, 138 }, { 118, 110 }, { 124, 40 }, t));
    }
    neon(d, p, {}, 2.6f, 3.4f, 1.f);
    neon(d, { { 104, 62 }, { 124, 32 }, { 142, 64 } }, {}, 2.6f, 3.4f, 1.f);
    return d;
}

// the slider's knob: a glossy pink ball with a white rim and a glow (the kit's)
Img sliderKnob() {
    Img d(96, 96);
    float c = 48.f, R = 24.f;
    glow(d, c, c, 46.f, 1.f, 0.35f, 0.85f, 0.7f, 2.f);
    for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 96; ++x) {
            float px = x + 0.5f - c, py = y + 0.5f - c, r = std::hypot(px, py);
            float cover = std::clamp(R - r + 0.5f, 0.f, 1.f);
            if (cover <= 0.f) continue;
            float ty = (py + R) / (2 * R);
            float rr = 1.f, gg = 0.66f - 0.3f * ty, bb = 0.9f - 0.08f * ty;
            float rim = std::exp(-std::pow((r - R + 1.6f) / 1.4f, 2.f)) * 0.9f;
            float gloss = std::max(0.f, 1.f - std::hypot(px / (R * 0.7f), (py + R * 0.45f) / (R * 0.4f))) * 0.55f;
            d.put(x, y, std::min(1.f, rr), std::min(1.f, gg + rim + gloss), std::min(1.f, bb + rim + gloss), cover);
        }
    return d;
}

// the slider's fill: a glossy pink capsule (nine slices, 16 px caps)
Img sliderFill() {
    Img d(96, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 96; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float qx = std::abs(px - 48.f) - (48.f - 4.f - 9.f), qy = std::abs(py - 16.f) - (16.f - 7.f - 9.f);
            float dd = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - 9.f;
            if (dd > 0.f) {
                d.add(x, y, 1.f, 0.35f, 0.85f, std::exp(-dd / 2.f) * 0.6f);
                continue;
            }
            float cover = std::clamp(0.5f - dd, 0.f, 1.f);
            float ty = (py - 7.f) / 18.f;
            float gloss = (1.f - smooth(0.1f, 0.55f, ty)) * 0.35f;
            d.put(x, y, 1.f, std::min(1.f, 0.42f - 0.18f * ty + gloss), std::min(1.f, 0.86f + gloss), cover);
        }
    return d;
}

// v1.81.0 the slider's track: a dark violet glass capsule with a soft pink rim (nine slices, 16 px caps, the fill's size)
Img sliderTrack() {
    Img d(96, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 96; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float qx = std::abs(px - 48.f) - (48.f - 4.f - 9.f), qy = std::abs(py - 16.f) - (16.f - 7.f - 9.f);
            float dd = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - 9.f;
            if (dd > 0.f) {
                d.add(x, y, 0.8f, 0.4f, 1.f, std::exp(-dd / 1.6f) * 0.25f);
                continue;
            }
            float cover = std::clamp(0.5f - dd, 0.f, 1.f);
            float ty = (py - 7.f) / 18.f;
            // v1.81.1: a light lavender glass (it was too dark to see on the panel), an inner shadow on top, a pink rim
            float rim = std::exp(-std::pow((dd + 1.f) / 1.1f, 2.f)) * 0.6f;
            float shadow = (1.f - smooth(0.f, 0.45f, ty)) * 0.12f;
            d.put(x, y, std::min(1.f, 0.5f + rim * 0.5f - shadow), std::min(1.f, 0.32f + rim * 0.2f - shadow), std::min(1.f, 0.66f + rim * 0.4f - shadow), cover * 0.82f);
        }
    return d;
}

// v1.81.1 the kit's settings row: a plain dark rounded box, no outline (shown at about 30% opacity; nine slices, 28 px caps)
Img rowBack() {
    Img d(96, 96);
    for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 96; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float qx = std::abs(px - 48.f) - (48.f - 2.f - 22.f), qy = std::abs(py - 48.f) - (48.f - 2.f - 22.f);
            float dd = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - 22.f;
            float cover = std::clamp(0.5f - dd, 0.f, 1.f);
            if (cover > 0.f) d.put(x, y, 0.06f, 0.015f, 0.09f, cover);
        }
    return d;
}

// white icons on transparent with a soft glow (64 px): star, note, speaker, speaker off, chevron
float sdFilledPoly(float px, float py, std::vector<V2> const& poly) {
    float dmin = 1e9f;
    bool inside = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        dmin = std::min(dmin, sdSegment(px, py, poly[j], poly[i]));
        if (((poly[i].y > py) != (poly[j].y > py)) && (px < (poly[j].x - poly[i].x) * (py - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)) inside = !inside;
    }
    return inside ? -dmin : dmin;
}
void fillShape(Img& d, std::function<float(float, float)> sdf) {
    Img glowL(d.w, d.h);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            float s = sdf(x + 0.5f, y + 0.5f);
            if (s > 0.f) d.add(x, y, 1.f, 0.5f, 0.92f, std::exp(-s / 3.f) * 0.45f);
            float c = std::clamp(0.5f - s, 0.f, 1.f);
            if (c > 0.f) d.put(x, y, 1.f, 1.f, 1.f, c);
        }
}
Img iconStar() {
    Img d(64, 64);
    std::vector<V2> poly;
    for (int i = 0; i < 10; ++i) {
        float a = (-90.f + i * 36.f) * PI / 180.f, r = i % 2 ? 10.f : 23.f;
        poly.push_back({ 32 + std::cos(a) * r, 33 + std::sin(a) * r });
    }
    fillShape(d, [&](float x, float y) { return sdFilledPoly(x, y, poly) - 1.2f; });
    return d;
}
Img iconMusic(bool off) {
    Img d(64, 64);
    fillShape(d, [&](float x, float y) {
        float h1 = std::hypot((x - 22) / 7.5f, (y - 46) / 6.f) - 1.f;
        float h2 = std::hypot((x - 44) / 7.5f, (y - 42) / 6.f) - 1.f;
        float s1 = sdSegment(x, y, { 28, 46 }, { 28, 14 }) - 2.2f;
        float s2 = sdSegment(x, y, { 50, 42 }, { 50, 10 }) - 2.2f;
        float beam = sdFilledPoly(x, y, { { 26, 12 }, { 52, 6 }, { 52, 15 }, { 26, 21 } });
        float s = std::min({ h1 * 6.f, h2 * 6.f, s1, s2, beam });
        if (off) s = std::max(s, -(sdSegment(x, y, { 10, 10 }, { 54, 54 }) - 4.5f));
        if (off) s = std::min(s, sdSegment(x, y, { 12, 12 }, { 52, 52 }) - 2.2f);
        return s;
    });
    return d;
}
Img iconSound(bool off) {
    Img d(64, 64);
    fillShape(d, [&](float x, float y) {
        float body = sdFilledPoly(x, y, { { 10, 25 }, { 20, 25 }, { 32, 14 }, { 32, 50 }, { 20, 39 }, { 10, 39 } }) - 1.f;
        float s = body;
        if (!off) {
            for (float r : { 10.f, 18.f }) {
                float dx = x - 32, dy = y - 32;
                float ring = std::abs(std::hypot(dx, dy) - r) - 2.f;
                float a = std::atan2(dy, dx);
                if (std::abs(a) < 0.75f) s = std::min(s, ring);
            }
        }
        else {
            s = std::min({ s, sdSegment(x, y, { 40, 24 }, { 54, 40 }) - 2.2f, sdSegment(x, y, { 54, 24 }, { 40, 40 }) - 2.2f });
        }
        return s;
    });
    return d;
}
Img iconChevron() {
    Img d(64, 64);
    fillShape(d, [&](float x, float y) { return std::min(sdSegment(x, y, { 24, 16 }, { 42, 32 }), sdSegment(x, y, { 42, 32 }, { 24, 48 })) - 3.6f; });
    return d;
}
// v1.82.2 the eye of the UI on / off button: an almond outline and the pupil; off = a slash through it
Img iconEye(bool off) {
    Img d(64, 64);
    fillShape(d, [&](float x, float y) {
        float almond = std::max(std::hypot(x - 32, y - 50) - 30.f, std::hypot(x - 32, y - 14) - 30.f);
        float s = std::min(std::abs(almond) - 2.4f, std::hypot(x - 32, y - 32) - 7.f);
        if (off) {
            s = std::max(s, -(sdSegment(x, y, { 12, 12 }, { 52, 52 }) - 5.f));
            s = std::min(s, sdSegment(x, y, { 13, 13 }, { 51, 51 }) - 2.4f);
        }
        return s;
    });
    return d;
}// v1.81.0 the kit's (i): a thin ring, the dot and the stem
Img iconInfo() {
    Img d(64, 64);
    fillShape(d, [&](float x, float y) {
        float ring = std::abs(std::hypot(x - 32, y - 32) - 24.f) - 2.4f;
        float dot = std::hypot(x - 32, y - 20) - 3.8f;
        float stem = sdSegment(x, y, { 32, 29 }, { 32, 45 }) - 3.f;
        return std::min({ ring, dot, stem });
    });
    return d;
}
// v1.81.0 the kit's switch (128 x 64): on = a glossy hot-pink capsule with a glow, the white glossy knob at the right;
// off = a dark violet glass capsule with a soft rim, a pale knob at the left
Img toggleArt(bool on) {
    Img d(128, 64);
    constexpr float X0 = 20.f, X1 = 108.f, CY = 32.f, R = 21.f;   // v1.81.1: shorter (88 x 42)
    auto sdCap = [&](float px, float py) {
        float qx = std::max({ X0 + R - px, px - (X1 - R), 0.f });
        return std::hypot(qx, py - CY) - R;
    };
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 128; ++x) {
            float px = x + 0.5f, py = y + 0.5f, s = sdCap(px, py);
            if (s > 0.f) {
                if (on) d.add(x, y, 1.f, 0.3f, 0.82f, std::exp(-s / 3.6f) * 0.75f);
                else d.add(x, y, 0.7f, 0.45f, 1.f, std::exp(-s / 2.5f) * 0.25f);
                continue;
            }
            float cover = std::clamp(0.5f - s, 0.f, 1.f);
            float ty = (py - (CY - R)) / (2.f * R);
            float rim = std::exp(-std::pow((s + 1.4f) / 1.3f, 2.f));
            float gloss = (1.f - smooth(0.08f, 0.5f, ty)) * (on ? 0.38f : 0.16f);
            if (on) d.put(x, y, 1.f, std::min(1.f, 0.36f - 0.16f * ty + gloss + rim * 0.5f), std::min(1.f, 0.8f + gloss + rim * 0.2f), cover);
            else d.put(x, y, std::min(1.f, 0.2f + gloss + rim * 0.55f), std::min(1.f, 0.1f + gloss + rim * 0.35f), std::min(1.f, 0.3f + gloss + rim * 0.6f), cover * 0.92f);
        }
    float kx = on ? X1 - R : X0 + R, kr = R - 4.f;
    glow(d, kx, CY + 2.f, kr + 9.f, 0.3f, 0.05f, 0.25f, 0.35f, 2.f);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 128; ++x) {
            float px = x + 0.5f - kx, py = y + 0.5f - CY, r = std::hypot(px, py);
            float cover = std::clamp(kr - r + 0.5f, 0.f, 1.f);
            if (cover <= 0.f) continue;
            float ty = (py + kr) / (2 * kr);
            float shade = 1.f - 0.16f * ty;
            float gloss = std::max(0.f, 1.f - std::hypot(px / (kr * 0.7f), (py + kr * 0.45f) / (kr * 0.38f))) * 0.4f;
            float tint = on ? 0.f : 0.1f;
            d.put(x, y, std::min(1.f, shade - tint + gloss), std::min(1.f, shade * 0.95f - tint * 1.5f + gloss), std::min(1.f, shade + gloss), cover);
        }
    return d;
}

// ---- the preview: a mock-up in the reference's style, built only from the canvas painter and the art above ----
void glassPanel(Img& d, float x0, float y0, float w, float h, float r, bool pinkBtn) {
    for (int y = static_cast<int>(y0 - 24); y < static_cast<int>(y0 + h + 24); ++y)
        for (int x = static_cast<int>(x0 - 24); x < static_cast<int>(x0 + w + 24); ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float qx = std::abs(px - (x0 + w / 2)) - (w / 2 - r), qy = std::abs(py - (y0 + h / 2)) - (h / 2 - r);
            float dd = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
            float ty = std::clamp((py - y0) / h, 0.f, 1.f), tx = std::clamp((px - x0) / w, 0.f, 1.f);
            if (dd > 0.f) {
                d.add(x, y, 1.f, 0.38f, 0.9f, std::exp(-dd / (pinkBtn ? 5.f : 6.f)) * (pinkBtn ? 0.6f : 0.45f));
                continue;
            }
            float cover = std::clamp(0.5f - dd, 0.f, 1.f);
            float R, G, B, A;
            if (pinkBtn) {
                R = 1.f; G = 0.45f - 0.2f * ty; B = 0.86f - 0.1f * ty; A = 1.f;
                float gloss = (1.f - smooth(0.05f, 0.5f, ty)) * 0.25f;
                R = std::min(1.f, R + gloss); G += gloss; B = std::min(1.f, B + gloss);
            }
            else {
                R = 0.42f - 0.16f * ty + 0.08f * (1 - tx); G = 0.18f - 0.06f * ty; B = 0.52f - 0.14f * ty; A = 0.78f;
                float band = std::exp(-std::pow((ty - (0.12f + 0.4f * (tx - 0.5f) * (tx - 0.5f))) / 0.08f, 2.f)) * 0.14f;
                R += band; G += band; B += band;
            }
            float border = std::exp(-std::pow((dd + 1.4f) / 1.2f, 2.f));
            R = std::min(1.f, R + border * 0.9f);
            G = std::min(1.f, G + border * (0.55f + 0.3f * (1 - ty)));
            B = std::min(1.f, B + border * 0.95f);
            d.put(x, y, R, G, B, cover * A);
        }
}

Img preview(Img const& scene, Img const& corner, Img const& sparkle, Img const& disc, Img const& tut, Img const& logo, Img const& petal) {
    Img d(1280, 720);
    // the backdrop: the sakura scene, darkened and violet
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            Px p = scene.sample(x * scene.w / 1280.f, y * scene.h / 720.f);
            d.at(x, y) = { p.r * 0.45f + 0.08f, p.g * 0.3f + 0.02f, p.b * 0.5f + 0.1f, 1.f };
        }
    auto mirror = [](Img const& s, bool fx, bool fy) {
        Img o(s.w, s.h);
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) o.at(x, y) = s.get(fx ? s.w - 1 - x : x, fy ? s.h - 1 - y : y);
        return o;
    };
    Img cTL = corner, cBR = mirror(corner, true, true), cTR = mirror(corner, true, false), cBL = mirror(corner, false, true);
    // sidebar
    glassPanel(d, 30, 40, 200, 640, 26, false);
    drawImage(d, cTL, 30 + 196 * 0.25f - 196 * 0.0f, 40 + 196 * 0.25f, 196, 0);
    drawImage(d, cBR, 230 - 196 * 0.25f, 680 - 196 * 0.25f, 196, 0);
    const char* none = nullptr;
    (void)none;
    for (int i = 0; i < 9; ++i) glassPanel(d, 50, 210 + i * 46, 160, 36, 14, i == 0);
    // hero: the logo, the macro pill
    drawImage(d, logo, 640, 230, 520, 0);
    glassPanel(d, 470, 380, 340, 76, 38, true);
    drawImage(d, disc, 518, 418, 84, 0);
    drawImage(d, corner, 810 - 30, 380 + 2, 140, 160);
    // four cards
    for (int i = 0; i < 4; ++i) {
        glassPanel(d, 300 + i * 175, 500, 150, 96, 18, false);
        drawImage(d, sparkle, 300 + i * 175 + 140, 508, 30, 0);
    }
    // settings window with toggles
    glassPanel(d, 1000, 40, 250, 400, 22, false);
    drawImage(d, cTR, 1250 - 196 * 0.25f, 40 + 196 * 0.25f, 196, 0);
    drawImage(d, cBL, 1000 + 120 * 0.25f, 440 - 120 * 0.25f, 120, 0);
    for (int i = 0; i < 5; ++i) {
        glassPanel(d, 1016, 110 + i * 56, 218, 44, 14, false);
        glassPanel(d, 1180, 122 + i * 56, 40, 20, 10, true);
        glow(d, 1210, 132 + i * 56, 9.f, 1, 1, 1, 0.95f, 0.6f);
    }
    // tutorial card
    glassPanel(d, 960, 470, 300, 220, 22, false);
    drawImage(d, tut, 1030, 580, 120, 0);
    drawImage(d, cBR, 1260 - 120 * 0.25f, 690 - 120 * 0.25f, 120, 0);
    // falling petals and sparkles
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> U(0.f, 1.f);
    for (int i = 0; i < 26; ++i) drawImage(d, petal, U(rng) * 1280, U(rng) * 720, 14 + U(rng) * 14, U(rng) * 360, 0.85f, 1.f, 0.75f, 0.9f);
    for (int i = 0; i < 14; ++i) drawImage(d, sparkle, U(rng) * 1280, U(rng) * 720, 18 + U(rng) * 26, 0, 0.9f);
    return d;
}
}

// a nine-slice picture added as light over [x0, x0+w] x [y0, y0+h] (the line M px inside the picture lands on the box's edge)
void drawNine(Img& d, Img const& src, float x0, float y0, float w, float h, float cap, float margin, float s, bool fx = false, bool fy = false) {
    float W = w + 2 * margin * s, H = h + 2 * margin * s, ox = x0 - margin * s, oy = y0 - margin * s;
    auto map = [&](float u, float D, float S) {
        if (u < cap * s) return u / s;
        if (u > D - cap * s) return S - (D - u) / s;
        return cap + (u - cap * s) / std::max(1.f, D - 2 * cap * s) * (S - 2 * cap);
    };
    for (int y = static_cast<int>(oy); y < static_cast<int>(oy + H); ++y)
        for (int x = static_cast<int>(ox); x < static_cast<int>(ox + W); ++x) {
            float u = x + 0.5f - ox, v = y + 0.5f - oy;
            if (fx) u = W - u;
            if (fy) v = H - v;
            Px p = src.sample(map(u, W, static_cast<float>(src.w)), map(v, H, static_cast<float>(src.h)));
            if (p.a <= 0.002f || x < 0 || y < 0 || x >= d.w || y >= d.h) continue;
            Px& q = d.at(x, y);
            q.r = std::min(1.f, q.r + p.r);
            q.g = std::min(1.f, q.g + p.g);
            q.b = std::min(1.f, q.b + p.b);
        }
}

// v1.80.0: the kit pieces on a mock-up of the menu (frames, the three-pill bottom bar, the tutorial card)
Img preview2(Img const& scene, Img const& corner, Img const& sparkle, Img const& disc, Img const& tut, Img const& logo, Img const& petal, Img const& flower) {
    Img d(1280, 720);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            Px p = scene.sample(x * scene.w / 1280.f, y * scene.h / 720.f);
            d.at(x, y) = { p.r * 0.45f + 0.08f, p.g * 0.3f + 0.02f, p.b * 0.5f + 0.1f, 1.f };
        }
    Img frame = kitFrame(), cap = barCap(), div = divider(), arrow = curveArrow(), knob = sliderKnob(), fill = sliderFill();
    Img icS = iconStar(), icM = iconMusic(false), icV = iconSound(false), chev = iconChevron();
    auto mirror = [](Img const& s, bool fx, bool fy) {
        Img o(s.w, s.h);
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) o.at(x, y) = s.get(fx ? s.w - 1 - x : x, fy ? s.h - 1 - y : y);
        return o;
    };
    Img cTL = corner, cBR = mirror(corner, true, true), cTR = mirror(corner, true, false), cBL = mirror(corner, false, true);
    auto framed = [&](float x, float y, float w, float h, float r, int variant) {
        glassPanel(d, x, y, w, h, r, false);
        float s = std::clamp(std::min(w, h) * 0.42f / 76.f, 0.22f, 0.62f);
        s = std::min(s, std::min(w, h) / 153.f);
        drawNine(d, frame, x, y, w, h, 120, 44, s, variant & 1, variant & 2);
    };
    // sidebar with rows, its sprays
    framed(24, 30, 210, 610, 22, 0);
    drawImage(d, cTL, 24 + 33, 30 + 33, 132, 0);
    drawImage(d, cBL, 24 + 33, 640 - 33, 132, 0);
    for (int i = 0; i < 10; ++i) glassPanel(d, 44, 180 + i * 42, 170, 34, 13, i == 0);
    // hero
    drawImage(d, logo, 640, 190, 470, 0);
    glassPanel(d, 480, 320, 320, 70, 35, true);
    drawImage(d, disc, 526, 355, 80, 0);
    drawImage(d, cTR, 800 - 25, 320 + 25, 100, 0);
    drawImage(d, cBL, 480 + 25, 390 - 25, 100, 0);
    for (int i = 0; i < 4; ++i) {
        framed(290 + i * 180, 420, 160, 100, 18, i);
        drawImage(d, sparkle, 290 + i * 180 + 150, 428, 30, 0);
    }
    // settings panel
    framed(1000, 30, 256, 410, 22, 1);
    drawImage(d, cTR, 1256 - 33, 30 + 33, 132, 0);
    drawImage(d, cBR, 1256 - 33, 440 - 33, 132, 0);
    for (int i = 0; i < 5; ++i) {
        glassPanel(d, 1016, 100 + i * 58, 224, 46, 14, false);
        glassPanel(d, 1186, 113 + i * 58, 40, 20, 10, true);
        glow(d, 1216, 123 + i * 58, 9.f, 1, 1, 1, 0.95f, 0.6f);
    }
    // a slider in the first row
    drawNine(d, fill, 1030, 152, 90, 14, 16, 0, 0.5f);
    drawImage(d, knob, 1120, 159, 34, 0);
    // tutorial card with its bubble, arrow, chevrons, dots
    framed(940, 470, 320, 160, 18, 0);
    drawImage(d, tut, 940 + 12 + 42, 470 + 84, 84, 0);
    drawImage(d, cTL, 940 + 21, 470 + 21, 84, 0);
    drawImage(d, cBR, 1260 - 21, 630 - 21, 84, 0);
    drawImage(d, flower, 940 + 115, 470 + 17, 18, 0);
    glassPanel(d, 940 + 108, 470 + 54, 200, 72, 10, false);
    glassPanel(d, 940 + 108, 470 + 131, 62, 22, 11, false);
    glassPanel(d, 940 + 240, 470 + 131, 68, 22, 11, true);
    drawImage(d, chev, 940 + 296, 470 + 142, 11, 0);
    for (int i = 0; i < 9; ++i) glow(d, 940 + 184 + i * 9.f, 470 + 142, 3.f, 1, 0.7f, 1, i == 3 ? 1.f : 0.5f, 0.5f);
    glassPanel(d, 940 + 192, 470 + 7, 24, 20, 10, false);
    glassPanel(d, 940 + 220, 470 + 7, 24, 20, 10, false);
    glassPanel(d, 940 + 258, 470 + 7, 50, 20, 10, false);
    drawImage(d, arrow, 900, 440, 44, -40);
    // the bottom bar: the ornament line, three pills with pointed ends
    drawImage(d, div, 640, 662, 760, 0);
    float pills[3][2] = { { 250, 500 }, { 514, 770 }, { 784, 904 } };
    for (auto& p : pills) {
        glassPanel(d, p[0], 680, p[1] - p[0], 32, 15, false);
        drawImage(d, cap, p[0] - 2, 696, 30, 0);
        drawImage(d, mirror(cap, true, false), p[1] + 2, 696, 30, 0);
    }
    glassPanel(d, 270, 686, 110, 20, 10, false);
    glassPanel(d, 392, 686, 96, 20, 10, true);
    glassPanel(d, 524, 686, 88, 20, 10, true);
    drawNine(d, fill, 626, 690, 60, 12, 16, 0, 0.5f);
    drawImage(d, knob, 686, 696, 26, 0);
    drawImage(d, flower, 620, 703, 14, 0);
    for (int i = 0; i < 3; ++i) {
        glassPanel(d, 796 + i * 36, 684, 26, 26, 13, false);
        drawImage(d, i == 0 ? icS : i == 1 ? icM : icV, 809 + i * 36, 697, 16, 0);
    }
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> U(0.f, 1.f);
    for (int i = 0; i < 26; ++i) drawImage(d, petal, U(rng) * 1280, U(rng) * 720, 14 + U(rng) * 14, U(rng) * 360, 0.85f, 1.f, 0.75f, 0.9f);
    for (int i = 0; i < 12; ++i) drawImage(d, sparkle, U(rng) * 1280, U(rng) * 720, 18 + U(rng) * 26, 0, 0.9f);
    return d;
}

// v1.81.0: the menu's real layout (1180 x 680 menu points drawn at 1280 x 720): sidebar, HOME, the wide settings window with its section
// list and kit switches, the outlines standing out / running in, the kit's bottom bar order (no text: the painter has no fonts)
Img preview3(Img const& scene, Img const& corner, Img const& sparkle, Img const& disc, Img const& logo, Img const& petal, Img const& flower) {
    Img d(1280, 720);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            Px p = scene.sample(x * scene.w / 1280.f, y * scene.h / 720.f);
            d.at(x, y) = { p.r * 0.45f + 0.08f, p.g * 0.3f + 0.02f, p.b * 0.5f + 0.1f, 1.f };
        }
    const float K = 1280.f / 1180.f, OY = (720.f - 680.f * K) / 2.f;
    auto X = [&](float x) { return x * K; };
    auto Y = [&](float y) { return OY + y * K; };
    Img frame = kitFrame(), cap = barCap(), div = divider(), knob = sliderKnob(), fill = sliderFill();
    Img icS = iconStar(), icM = iconMusic(false), icV = iconSound(false), info = iconInfo(), tOn = toggleArt(true), tOff = toggleArt(false);
    auto mirror = [](Img const& s, bool fx, bool fy) {
        Img o(s.w, s.h);
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) o.at(x, y) = s.get(fx ? s.w - 1 - x : x, fy ? s.h - 1 - y : y);
        return o;
    };
    Img cTL = corner, cBR = mirror(corner, true, true), cTR = mirror(corner, true, false), cBL = mirror(corner, false, true);
    auto nine = [&](float x, float y, float w, float h, int variant, float out) {
        float s = std::clamp(std::min(w, h) * 0.42f / 76.f, 0.22f, 0.62f);
        s = std::min(s, std::min(w, h) / 153.f);
        drawNine(d, frame, x - out, y - out, w + 2 * out, h + 2 * out, 120, 44, s, variant & 1, variant & 2);
    };
    auto framed = [&](float x0, float y0, float x1, float y1, float r, int variant, float out, bool echo) {
        float x = X(x0), y = Y(y0), w = X(x1) - X(x0), h = Y(y1) - Y(y0);
        glassPanel(d, x, y, w, h, r, false);
        nine(x, y, w, h, variant, out);
        if (echo) nine(x + 0.7f * out, y + 0.7f * out, w - 1.4f * out, h - 1.4f * out, variant ^ 3, 0.f);
    };
    // sidebar (line outside), the branches off its right side
    framed(0, 16, 188, 664, 22, 0, 4, true);
    drawImage(d, cTL, X(0) + 33, Y(16) + 33, 140, 0);
    drawImage(d, cBL, X(0) + 33, Y(664) - 33, 140, 0);
    drawImage(d, logo, X(94), Y(94), 190, 0);
    for (int i = 0; i < 10; ++i) glassPanel(d, X(14), Y(150 + i * 42), X(160), 34, 13, i == 0);
    for (auto [bx, by, s] : { std::tuple { 200.f, 90.f, 26.f }, std::tuple { 222.f, 110.f, 18.f }, std::tuple { 204.f, 360.f, 22.f } }) drawImage(d, flower, X(bx), Y(by), s, 20);
    // HOME, centred at 524
    drawImage(d, logo, X(524), Y(232), 440, 0);
    glassPanel(d, X(524 - 150), Y(462 - 33), X(300), 66 * K, 33, true);
    drawImage(d, disc, X(524 - 150 + 44), Y(462), 66, 0);
    drawImage(d, cTR, X(524 + 150) - 24, Y(462 - 33) + 24, 104, 0);
    glassPanel(d, X(524 + 196 - 56), Y(112 - 15), X(112), 30 * K, 15, true);
    for (int i = 0; i < 4; ++i) {
        float cx = 524 - 192 + 128 * i;
        float x = X(cx - 60), y = Y(540 - 45), w = X(120), h = 90 * K;
        glassPanel(d, x, y, w, h, 16, false);
        nine(x, y, w, h, i, i % 2 ? 3.f : -2.f);
        drawImage(d, sparkle, x + w - 8, y + 8, 28, 0);
    }
    // the settings window: line inside, a fainter one outside; the rows have no box, only a faint line under each (the kit's)
    framed(860, 16, 1180, 664, 22, 1, -4, true);
    drawImage(d, cTR, X(1180) - 33, Y(16) + 33, 140, 0);
    drawImage(d, cBR, X(1180) - 33, Y(664) - 33, 140, 0);
    drawImage(d, cBL, X(860) + 33, Y(664) - 33, 140, 0);
    glassPanel(d, X(880), Y(70), X(1110) - X(880), 30, 12, false);
    for (int i = 0; i < 8; ++i) {
        float cy = Y(182 + i * 42);
        for (int x = static_cast<int>(X(882)); x < static_cast<int>(X(1158)); ++x) {
            float t = (x - X(882)) / (X(1158) - X(882));
            d.add(x, static_cast<int>(cy + 19), 1.f, 0.55f, 0.88f, std::sin(t * PI) * 0.35f);
        }
        glassPanel(d, X(890), cy - 4, X(70 + (i * 37) % 50), 8, 4, false);   // the setting's name
        drawImage(d, info, X(890 + 70 + (i * 37) % 50) + 14, cy, 15, 0);
        drawImage(d, i % 3 == 1 ? tOff : tOn, X(1122), cy, 72, 0);
    }
    // the bottom bar: the ornament line with CHANGELOG / ONLINE / MACRO on it, flowers at its ends, then tagline | controls | version
    drawImage(d, div, X(524), Y(616), X(540), 0);
    drawImage(d, flower, X(524 - 262), Y(616), 26, 0);
    drawImage(d, flower, X(524 + 262), Y(616), 22, 0);
    glassPanel(d, X(414 - 60), Y(616 - 12), X(120), 24 * K, 10, false);
    glassPanel(d, X(538 - 52), Y(616 - 12), X(104), 24 * K, 10, true);
    glassPanel(d, X(648 - 46), Y(616 - 12), X(92), 24 * K, 10, true);
    float pills[3][2] = { { 199, 372 }, { 384, 660 }, { 672, 848 } };
    for (auto& p : pills) {
        glassPanel(d, X(p[0]), Y(650 - 17), X(p[1]) - X(p[0]), 34 * K, 15, false);
        drawImage(d, cap, X(p[0]) - 2, Y(650), 30, 0);
        drawImage(d, mirror(cap, true, false), X(p[1]) + 2, Y(650), 30, 0);
    }
    glassPanel(d, X(225), Y(646), X(120), 8, 4, false);   // the tagline
    glassPanel(d, X(700), Y(646), X(120), 8, 4, false);    // the version
    glassPanel(d, X(408 - 14), Y(650 - 14), 28 * K, 28 * K, 9, true);
    drawNine(d, sliderTrack(), X(444), Y(650) - 6, X(92), 12, 16, 0, 0.5f);
    drawNine(d, fill, X(444), Y(650) - 6, X(56), 12, 16, 0, 0.5f);
    drawImage(d, flower, X(444), Y(641), 16, 0);
    for (int i = 0; i < 3; ++i) {
        glassPanel(d, X(580 + 30 * i - 13), Y(650 - 13), 26 * K, 26 * K, 13, false);
        drawImage(d, i == 0 ? icS : i == 1 ? icM : icV, X(580 + 30 * i), Y(650), 17, 0);
    }
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> U(0.f, 1.f);
    for (int i = 0; i < 26; ++i) drawImage(d, petal, U(rng) * 1280, U(rng) * 720, 14 + U(rng) * 14, U(rng) * 360, 0.85f, 1.f, 0.75f, 0.9f);
    for (int i = 0; i < 12; ++i) drawImage(d, sparkle, U(rng) * 1280, U(rng) * 720, 18 + U(rng) * 26, 0, 0.9f);
    return d;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::printf("sakuraart <resources dir> [preview.png]\n");
        return 1;
    }
    std::wstring dir = argv[1];
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L"\\";
    Img flower, petal, scene, logo;
    if (!load(dir + L"fxart-flower.png", flower) || !load(dir + L"fxart-petal-white.png", petal) || !load(dir + L"synca-sakura-bg.jpg", scene)
        || !load(dir + L"fxart-logo.png", logo)) {
        std::printf("missing source art in the resources folder\n");
        return 1;
    }
    Img corner = sakuraCorner(flower), sparkle = sparkleStar(), disc = playDisc(), tut = tutorialArt(scene), gg = glassGlow();
    bool ok = save(dir + L"fxart-sakura-corner.png", corner) && save(dir + L"fxart-sparkle-star.png", sparkle)
        && save(dir + L"fxart-play-disc.png", disc) && save(dir + L"fxart-tutorial-art.png", tut) && save(dir + L"fxart-glass-glow.png", gg);
    ok = ok && save(dir + L"fxart-kit-frame.png", kitFrame()) && save(dir + L"fxart-bar-cap.png", barCap()) && save(dir + L"fxart-divider.png", divider())
        && save(dir + L"fxart-curve-arrow.png", curveArrow()) && save(dir + L"fxart-slider-knob.png", sliderKnob()) && save(dir + L"fxart-slider-fill.png", sliderFill())
        && save(dir + L"fxart-icon-star.png", iconStar()) && save(dir + L"fxart-icon-music.png", iconMusic(false)) && save(dir + L"fxart-icon-music-off.png", iconMusic(true))
        && save(dir + L"fxart-icon-sound.png", iconSound(false)) && save(dir + L"fxart-icon-sound-off.png", iconSound(true)) && save(dir + L"fxart-icon-chevron.png", iconChevron())
        && save(dir + L"fxart-icon-eye.png", iconEye(false)) && save(dir + L"fxart-icon-eye-off.png", iconEye(true)) && save(dir + L"fxart-icon-info.png", iconInfo()) && save(dir + L"fxart-slider-track.png", sliderTrack()) && save(dir + L"fxart-row-back.png", rowBack()) && save(dir + L"fxart-toggle-on.png", toggleArt(true)) && save(dir + L"fxart-toggle-off.png", toggleArt(false));
    if (argc > 2) ok = ok && save(argv[2], preview3(scene, corner, sparkle, disc, logo, petal, flower));
    std::printf(ok ? "ok\n" : "write failed\n");
    return ok ? 0 : 1;
}
