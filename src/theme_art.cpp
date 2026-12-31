#include "theme_art.hpp"
#include <cstring>

// THE THEMES' PICTURES (v1.64.0): every scene is original art painted here from gradients, soft lights, noise and silhouettes. The pictures are
// painted in "scene units": the width is 1280 units whatever the pixel size, so a thumbnail and the full background are the same picture.

namespace synca::art {

namespace {

    constexpr float PI = 3.14159265f;

    struct Ctx {
        Canvas& c;
        float k;            // pixels per unit (W / 1280)
        float W, H;
        float X(float u) const { return u * k; }
        float Y(float v) const { return v * k; }   // units are square: 720 units tall at 16:9
    };

    // a field of stars: small soft dots, a few with a cross glint
    void stars(Ctx& g, int count, uint32_t seed, float maxY, RGB tint, float bright = 1.f) {
        Rng r(seed);
        for (int i = 0; i < count; ++i) {
            float x = r.range(0.f, g.W), y = r.range(0.f, maxY * g.H);
            float s = r.next();
            float size = (0.6f + s * s * 1.6f) * std::max(0.6f, g.k);
            float a = (0.35f + 0.65f * r.next()) * bright * (1.f - 0.6f * y / std::max(1.f, maxY * g.H));
            RGB c = mix(rgb(255, 255, 255), tint, r.next() * 0.6f);
            g.c.glow(x, y, size * 3.5f, c, a * 0.35f, 2.f);
            g.c.disc(x, y, size * 0.55f, c, a, 1.2f);
            if (s > 0.93f) {
                g.c.capsule(x - size * 6.f, y, x + size * 6.f, y, size * 0.18f, c, a * 0.5f, size * 0.6f, true);
                g.c.capsule(x, y - size * 6.f, x, y + size * 6.f, size * 0.18f, c, a * 0.5f, size * 0.6f, true);
            }
        }
    }

    // soft clouds: fractal noise shaped by a band
    void cloudBand(Ctx& g, float yTop, float yBottom, RGB c, float alpha, float scale, uint32_t seed, float cover = 0.5f) {
        int y0 = std::max(0, static_cast<int>(g.Y(yTop))), y1 = std::min(g.c.h(), static_cast<int>(g.Y(yBottom)));
        if (y0 >= y1) return;
        forRows(y1 - y0, [&](int a, int b) {
            for (int yy = a; yy < b; ++yy) {
                int y = y0 + yy;
                float band = std::sin(PI * (yy + 0.5f) / (y1 - y0));
                for (int x = 0; x < g.c.w(); ++x) {
                    float n = fbm(x / (scale * g.k), y / (scale * g.k * 0.55f), 5, seed);
                    float d = smooth(cover, cover + 0.22f, n * band + band * 0.25f);
                    if (d > 0.f) g.c.put(x, y, c, d * alpha);
                }
            }
        });
    }

    // a ridge line: base + fbm hills (units), used for mountains and far hills
    std::function<float(float)> ridge(Ctx const& g, float base, float height, float freq, uint32_t seed, float sharp = 0.f) {
        float k = g.k;
        return [=](float px) {
            float u = px / k;
            float n = fbm(u / freq, 3.7f, 5, seed);
            if (sharp > 0.f) n = n * (1.f - sharp) + sharp * (1.f - std::abs(fbm(u / (freq * 0.6f), 9.1f, 4, seed + 7) * 2.f - 1.f));
            return (base - n * height) * k;
        };
    }

    // a mountain range with a light edge on top (snow / moonlight)
    void mountains(Ctx& g, float base, float height, float freq, uint32_t seed, RGB body, RGB rim, float rimA, float sharp = 0.5f) {
        auto top = ridge(g, base, height, freq, seed, sharp);
        g.c.below(top, body, 1.f);
        if (rimA > 0.f) {
            for (int x = 0; x < g.c.w(); ++x) {
                float t = top(x + 0.5f);
                float slope = top(x + 1.5f) - top(x - 0.5f);
                float lit = std::clamp(-slope * 0.8f + 0.3f, 0.f, 1.f);
                for (int d = 0; d < static_cast<int>(6 * g.k) + 1; ++d) {
                    g.c.put(x, static_cast<int>(t) + d, rim, rimA * lit * (1.f - d / (6.f * g.k + 1.f)));
                }
            }
        }
    }

    // a tree line: many small triangles / round crowns over a ground
    void forest(Ctx& g, float ground, float hMin, float hMax, uint32_t seed, RGB c, bool pines) {
        Rng r(seed);
        g.c.rect(0.f, g.Y(ground), g.W, g.H, c, 1.f);
        float x = -20.f;
        while (x < 1300.f) {
            float h = r.range(hMin, hMax), w = h * (pines ? 0.42f : 0.7f);
            if (pines) {
                for (int layer = 0; layer < 3; ++layer) {
                    float lh = h * (0.55f - layer * 0.1f), top = ground - h + layer * h * 0.26f;
                    float lw = w * (0.6f + layer * 0.25f);
                    g.c.polygon({ { g.X(x), g.Y(top) }, { g.X(x + lw * 0.5f), g.Y(top + lh) }, { g.X(x - lw * 0.5f), g.Y(top + lh) } }, c, 1.f);
                }
                g.c.rect(g.X(x - 1.5f), g.Y(ground - h * 0.25f), g.X(x + 1.5f), g.Y(ground + 1.f), c, 1.f);
            }
            else {
                g.c.disc(g.X(x), g.Y(ground - h * 0.62f), g.Y(w * 0.5f), c, 1.f, 1.2f);
                g.c.disc(g.X(x - w * 0.3f), g.Y(ground - h * 0.42f), g.Y(w * 0.38f), c, 1.f, 1.2f);
                g.c.disc(g.X(x + w * 0.32f), g.Y(ground - h * 0.45f), g.Y(w * 0.36f), c, 1.f, 1.2f);
                g.c.rect(g.X(x - 2.f), g.Y(ground - h * 0.3f), g.X(x + 2.f), g.Y(ground + 1.f), c, 1.f);
            }
            x += w * r.range(0.45f, 0.8f);
        }
    }

    // a city skyline with lit windows
    void skyline(Ctx& g, float ground, float hMin, float hMax, uint32_t seed, RGB body, RGB window, float windowA, float wMin = 30.f, float wMax = 80.f) {
        Rng r(seed);
        float x = -10.f;
        while (x < 1300.f) {
            float w = r.range(wMin, wMax), h = r.range(hMin, hMax);
            float top = ground - h;
            g.c.rect(g.X(x), g.Y(top), g.X(x + w), g.H, body, 1.f);
            if (r.next() < 0.3f) g.c.rect(g.X(x + w * 0.4f), g.Y(top - h * 0.12f), g.X(x + w * 0.46f), g.Y(top), body, 1.f);   // a mast
            if (r.next() < 0.25f) g.c.rect(g.X(x + w * 0.15f), g.Y(top - 8.f), g.X(x + w * 0.85f), g.Y(top), body, 1.f);      // a top floor
            if (windowA > 0.f) {
                for (float wy = top + 8.f; wy < ground - 4.f; wy += 9.f) {
                    for (float wx = x + 5.f; wx < x + w - 6.f; wx += 8.f) {
                        if (r.next() < 0.36f) {
                            float a = windowA * r.range(0.4f, 1.f);
                            g.c.rect(g.X(wx), g.Y(wy), g.X(wx + 3.5f), g.Y(wy + 4.f), window, a);
                        }
                    }
                }
            }
            x += w + r.range(-4.f, 6.f);
        }
    }

    // a full moon with a soft halo and a few seas
    void moon(Ctx& g, float x, float y, float r, RGB c, RGB halo, uint32_t seed) {
        g.c.glow(g.X(x), g.Y(y), g.Y(r * 6.f), halo, 0.35f, 2.2f);
        g.c.glow(g.X(x), g.Y(y), g.Y(r * 2.2f), halo, 0.45f, 1.6f);
        g.c.disc(g.X(x), g.Y(y), g.Y(r), c, 1.f, 1.5f);
        Rng rr(seed);
        for (int i = 0; i < 6; ++i) {
            float a = rr.range(0.f, 2.f * PI), d = rr.range(0.f, r * 0.6f);
            g.c.disc(g.X(x + std::cos(a) * d), g.Y(y + std::sin(a) * d), g.Y(rr.range(r * 0.1f, r * 0.26f)), scale(c, 0.86f), 0.5f, g.Y(r * 0.15f));
        }
    }

    // a lotus / dahlia flower (the floral themes): pointed outer petals, a rotated inner ring, a glowing rim
    void lotus(Canvas& c, float cx, float cy, float r, float rot, RGB fill, RGB rim, float fillA, float rimA, int petals = 6) {
        auto petal = [&](float angle, float len, float width, RGB f, float fa, RGB e, float ea) {
            std::vector<std::pair<float, float>> pts;
            // a pointed almond: two arcs from the centre to the tip
            for (int s = 0; s <= 24; ++s) {
                float t = s / 24.f;
                float side = std::sin(PI * t) * width * (1.f - 0.35f * t);
                pts.push_back({ t * len, side });
            }
            for (int s = 24; s >= 0; --s) {
                float t = s / 24.f;
                float side = std::sin(PI * t) * width * (1.f - 0.35f * t);
                pts.push_back({ t * len, -side });
            }
            float ca = std::cos(angle), sa = std::sin(angle);
            std::vector<std::pair<float, float>> world;
            for (auto& p : pts) world.push_back({ cx + p.first * ca - p.second * sa, cy + p.first * sa + p.second * ca });
            c.polygon(world, f, fa);
            for (size_t i = 0; i + 1 < world.size(); ++i) {
                c.capsule(world[i].first, world[i].second, world[i + 1].first, world[i + 1].second, std::max(0.5f, r * 0.022f), e, ea, std::max(0.5f, r * 0.03f));
            }
        };
        for (int i = 0; i < petals; ++i) petal(rot + 2.f * PI * i / petals, r, r * 0.34f, fill, fillA, rim, rimA);
        for (int i = 0; i < petals; ++i) petal(rot + PI / petals + 2.f * PI * i / petals, r * 0.66f, r * 0.26f, scale(fill, 1.15f), fillA * 0.9f, rim, rimA * 0.85f);
        c.disc(cx, cy, r * 0.2f, scale(fill, 0.35f), 0.92f, std::max(1.f, r * 0.05f));
        c.ring(cx, cy, r * 0.2f, std::max(0.8f, r * 0.03f), rim, rimA * 0.8f);
        c.glow(cx, cy, r * 1.5f, rim, 0.10f * rimA, 2.f);
    }

