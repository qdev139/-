#pragma once

// THE PATH EDITOR'S CANVAS (v1.63.0). Everything the editor draws (the path, your recording, the clicks, the playhead, the windows, the
// death, the timeline) is painted pixel by pixel into one picture and shown as one sprite, like the menus' painted panels: smooth edges,
// and a line's own overlaps never add up (the old draw nodes blended every piece of a line on the one before it, so every joint and every
// crossing was brighter: the "beads" along the path). Each stroke is a coverage mask first (the strongest coverage per pixel wins), then put
// over the picture once with its colour. Plain C++ (no cocos), so it can be checked without the game.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace synca::edcanvas {

    struct Vec2 {
        float x = 0.f, y = 0.f;
    };

    struct Color {
        float r = 1.f, g = 1.f, b = 1.f, a = 1.f;   // straight colour, 0..1
    };

    inline Color rgb(int r, int g, int b, float a = 1.f) {
        return { r / 255.f, g / 255.f, b / 255.f, a };
    }

    class Raster {
    public:
        int width() const { return m_w; }
        int height() const { return m_h; }

        void resize(int w, int h) {
            w = std::max(1, w);
            h = std::max(1, h);
            if (w == m_w && h == m_h) return;
            m_w = w;
            m_h = h;
            size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
            m_px.assign(n * 4, 0);
            m_cov.assign(n, 0.f);
            m_stamp.assign(n, 0u);
            m_touched.clear();
            m_strokeId = 0;
        }

        void clear() {
            std::memset(m_px.data(), 0, m_px.size());
        }

        // a filled rectangle (pixels, top-left origin)
        void fillRect(float x0, float y0, float x1, float y1, Color c) {
            begin();
            int ax = std::max(0, static_cast<int>(std::floor(std::min(x0, x1))));
            int bx = std::min(m_w - 1, static_cast<int>(std::ceil(std::max(x0, x1))));
            int ay = std::max(0, static_cast<int>(std::floor(std::min(y0, y1))));
            int by = std::min(m_h - 1, static_cast<int>(std::ceil(std::max(y0, y1))));
            float lx = std::min(x0, x1), hx = std::max(x0, x1), ly = std::min(y0, y1), hy = std::max(y0, y1);
            for (int y = ay; y <= by; ++y) {
                float cy = std::clamp(std::min(y + 1.f, hy) - std::max(static_cast<float>(y), ly), 0.f, 1.f);
                if (cy <= 0.f) continue;
                for (int x = ax; x <= bx; ++x) {
                    float cx = std::clamp(std::min(x + 1.f, hx) - std::max(static_cast<float>(x), lx), 0.f, 1.f);
                    if (cx > 0.f) cover(x, y, cx * cy);
                }
            }
            end(c);
        }

        // a rounded box outline / fill (pixels)
        void roundBox(float x0, float y0, float x1, float y1, float r, Color fill, float line, Color edge) {
            auto sd = [&](float px, float py) {
                float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
                float hx = (x1 - x0) * 0.5f - r, hy = (y1 - y0) * 0.5f - r;
                float qx = std::abs(px - cx) - hx, qy = std::abs(py - cy) - hy;
                return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
            };
            int ax = std::max(0, static_cast<int>(x0) - 2), bx = std::min(m_w - 1, static_cast<int>(x1) + 2);
            int ay = std::max(0, static_cast<int>(y0) - 2), by = std::min(m_h - 1, static_cast<int>(y1) + 2);
            if (fill.a > 0.f) {
                begin();
                for (int y = ay; y <= by; ++y) {
                    for (int x = ax; x <= bx; ++x) {
                        float c = std::clamp(0.5f - sd(x + 0.5f, y + 0.5f), 0.f, 1.f);
                        if (c > 0.f) cover(x, y, c);
                    }
                }
                end(fill);
            }
            if (line > 0.f && edge.a > 0.f) {
                begin();
                for (int y = ay; y <= by; ++y) {
                    for (int x = ax; x <= bx; ++x) {
                        float d = std::abs(sd(x + 0.5f, y + 0.5f) + line * 0.5f);
                        float c = std::clamp(line * 0.5f + 0.5f - d, 0.f, 1.f);
                        if (c > 0.f) cover(x, y, c);
                    }
                }
                end(edge);
            }
        }

        // a line through points (pixels) as ONE stroke: round joins and ends, `width` pixels wide; `soft` > 0 = a soft edge that wide
        void polyline(std::vector<Vec2> const& pts, float width, Color c, float soft = 0.f) {
            if (pts.empty()) return;
            begin();
            if (pts.size() == 1) segment(pts[0], pts[0], width * 0.5f, soft);
            for (size_t i = 1; i < pts.size(); ++i) segment(pts[i - 1], pts[i], width * 0.5f, soft);
            end(c);
        }

        // several separate pieces of one stroke (a dashed or broken line): still one coverage mask
        void segments(std::vector<std::pair<Vec2, Vec2>> const& list, float width, Color c, float soft = 0.f) {
            if (list.empty()) return;
            begin();
            for (auto const& s : list) segment(s.first, s.second, width * 0.5f, soft);
            end(c);
        }

        void disc(Vec2 at, float r, Color c, float soft = 0.f) {
            begin();
            round(at, r, soft);
            end(c);
        }

        void ring(Vec2 at, float r, float width, Color c) {
            begin();
            float hw = width * 0.5f;
            int ax = std::max(0, static_cast<int>(std::floor(at.x - r - hw - 1.f)));
            int bx = std::min(m_w - 1, static_cast<int>(std::ceil(at.x + r + hw + 1.f)));
            int ay = std::max(0, static_cast<int>(std::floor(at.y - r - hw - 1.f)));
            int by = std::min(m_h - 1, static_cast<int>(std::ceil(at.y + r + hw + 1.f)));
            for (int y = ay; y <= by; ++y) {
                for (int x = ax; x <= bx; ++x) {
                    float d = std::abs(std::hypot(x + 0.5f - at.x, y + 0.5f - at.y) - r);
                    float cv = std::clamp(hw + 0.5f - d, 0.f, 1.f);
                    if (cv > 0.f) cover(x, y, cv);
                }
            }
            end(c);
        }

        // a filled triangle (pixels)
        void triangle(Vec2 a, Vec2 b, Vec2 c, Color col) {
            begin();
            int ax = std::max(0, static_cast<int>(std::floor(std::min({ a.x, b.x, c.x }))) - 1);
            int bx = std::min(m_w - 1, static_cast<int>(std::ceil(std::max({ a.x, b.x, c.x }))) + 1);
            int ay = std::max(0, static_cast<int>(std::floor(std::min({ a.y, b.y, c.y }))) - 1);
            int by = std::min(m_h - 1, static_cast<int>(std::ceil(std::max({ a.y, b.y, c.y }))) + 1);
            auto edge = [](Vec2 p, Vec2 q, float x, float y) {
                float dx = q.x - p.x, dy = q.y - p.y;
                float len = std::max(1e-4f, std::hypot(dx, dy));
                return ((x - p.x) * dy - (y - p.y) * dx) / len;
            };
            float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            float sgn = area < 0.f ? -1.f : 1.f;
            for (int y = ay; y <= by; ++y) {
                for (int x = ax; x <= bx; ++x) {
                    float px = x + 0.5f, py = y + 0.5f;
                    float d = std::min({ -sgn * edge(a, b, px, py), -sgn * edge(b, c, px, py), -sgn * edge(c, a, px, py) });
                    float cv = std::clamp(d + 0.5f, 0.f, 1.f);
                    if (cv > 0.f) cover(x, y, cv);
                }
            }
            end(col);
        }

        // the picture as RGBA8 premultiplied, row 0 at the top (kept that way: nothing to convert)
        std::vector<uint8_t> const& bytes() const {
            return m_px;
        }

    private:
        void begin() {
            ++m_strokeId;
            if (m_strokeId == 0) {   // wrapped: every stamp is stale again
                std::fill(m_stamp.begin(), m_stamp.end(), 0u);
                m_strokeId = 1;
            }
            m_touched.clear();
        }

        void cover(int x, int y, float c) {
            if (x < 0 || y < 0 || x >= m_w || y >= m_h || c <= 0.f) return;
            size_t i = static_cast<size_t>(y) * static_cast<size_t>(m_w) + static_cast<size_t>(x);
            if (m_stamp[i] != m_strokeId) {
                m_stamp[i] = m_strokeId;
                m_cov[i] = c;
                m_touched.push_back(static_cast<uint32_t>(i));
            }
            else if (c > m_cov[i]) {
                m_cov[i] = c;
            }
        }

        void end(Color c) {
            for (uint32_t i : m_touched) {
                float a = std::clamp(m_cov[i], 0.f, 1.f) * c.a;
                if (a <= 0.f) continue;
                uint8_t* p = &m_px[static_cast<size_t>(i) * 4];
                float k = 1.f - a;
                p[0] = static_cast<uint8_t>(std::min(255.f, c.r * a * 255.f + p[0] * k + 0.5f));
                p[1] = static_cast<uint8_t>(std::min(255.f, c.g * a * 255.f + p[1] * k + 0.5f));
                p[2] = static_cast<uint8_t>(std::min(255.f, c.b * a * 255.f + p[2] * k + 0.5f));
                p[3] = static_cast<uint8_t>(std::min(255.f, a * 255.f + p[3] * k + 0.5f));
            }
            m_touched.clear();
        }

        void segment(Vec2 a, Vec2 b, float hw, float soft) {
            float pad = hw + soft + 1.5f;
            int ax = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) - pad)));
            int bx = std::min(m_w - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) + pad)));
            int ay = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) - pad)));
            int by = std::min(m_h - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) + pad)));
            if (ax > bx || ay > by) return;
            float dx = b.x - a.x, dy = b.y - a.y;
            float len2 = dx * dx + dy * dy;
            for (int y = ay; y <= by; ++y) {
                for (int x = ax; x <= bx; ++x) {
                    float px = x + 0.5f - a.x, py = y + 0.5f - a.y;
                    float t = len2 > 1e-6f ? std::clamp((px * dx + py * dy) / len2, 0.f, 1.f) : 0.f;
                    float d = std::hypot(px - dx * t, py - dy * t);
                    float cv = soft > 0.f ? std::clamp(1.f - (d - hw) / soft, 0.f, 1.f) * std::clamp(hw + soft + 0.5f - d, 0.f, 1.f)
                                          : std::clamp(hw + 0.5f - d, 0.f, 1.f);
                    if (soft > 0.f && d < hw) cv = 1.f;
                    if (cv > 0.f) cover(x, y, cv);
                }
            }
        }

        void round(Vec2 at, float r, float soft) {
            float pad = r + soft + 1.5f;
            int ax = std::max(0, static_cast<int>(std::floor(at.x - pad)));
            int bx = std::min(m_w - 1, static_cast<int>(std::ceil(at.x + pad)));
            int ay = std::max(0, static_cast<int>(std::floor(at.y - pad)));
            int by = std::min(m_h - 1, static_cast<int>(std::ceil(at.y + pad)));
            for (int y = ay; y <= by; ++y) {
                for (int x = ax; x <= bx; ++x) {
                    float d = std::hypot(x + 0.5f - at.x, y + 0.5f - at.y);
                    float cv = soft > 0.f ? (d < r ? 1.f : std::clamp(1.f - (d - r) / soft, 0.f, 1.f)) : std::clamp(r + 0.5f - d, 0.f, 1.f);
                    if (cv > 0.f) cover(x, y, cv);
                }
            }
        }

        int m_w = 0, m_h = 0;
        std::vector<uint8_t> m_px;        // premultiplied RGBA8, row 0 at the top
        std::vector<float> m_cov;         // the stroke being drawn: coverage per pixel
        std::vector<uint32_t> m_stamp;    // which stroke a coverage belongs to (no clearing between strokes)
        std::vector<uint32_t> m_touched;
        uint32_t m_strokeId = 0;
    };
}
