#pragma once

// THE THEMES' PICTURES (v1.64.0). Every theme's background is a scene painted pixel by pixel (original artwork made here, nothing downloaded),
// and every particle of a theme's moving layer (petals, snow, rain, fireflies, hearts, lotus flowers ...) is painted the same way. Plain C++
// (no cocos): the game paints them into textures (theme_view.cpp) and tools/themepreview.cpp paints the very same pictures into PNG files, so
// the look can be checked without the game.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

namespace synca::art {

    struct RGB {
        float r = 0.f, g = 0.f, b = 0.f;
    };

    inline RGB rgb(int r, int g, int b) {
        return { r / 255.f, g / 255.f, b / 255.f };
    }

    inline RGB mix(RGB a, RGB b, float t) {
        t = std::clamp(t, 0.f, 1.f);
        return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
    }

    inline RGB scale(RGB a, float k) {
        return { a.r * k, a.g * k, a.b * k };
    }

    inline float smooth(float e0, float e1, float x) {
        float t = std::clamp((x - e0) / (e1 - e0), 0.f, 1.f);
        return t * t * (3.f - 2.f * t);
    }

    // a small deterministic random (the same picture every time)
    struct Rng {
        uint32_t s;
        explicit Rng(uint32_t seed) : s(seed * 2654435761u + 0x9e3779b9u) {}
        float next() {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            return static_cast<float>(s >> 8) / 16777216.f;
        }
        float range(float a, float b) { return a + (b - a) * next(); }
    };

    // value noise and fractal noise (0..1)
    inline float hash2(int x, int y, uint32_t seed) {
        uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return static_cast<float>(h & 0xffffff) / 16777216.f;
    }

    inline float noise2(float x, float y, uint32_t seed) {
        int xi = static_cast<int>(std::floor(x)), yi = static_cast<int>(std::floor(y));
        float fx = x - xi, fy = y - yi;
        float u = fx * fx * (3.f - 2.f * fx), v = fy * fy * (3.f - 2.f * fy);
        float a = hash2(xi, yi, seed), b = hash2(xi + 1, yi, seed), c = hash2(xi, yi + 1, seed), d = hash2(xi + 1, yi + 1, seed);
        return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
    }

    inline float fbm(float x, float y, int octaves, uint32_t seed) {
        float sum = 0.f, amp = 0.5f, norm = 0.f;
        for (int i = 0; i < octaves; ++i) {
            sum += noise2(x, y, seed + static_cast<uint32_t>(i) * 101u) * amp;
            norm += amp;
            x = x * 2.03f + 17.1f;
            y = y * 2.03f + 9.3f;
            amp *= 0.5f;
        }
        return sum / norm;
    }