    // a soft curvy five-arm star ("starfish") silhouette
    void starfish(Canvas& c, float cx, float cy, float r, float rot, RGB col, float a) {
        std::vector<std::pair<float, float>> pts;
        for (int i = 0; i < 160; ++i) {
            float t = 2.f * PI * i / 160.f;
            float rr = r * (0.48f + 0.52f * std::pow(0.5f + 0.5f * std::cos(5.f * (t - rot)), 1.6f));
            pts.push_back({ cx + std::cos(t) * rr, cy + std::sin(t) * rr });
        }
        c.polygon(pts, col, a);
    }

    // a sakura branch with blossoms
    void sakuraBranch(Ctx& g, float x0, float y0, float x1, float y1, float thick, uint32_t seed, RGB bark, RGB bloom, RGB bloom2, int depth = 0) {
        Rng r(seed);
        float mx = (x0 + x1) * 0.5f + r.range(-30.f, 30.f), my = (y0 + y1) * 0.5f + r.range(-20.f, 20.f);
        g.c.capsule(g.X(x0), g.Y(y0), g.X(mx), g.Y(my), g.Y(thick), bark, 1.f);
        g.c.capsule(g.X(mx), g.Y(my), g.X(x1), g.Y(y1), g.Y(thick * 0.7f), bark, 1.f);
        if (depth < 3) {
            for (int i = 0; i < 2; ++i) {
                float ang = std::atan2(y1 - my, x1 - mx) + r.range(-0.9f, 0.9f);
                float len = std::hypot(x1 - x0, y1 - y0) * r.range(0.35f, 0.55f);
                sakuraBranch(g, x1, y1, x1 + std::cos(ang) * len, y1 + std::sin(ang) * len, thick * 0.6f, seed * 7 + i + 1, bark, bloom, bloom2, depth + 1);
            }
        }
        else {
            // a cloud of blossoms at the tip
            for (int i = 0; i < 26; ++i) {
                float bx = x1 + r.range(-34.f, 34.f), by = y1 + r.range(-24.f, 24.f);
                RGB col = mix(bloom, bloom2, r.next());
                g.c.disc(g.X(bx), g.Y(by), g.Y(r.range(3.f, 7.5f)), col, r.range(0.55f, 0.95f), 1.4f);
            }
            g.c.glow(g.X(x1), g.Y(y1), g.Y(70.f), bloom, 0.12f, 2.f);
        }
    }

    // a paper lantern
    void lantern(Ctx& g, float x, float y, float s, RGB c) {
        g.c.glow(g.X(x), g.Y(y), g.Y(s * 5.f), c, 0.30f, 2.f);
        g.c.capsule(g.X(x), g.Y(y - s * 0.55f), g.X(x), g.Y(y + s * 0.55f), g.Y(s * 0.62f), mix(c, rgb(255, 240, 200), 0.3f), 1.f, g.Y(0.6f));
        g.c.rect(g.X(x - s * 0.4f), g.Y(y - s * 1.2f), g.X(x + s * 0.4f), g.Y(y - s * 1.05f), rgb(40, 20, 20), 1.f);
        g.c.rect(g.X(x - s * 0.4f), g.Y(y + s * 1.05f), g.X(x + s * 0.4f), g.Y(y + s * 1.2f), rgb(40, 20, 20), 1.f);
    }

    // a torii gate silhouette
    void torii(Ctx& g, float x, float ground, float s, RGB c) {
        float w = 120.f * s, h = 110.f * s;
        g.c.rect(g.X(x - w * 0.36f), g.Y(ground - h), g.X(x - w * 0.28f), g.Y(ground), c, 1.f);
        g.c.rect(g.X(x + w * 0.28f), g.Y(ground - h), g.X(x + w * 0.36f), g.Y(ground), c, 1.f);
        g.c.polygon({ { g.X(x - w * 0.62f), g.Y(ground - h - 4.f * s) }, { g.X(x + w * 0.62f), g.Y(ground - h - 4.f * s) },
                        { g.X(x + w * 0.54f), g.Y(ground - h + 9.f * s) }, { g.X(x - w * 0.54f), g.Y(ground - h + 9.f * s) } }, c, 1.f);
        g.c.rect(g.X(x - w * 0.46f), g.Y(ground - h * 0.78f), g.X(x + w * 0.46f), g.Y(ground - h * 0.72f), c, 1.f);
    }

    // an aurora curtain: vertical rays along a wavy line
    void aurora(Ctx& g, float baseY, float amp, float height, RGB low, RGB high, float alpha, uint32_t seed) {
        int w = g.c.w();
        forRows(g.c.h(), [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                for (int x = 0; x < w; ++x) {
                    float u = x / g.k;
                    float line = baseY + amp * std::sin(u * 0.006f + 0.7f) + amp * 0.5f * std::sin(u * 0.017f + 2.f) + fbm(u * 0.01f, 0.5f, 3, seed) * amp;
                    float v = y / g.k;
                    float above = line - v;   // >0 above the line
                    if (above < -12.f || above > height) continue;
                    float rays = 0.55f + 0.45f * fbm(u * 0.05f, 1.f, 3, seed + 3);
                    float fall = above < 0.f ? smooth(-12.f, 0.f, above) : std::pow(1.f - above / height, 1.6f);
                    RGB c = mix(low, high, std::clamp(above / height * 1.4f, 0.f, 1.f));
                    g.c.add(x, y, c, alpha * fall * rays);
                }
            }
        });
    }

    // a smooth glass blob (dreamy shapes): a soft disc with a light rim on the top left
    void glassBlob(Ctx& g, float x, float y, float r, RGB c, float a) {
        g.c.disc(g.X(x), g.Y(y), g.Y(r), c, a, g.Y(r * 0.5f));
        g.c.glow(g.X(x - r * 0.3f), g.Y(y - r * 0.35f), g.Y(r * 0.6f), rgb(255, 255, 255), a * 0.35f, 2.f);
    }

    // a perspective grid floor (the 80s sun-and-grid look)
    void gridFloor(Ctx& g, float horizon, RGB c, float a) {
        float cx = 640.f;
        for (int i = -24; i <= 24; ++i) {
            float bx = cx + i * 70.f;
            g.c.capsule(g.X(cx + i * 6.f), g.Y(horizon), g.X(cx + (bx - cx) * 4.f), g.Y(720.f + 400.f), g.Y(0.7f), c, a, g.Y(1.2f), true);
        }
        for (int j = 1; j < 18; ++j) {
            float t = std::pow(j / 18.f, 2.2f);
            float y = horizon + (720.f - horizon) * t;
            g.c.capsule(0.f, g.Y(y), g.W, g.Y(y), g.Y(0.5f + t), c, a * (0.3f + 0.7f * t), g.Y(1.2f), true);
        }
    }

    // a striped sunset sun
    void stripedSun(Ctx& g, float x, float y, float r, RGB top, RGB bottom) {
        g.c.glow(g.X(x), g.Y(y), g.Y(r * 3.f), top, 0.35f, 2.f);
        int px0 = static_cast<int>(g.X(x - r)), px1 = static_cast<int>(g.X(x + r)) + 1;
        int py0 = static_cast<int>(g.Y(y - r)), py1 = static_cast<int>(g.Y(y + r)) + 1;
        for (int py = std::max(0, py0); py <= std::min(g.c.h() - 1, py1); ++py) {
            float v = py / g.k;
            float t = (v - (y - r)) / (2.f * r);
            if (t > 0.5f) {
                float stripe = std::fmod((t - 0.5f) * 14.f, 1.f);
                if (stripe < 0.25f + (t - 0.5f) * 0.9f) continue;
            }
            for (int px = std::max(0, px0); px <= std::min(g.c.w() - 1, px1); ++px) {
                float d = std::hypot(px + 0.5f - g.X(x), py + 0.5f - g.Y(y));
                float cov = std::clamp(g.Y(r) + 0.5f - d, 0.f, 1.f);
                if (cov > 0.f) g.c.put(px, py, mix(top, bottom, t), cov);
            }
        }
    }

    void water(Ctx& g, float y, RGB c, float a, RGB shine, float shineX) {
        g.c.rect(0.f, g.Y(y), g.W, g.H, c, a);
        Rng r(77);
        for (int i = 0; i < 90; ++i) {
            float yy = y + std::pow(r.next(), 1.6f) * (720.f - y);
            float spread = 20.f + (yy - y) * 0.8f;
            float xx = shineX + r.range(-spread, spread);
            float len = r.range(8.f, 30.f) * (0.5f + (yy - y) / (720.f - y));
            g.c.capsule(g.X(xx - len), g.Y(yy), g.X(xx + len), g.Y(yy), g.Y(0.8f), shine, r.range(0.15f, 0.5f), g.Y(1.f), true);
        }
    }

    // ------------------------------------------------------------ the scenes

    void sceneSynca(Ctx& g) {
        g.c.diagonal({ { 0.f, rgb(54, 6, 52) }, { 0.45f, rgb(26, 4, 30) }, { 1.f, rgb(8, 2, 12) } }, 0.4f, 1.f);
        g.c.glow(g.X(220.f), g.Y(120.f), g.Y(520.f), rgb(255, 60, 190), 0.30f);
        g.c.glow(g.X(1080.f), g.Y(620.f), g.Y(480.f), rgb(150, 70, 255), 0.26f);
        stars(g, 160, 11, 1.f, rgb(255, 150, 230), 0.8f);
        // soft rings, like the logo
        for (int i = 0; i < 4; ++i) g.c.ring(g.X(1000.f), g.Y(200.f), g.Y(90.f + i * 46.f), g.Y(1.2f), rgb(255, 130, 220), 0.10f - i * 0.02f);
        g.c.vignette(0.5f);
    }

    void sceneNeonTokyo(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(14, 6, 40) }, { 0.5f, rgb(70, 16, 90) }, { 0.78f, rgb(190, 40, 120) }, { 1.f, rgb(30, 8, 40) } });
        stars(g, 60, 21, 0.4f, rgb(200, 180, 255), 0.5f);
        moon(g, 980.f, 140.f, 46.f, rgb(255, 228, 246), rgb(255, 120, 200), 3);
        skyline(g, 610.f, 120.f, 300.f, 22, rgb(36, 12, 60), rgb(255, 180, 240), 0.35f, 40.f, 90.f);
        g.c.glow(g.X(640.f), g.Y(560.f), g.Y(700.f), rgb(255, 40, 160), 0.18f, 1.4f);
        skyline(g, 700.f, 160.f, 420.f, 23, rgb(14, 6, 26), rgb(120, 230, 255), 0.6f, 50.f, 110.f);
        // neon signs on the near towers
        Rng r(24);
        for (int i = 0; i < 14; ++i) {
            float x = r.range(20.f, 1260.f), y = r.range(330.f, 600.f), h = r.range(30.f, 90.f);
            RGB col = r.next() < 0.5f ? rgb(255, 60, 190) : rgb(80, 220, 255);
            g.c.capsule(g.X(x), g.Y(y), g.X(x), g.Y(y + h), g.Y(2.2f), col, 0.9f, g.Y(1.f));
            g.c.capsule(g.X(x), g.Y(y), g.X(x), g.Y(y + h), g.Y(10.f), col, 0.18f, g.Y(10.f), true);
        }
        g.c.rect(0.f, g.Y(700.f), g.W, g.H, rgb(10, 4, 18), 1.f);
        g.c.grain(0.04f, 5);
        g.c.vignette(0.45f);
    }

    void sceneSkyCastle(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(40, 110, 200) }, { 0.55f, rgb(120, 190, 240) }, { 1.f, rgb(230, 240, 255) } });
        g.c.glow(g.X(220.f), g.Y(110.f), g.Y(380.f), rgb(255, 250, 220), 0.5f, 1.8f);
        cloudBand(g, 380.f, 720.f, rgb(255, 255, 255), 0.95f, 260.f, 31, 0.42f);
        // a floating island with a castle
        float ix = 820.f, iy = 330.f;
        g.c.polygon({ { g.X(ix - 210.f), g.Y(iy) }, { g.X(ix + 210.f), g.Y(iy) }, { g.X(ix + 90.f), g.Y(iy + 90.f) }, { g.X(ix + 10.f), g.Y(iy + 170.f) },
                        { g.X(ix - 60.f), g.Y(iy + 100.f) } }, rgb(90, 80, 110), 1.f);
        g.c.rect(g.X(ix - 210.f), g.Y(iy - 10.f), g.X(ix + 210.f), g.Y(iy + 6.f), rgb(90, 160, 110), 1.f);
        RGB stone = rgb(214, 220, 236), shade = rgb(160, 170, 200), roof = rgb(70, 110, 190);
        auto tower = [&](float x, float w, float h) {
            g.c.rect(g.X(x - w / 2), g.Y(iy - h), g.X(x + w / 2), g.Y(iy), stone, 1.f);
            g.c.rect(g.X(x + w * 0.15f), g.Y(iy - h), g.X(x + w / 2), g.Y(iy), shade, 1.f);
            g.c.polygon({ { g.X(x - w * 0.65f), g.Y(iy - h) }, { g.X(x + w * 0.65f), g.Y(iy - h) }, { g.X(x), g.Y(iy - h - w * 1.4f) } }, roof, 1.f);
            for (float wy = iy - h + 14.f; wy < iy - 10.f; wy += 26.f) g.c.rect(g.X(x - 3.f), g.Y(wy), g.X(x + 3.f), g.Y(wy + 9.f), rgb(60, 70, 110), 1.f);
        };
        g.c.rect(g.X(ix - 120.f), g.Y(iy - 70.f), g.X(ix + 120.f), g.Y(iy), stone, 1.f);
        tower(ix - 120.f, 34.f, 120.f);
        tower(ix + 120.f, 34.f, 110.f);
        tower(ix - 40.f, 46.f, 170.f);
        tower(ix + 50.f, 38.f, 140.f);
        // waterfalls off the edge
        for (int i = 0; i < 3; ++i) {
            float x = ix - 150.f + i * 130.f;
            g.c.capsule(g.X(x), g.Y(iy + 4.f), g.X(x), g.Y(iy + 230.f + i * 40.f), g.Y(3.f), rgb(230, 245, 255), 0.6f, g.Y(4.f));
        }
        cloudBand(g, 470.f, 720.f, rgb(255, 255, 255), 0.85f, 200.f, 32, 0.46f);
        g.c.vignette(0.2f);
    }

    void sceneMoonShrine(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(6, 10, 30) }, { 0.6f, rgb(24, 30, 70) }, { 1.f, rgb(50, 40, 80) } });
        stars(g, 220, 41, 0.75f, rgb(180, 200, 255));
        moon(g, 640.f, 250.f, 110.f, rgb(250, 244, 230), rgb(150, 170, 255), 4);
        mountains(g, 560.f, 160.f, 380.f, 42, rgb(30, 32, 70), rgb(160, 170, 255), 0.25f);
        mountains(g, 610.f, 90.f, 220.f, 43, rgb(18, 18, 44), rgb(120, 130, 230), 0.15f);
        torii(g, 640.f, 640.f, 2.0f, rgb(140, 26, 46));
        g.c.rect(0.f, g.Y(640.f), g.W, g.H, rgb(10, 10, 26), 1.f);
        // the stairs up to the gate
        for (int i = 0; i < 8; ++i) {
            float y = 640.f + i * 10.f, w = 70.f + i * 22.f;
            g.c.rect(g.X(640.f - w), g.Y(y), g.X(640.f + w), g.Y(y + 3.f), rgb(60, 60, 110), 0.6f);
        }
        lantern(g, 470.f, 600.f, 14.f, rgb(255, 170, 90));
        lantern(g, 810.f, 600.f, 14.f, rgb(255, 170, 90));
        g.c.vignette(0.5f);
    }

    void sceneStarfall(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(8, 6, 32) }, { 0.55f, rgb(40, 30, 100) }, { 0.85f, rgb(200, 110, 160) }, { 1.f, rgb(250, 180, 150) } });
        stars(g, 320, 51, 0.85f, rgb(255, 220, 250), 1.1f);
        // the milky way: a soft band of noise across the sky
        int w = g.c.w();
        forRows(g.c.h(), [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                for (int x = 0; x < w; ++x) {
                    float u = x / g.k, v = y / g.k;
                    float d = std::abs(v - (480.f - u * 0.32f));
                    if (d > 160.f) continue;
                    float n = fbm(u * 0.012f, v * 0.012f, 5, 52);
                    g.c.add(x, y, mix(rgb(160, 140, 255), rgb(255, 180, 230), n), 0.22f * (1.f - d / 160.f) * n);
                }
            }
        });
        // shooting stars
        Rng r(53);
        for (int i = 0; i < 6; ++i) {
            float x = r.range(200.f, 1200.f), y = r.range(40.f, 300.f), len = r.range(80.f, 200.f);
            for (int s = 0; s < 12; ++s) {
                float t0 = s / 12.f, t1 = (s + 1) / 12.f;
                g.c.capsule(g.X(x - len * t0), g.Y(y - len * 0.4f * t0), g.X(x - len * t1), g.Y(y - len * 0.4f * t1), g.Y(1.2f * (1.f - t0)),
                    rgb(255, 240, 255), 0.9f * (1.f - t0), g.Y(1.f), true);
            }
            g.c.glow(g.X(x), g.Y(y), g.Y(12.f), rgb(255, 255, 255), 0.7f);
        }
        // the hill and a lone tree
        auto hill = [&](float px) { return g.Y(600.f - 60.f * std::sin((px / g.k) * 0.003f + 0.5f) - 20.f * std::sin((px / g.k) * 0.011f)); };
        g.c.below(hill, rgb(16, 10, 36), 1.f);
        float tx = 920.f, ty = hill(g.X(tx)) / g.k;
        g.c.capsule(g.X(tx), g.Y(ty), g.X(tx + 6.f), g.Y(ty - 70.f), g.Y(4.f), rgb(16, 10, 36), 1.f);
        for (int i = 0; i < 9; ++i) g.c.disc(g.X(tx + 6.f + r.range(-45.f, 45.f)), g.Y(ty - 90.f + r.range(-25.f, 25.f)), g.Y(r.range(18.f, 30.f)), rgb(16, 10, 36), 1.f, 1.2f);
        g.c.vignette(0.35f);
    }

    void sceneSpiritForest(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(6, 26, 30) }, { 0.6f, rgb(14, 60, 60) }, { 1.f, rgb(6, 20, 22) } });
        // light shafts from the canopy
        Rng r(61);
        for (int i = 0; i < 7; ++i) {
            float x = r.range(100.f, 1180.f), w = r.range(30.f, 80.f);
            g.c.polygon({ { g.X(x), 0.f }, { g.X(x + w), 0.f }, { g.X(x + w * 2.5f + 160.f), g.H }, { g.X(x + 160.f), g.H } }, rgb(180, 255, 220), 0.05f);
        }
        g.c.blur(static_cast<int>(6 * g.k) + 1);
        forest(g, 520.f, 200.f, 320.f, 62, rgb(10, 40, 42), false);
        g.c.glow(g.X(640.f), g.Y(560.f), g.Y(600.f), rgb(120, 255, 200), 0.10f);
        forest(g, 620.f, 260.f, 420.f, 63, rgb(4, 18, 20), false);
        // glowing mushrooms and spirit lights
        for (int i = 0; i < 26; ++i) {
            float x = r.range(0.f, 1280.f), y = r.range(300.f, 680.f);
            g.c.glow(g.X(x), g.Y(y), g.Y(r.range(10.f, 26.f)), rgb(160, 255, 200), r.range(0.3f, 0.7f));
            g.c.disc(g.X(x), g.Y(y), g.Y(1.6f), rgb(230, 255, 240), 0.9f, 1.f);
        }
        g.c.vignette(0.55f);
    }

    void sceneSakuraPromise(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(255, 200, 220) }, { 0.5f, rgb(255, 170, 190) }, { 0.8f, rgb(255, 210, 190) }, { 1.f, rgb(250, 230, 220) } });
        g.c.glow(g.X(640.f), g.Y(520.f), g.Y(420.f), rgb(255, 250, 220), 0.55f, 1.6f);
        mountains(g, 560.f, 110.f, 320.f, 71, rgb(230, 150, 180), rgb(255, 230, 240), 0.4f, 0.3f);
        mountains(g, 610.f, 60.f, 200.f, 72, rgb(200, 120, 160), rgb(255, 210, 230), 0.3f, 0.2f);
        // a path between two trees
        g.c.rect(0.f, g.Y(640.f), g.W, g.H, rgb(170, 100, 130), 1.f);
        g.c.polygon({ { g.X(600.f), g.Y(640.f) }, { g.X(680.f), g.Y(640.f) }, { g.X(860.f), g.H }, { g.X(420.f), g.H } }, rgb(240, 190, 200), 0.7f);
        sakuraBranch(g, 60.f, 720.f, 140.f, 380.f, 14.f, 73, rgb(80, 40, 60), rgb(255, 190, 215), rgb(255, 235, 245));
        sakuraBranch(g, 1230.f, 720.f, 1130.f, 360.f, 14.f, 74, rgb(80, 40, 60), rgb(255, 190, 215), rgb(255, 235, 245));
        sakuraBranch(g, 0.f, 120.f, 300.f, 60.f, 9.f, 75, rgb(80, 40, 60), rgb(255, 180, 210), rgb(255, 240, 248));
        // petals on the ground
        Rng r(76);
        for (int i = 0; i < 120; ++i) g.c.disc(g.X(r.range(0.f, 1280.f)), g.Y(r.range(645.f, 720.f)), g.Y(r.range(1.5f, 3.f)), rgb(255, 210, 228), 0.8f, 1.f);
        g.c.vignette(0.25f);
    }

    void sceneFirstSnow(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(40, 50, 90) }, { 0.5f, rgb(110, 120, 170) }, { 1.f, rgb(200, 205, 230) } });
        cloudBand(g, 0.f, 260.f, rgb(220, 225, 245), 0.5f, 300.f, 81, 0.5f);
        mountains(g, 470.f, 120.f, 300.f, 82, rgb(170, 180, 220), rgb(255, 255, 255), 0.6f);
        forest(g, 600.f, 80.f, 160.f, 83, rgb(70, 80, 120), true);
        // snow on the ground, a warm lamp post
        g.c.below([&](float px) { return g.Y(610.f + 10.f * std::sin(px / g.k * 0.01f)); }, rgb(236, 240, 252), 1.f);
        float lx = 860.f;
        g.c.rect(g.X(lx - 2.5f), g.Y(470.f), g.X(lx + 2.5f), g.Y(640.f), rgb(40, 40, 60), 1.f);
        g.c.glow(g.X(lx), g.Y(470.f), g.Y(150.f), rgb(255, 200, 130), 0.6f, 1.8f);
        g.c.disc(g.X(lx), g.Y(470.f), g.Y(9.f), rgb(255, 236, 190), 1.f, 1.5f);
        g.c.glow(g.X(lx), g.Y(640.f), g.Y(120.f), rgb(255, 210, 150), 0.25f, 2.f);
        Rng r(84);
        for (int i = 0; i < 260; ++i) {
            float x = r.range(0.f, 1280.f), y = r.range(0.f, 720.f);
            g.c.disc(g.X(x), g.Y(y), g.Y(r.range(0.8f, 2.4f)), rgb(255, 255, 255), r.range(0.4f, 0.9f), 1.2f);
        }
        g.c.vignette(0.3f);
    }

    void sceneFestival(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(10, 10, 40) }, { 0.6f, rgb(40, 20, 70) }, { 1.f, rgb(120, 40, 70) } });
        stars(g, 90, 91, 0.6f, rgb(255, 220, 200), 0.6f);
        // fireworks
        Rng r(92);
        RGB fw[] = { rgb(255, 120, 170), rgb(255, 210, 110), rgb(140, 200, 255), rgb(200, 140, 255) };
        for (int f = 0; f < 5; ++f) {
            float x = r.range(150.f, 1130.f), y = r.range(90.f, 280.f), rad = r.range(70.f, 130.f);
            RGB col = fw[f % 4];
            g.c.glow(g.X(x), g.Y(y), g.Y(rad * 1.3f), col, 0.18f);
            int rays = 36;
            for (int i = 0; i < rays; ++i) {
                float a = 2.f * PI * i / rays + r.range(-0.03f, 0.03f);
                float l = rad * r.range(0.8f, 1.f);
                for (int s = 0; s < 8; ++s) {
                    float t = 0.2f + 0.8f * s / 8.f;
                    g.c.disc(g.X(x + std::cos(a) * l * t), g.Y(y + std::sin(a) * l * t + t * t * 14.f), g.Y(1.3f * (1.2f - t)), col, 0.85f * t, 1.f);
                }
            }
        }
        skyline(g, 560.f, 30.f, 80.f, 93, rgb(26, 12, 32), rgb(255, 190, 120), 0.4f, 60.f, 120.f);
        // the lantern rows of the stalls
        for (int row = 0; row < 2; ++row) {
            float y0 = 520.f + row * 70.f;
            for (float x = -20.f; x < 1300.f; x += 48.f + row * 10.f) {
                float sag = 18.f * std::sin((std::fmod(x, 300.f) / 300.f) * PI);
                lantern(g, x, y0 + sag, 10.f + row * 3.f, row ? rgb(255, 90, 80) : rgb(255, 170, 80));
            }
        }
        g.c.rect(0.f, g.Y(660.f), g.W, g.H, rgb(20, 10, 22), 1.f);
        g.c.vignette(0.4f);
    }

    void sceneLoveLetter(Ctx& g) {
        g.c.diagonal({ { 0.f, rgb(255, 214, 226) }, { 0.6f, rgb(250, 180, 200) }, { 1.f, rgb(220, 140, 180) } }, 0.6f, 1.f);
        // a soft paper texture
        int w = g.c.w();
        forRows(g.c.h(), [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                for (int x = 0; x < w; ++x) {
                    float n = fbm(x / (6.f * g.k), y / (6.f * g.k), 3, 101);
                    g.c.put(x, y, rgb(255, 240, 245), 0.12f * n);
                }
            }
        });
        // floating hearts of different sizes, a few blurred (depth)
        Rng r(102);
        auto heart = [&](float x, float y, float s, RGB c, float a) {
            std::vector<std::pair<float, float>> pts;
            for (int i = 0; i < 80; ++i) {
                float t = 2.f * PI * i / 80.f;
                float hx = 16.f * std::pow(std::sin(t), 3.f);
                float hy = -(13.f * std::cos(t) - 5.f * std::cos(2.f * t) - 2.f * std::cos(3.f * t) - std::cos(4.f * t));
                pts.push_back({ g.X(x + hx * s / 16.f), g.Y(y + hy * s / 16.f) });
            }
            g.c.polygon(pts, c, a);
        };
        for (int i = 0; i < 14; ++i) heart(r.range(0.f, 1280.f), r.range(0.f, 720.f), r.range(40.f, 90.f), rgb(255, 150, 190), 0.35f);
        g.c.blur(static_cast<int>(8 * g.k) + 1);
        for (int i = 0; i < 22; ++i) heart(r.range(0.f, 1280.f), r.range(0.f, 720.f), r.range(10.f, 26.f), i % 3 ? rgb(255, 110, 160) : rgb(255, 250, 252), 0.8f);
        // a letter with a seal
        float lx = 860.f, ly = 420.f;
        g.c.polygon({ { g.X(lx - 150.f), g.Y(ly - 90.f) }, { g.X(lx + 150.f), g.Y(ly - 110.f) }, { g.X(lx + 160.f), g.Y(ly + 90.f) }, { g.X(lx - 140.f), g.Y(ly + 110.f) } },
            rgb(255, 248, 240), 0.95f);
        g.c.polygon({ { g.X(lx - 150.f), g.Y(ly - 90.f) }, { g.X(lx + 150.f), g.Y(ly - 110.f) }, { g.X(lx + 6.f), g.Y(ly + 10.f) } }, rgb(245, 225, 220), 0.95f);
        heart(lx + 6.f, ly + 6.f, 22.f, rgb(200, 40, 80), 1.f);
        g.c.vignette(0.2f);
    }

    void sceneRainyDay(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(40, 50, 70) }, { 0.6f, rgb(70, 80, 105) }, { 1.f, rgb(30, 36, 50) } });
        skyline(g, 560.f, 120.f, 330.f, 111, rgb(50, 58, 80), rgb(255, 210, 150), 0.25f, 50.f, 120.f);
        g.c.blur(static_cast<int>(4 * g.k) + 1);
        // a window frame and drops on the glass
        Rng r(112);
        for (int i = 0; i < 18; ++i) {
            float x = r.range(0.f, 1280.f);
            g.c.glow(g.X(x), g.Y(r.range(420.f, 600.f)), g.Y(r.range(30.f, 70.f)), r.next() < 0.5f ? rgb(255, 190, 120) : rgb(140, 190, 255), 0.25f);
        }
        for (int i = 0; i < 160; ++i) {
            float x = r.range(0.f, 1280.f), y = r.range(0.f, 720.f), s = r.range(2.f, 6.f);
            g.c.disc(g.X(x), g.Y(y), g.Y(s), rgb(200, 215, 240), 0.22f, g.Y(1.f));
            g.c.disc(g.X(x - s * 0.3f), g.Y(y - s * 0.3f), g.Y(s * 0.3f), rgb(255, 255, 255), 0.5f, 1.f);
            if (r.next() < 0.2f) g.c.capsule(g.X(x), g.Y(y), g.X(x + r.range(-3.f, 3.f)), g.Y(y + r.range(20.f, 60.f)), g.Y(s * 0.35f), rgb(200, 215, 240), 0.2f);
        }
        g.c.rect(0.f, g.Y(690.f), g.W, g.H, rgb(24, 26, 36), 1.f);
        g.c.rect(g.X(636.f), 0.f, g.X(644.f), g.H, rgb(24, 26, 36), 1.f);
        g.c.vignette(0.45f);
    }

    void sceneMinimal(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(22, 22, 26) }, { 1.f, rgb(10, 10, 12) } });
        g.c.glow(g.X(1000.f), g.Y(120.f), g.Y(700.f), rgb(120, 120, 140), 0.08f, 1.4f);
        // a fine dot grid
        for (float y = 20.f; y < 720.f; y += 32.f)
            for (float x = 20.f; x < 1280.f; x += 32.f) g.c.disc(g.X(x), g.Y(y), g.Y(0.9f), rgb(255, 255, 255), 0.06f, 1.f);
        g.c.grain(0.03f, 121);
    }

    void sceneMidnight(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(2, 6, 22) }, { 0.7f, rgb(10, 22, 56) }, { 1.f, rgb(16, 34, 80) } });
        stars(g, 260, 131, 0.9f, rgb(170, 200, 255));
        moon(g, 1060.f, 130.f, 40.f, rgb(230, 236, 255), rgb(90, 130, 255), 5);
        cloudBand(g, 420.f, 720.f, rgb(40, 60, 120), 0.6f, 320.f, 132, 0.48f);
        mountains(g, 650.f, 80.f, 240.f, 133, rgb(6, 10, 26), rgb(120, 150, 255), 0.2f);
        g.c.vignette(0.5f);
    }

    void sceneAurora(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(2, 8, 20) }, { 0.7f, rgb(8, 30, 48) }, { 1.f, rgb(10, 24, 36) } });
        stars(g, 200, 141, 0.8f, rgb(200, 255, 240));
        aurora(g, 380.f, 60.f, 300.f, rgb(60, 255, 160), rgb(150, 80, 255), 0.45f, 142);
        aurora(g, 300.f, 40.f, 200.f, rgb(80, 220, 255), rgb(255, 90, 200), 0.25f, 143);
        mountains(g, 590.f, 130.f, 260.f, 144, rgb(8, 18, 30), rgb(150, 255, 220), 0.35f);
        water(g, 640.f, rgb(6, 14, 24), 1.f, rgb(90, 255, 190), 640.f);
        g.c.vignette(0.4f);
    }

    void sceneCyber(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(10, 0, 30) }, { 0.5f, rgb(60, 0, 80) }, { 0.62f, rgb(255, 60, 150) }, { 0.63f, rgb(20, 0, 40) }, { 1.f, rgb(6, 0, 20) } });
        stars(g, 80, 151, 0.45f, rgb(120, 240, 255), 0.7f);
        stripedSun(g, 640.f, 330.f, 150.f, rgb(255, 230, 90), rgb(255, 40, 160));
        mountains(g, 450.f, 90.f, 150.f, 152, rgb(30, 0, 60), rgb(0, 240, 255), 0.6f, 0.8f);
        g.c.rect(0.f, g.Y(452.f), g.W, g.H, rgb(14, 0, 34), 1.f);
        gridFloor(g, 452.f, rgb(0, 230, 255), 0.55f);
        g.c.glow(g.X(640.f), g.Y(452.f), g.Y(800.f), rgb(255, 40, 180), 0.12f, 1.4f);
        g.c.vignette(0.4f);
    }

    void sceneNeon(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(6, 4, 16) }, { 1.f, rgb(14, 6, 26) } });
        // neon tubes: arcs and lines glowing
        auto tube = [&](std::vector<std::pair<float, float>> const& pts, RGB c) {
            for (size_t i = 0; i + 1 < pts.size(); ++i) {
                g.c.capsule(g.X(pts[i].first), g.Y(pts[i].second), g.X(pts[i + 1].first), g.Y(pts[i + 1].second), g.Y(14.f), c, 0.12f, g.Y(18.f), true);
            }
            for (size_t i = 0; i + 1 < pts.size(); ++i) {
                g.c.capsule(g.X(pts[i].first), g.Y(pts[i].second), g.X(pts[i + 1].first), g.Y(pts[i + 1].second), g.Y(2.2f), mix(c, rgb(255, 255, 255), 0.6f), 1.f, g.Y(1.f));
            }
        };
        auto arc = [&](float cx, float cy, float r, float a0, float a1) {
            std::vector<std::pair<float, float>> p;
            for (int i = 0; i <= 40; ++i) {
                float a = a0 + (a1 - a0) * i / 40.f;
                p.push_back({ cx + std::cos(a) * r, cy + std::sin(a) * r });
            }
            return p;
        };
        tube(arc(300.f, 360.f, 180.f, -0.4f, 4.2f), rgb(255, 40, 190));
        tube(arc(980.f, 300.f, 140.f, 1.f, 6.f), rgb(40, 220, 255));
        tube({ { 560.f, 120.f }, { 760.f, 120.f }, { 700.f, 220.f }, { 900.f, 220.f } }, rgb(180, 90, 255));
        tube({ { 120.f, 640.f }, { 1160.f, 640.f } }, rgb(255, 120, 60));
        tube(arc(700.f, 520.f, 70.f, 0.f, 6.3f), rgb(120, 255, 160));
        // reflections on a wet floor
        g.c.vignette(0.35f);
        g.c.grain(0.03f, 161);
    }

    void sceneSakura(Ctx& g) {
        g.c.diagonal({ { 0.f, rgb(60, 14, 40) }, { 0.5f, rgb(120, 40, 80) }, { 1.f, rgb(30, 8, 26) } }, 0.3f, 1.f);
        g.c.glow(g.X(900.f), g.Y(260.f), g.Y(520.f), rgb(255, 160, 210), 0.3f);
        moon(g, 900.f, 240.f, 70.f, rgb(255, 236, 244), rgb(255, 150, 200), 6);
        sakuraBranch(g, 1280.f, 40.f, 980.f, 110.f, 12.f, 171, rgb(30, 8, 20), rgb(255, 170, 210), rgb(255, 230, 245));
        sakuraBranch(g, 0.f, 560.f, 260.f, 420.f, 16.f, 172, rgb(30, 8, 20), rgb(255, 150, 200), rgb(255, 220, 240));
        Rng r(173);
        for (int i = 0; i < 60; ++i) g.c.disc(g.X(r.range(0.f, 1280.f)), g.Y(r.range(0.f, 720.f)), g.Y(r.range(1.5f, 4.f)), rgb(255, 200, 228), r.range(0.3f, 0.8f), 1.2f);
        g.c.vignette(0.45f);
    }

    void sceneGlass(Ctx& g) {
        g.c.diagonal({ { 0.f, rgb(30, 40, 80) }, { 0.5f, rgb(70, 40, 110) }, { 1.f, rgb(20, 70, 100) } }, 1.f, 0.7f);
        Rng r(181);
        RGB cols[] = { rgb(120, 200, 255), rgb(255, 140, 220), rgb(160, 120, 255), rgb(90, 255, 220) };
        for (int i = 0; i < 9; ++i) glassBlob(g, r.range(0.f, 1280.f), r.range(0.f, 720.f), r.range(90.f, 220.f), cols[i % 4], 0.45f);
        g.c.blur(static_cast<int>(30 * g.k) + 1);
        // frosted panes
        for (int i = 0; i < 4; ++i) {
            float x = 140.f + i * 280.f, y = 160.f + (i % 2) * 120.f;
            g.c.rect(g.X(x), g.Y(y), g.X(x + 200.f), g.Y(y + 260.f), rgb(255, 255, 255), 0.06f);
            g.c.rect(g.X(x), g.Y(y), g.X(x + 200.f), g.Y(y + 1.5f), rgb(255, 255, 255), 0.35f);
        }
        g.c.grain(0.035f, 182);
    }

    void sceneSpace(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(2, 2, 10) }, { 1.f, rgb(6, 4, 18) } });
        // nebula clouds
        int w = g.c.w();
        forRows(g.c.h(), [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                for (int x = 0; x < w; ++x) {
                    float u = x / g.k, v = y / g.k;
                    float n = fbm(u * 0.004f, v * 0.004f, 6, 191);
                    float m = fbm(u * 0.006f + 3.f, v * 0.006f, 5, 192);
                    float a = smooth(0.42f, 0.8f, n);
                    g.c.add(x, y, mix(rgb(120, 40, 200), rgb(255, 80, 140), m), a * 0.5f);
                    float b = smooth(0.5f, 0.85f, m);
                    g.c.add(x, y, rgb(40, 140, 255), b * 0.3f);
                }
            }
        });
        stars(g, 420, 193, 1.f, rgb(200, 220, 255), 1.1f);
        // a ringed planet
        float px = 300.f, py = 520.f, pr = 120.f;
        g.c.glow(g.X(px), g.Y(py), g.Y(pr * 1.8f), rgb(255, 140, 120), 0.25f);
        g.c.disc(g.X(px), g.Y(py), g.Y(pr), rgb(200, 110, 120), 1.f, 1.5f);
        g.c.disc(g.X(px + pr * 0.35f), g.Y(py + pr * 0.35f), g.Y(pr * 0.95f), rgb(60, 20, 50), 0.6f, g.Y(pr * 0.6f));
        for (int i = 0; i < 3; ++i) {
            std::vector<std::pair<float, float>> ring;
            for (int s = 0; s <= 80; ++s) {
                float a = 2.f * PI * s / 80.f;
                ring.push_back({ px + std::cos(a) * pr * (1.6f + i * 0.12f), py + std::sin(a) * pr * (0.32f + i * 0.03f) });
            }
            for (size_t s = 0; s + 1 < ring.size(); ++s) {
                bool behind = ring[s].second < py && std::abs(ring[s].first - px) < pr;
                if (behind) continue;
                g.c.capsule(g.X(ring[s].first), g.Y(ring[s].second), g.X(ring[s + 1].first), g.Y(ring[s + 1].second), g.Y(2.f), rgb(255, 210, 190), 0.55f - i * 0.12f, g.Y(1.f));
            }
        }
        g.c.vignette(0.4f);
    }

    void sceneDream(Ctx& g) {
        g.c.diagonal({ { 0.f, rgb(140, 120, 230) }, { 0.45f, rgb(240, 160, 220) }, { 1.f, rgb(255, 210, 190) } }, 1.f, 1.f);
        cloudBand(g, 260.f, 720.f, rgb(255, 240, 255), 0.85f, 240.f, 201, 0.44f);
        // floating islands of cloud and soft spheres
        Rng r(202);
        for (int i = 0; i < 8; ++i) glassBlob(g, r.range(0.f, 1280.f), r.range(0.f, 500.f), r.range(20.f, 60.f), rgb(255, 255, 255), 0.35f);
        stars(g, 80, 203, 0.6f, rgb(255, 255, 255), 0.6f);
        // a crescent
        g.c.disc(g.X(1040.f), g.Y(150.f), g.Y(60.f), rgb(255, 250, 230), 1.f, 1.5f);
        g.c.disc(g.X(1066.f), g.Y(136.f), g.Y(54.f), rgb(200, 150, 230), 1.f, 1.5f);
        g.c.glow(g.X(1040.f), g.Y(150.f), g.Y(240.f), rgb(255, 240, 220), 0.25f);
        g.c.vignette(0.2f);
    }

    void floralBase(Ctx& g, bool dawn) {
        if (dawn) g.c.diagonal({ { 0.f, rgb(255, 228, 236) }, { 0.55f, rgb(248, 196, 214) }, { 1.f, rgb(230, 170, 200) } }, 0.4f, 1.f);
        else g.c.diagonal({ { 0.f, rgb(70, 18, 44) }, { 0.5f, rgb(44, 10, 30) }, { 1.f, rgb(22, 4, 16) } }, 0.4f, 1.f);
        RGB rim = dawn ? rgb(255, 120, 170) : rgb(255, 170, 210);
        RGB fill = dawn ? rgb(255, 200, 220) : rgb(200, 80, 140);
        g.c.glow(g.X(200.f), g.Y(150.f), g.Y(520.f), rim, dawn ? 0.12f : 0.18f);
        g.c.glow(g.X(1100.f), g.Y(600.f), g.Y(560.f), rim, dawn ? 0.10f : 0.14f);
        Rng r(dawn ? 212 : 211);
        // big soft starfish, blurred far away
        for (int i = 0; i < 7; ++i) starfish(g.c, g.X(r.range(0.f, 1280.f)), g.Y(r.range(0.f, 720.f)), g.Y(r.range(60.f, 140.f)), r.range(0.f, 6.28f), rim, dawn ? 0.10f : 0.08f);
        g.c.blur(static_cast<int>(10 * g.k) + 1);
        // lotus flowers of several sizes, line art glowing
        for (int i = 0; i < 11; ++i) {
            float s = r.range(26.f, 70.f);
            lotus(g.c, g.X(r.range(0.f, 1280.f)), g.Y(r.range(0.f, 720.f)), g.Y(s), r.range(0.f, 6.28f), fill, rim, dawn ? 0.25f : 0.18f, dawn ? 0.55f : 0.7f);
        }
        for (int i = 0; i < 70; ++i) {
            float x = r.range(0.f, 1280.f), y = r.range(0.f, 720.f), s = r.range(2.f, 5.f), a = r.range(0.f, 6.28f);
            float ca = std::cos(a) * s, sa = std::sin(a) * s;
            g.c.polygon({ { g.X(x + ca), g.Y(y + sa) }, { g.X(x - sa), g.Y(y + ca) }, { g.X(x - ca), g.Y(y - sa) }, { g.X(x + sa), g.Y(y - ca) } }, rim, r.range(0.2f, 0.6f));
        }
        g.c.vignette(dawn ? 0.15f : 0.45f);
    }

    void scenePastel(Ctx& g) {
        g.c.diagonal({ { 0.f, rgb(200, 230, 255) }, { 0.35f, rgb(230, 210, 255) }, { 0.7f, rgb(255, 214, 230) }, { 1.f, rgb(255, 236, 210) } }, 1.f, 0.6f);
        Rng r(221);
        RGB cols[] = { rgb(255, 190, 220), rgb(190, 220, 255), rgb(210, 255, 220), rgb(255, 240, 190), rgb(220, 200, 255) };
        for (int i = 0; i < 12; ++i) glassBlob(g, r.range(-50.f, 1330.f), r.range(-50.f, 770.f), r.range(80.f, 200.f), cols[i % 5], 0.55f);
        g.c.blur(static_cast<int>(24 * g.k) + 1);
        for (int i = 0; i < 40; ++i) g.c.disc(g.X(r.range(0.f, 1280.f)), g.Y(r.range(0.f, 720.f)), g.Y(r.range(2.f, 5.f)), rgb(255, 255, 255), 0.6f, 1.2f);
        g.c.grain(0.02f, 222);
    }

    // SAKURA DREAM (v1.66.0, the menu's own scene): a violet night, a huge moon, a pagoda and a red gate in the mist, cherry branches
    // heavy with blossoms over the top corners
    void pagoda(Ctx& g, float x, float ground, float s, RGB c) {
        float y = ground;
        for (int level = 0; level < 4; ++level) {
            float w = (120.f - level * 20.f) * s, h = 34.f * s;
            g.c.rect(g.X(x - w * 0.32f), g.Y(y - h), g.X(x + w * 0.32f), g.Y(y), c, 1.f);
            // the curved roof
            std::vector<std::pair<float, float>> roof;
            for (int i = 0; i <= 20; ++i) {
                float t = i / 20.f;
                float rx = x - w * 0.62f + w * 1.24f * t;
                float lift = std::pow(std::abs(t - 0.5f) * 2.f, 3.f) * 10.f * s;
                roof.push_back({ g.X(rx), g.Y(y - h - lift) });
            }
            roof.push_back({ g.X(x + w * 0.3f), g.Y(y - h - 16.f * s) });
            roof.push_back({ g.X(x - w * 0.3f), g.Y(y - h - 16.f * s) });
            g.c.polygon(roof, c, 1.f);
            y -= h + 14.f * s;
        }
        g.c.rect(g.X(x - 2.f * s), g.Y(y - 40.f * s), g.X(x + 2.f * s), g.Y(y), c, 1.f);
    }

    void blossomCluster(Ctx& g, float x, float y, float spread, int count, Rng& r) {
        RGB a = rgb(255, 170, 226), b = rgb(255, 228, 246), d = rgb(214, 110, 210);
        g.c.glow(g.X(x), g.Y(y), g.Y(spread * 1.8f), rgb(255, 120, 220), 0.10f);
        for (int i = 0; i < count; ++i) {
            float bx = x + r.range(-spread, spread), by = y + r.range(-spread * 0.6f, spread * 0.6f);
            float s = r.range(2.5f, 6.5f);
            RGB col = mix(mix(a, b, r.next()), d, r.next() * 0.35f);
            // a five-petal flower: five small discs round a centre
            float rot = r.range(0.f, 6.28f);
            for (int p = 0; p < 5; ++p) {
                float ang = rot + 6.28f * p / 5.f;
                g.c.disc(g.X(bx + std::cos(ang) * s * 0.7f), g.Y(by + std::sin(ang) * s * 0.7f), g.Y(s * 0.62f), col, 0.92f, 1.2f);
            }
            g.c.disc(g.X(bx), g.Y(by), g.Y(s * 0.28f), rgb(255, 90, 170), 0.9f, 1.f);
        }
    }

    void sakuraLimb(Ctx& g, float x0, float y0, float x1, float y1, float thick, uint32_t seed, int depth, RGB bark) {
        Rng r(seed);
        float mx = (x0 + x1) * 0.5f + r.range(-25.f, 25.f), my = (y0 + y1) * 0.5f + r.range(-18.f, 18.f);
        g.c.capsule(g.X(x0), g.Y(y0), g.X(mx), g.Y(my), g.Y(thick), bark, 1.f);
        g.c.capsule(g.X(mx), g.Y(my), g.X(x1), g.Y(y1), g.Y(thick * 0.75f), bark, 1.f);
        if (depth < 3) {
            for (int i = 0; i < 2 + (depth == 0 ? 1 : 0); ++i) {
                float ang = std::atan2(y1 - my, x1 - mx) + r.range(-1.f, 1.f);
                float len = std::hypot(x1 - x0, y1 - y0) * r.range(0.4f, 0.65f);
                sakuraLimb(g, x1, y1, x1 + std::cos(ang) * len, y1 + std::sin(ang) * len, thick * 0.62f, seed * 13 + i + 3, depth + 1, bark);
            }
        }
        blossomCluster(g, x1, y1, 26.f + (3 - depth) * 8.f, 18 + (3 - depth) * 10, r);
    }

    // a full cherry tree: a trunk, limbs, and a crown of blossom clouds (soft big puffs, then small flowers on them)
    void cherryTree(Ctx& g, float x, float ground, float height, float lean, uint32_t seed, RGB bark) {
        Rng r(seed);
        float topX = x + lean * height * 0.4f, topY = ground - height * 0.55f;
        g.c.capsule(g.X(x), g.Y(ground), g.X(topX), g.Y(topY), g.Y(height * 0.045f), bark, 1.f);
        std::vector<std::pair<float, float>> tips;
        for (int i = 0; i < 6; ++i) {
            float ang = -1.57f + lean * 0.6f + r.range(-1.25f, 1.25f);
            float len = height * r.range(0.28f, 0.5f);
            float ex = topX + std::cos(ang) * len, ey = topY + std::sin(ang) * len * 0.8f;
            g.c.capsule(g.X(topX), g.Y(topY), g.X(ex), g.Y(ey), g.Y(height * 0.018f), bark, 1.f);
            tips.push_back({ ex, ey });
            float bx = (topX + ex) * 0.5f, by = (topY + ey) * 0.5f;
            tips.push_back({ bx + r.range(-20.f, 20.f), by + r.range(-14.f, 6.f) });
        }
        // the crown: puffs in three tones, darker underneath
        RGB deep = rgb(186, 96, 190), mid = rgb(236, 150, 226), light = rgb(255, 214, 244);
        for (auto const& [tx, ty] : tips) {
            for (int k = 0; k < 7; ++k) {
                float px = tx + r.range(-46.f, 46.f), py = ty + r.range(-30.f, 26.f);
                float s = r.range(18.f, 40.f) * height / 420.f;
                g.c.disc(g.X(px), g.Y(py + s * 0.25f), g.Y(s), deep, 0.9f, g.Y(s * 0.35f));
                g.c.disc(g.X(px - s * 0.15f), g.Y(py - s * 0.1f), g.Y(s * 0.8f), mid, 0.9f, g.Y(s * 0.3f));
                g.c.disc(g.X(px - s * 0.3f), g.Y(py - s * 0.35f), g.Y(s * 0.45f), light, 0.75f, g.Y(s * 0.25f));
            }
            blossomCluster(g, tx, ty, 50.f * height / 420.f, 26, r);
            g.c.glow(g.X(tx), g.Y(ty), g.Y(90.f * height / 420.f), rgb(255, 160, 240), 0.10f);
        }
    }

    void sceneSakuraDream(Ctx& g) {
        constexpr float WATER = 540.f;
        g.c.vertical({ { 0.f, rgb(36, 22, 86) }, { 0.35f, rgb(84, 50, 150) }, { 0.62f, rgb(200, 120, 210) }, { 0.75f, rgb(150, 90, 190) }, { 1.f, rgb(60, 40, 110) } });
        stars(g, 200, 251, 0.55f, rgb(255, 230, 255), 0.9f);
        moon(g, 660.f, 170.f, 105.f, rgb(250, 246, 255), rgb(210, 170, 255), 7);
        cloudBand(g, 60.f, 260.f, rgb(170, 130, 230), 0.35f, 260.f, 252, 0.55f);
        cloudBand(g, 330.f, 470.f, rgb(255, 180, 240), 0.30f, 220.f, 259, 0.5f);
        // mountains, a far tree line, pagodas and a temple hall
        mountains(g, 470.f, 70.f, 260.f, 253, rgb(110, 80, 160), rgb(220, 190, 255), 0.2f, 0.25f);
        pagoda(g, 840.f, 512.f, 0.62f, rgb(70, 36, 90));
        pagoda(g, 1060.f, 520.f, 0.95f, rgb(96, 40, 80));
        {
            // the temple hall (left of the middle)
            float hx = 640.f, gy = 520.f;
            g.c.rect(g.X(hx - 80.f), g.Y(gy - 40.f), g.X(hx + 80.f), g.Y(gy), rgb(110, 46, 80), 1.f);
            for (int i = 0; i < 6; ++i) g.c.rect(g.X(hx - 70.f + i * 28.f), g.Y(gy - 34.f), g.X(hx - 62.f + i * 28.f), g.Y(gy - 4.f), rgb(255, 190, 150), 0.35f);
            std::vector<std::pair<float, float>> roof;
            for (int i = 0; i <= 24; ++i) {
                float t = i / 24.f;
                roof.push_back({ g.X(hx - 120.f + 240.f * t), g.Y(gy - 40.f - std::pow(std::abs(t - 0.5f) * 2.f, 3.f) * 12.f) });
            }
            roof.push_back({ g.X(hx + 70.f), g.Y(gy - 80.f) });
            roof.push_back({ g.X(hx - 70.f), g.Y(gy - 80.f) });
            g.c.polygon(roof, rgb(70, 36, 90), 1.f);
        }
        Rng distant(260);
        for (int i = 0; i < 70; ++i) {
            float x = distant.range(380.f, 1280.f), y = distant.range(505.f, 535.f), s = distant.range(12.f, 26.f);
            g.c.disc(g.X(x), g.Y(y), g.Y(s), mix(rgb(220, 140, 220), rgb(255, 200, 240), distant.next()), 0.95f, g.Y(s * 0.4f));
        }
        g.c.rect(0.f, g.Y(532.f), g.W, g.Y(WATER + 2.f), rgb(60, 40, 90), 1.f);
        // the great cherry trees on both sides
        RGB bark = rgb(46, 22, 52);
        cherryTree(g, 120.f, 640.f, 620.f, 0.35f, 261, bark);
        cherryTree(g, 330.f, 600.f, 380.f, 0.15f, 262, bark);
        cherryTree(g, 1180.f, 630.f, 540.f, -0.3f, 263, bark);
        // THE LAKE: everything above the water line mirrored, rippled, darker and bluer
        int wy = static_cast<int>(g.Y(WATER));
        int H = g.c.h(), Wd = g.c.w();
        std::vector<float> above(static_cast<size_t>(Wd) * wy * 4);
        for (int y = 0; y < wy; ++y) std::memcpy(&above[static_cast<size_t>(y) * Wd * 4], g.c.at(0, y), static_cast<size_t>(Wd) * 4 * sizeof(float));
        for (int y = wy; y < H; ++y) {
            int depth = y - wy;
            int src = wy - 1 - depth;
            if (src < 0) src = 0;
            float fade = static_cast<float>(depth) / std::max(1, H - wy);
            for (int x = 0; x < Wd; ++x) {
                int sx = std::clamp(x + static_cast<int>(std::sin(y * 0.35f / g.k + x * 0.01f) * 2.5f * g.k * (0.4f + fade)), 0, Wd - 1);
                float const* s = &above[(static_cast<size_t>(src) * Wd + sx) * 4];
                float* d = g.c.at(x, y);
                float k = 0.62f - 0.22f * fade;
                d[0] = s[0] * k * 0.85f + 0.03f;
                d[1] = s[1] * k * 0.85f + 0.03f;
                d[2] = s[2] * k + 0.08f;
                d[3] = 1.f;
            }
        }
        // the moon's path on the water and floating petals
        water(g, WATER, rgb(40, 30, 90), 0.0f, rgb(255, 230, 255), 660.f);
        Rng r(258);
        for (int i = 0; i < 160; ++i) {
            float x = r.range(0.f, 1280.f), y = r.range(WATER + 4.f, 720.f), s = r.range(1.5f, 3.5f);
            g.c.disc(g.X(x), g.Y(y), g.Y(s), rgb(255, 190, 236), r.range(0.4f, 0.9f), 1.2f);
        }
        // the near banks
        g.c.polygon({ { 0.f, g.Y(600.f) }, { g.X(260.f), g.Y(660.f) }, { g.X(420.f), g.Y(720.f) }, { 0.f, g.H } }, rgb(30, 24, 50), 1.f);
        g.c.polygon({ { g.W, g.Y(610.f) }, { g.X(1080.f), g.Y(650.f) }, { g.X(980.f), g.H }, { g.W, g.H } }, rgb(30, 24, 50), 1.f);
        for (int i = 0; i < 90; ++i) {
            float x = r.next() < 0.5f ? r.range(0.f, 300.f) : r.range(1000.f, 1280.f), y = r.range(640.f, 720.f);
            g.c.disc(g.X(x), g.Y(y), g.Y(r.range(1.5f, 3.f)), rgb(255, 190, 236), 0.8f, 1.f);
        }
        g.c.vignette(0.3f);
    }
    void sceneMono(Ctx& g) {
        g.c.vertical({ { 0.f, rgb(30, 30, 30) }, { 1.f, rgb(8, 8, 8) } });
        // fine diagonal lines and a large circle outline, like a print
        for (int i = -40; i < 80; ++i) {
            float x = i * 28.f;
            g.c.capsule(g.X(x), 0.f, g.X(x + 720.f), g.H, g.Y(0.4f), rgb(255, 255, 255), 0.035f);
        }
        g.c.ring(g.X(900.f), g.Y(340.f), g.Y(240.f), g.Y(1.2f), rgb(255, 255, 255), 0.3f);
        g.c.ring(g.X(900.f), g.Y(340.f), g.Y(200.f), g.Y(0.6f), rgb(255, 255, 255), 0.18f);
        g.c.disc(g.X(900.f), g.Y(340.f), g.Y(120.f), rgb(240, 240, 240), 0.08f, g.Y(30.f));
        g.c.rect(g.X(120.f), g.Y(520.f), g.X(560.f), g.Y(521.5f), rgb(255, 255, 255), 0.4f);
        g.c.grain(0.05f, 231);
        g.c.vignette(0.5f);
    }
}