    // rows of a picture over the CPU's cores
    inline void forRows(int h, std::function<void(int, int)> const& fn) {
        int threads = h >= 96 ? std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 12) : 1;
        if (threads <= 1) {
            fn(0, h);
            return;
        }
        std::vector<std::thread> pool;
        int chunk = (h + threads - 1) / threads;
        for (int i = 1; i < threads; ++i) {
            int a = i * chunk, b = std::min(h, a + chunk);
            if (a < b) pool.emplace_back(fn, a, b);
        }
        fn(0, std::min(h, chunk));
        for (auto& t : pool) t.join();
    }

    // A PICTURE: premultiplied RGBA floats, row 0 at the top, x right, y down (pixels)
    class Canvas {
    public:
        Canvas(int w, int h) : m_w(std::max(1, w)), m_h(std::max(1, h)), m_px(static_cast<size_t>(m_w) * static_cast<size_t>(m_h) * 4, 0.f) {}

        int w() const { return m_w; }
        int h() const { return m_h; }
        float* at(int x, int y) { return &m_px[(static_cast<size_t>(y) * static_cast<size_t>(m_w) + static_cast<size_t>(x)) * 4]; }

        // c with coverage a, over the pixel
        void put(int x, int y, RGB c, float a) {
            if (x < 0 || y < 0 || x >= m_w || y >= m_h || a <= 0.f) return;
            a = std::min(a, 1.f);
            float* p = at(x, y);
            float k = 1.f - a;
            p[0] = c.r * a + p[0] * k;
            p[1] = c.g * a + p[1] * k;
            p[2] = c.b * a + p[2] * k;
            p[3] = a + p[3] * k;
        }

        // light added (a glow): never darkens
        void add(int x, int y, RGB c, float a) {
            if (x < 0 || y < 0 || x >= m_w || y >= m_h || a <= 0.f) return;
            float* p = at(x, y);
            p[0] += c.r * a;
            p[1] += c.g * a;
            p[2] += c.b * a;
            p[3] = std::min(1.f, p[3] + a * 0.5f);
        }

        // a gradient from the top (t = 0) to the bottom (t = 1) over the whole picture
        void vertical(std::vector<std::pair<float, RGB>> const& stops) {
            forRows(m_h, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    float t = (y + 0.5f) / m_h;
                    RGB c = stops.front().second;
                    for (size_t i = 1; i < stops.size(); ++i) {
                        if (t <= stops[i].first) {
                            float u = (t - stops[i - 1].first) / std::max(1e-4f, stops[i].first - stops[i - 1].first);
                            c = mix(stops[i - 1].second, stops[i].second, smooth(0.f, 1.f, u));
                            break;
                        }
                        c = stops[i].second;
                    }
                    for (int x = 0; x < m_w; ++x) {
                        float* p = at(x, y);
                        p[0] = c.r;
                        p[1] = c.g;
                        p[2] = c.b;
                        p[3] = 1.f;
                    }
                }
            });
        }

        // the same along a direction (dx, dy normalised over the picture)
        void diagonal(std::vector<std::pair<float, RGB>> const& stops, float dx, float dy) {
            float len = std::hypot(dx, dy);
            dx /= len;
            dy /= len;
            float lo = std::min({ 0.f, dx * m_w, dy * m_h, dx * m_w + dy * m_h }), hi = std::max({ 0.f, dx * m_w, dy * m_h, dx * m_w + dy * m_h });
            forRows(m_h, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    for (int x = 0; x < m_w; ++x) {
                        float t = ((x * dx + y * dy) - lo) / std::max(1.f, hi - lo);
                        RGB c = stops.front().second;
                        for (size_t i = 1; i < stops.size(); ++i) {
                            if (t <= stops[i].first) {
                                float u = (t - stops[i - 1].first) / std::max(1e-4f, stops[i].first - stops[i - 1].first);
                                c = mix(stops[i - 1].second, stops[i].second, smooth(0.f, 1.f, u));
                                break;
                            }
                            c = stops[i].second;
                        }
                        float* p = at(x, y);
                        p[0] = c.r;
                        p[1] = c.g;
                        p[2] = c.b;
                        p[3] = 1.f;
                    }
                }
            });
        }

        // a soft light: strength at the centre falling to 0 at `radius` (added light)
        void glow(float cx, float cy, float radius, RGB c, float strength, float power = 2.f) {
            int x0 = std::max(0, static_cast<int>(cx - radius)), x1 = std::min(m_w - 1, static_cast<int>(cx + radius));
            int y0 = std::max(0, static_cast<int>(cy - radius)), y1 = std::min(m_h - 1, static_cast<int>(cy + radius));
            if (x0 > x1 || y0 > y1) return;
            forRows(y1 - y0 + 1, [&](int a, int b) {
                for (int yy = a; yy < b; ++yy) {
                    int y = y0 + yy;
                    for (int x = x0; x <= x1; ++x) {
                        float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy) / radius;
                        if (d >= 1.f) continue;
                        add(x, y, c, strength * std::pow(1.f - d, power));
                    }
                }
            });
        }

        // a soft disc put over (not added): alpha a inside, fading over `soft` pixels
        void disc(float cx, float cy, float r, RGB c, float a, float soft = 1.f) {
            float pad = r + soft + 1.f;
            int x0 = std::max(0, static_cast<int>(cx - pad)), x1 = std::min(m_w - 1, static_cast<int>(cx + pad));
            int y0 = std::max(0, static_cast<int>(cy - pad)), y1 = std::min(m_h - 1, static_cast<int>(cy + pad));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
                    float cov = soft <= 1.f ? std::clamp(r + 0.5f - d, 0.f, 1.f) : 1.f - smooth(r - soft * 0.5f, r + soft * 0.5f, d);
                    if (cov > 0.f) put(x, y, c, a * cov);
                }
            }
        }

        void ring(float cx, float cy, float r, float width, RGB c, float a) {
            float pad = r + width + 2.f;
            int x0 = std::max(0, static_cast<int>(cx - pad)), x1 = std::min(m_w - 1, static_cast<int>(cx + pad));
            int y0 = std::max(0, static_cast<int>(cy - pad)), y1 = std::min(m_h - 1, static_cast<int>(cy + pad));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    float d = std::abs(std::hypot(x + 0.5f - cx, y + 0.5f - cy) - r);
                    float cov = std::clamp(width * 0.5f + 0.5f - d, 0.f, 1.f);
                    if (cov > 0.f) put(x, y, c, a * cov);
                }
            }
        }

        // a filled rectangle with smooth edges
        void rect(float x0, float y0, float x1, float y1, RGB c, float a) {
            int ax = std::max(0, static_cast<int>(std::floor(x0))), bx = std::min(m_w - 1, static_cast<int>(std::ceil(x1)));
            int ay = std::max(0, static_cast<int>(std::floor(y0))), by = std::min(m_h - 1, static_cast<int>(std::ceil(y1)));
            for (int y = ay; y <= by; ++y) {
                float cy = std::clamp(std::min(y + 1.f, y1) - std::max(static_cast<float>(y), y0), 0.f, 1.f);
                if (cy <= 0.f) continue;
                for (int x = ax; x <= bx; ++x) {
                    float cx = std::clamp(std::min(x + 1.f, x1) - std::max(static_cast<float>(x), x0), 0.f, 1.f);
                    if (cx > 0.f) put(x, y, c, a * cx * cy);
                }
            }
        }

        // a thick line with round ends (soft > 0: a soft edge that wide; glow lines use add = true)
        void capsule(float ax, float ay, float bx, float by, float radius, RGB c, float a, float soft = 0.f, bool additive = false) {
            float pad = radius + soft + 1.5f;
            int x0 = std::max(0, static_cast<int>(std::min(ax, bx) - pad)), x1 = std::min(m_w - 1, static_cast<int>(std::max(ax, bx) + pad));
            int y0 = std::max(0, static_cast<int>(std::min(ay, by) - pad)), y1 = std::min(m_h - 1, static_cast<int>(std::max(ay, by) + pad));
            float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    float px = x + 0.5f - ax, py = y + 0.5f - ay;
                    float t = len2 > 1e-6f ? std::clamp((px * dx + py * dy) / len2, 0.f, 1.f) : 0.f;
                    float d = std::hypot(px - dx * t, py - dy * t);
                    float cov = soft > 0.f ? 1.f - smooth(radius, radius + soft, d) : std::clamp(radius + 0.5f - d, 0.f, 1.f);
                    if (cov <= 0.f) continue;
                    if (additive) add(x, y, c, a * cov);
                    else put(x, y, c, a * cov);
                }
            }
        }

        // everything below the line top(x) (pixels), smooth along the edge (silhouettes: hills, skylines, forests)
        void below(std::function<float(float)> const& top, RGB c, float a) {
            forRows(m_h, [&](int y0, int y1) {
                for (int x = 0; x < m_w; ++x) {
                    float t = top(x + 0.5f);
                    for (int y = std::max(y0, static_cast<int>(std::floor(t)) - 1); y < y1; ++y) {
                        float cov = std::clamp(y + 1.f - t, 0.f, 1.f);
                        if (cov > 0.f) put(x, y, c, a * cov);
                    }
                }
            });
        }

        // a filled polygon (even-odd), 4 x 4 samples per pixel at the edges
        void polygon(std::vector<std::pair<float, float>> const& pts, RGB c, float a) {
            if (pts.size() < 3) return;
            float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
            for (auto const& p : pts) {
                minx = std::min(minx, p.first);
                maxx = std::max(maxx, p.first);
                miny = std::min(miny, p.second);
                maxy = std::max(maxy, p.second);
            }
            int x0 = std::max(0, static_cast<int>(minx) - 1), x1 = std::min(m_w - 1, static_cast<int>(maxx) + 1);
            int y0 = std::max(0, static_cast<int>(miny) - 1), y1 = std::min(m_h - 1, static_cast<int>(maxy) + 1);
            auto inside = [&](float x, float y) {
                bool in = false;
                for (size_t i = 0, j = pts.size() - 1; i < pts.size(); j = i++) {
                    float xi = pts[i].first, yi = pts[i].second, xj = pts[j].first, yj = pts[j].second;
                    if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) in = !in;
                }
                return in;
            };
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    int n = 0;
                    for (int sy = 0; sy < 4; ++sy) {
                        for (int sx = 0; sx < 4; ++sx) n += inside(x + (sx + 0.5f) / 4.f, y + (sy + 0.5f) / 4.f) ? 1 : 0;
                    }
                    if (n) put(x, y, c, a * n / 16.f);
                }
            }
        }

        // a box blur three times (close to a gaussian), `radius` pixels
        void blur(int radius) {
            if (radius <= 0) return;
            std::vector<float> tmp(m_px.size());
            for (int pass = 0; pass < 3; ++pass) {
                // rows
                forRows(m_h, [&](int y0, int y1) {
                    for (int y = y0; y < y1; ++y) {
                        for (int ch = 0; ch < 4; ++ch) {
                            float sum = 0.f;
                            int n = 2 * radius + 1;
                            for (int k = -radius; k <= radius; ++k) sum += at(std::clamp(k, 0, m_w - 1), y)[ch];
                            for (int x = 0; x < m_w; ++x) {
                                tmp[(static_cast<size_t>(y) * m_w + x) * 4 + ch] = sum / n;
                                sum += at(std::clamp(x + radius + 1, 0, m_w - 1), y)[ch] - at(std::clamp(x - radius, 0, m_w - 1), y)[ch];
                            }
                        }
                    }
                });
                // columns
                forRows(m_w, [&](int x0, int x1) {
                    for (int x = x0; x < x1; ++x) {
                        for (int ch = 0; ch < 4; ++ch) {
                            float sum = 0.f;
                            int n = 2 * radius + 1;
                            auto src = [&](int y) { return tmp[(static_cast<size_t>(std::clamp(y, 0, m_h - 1)) * m_w + x) * 4 + ch]; };
                            for (int k = -radius; k <= radius; ++k) sum += src(k);
                            for (int y = 0; y < m_h; ++y) {
                                at(x, y)[ch] = sum / n;
                                sum += src(y + radius + 1) - src(y - radius);
                            }
                        }
                    }
                });
            }
        }

        // a fine grain over everything (film), amount 0..1
        void grain(float amount, uint32_t seed) {
            forRows(m_h, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    for (int x = 0; x < m_w; ++x) {
                        float n = (hash2(x, y, seed) - 0.5f) * amount;
                        float* p = at(x, y);
                        p[0] = std::max(0.f, p[0] + n * p[3]);
                        p[1] = std::max(0.f, p[1] + n * p[3]);
                        p[2] = std::max(0.f, p[2] + n * p[3]);
                    }
                }
            });
        }

        // darker towards the edges
        void vignette(float strength) {
            forRows(m_h, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    for (int x = 0; x < m_w; ++x) {
                        float u = (x + 0.5f) / m_w - 0.5f, v = (y + 0.5f) / m_h - 0.5f;
                        float d = std::sqrt(u * u * 1.4f + v * v * 2.f);
                        float k = 1.f - strength * smooth(0.25f, 0.85f, d);
                        float* p = at(x, y);
                        p[0] *= k;
                        p[1] *= k;
                        p[2] *= k;
                    }
                }
            });
        }

        // straight-alpha RGBA8, row 0 at the top (what a texture takes)
        std::vector<uint8_t> rgba8() const {
            std::vector<uint8_t> out(m_px.size());
            for (size_t i = 0; i < m_px.size(); i += 4) {
                float a = std::clamp(m_px[i + 3], 0.f, 1.f);
                float inv = a > 1e-4f ? 1.f / a : 0.f;
                out[i] = static_cast<uint8_t>(std::clamp(m_px[i] * inv, 0.f, 1.f) * 255.f + 0.5f);
                out[i + 1] = static_cast<uint8_t>(std::clamp(m_px[i + 1] * inv, 0.f, 1.f) * 255.f + 0.5f);
                out[i + 2] = static_cast<uint8_t>(std::clamp(m_px[i + 2] * inv, 0.f, 1.f) * 255.f + 0.5f);
                out[i + 3] = static_cast<uint8_t>(a * 255.f + 0.5f);
            }
            return out;
        }

    private:
        int m_w, m_h;
        std::vector<float> m_px;
    };

    // ---------------------------------------------------------------- the scenes

    enum Scene {
        SC_SYNCA, SC_NEON_TOKYO, SC_SKY_CASTLE, SC_MOON_SHRINE, SC_STARFALL, SC_SPIRIT_FOREST, SC_SAKURA_PROMISE, SC_FIRST_SNOW, SC_FESTIVAL,
        SC_LOVE_LETTER, SC_RAINY_DAY, SC_MINIMAL, SC_MIDNIGHT, SC_AURORA, SC_CYBER, SC_NEON, SC_SAKURA, SC_GLASS, SC_SPACE, SC_DREAM, SC_FLORAL,
        SC_FLORAL_DAWN, SC_PASTEL, SC_MONO, SC_SAKURA_DREAM, SC_COUNT
    };

    void paintScene(Canvas& c, int scene);

    // ---------------------------------------------------------------- the moving layer's pictures

    enum Sprite {
        SPR_PETAL, SPR_SNOW, SPR_RAIN, SPR_FIREFLY, SPR_HEART, SPR_BUBBLE, SPR_SQUARE, SPR_SPARK, SPR_LOTUS, SPR_STARFISH, SPR_SHOOT,
        SPR_ORB, SPR_PLANE, SPR_FIREWORK, SPR_DUST, SPR_BLOB, SPR_RIBBON, SPR_GRIDLINE, SPR_BIRD, SPR_COUNT
    };

    // the size (pixels) a sprite is painted at
    void spriteSize(int sprite, int& w, int& h);
    void paintSprite(Canvas& c, int sprite);
}