void paintScene(Canvas& c, int scene) {
    Ctx g { c, c.w() / 1280.f, static_cast<float>(c.w()), static_cast<float>(c.h()) };
    switch (scene) {
        case SC_NEON_TOKYO: sceneNeonTokyo(g); break;
        case SC_SKY_CASTLE: sceneSkyCastle(g); break;
        case SC_MOON_SHRINE: sceneMoonShrine(g); break;
        case SC_STARFALL: sceneStarfall(g); break;
        case SC_SPIRIT_FOREST: sceneSpiritForest(g); break;
        case SC_SAKURA_PROMISE: sceneSakuraPromise(g); break;
        case SC_FIRST_SNOW: sceneFirstSnow(g); break;
        case SC_FESTIVAL: sceneFestival(g); break;
        case SC_LOVE_LETTER: sceneLoveLetter(g); break;
        case SC_RAINY_DAY: sceneRainyDay(g); break;
        case SC_MINIMAL: sceneMinimal(g); break;
        case SC_MIDNIGHT: sceneMidnight(g); break;
        case SC_AURORA: sceneAurora(g); break;
        case SC_CYBER: sceneCyber(g); break;
        case SC_NEON: sceneNeon(g); break;
        case SC_SAKURA: sceneSakura(g); break;
        case SC_GLASS: sceneGlass(g); break;
        case SC_SPACE: sceneSpace(g); break;
        case SC_DREAM: sceneDream(g); break;
        case SC_FLORAL: floralBase(g, false); break;
        case SC_FLORAL_DAWN: floralBase(g, true); break;
        case SC_PASTEL: scenePastel(g); break;
        case SC_MONO: sceneMono(g); break;
        case SC_SAKURA_DREAM: sceneSakuraDream(g); break;
        default: sceneSynca(g); break;
    }
}

// ---------------------------------------------------------------- sprites (white or coloured; the game tints them per theme)

void spriteSize(int sprite, int& w, int& h) {
    switch (sprite) {
        case SPR_RAIN: w = 8; h = 64; break;
        case SPR_SHOOT: w = 160; h = 16; break;
        case SPR_LOTUS: w = h = 128; break;
        case SPR_STARFISH: w = h = 128; break;
        case SPR_ORB: case SPR_BLOB: w = h = 128; break;
        case SPR_FIREWORK: w = h = 128; break;
        case SPR_RIBBON: w = 128; h = 24; break;
        case SPR_GRIDLINE: w = 256; h = 8; break;
        case SPR_BIRD: w = 48; h = 24; break;
        default: w = h = 48; break;
    }
}

void paintSprite(Canvas& c, int sprite) {
    float W = static_cast<float>(c.w()), H = static_cast<float>(c.h()), cx = W / 2.f, cy = H / 2.f;
    RGB white = rgb(255, 255, 255);
    switch (sprite) {
        case SPR_PETAL: {
            // a sakura petal: broad and notched at the top, narrow at the base, a pink blush at the base
            std::vector<std::pair<float, float>> pts;
            float R = 20.f;
            for (int i = 0; i < 120; ++i) {
                float t = 2.f * PI * i / 120.f;
                float wrapped = t > PI ? t - 2.f * PI : t;
                float width = 0.55f + 0.45f * (1.f + std::cos(t)) * 0.5f;
                float x = 0.62f * R * std::sin(t) * width;
                float y = -R * std::cos(t) + R * 0.28f * std::exp(-(wrapped * wrapped) / 0.04f);
                pts.push_back({ cx + x, cy + y });
            }
            c.polygon(pts, white, 1.f);
            c.glow(cx, cy + R * 0.8f, R * 0.9f, rgb(255, 120, 170), 0.25f);
            break;
        }
        case SPR_SNOW:
            c.glow(cx, cy, 22.f, white, 0.5f, 2.2f);
            c.disc(cx, cy, 6.f, white, 1.f, 3.f);
            break;
        case SPR_RAIN:
            c.capsule(cx, 4.f, cx, H - 4.f, 1.2f, white, 0.9f, 1.2f);
            break;
        case SPR_FIREFLY:
            c.glow(cx, cy, 23.f, white, 0.8f, 2.5f);
            c.disc(cx, cy, 2.5f, white, 1.f, 1.5f);
            break;
        case SPR_HEART: {
            std::vector<std::pair<float, float>> pts;
            for (int i = 0; i < 100; ++i) {
                float t = 2.f * PI * i / 100.f;
                float hx = 16.f * std::pow(std::sin(t), 3.f);
                float hy = -(13.f * std::cos(t) - 5.f * std::cos(2.f * t) - 2.f * std::cos(3.f * t) - std::cos(4.f * t));
                pts.push_back({ cx + hx * 1.2f, cy + hy * 1.2f + 2.f });
            }
            c.polygon(pts, white, 1.f);
            c.glow(cx - 6.f, cy - 6.f, 8.f, white, 0.5f);
            break;
        }
        case SPR_BUBBLE:
            c.disc(cx, cy, 20.f, white, 0.12f, 2.f);
            c.ring(cx, cy, 20.f, 1.6f, white, 0.8f);
            c.disc(cx - 7.f, cy - 8.f, 4.f, white, 0.8f, 3.f);
            break;
        case SPR_SQUARE:
            c.rect(cx - 10.f, cy - 10.f, cx + 10.f, cy + 10.f, white, 1.f);
            break;
        case SPR_SPARK:
            c.glow(cx, cy, 23.f, white, 0.4f, 2.f);
            c.capsule(cx - 20.f, cy, cx + 20.f, cy, 1.1f, white, 0.9f, 2.f, true);
            c.capsule(cx, cy - 20.f, cx, cy + 20.f, 1.1f, white, 0.9f, 2.f, true);
            c.disc(cx, cy, 2.5f, white, 1.f, 1.5f);
            break;
        case SPR_LOTUS:
            // white line art and a light fill: the game tints it (rim and fill share the tint, the fill is lighter)
            lotus(c, cx, cy, 54.f, 0.f, rgb(255, 210, 230), white, 0.28f, 0.95f);
            break;
        case SPR_STARFISH:
            starfish(c, cx, cy, 58.f, 0.f, white, 0.9f);
            c.blur(2);
            break;
        case SPR_SHOOT:
            for (int s = 0; s < 40; ++s) {
                float t0 = s / 40.f, t1 = (s + 1) / 40.f;
                c.capsule(W - 10.f - (W - 20.f) * t0, cy, W - 10.f - (W - 20.f) * t1, cy, 2.4f * (1.f - t0) + 0.3f, white, 0.9f * (1.f - t0), 1.5f, true);
            }
            c.glow(W - 10.f, cy, 8.f, white, 0.9f);
            break;
        case SPR_ORB:
            c.glow(cx, cy, 62.f, white, 0.9f, 2.2f);
            break;
        case SPR_PLANE: {
            // a little paper plane
            c.polygon({ { 6.f, cy }, { W - 4.f, cy - 12.f }, { 20.f, cy + 2.f } }, white, 1.f);
            c.polygon({ { 20.f, cy + 2.f }, { W - 4.f, cy - 12.f }, { 26.f, cy + 12.f } }, rgb(220, 220, 230), 1.f);
            break;
        }
        case SPR_FIREWORK:
            for (int i = 0; i < 28; ++i) {
                float a = 2.f * PI * i / 28.f;
                for (int s = 0; s < 6; ++s) {
                    float t = 0.25f + 0.75f * s / 6.f;
                    c.disc(cx + std::cos(a) * 58.f * t, cy + std::sin(a) * 58.f * t, 1.8f * (1.2f - t), white, 0.4f + 0.6f * t, 1.f);
                }
            }
            c.glow(cx, cy, 60.f, white, 0.2f);
            break;
        case SPR_DUST:
            c.glow(cx, cy, 16.f, white, 0.6f, 2.f);
            break;
        case SPR_BLOB:
            c.disc(cx, cy, 44.f, white, 0.9f, 30.f);
            break;
        case SPR_RIBBON:
            for (int x = 0; x < c.w(); ++x) {
                float t = x / W;
                float y = cy + std::sin(t * 2.f * PI) * 6.f;
                c.capsule(static_cast<float>(x), y, x + 1.f, cy + std::sin((t + 1.f / W) * 2.f * PI) * 6.f, 2.f, white, std::sin(t * PI), 2.f, true);
            }
            break;
        case SPR_GRIDLINE:
            c.capsule(4.f, cy, W - 4.f, cy, 1.f, white, 0.9f, 2.f, true);
            break;
        case SPR_BIRD: {
            // two curved wings (a far bird)
            for (int i = 0; i < 20; ++i) {
                float t0 = i / 20.f, t1 = (i + 1) / 20.f;
                auto wing = [&](float t, float side) { return std::pair<float, float> { cx + side * t * 20.f, cy - std::sin(t * PI) * 7.f + t * 4.f }; };
                auto a = wing(t0, 1.f), b = wing(t1, 1.f);
                c.capsule(a.first, a.second, b.first, b.second, 1.6f * (1.f - t0 * 0.6f), white, 1.f);
                a = wing(t0, -1.f);
                b = wing(t1, -1.f);
                c.capsule(a.first, a.second, b.first, b.second, 1.6f * (1.f - t0 * 0.6f), white, 1.f);
            }
            break;
        }
        default:
            c.disc(cx, cy, 10.f, white, 1.f, 2.f);
            break;
    }
}

}
