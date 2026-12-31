#include "ui_art.hpp"

#include <cmath>

// THE MENU'S OWN PICTURES (v1.66.0): see ui_art.hpp. Icons are drawn on a 96 x 96 grid with rounded strokes.

namespace synca::uiart {

namespace {
    constexpr float PI = 3.14159265f;

    using Points = std::vector<std::pair<float, float>>;

    // THE ICONS ARE SHAPES (v1.0.19): every stroke, disc and body is an exact distance, so its edge is smooth at any size. Shapes join without a
    // seam; between cut(true) and cut(false) they take away instead (the eyes of the cube, the hole of the gear). The grid is 96 x 96, y down.
    struct Ink {
        art::Canvas& c;
        float k;          // pixels per grid unit
        float w = 8.f;    // stroke width
        bool away = false;
        std::vector<float> m;

        explicit Ink(art::Canvas& canvas) : c(canvas), k(canvas.w() / 96.f), m(static_cast<size_t>(canvas.w()) * canvas.h(), 0.f) {}

        template <class D>
        void shape(float x0, float y0, float x1, float y1, D const& dist) {
            int W = c.w(), H = c.h();
            int ax = std::max(0, static_cast<int>(x0 * k) - 2), bx = std::min(W - 1, static_cast<int>(x1 * k) + 2);
            int ay = std::max(0, static_cast<int>(y0 * k) - 2), by = std::min(H - 1, static_cast<int>(y1 * k) + 2);
            for (int y = ay; y <= by; ++y) {
                for (int x = ax; x <= bx; ++x) {
                    float cover = std::clamp(0.5f - dist((x + 0.5f) / k, (y + 0.5f) / k) * k, 0.f, 1.f);
                    float& p = m[static_cast<size_t>(y) * W + x];
                    p = away ? std::min(p, 1.f - cover) : std::max(p, cover);
                }
            }
        }
        void cut(bool on) { away = on; }
        void line(float x0, float y0, float x1, float y1, float width = -1.f) {
            float r = (width > 0.f ? width : w) * 0.5f, dx = x1 - x0, dy = y1 - y0, len2 = std::max(1e-4f, dx * dx + dy * dy);
            shape(std::min(x0, x1) - r, std::min(y0, y1) - r, std::max(x0, x1) + r, std::max(y0, y1) + r, [=](float x, float y) {
                float t = std::clamp(((x - x0) * dx + (y - y0) * dy) / len2, 0.f, 1.f);
                return std::hypot(x - x0 - dx * t, y - y0 - dy * t) - r;
            });
        }
        void path(Points const& p, bool closed = false, float width = -1.f) {
            for (size_t i = 0; i + 1 < p.size(); ++i) line(p[i].first, p[i].second, p[i + 1].first, p[i + 1].second, width);
            if (closed && p.size() > 2) line(p.back().first, p.back().second, p.front().first, p.front().second, width);
        }
        // a filled body; `round` = how much its corners are rounded (it grows by that)
        void fill(Points const& p, float round = 2.f) {
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            for (auto const& q : p) {
                x0 = std::min(x0, q.first);
                y0 = std::min(y0, q.second);
                x1 = std::max(x1, q.first);
                y1 = std::max(y1, q.second);
            }
            shape(x0 - round, y0 - round, x1 + round, y1 + round, [&](float x, float y) {
                float best = 1e9f;
                bool in = false;
                for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
                    float ex = p[j].first - p[i].first, ey = p[j].second - p[i].second, vx = x - p[i].first, vy = y - p[i].second;
                    float t = std::clamp((vx * ex + vy * ey) / std::max(1e-4f, ex * ex + ey * ey), 0.f, 1.f);
                    best = std::min(best, std::hypot(vx - ex * t, vy - ey * t));
                    if ((p[i].second > y) != (p[j].second > y) && x < ex * (y - p[i].second) / ey + p[i].first) in = !in;
                }
                return (in ? -best : best) - round;
            });
        }
        void disc(float x0, float y0, float r) {
            shape(x0 - r, y0 - r, x0 + r, y0 + r, [=](float x, float y) { return std::hypot(x - x0, y - y0) - r; });
        }
        void ring(float x0, float y0, float r, float width = -1.f) {
            float h = (width > 0.f ? width : w) * 0.5f;
            shape(x0 - r - h, y0 - r - h, x0 + r + h, y0 + r + h, [=](float x, float y) { return std::abs(std::hypot(x - x0, y - y0) - r) - h; });
        }
        void box(float x0, float y0, float x1, float y1, float r = 3.f) {
            shape(x0, y0, x1, y1, [=](float x, float y) { return boxDist(x, y, x0, y0, x1, y1, r); });
        }
        void frame(float x0, float y0, float x1, float y1, float r = 8.f, float width = -1.f) {
            float h = (width > 0.f ? width : w) * 0.5f;
            shape(x0 - h, y0 - h, x1 + h, y1 + h, [=](float x, float y) { return std::abs(boxDist(x, y, x0, y0, x1, y1, r)) - h; });
        }
        void arc(float cx, float cy, float r, float a0, float a1, float width = -1.f, float squash = 1.f) {
            Points p;
            for (int i = 0; i <= 40; ++i) {
                float a = a0 + (a1 - a0) * i / 40.f;
                p.push_back({ cx + std::cos(a) * r, cy + std::sin(a) * r * squash });
            }
            path(p, false, width);
        }
        static float boxDist(float x, float y, float x0, float y0, float x1, float y1, float r) {
            float qx = std::abs(x - (x0 + x1) * 0.5f) - (x1 - x0) * 0.5f + r, qy = std::abs(y - (y0 + y1) * 0.5f) - (y1 - y0) * 0.5f + r;
            return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
        }
        void done() {
            for (int y = 0; y < c.h(); ++y)
                for (int x = 0; x < c.w(); ++x) c.put(x, y, art::rgb(255, 255, 255), m[static_cast<size_t>(y) * c.w() + x]);
        }
    };
    std::vector<std::pair<float, float>> star(float cx, float cy, float outer, float inner, int points, float rot) {
        std::vector<std::pair<float, float>> p;
        for (int i = 0; i < points * 2; ++i) {
            float a = rot + PI * i / points;
            float r = i % 2 == 0 ? outer : inner;
            p.push_back({ cx + std::cos(a) * r, cy + std::sin(a) * r });
        }
        return p;
    }
}

void paintIcon(art::Canvas& c, int icon) {
    Ink p(c);
    auto speaker = [&] { p.fill({ { 12, 38 }, { 28, 38 }, { 46, 22 }, { 46, 74 }, { 28, 58 }, { 12, 58 } }, 3); };
    auto note = [&] {
        p.disc(28, 74, 12);
        p.disc(70, 66, 12);
        p.line(37, 74, 37, 24, 7);
        p.line(79, 66, 79, 16, 7);
        p.fill({ { 36, 22 }, { 80, 13 }, { 80, 26 }, { 36, 35 } }, 2);
    };
    auto eye = [&] {
        Points lid;
        for (int i = 0; i <= 28; ++i) lid.push_back({ 8 + 80 * i / 28.f, 48 - std::pow(std::max(0.f, std::sin(PI * i / 28.f)), 0.85f) * 27 });
        for (int i = 27; i >= 1; --i) lid.push_back({ 8 + 80 * i / 28.f, 48 + std::pow(std::max(0.f, std::sin(PI * i / 28.f)), 0.85f) * 27 });
        p.path(lid, true, 7);
        p.disc(48, 48, 14);
        p.cut(true);
        p.disc(53, 43, 5);
        p.cut(false);
    };
    auto strike = [&] {   // the line through something that is off
        p.cut(true);
        p.line(14, 14, 82, 82, 18);
        p.cut(false);
        p.line(16, 16, 80, 80, 8);
    };
    switch (icon) {
        case IC_HOME:   // a house: roof, walls, door, chimney
            p.path({ { 10, 48 }, { 48, 15 }, { 86, 48 } }, false, 9);
            p.box(66, 16, 76, 38, 2);
            p.fill({ { 24, 50 }, { 48, 30 }, { 72, 50 }, { 72, 80 }, { 24, 80 } }, 3);
            p.cut(true);
            p.box(41, 57, 55, 88, 2);
            p.cut(false);
            break;
        case IC_BASIC:   // a mouse pointer that clicks
            p.fill({ { 36, 32 }, { 36, 78 }, { 47, 68 }, { 55, 86 }, { 64, 82 }, { 56, 64 }, { 71, 63 } }, 3);
            p.line(24, 22, 15, 13, 7);
            p.line(37, 17, 38, 6, 7);
            p.line(20, 35, 8, 36, 7);
            break;
        case IC_SMART:   // a cube and the jump it will make
            p.box(6, 60, 30, 84, 5);
            p.cut(true);
            p.box(14, 68, 22, 76, 1);
            p.cut(false);
            p.disc(31, 44, 5);
            p.disc(44, 29, 5);
            p.disc(60, 27, 5);
            p.disc(72, 39, 5);
            p.ring(78, 69, 12, 7);
            p.disc(78, 69, 3.5f);
            break;
        case IC_VISUALS:
            eye();
            break;
        case IC_GAMEMODES:   // the cube: its frame, two eyes and the mouth
            p.box(11, 11, 85, 85, 9);
            p.cut(true);
            p.box(26, 28, 42, 45, 2);
            p.box(54, 28, 70, 45, 2);
            p.box(26, 57, 70, 69, 2);
            p.cut(false);
            break;
        case IC_ORBS:   // a jump orb: the ball in its ring
            p.ring(48, 48, 35, 7);
            p.disc(48, 48, 22);
            p.cut(true);
            p.arc(48, 48, 14, -PI * 0.95f, -PI * 0.55f, 5);
            p.cut(false);
            break;
        case IC_KEYBINDS:   // a keyboard
            p.box(6, 22, 90, 74, 9);
            p.cut(true);
            for (int i = 0; i < 4; ++i) {
                p.box(15.f + i * 17.f, 31, 26.f + i * 17.f, 41, 2);
                p.box(15.f + i * 17.f, 46, 26.f + i * 17.f, 54, 2);
            }
            p.box(27, 59, 69, 66, 3);
            p.cut(false);
            break;
        case IC_MACRO:   // play
        case IC_PLAY:
            if (icon == IC_MACRO) {
                p.disc(48, 48, 40);
                p.cut(true);
            }
            p.fill(icon == IC_MACRO ? Points { { 40, 32 }, { 40, 64 }, { 65, 48 } } : Points { { 28, 18 }, { 28, 78 }, { 76, 48 } }, 4);
            p.cut(false);
            break;
        case IC_EDITOR:   // a pencil
            p.fill({ { 64, 13 }, { 83, 32 }, { 36, 79 }, { 14, 82 }, { 17, 60 } }, 3);
            p.cut(true);
            p.line(54, 22, 74, 42, 5);
            p.line(20, 57, 39, 76, 5);
            p.cut(false);
            break;
        case IC_SETTINGS:   // a gear
            for (int i = 0; i < 8; ++i) {
                float a = PI * i / 4.f;
                p.line(48 + std::cos(a) * 22, 48 + std::sin(a) * 22, 48 + std::cos(a) * 36, 48 + std::sin(a) * 36, 14);
            }
            p.disc(48, 48, 29);
            p.cut(true);
            p.disc(48, 48, 13);
            p.cut(false);
            break;
        case IC_THEMES: {   // a painter's palette
            Points pal;
            for (int i = 0; i < 60; ++i) {
                float a = 2.f * PI * i / 60.f;
                pal.push_back({ 48 + std::cos(a) * 38, 48 + std::sin(a) * 33 });
            }
            p.fill(pal, 2);
            p.cut(true);
            p.disc(28, 46, 6);
            p.disc(42, 30, 6);
            p.disc(62, 32, 6);
            p.disc(64, 62, 10);
            p.line(64, 62, 80, 74, 10);
            p.cut(false);
            break;
        }
        case IC_GRAPH:   // bars on two axes
            p.path({ { 13, 12 }, { 13, 83 }, { 86, 83 } }, false, 7);
            p.box(26, 48, 40, 73, 3);
            p.box(46, 22, 60, 73, 3);
            p.box(66, 36, 80, 73, 3);
            break;
        case IC_PATH:
            p.path({ { 14, 72 }, { 34, 42 }, { 54, 60 }, { 82, 22 } }, false, 7);
            p.disc(14, 72, 9);
            p.disc(82, 22, 9);
            break;
        case IC_TUNING:   // three sliders
            for (int i = 0; i < 3; ++i) {
                float x = 20.f + i * 28.f, y = i == 1 ? 32.f : i == 0 ? 62.f : 52.f;
                p.line(x, 12, x, 84, 7);
                p.cut(true);
                p.disc(x, y, 15);
                p.cut(false);
                p.ring(x, y, 8, 7);
            }
            break;
        case IC_ASSIST:   // the wave and its zigzag trail
            p.path({ { 7, 74 }, { 24, 46 }, { 42, 74 }, { 64, 40 } }, false, 8);
            p.fill({ { 86, 12 }, { 82, 48 }, { 67, 38 }, { 52, 30 } }, 3);
            break;
        case IC_FLY:   // the ship, with the cube in its seat
            p.fill({ { 7, 47 }, { 22, 58 }, { 68, 58 }, { 90, 66 }, { 74, 78 }, { 26, 78 }, { 14, 70 } }, 3);   // hull, nose to the right
            p.fill({ { 5, 32 }, { 17, 36 }, { 28, 58 }, { 12, 58 } }, 2);   // tail fin
            p.fill({ { 34, 78 }, { 54, 78 }, { 40, 90 } }, 2);              // the fin under it
            p.cut(true);
            p.box(30, 14, 70, 60, 6);
            p.line(32, 68, 68, 68, 5);
            p.cut(false);
            p.box(34, 18, 66, 50, 5);                                       // the cube
            p.box(28, 53.5f, 72, 62, 2);
            p.cut(true);
            p.box(41, 26, 47, 33, 1);
            p.box(53, 26, 59, 33, 1);
            p.box(41, 39, 59, 44, 1);
            p.cut(false);
            break;
        case IC_FUN:   // a smile
            p.ring(48, 48, 37, 8);
            p.disc(35, 39, 6);
            p.disc(61, 39, 6);
            p.arc(48, 49, 19, PI * 0.12f, PI * 0.88f, 7);
            break;
        case IC_DISPLAY:   // a screen on its foot
            p.frame(11, 15, 85, 64, 7, 8);
            p.fill({ { 40, 66 }, { 56, 66 }, { 60, 80 }, { 36, 80 } }, 1);
            p.line(28, 83, 68, 83, 7);
            break;
        case IC_LANGUAGE: {   // a globe
            p.ring(48, 48, 36, 7);
            p.line(13, 48, 83, 48, 6);
            for (int side : { -1, 1 }) {
                Points q;
                for (int i = 0; i <= 28; ++i) {
                    float a = -PI / 2.f + PI * i / 28.f;
                    q.push_back({ 48 + side * std::cos(a) * 16, 48 + std::sin(a) * 35 });
                }
                p.path(q, false, 6);
            }
            break;
        }
        case IC_PRESETS:   // layers
            p.fill({ { 48, 13 }, { 85, 32 }, { 48, 51 }, { 11, 32 } }, 3);
            p.path({ { 11, 50 }, { 48, 69 }, { 85, 50 } }, false, 7);
            p.path({ { 11, 65 }, { 48, 84 }, { 85, 65 } }, false, 7);
            break;
        case IC_ENGINE:   // a chip
            for (int i = 0; i < 3; ++i) {
                float o = 34.f + i * 14.f;
                p.line(o, 9, o, 87, 6);
                p.line(9, o, 87, o, 6);
            }
            p.cut(true);
            p.box(18, 18, 78, 78, 9);
            p.cut(false);
            p.box(21, 21, 75, 75, 8);
            p.cut(true);
            p.box(36, 36, 60, 60, 4);
            p.cut(false);
            break;
        case IC_LEVEL: {   // a flag in the wind
            p.line(20, 11, 20, 86, 8);
            Points q;
            for (int i = 0; i <= 20; ++i) q.push_back({ 24 + 58 * i / 20.f, 18 + std::sin(2.f * PI * i / 20.f) * 5 });
            for (int i = 20; i >= 0; --i) q.push_back({ 24 + 58 * i / 20.f, 52 + std::sin(2.f * PI * i / 20.f) * 5 });
            p.fill(q, 2);
            break;
        }
        case IC_EXPERIMENTAL:   // a flask that is half full
            p.path({ { 38, 14 }, { 38, 38 }, { 16, 76 }, { 20, 83 }, { 76, 83 }, { 80, 76 }, { 58, 38 }, { 58, 14 } }, false, 7);
            p.line(30, 13, 66, 13, 8);
            p.fill({ { 33, 60 }, { 63, 60 }, { 71, 75 }, { 25, 75 } }, 1);
            p.disc(46, 48, 4);
            break;
        case IC_CLICKSYNC:   // a speaker with waves
        case IC_SOUND:
            speaker();
            p.arc(48, 48, 15, -PI / 3.2f, PI / 3.2f, 7);
            p.arc(48, 48, 31, -PI / 3.2f, PI / 3.2f, 7);
            break;
        case IC_SOUND_OFF:
            speaker();
            p.line(62, 37, 84, 59, 8);
            p.line(84, 37, 62, 59, 8);
            break;
        case IC_BANDS:   // a level's progress, cut into parts, and where you are
            p.box(6, 54, 34, 74, 5);
            p.box(39, 54, 61, 74, 5);
            p.frame(69, 57, 87, 71, 3, 6);
            p.fill({ { 50, 45 }, { 37, 25 }, { 63, 25 } }, 3);
            break;
        case IC_SOCIAL: {   // two people
            auto person = [&](float x, float y, float s) {
                p.disc(x, y, 13 * s);
                Points q;
                for (int i = 0; i <= 24; ++i) {
                    float a = PI + PI * i / 24.f;
                    q.push_back({ x + std::cos(a) * 24 * s, y + 46 * s + std::sin(a) * 26 * s });
                }
                p.fill(q, 2);
            };
            person(66, 30, 0.9f);
            p.cut(true);
            person(36, 34, 1.24f);
            p.cut(false);
            person(34, 34, 1.f);
            break;
        }
        case IC_CHANGELOG:   // a page with a folded corner
            p.fill({ { 22, 12 }, { 57, 12 }, { 76, 31 }, { 76, 84 }, { 22, 84 } }, 3);
            p.cut(true);
            p.path({ { 55, 9 }, { 55, 33 }, { 79, 33 } }, false, 4);
            p.line(32, 46, 66, 46, 6);
            p.line(32, 59, 66, 59, 6);
            p.line(32, 72, 54, 72, 6);
            p.cut(false);
            break;
        case IC_CONFIG:   // a folder
            p.fill({ { 11, 22 }, { 37, 22 }, { 46, 32 }, { 85, 32 }, { 85, 77 }, { 11, 77 } }, 4);
            p.cut(true);
            p.line(20, 44, 76, 44, 5);
            p.cut(false);
            break;
        case IC_CLOSE:
            p.line(22, 22, 74, 74, 10);
            p.line(74, 22, 22, 74, 10);
            break;
        case IC_SEARCH:   // a magnifying glass
            p.ring(40, 40, 26, 9);
            p.line(60, 60, 82, 82, 11);
            break;
        case IC_SPARK: {   // a four-point sparkle
            Points q;
            for (int i = 0; i < 96; ++i) {
                float a = 2.f * PI * i / 96.f, x = std::cos(a), y = std::sin(a);
                q.push_back({ 48 + 40 * x * x * x, 48 + 40 * y * y * y });
            }
            p.fill(q, 2);
            break;
        }
        case IC_STAR:
            p.fill(star(48, 50, 36, 16, 5, -PI / 2.f), 5);
            break;
        case IC_TERMINAL:   // a prompt
            p.frame(9, 15, 87, 81, 9, 7);
            p.path({ { 26, 35 }, { 41, 48 }, { 26, 61 } }, false, 8);
            p.line(50, 62, 69, 62, 8);
            break;
        case IC_INTERFACE:   // a window with panels
            p.frame(11, 15, 85, 81, 9, 7);
            p.line(11, 33, 85, 33, 6);
            p.line(37, 33, 37, 81, 6);
            break;
        case IC_RESCUE:   // a clock that is turned back
            p.arc(50, 48, 35, -PI * 0.72f, PI * 0.86f, 8);
            p.fill({ { 10, 14 }, { 13, 42 }, { 38, 30 } }, 3);
            p.path({ { 50, 28 }, { 50, 50 }, { 65, 59 } }, false, 8);
            break;
        case IC_MUSIC:
            note();
            break;
        case IC_MUSIC_OFF:
            note();
            strike();
            break;
        case IC_EYE_OFF:
            eye();
            strike();
            break;
        case IC_INFO:
            p.ring(48, 48, 38, 8);
            p.disc(48, 28, 6);
            p.line(48, 45, 48, 70, 10);
            break;
        case IC_CHEVRON:
            p.path({ { 34, 16 }, { 66, 48 }, { 34, 80 } }, false, 12);
            break;
        default:
            p.disc(48, 48, 20);
            break;
    }
    p.done();
}
void paintOutline(art::Canvas& c, float w, float h, float r, float s, float pad) {
    auto sd = [&](float x, float y) {
        float cx = w * 0.5f, cy = h * 0.5f;
        float qx = std::abs(x - cx) - (cx - r), qy = std::abs(y - cy) - (cy - r);
        return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
    };
    art::forRows(c.h(), [&](int y0, int y1) {
        for (int py = y0; py < y1; ++py) {
            for (int px = 0; px < c.w(); ++px) {
                float x = (px + 0.5f) / s - pad, y = (py + 0.5f) / s - pad;
                float d = std::abs(sd(x, y));
                float line = std::clamp(1.2f - d * s * 0.6f, 0.f, 1.f);
                float glow = std::exp(-d / 3.f) * 0.45f;
                float a = std::min(1.f, line + glow);
                if (a <= 0.003f) continue;
                // white core, the glow tinted by the game
                c.put(px, py, art::rgb(255, 255, 255), a);
            }
        }
    });
}

void paintShine(art::Canvas& c) {
    float W = static_cast<float>(c.w()), H = static_cast<float>(c.h());
    for (int y = 0; y < c.h(); ++y)
        for (int x = 0; x < c.w(); ++x) {
            float u = (x + 0.5f) / W - 0.5f;
            float a = std::exp(-u * u * 18.f) * 0.85f * std::sin(PI * (y + 0.5f) / H);
            c.put(x, y, art::rgb(255, 255, 255), a);
        }
}

void paintLogo(art::Canvas& c, fontgen::Result const& font, std::string const& text, bool crestA) {
    int W = c.w(), H = c.h();
    // 1. the letters' coverage, leaning forward (a shear), centred
    std::vector<float> mask(static_cast<size_t>(W) * H, 0.f);
    float width = 0.f;
    for (unsigned char ch : text) {
        for (auto const& g : font.glyphs)
            if (g.code == ch) width += static_cast<float>(g.advance);
    }
    // sized by the letters themselves (their ink), not the font's line height (a tall display face left the word small)
    int inkTop = 1 << 30, inkBottom = -(1 << 30);
    for (unsigned char ch : text) {
        for (auto const& g : font.glyphs)
            if (g.code == ch && g.h > 0) {
                inkTop = std::min(inkTop, g.yoff);
                inkBottom = std::max(inkBottom, g.yoff + g.h);
            }
    }
    float inkH = static_cast<float>(std::max(1, inkBottom - inkTop));
    float scale = std::min((W * 0.86f) / std::max(1.f, width), (H * 0.60f) / inkH);
    float shear = 0.22f;
    float pen = (W - width * scale) * 0.5f;
    float top = (H - inkH * scale) * 0.5f - inkTop * scale;
    float crestX = 0.f, crestW = 0.f;
    size_t index = 0;
    for (unsigned char ch : text) {
        bool last = ++index == text.size();
        if (crestA && last) {
            for (auto const& q : font.glyphs)
                if (q.code == ch) crestW = q.advance * scale;
            crestX = pen;
            pen += crestW;
            continue;
        }
        fontgen::Glyph const* g = nullptr;
        for (auto const& q : font.glyphs)
            if (q.code == ch) g = &q;
        if (!g) continue;
        for (int yy = 0; yy < static_cast<int>(g->h * scale); ++yy) {
            for (int xx = 0; xx < static_cast<int>(g->w * scale); ++xx) {
                float sx = xx / scale, sy = yy / scale;
                int ix = std::min(g->w - 1, static_cast<int>(sx)), iy = std::min(g->h - 1, static_cast<int>(sy));
                float a = font.alpha[static_cast<size_t>(g->y + iy) * font.atlasW + g->x + ix] / 255.f;
                if (a <= 0.f) continue;
                float y = top + (g->yoff + sy) * scale;
                float x = pen + (g->xoff + sx) * scale + (H * 0.5f - y) * shear;
                int px = static_cast<int>(x), py = static_cast<int>(y);
                if (px < 0 || py < 0 || px >= W || py >= H) continue;
                float& m = mask[static_cast<size_t>(py) * W + px];
                m = std::max(m, a);
            }
        }
        pen += g->advance * scale;
    }
    // 1a. the crest in the A's place: a peaked chevron (its inside cut), two small wings, a diamond; leaning like the letters
    float crestPeakX = 0.f, crestPeakY = 0.f;
    if (crestA && crestW > 0.f) {
        float bottom = top + (inkTop + inkH) * scale, peak = top + inkTop * scale - inkH * scale * 0.08f;
        float h = bottom - peak, mid = crestX + crestW * 0.5f;
        auto lean = [&](float x, float y) { return std::pair<float, float> { x + (H * 0.5f - y) * shear, y }; };
        art::Canvas cm(W, H);
        std::vector<std::pair<float, float>> chev = { lean(mid, peak), lean(mid + crestW * 0.50f, bottom), lean(mid + crestW * 0.30f, bottom),
            lean(mid, peak + h * 0.36f), lean(mid - crestW * 0.30f, bottom), lean(mid - crestW * 0.50f, bottom) };
        cm.polygon(chev, art::rgb(255, 255, 255), 1.f);
        for (float side : { 1.f, -1.f }) {
            std::vector<std::pair<float, float>> wing;
            for (int i = 0; i <= 16; ++i) {
                float u = i / 16.f;
                wing.push_back(lean(mid + side * (crestW * 0.26f + crestW * 0.32f * u), peak + h * (0.62f - 0.30f * u * u)));
            }
            for (int i = 16; i >= 0; --i) {
                float u = i / 16.f;
                wing.push_back(lean(mid + side * (crestW * 0.26f + crestW * 0.27f * u), peak + h * (0.70f - 0.24f * u * u)));
            }
            cm.polygon(wing, art::rgb(255, 255, 255), 1.f);
        }
        cm.polygon({ lean(mid, peak + h * 0.70f), lean(mid + crestW * 0.07f, peak + h * 0.83f), lean(mid, peak + h * 0.97f), lean(mid - crestW * 0.07f, peak + h * 0.83f) },
            art::rgb(255, 255, 255), 1.f);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float a = cm.at(x, y)[3];
                if (a > 0.f) {
                    float& m = mask[static_cast<size_t>(y) * W + x];
                    m = std::max(m, a);
                }
            }
        auto p = lean(mid, peak);
        crestPeakX = p.first;
        crestPeakY = p.second;
    }
    // 1b. bolder strokes: the coverage grown by a few pixels (a thin display face reads as a brush stroke then)
    {
        int grow = std::max(2, W / 170);
        std::vector<float> wider(mask.size(), 0.f);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float m = 0.f;
                for (int dx = -grow; dx <= grow && m < 1.f; ++dx) {
                    int xx = x + dx;
                    if (xx < 0 || xx >= W) continue;
                    m = std::max(m, mask[static_cast<size_t>(y) * W + xx] * (1.f - 0.15f * std::abs(dx) / grow));
                }
                wider[static_cast<size_t>(y) * W + x] = m;
            }
        std::vector<float> both(mask.size(), 0.f);
        int growY = std::max(1, grow / 2);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float m = 0.f;
                for (int dy = -growY; dy <= growY; ++dy) {
                    int yy = y + dy;
                    if (yy < 0 || yy >= H) continue;
                    m = std::max(m, wider[static_cast<size_t>(yy) * W + x]);
                }
                both[static_cast<size_t>(y) * W + x] = m;
            }
        mask = std::move(both);
    }
    // 2. a glow: the mask blurred, magenta, added under the letters
    art::Canvas glow(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float m = mask[static_cast<size_t>(y) * W + x];
            if (m > 0.f) glow.put(x, y, art::rgb(230, 80, 255), m);
        }
    glow.blur(std::max(2, W / 90));
    art::Canvas wide(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float m = mask[static_cast<size_t>(y) * W + x];
            if (m > 0.f) wide.put(x, y, art::rgb(160, 60, 255), m);
        }
    wide.blur(std::max(4, W / 30));
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float* a = wide.at(x, y);
            float* b = glow.at(x, y);
            if (a[3] > 0.001f) c.add(x, y, art::rgb(150, 60, 255), std::min(1.f, a[3] * 1.4f));
            if (b[3] > 0.001f) c.add(x, y, art::rgb(255, 90, 230), std::min(1.f, b[3] * 1.5f));
        }
    // 3. the letters: white at the top -> pink -> violet, a dry-brush streak texture, a light edge
    art::forRows(H, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            float t = static_cast<float>(y) / H;
            art::RGB fill = t < 0.45f ? art::mix(art::rgb(255, 255, 255), art::rgb(255, 176, 244), (t - 0.25f) / 0.2f)
                                      : art::mix(art::rgb(255, 176, 244), art::rgb(186, 104, 255), (t - 0.45f) / 0.3f);
            for (int x = 0; x < W; ++x) {
                float m = mask[static_cast<size_t>(y) * W + x];
                if (m <= 0.f) continue;
                // dry brush: long streaks (noise stretched along the stroke direction) thin the paint near the edges
                float streak = art::fbm(x / 40.f, y / 3.f, 3, 77);
                float edgeNear = 1.f;
                int r = 3;
                for (int k = 1; k <= r; ++k) {
                    if (x + k >= W || x - k < 0 || y + k >= H || y - k < 0) break;
                    float n = std::min({ mask[static_cast<size_t>(y) * W + x + k], mask[static_cast<size_t>(y) * W + x - k], mask[static_cast<size_t>(y + k) * W + x],
                        mask[static_cast<size_t>(y - k) * W + x] });
                    edgeNear = std::min(edgeNear, n);
                }
                float dry = edgeNear < 0.35f ? std::clamp(streak * 1.6f + 0.15f, 0.55f, 1.f) : 1.f;
                art::RGB col = fill;
                if (edgeNear < 0.5f) col = art::mix(col, art::rgb(255, 255, 255), 0.35f);   // a light rim
                c.put(x, y, col, m * dry);
            }
        }
    });
    // 3b. the crest's four-point star on its peak (kept as it was liked)
    if (crestA && crestW > 0.f) {
        float s = crestW * 0.24f;
        std::vector<std::pair<float, float>> star;
        for (int i = 0; i < 8; ++i) {
            float a = PI * i / 4.f - PI / 2.f;
            float r = i % 2 == 0 ? s : s * 0.22f;
            star.push_back({ crestPeakX + std::cos(a) * r, crestPeakY - s * 0.2f + std::sin(a) * r });
        }
        c.glow(crestPeakX, crestPeakY - s * 0.2f, s * 1.8f, art::rgb(255, 230, 255), 0.8f);
        c.polygon(star, art::rgb(255, 255, 255), 1.f);
    }
    // 4. a few sparkles on the letters
    art::Rng rng(91);
    for (int i = 0; i < 6; ++i) {
        float x = rng.range(W * 0.15f, W * 0.85f), y = rng.range(H * 0.25f, H * 0.7f);
        float s = rng.range(0.012f, 0.025f) * W;
        c.glow(x, y, s * 2.5f, art::rgb(255, 255, 255), 0.5f);
        c.capsule(x - s, y, x + s, y, s * 0.06f, art::rgb(255, 255, 255), 0.9f, s * 0.08f, true);
        c.capsule(x, y - s, x, y + s, s * 0.06f, art::rgb(255, 255, 255), 0.9f, s * 0.08f, true);
    }
}

void paintBranch(art::Canvas& c) {
    float W = static_cast<float>(c.w()), H = static_cast<float>(c.h());
    art::RGB bark = art::rgb(150, 80, 150), leaf = art::rgb(170, 110, 200);
    auto curve = [&](float x0, float y0, float cx, float cy, float x1, float y1, float w0, float w1) {
        int steps = 40;
        for (int i = 0; i < steps; ++i) {
            float t0 = static_cast<float>(i) / steps, t1 = static_cast<float>(i + 1) / steps;
            auto at = [&](float t) {
                float u = 1.f - t;
                return std::pair<float, float> { u * u * x0 + 2.f * u * t * cx + t * t * x1, u * u * y0 + 2.f * u * t * cy + t * t * y1 };
            };
            auto a = at(t0), b = at(t1);
            c.capsule(a.first, a.second, b.first, b.second, w0 + (w1 - w0) * t0, bark, 1.f, 1.f);
        }
    };
    // the main branch from the lower left, two side twigs; the flowers sit at their ends (kit::blossomBranch)
    curve(0.02f * W, 0.95f * H, 0.35f * W, 0.75f * H, 0.62f * W, 0.22f * H, 0.07f * H, 0.02f * H);
    curve(0.36f * W, 0.68f * H, 0.6f * W, 0.72f * H, 0.88f * W, 0.48f * H, 0.035f * H, 0.012f * H);
    curve(0.22f * W, 0.8f * H, 0.24f * W, 0.55f * H, 0.33f * W, 0.42f * H, 0.03f * H, 0.011f * H);
    // leaves
    auto leafAt = [&](float x, float y, float ang, float len) {
        std::vector<std::pair<float, float>> pts;
        for (int i = 0; i <= 12; ++i) {
            float t = i / 12.f;
            pts.push_back({ x + std::cos(ang) * len * t - std::sin(ang) * std::sin(PI * t) * len * 0.28f,
                            y + std::sin(ang) * len * t + std::cos(ang) * std::sin(PI * t) * len * 0.28f });
        }
        for (int i = 12; i >= 0; --i) {
            float t = i / 12.f;
            pts.push_back({ x + std::cos(ang) * len * t + std::sin(ang) * std::sin(PI * t) * len * 0.28f,
                            y + std::sin(ang) * len * t - std::cos(ang) * std::sin(PI * t) * len * 0.28f });
        }
        c.polygon(pts, leaf, 0.9f);
    };
    leafAt(0.45f * W, 0.55f * H, -0.4f, 0.16f * H);
    leafAt(0.7f * W, 0.62f * H, 0.3f, 0.14f * H);
    leafAt(0.28f * W, 0.62f * H, -2.2f, 0.12f * H);
    // buds
    art::RGB bud = art::rgb(255, 170, 225);
    c.disc(0.52f * W, 0.36f * H, 0.03f * H, bud, 1.f, 1.5f);
    c.disc(0.78f * W, 0.55f * H, 0.025f * H, bud, 1.f, 1.5f);
    c.disc(0.18f * W, 0.86f * H, 0.022f * H, bud, 1.f, 1.5f);
}

void paintEmblem(art::Canvas& c) {
    float W = static_cast<float>(c.w()), H = static_cast<float>(c.h());
    float cx = W * 0.5f;
    // the crest's shapes as one mask (so the fill, the edge and the glow are painted once)
    art::Canvas mask(c.w(), c.h());
    art::RGB white = art::rgb(255, 255, 255);
    // the chevron: an A without its bar, its inside cut out
    mask.polygon({ { cx, H * 0.16f }, { W * 0.86f, H * 0.80f }, { W * 0.68f, H * 0.80f }, { cx, H * 0.40f }, { W * 0.32f, H * 0.80f }, { W * 0.14f, H * 0.80f } }, white, 1.f);
    // the wings: two thin curved blades out of the chevron's sides
    auto wing = [&](float side) {
        std::vector<std::pair<float, float>> pts;
        for (int i = 0; i <= 20; ++i) {
            float t = i / 20.f;
            pts.push_back({ cx + side * (W * 0.22f + W * 0.24f * t), H * (0.56f - 0.22f * t * t) });
        }
        for (int i = 20; i >= 0; --i) {
            float t = i / 20.f;
            pts.push_back({ cx + side * (W * 0.22f + W * 0.2f * t), H * (0.62f - 0.16f * t * t) });
        }
        mask.polygon(pts, white, 1.f);
    };
    wing(1.f);
    wing(-1.f);
    // the diamond under it
    mask.polygon({ { cx, H * 0.70f }, { cx + W * 0.06f, H * 0.80f }, { cx, H * 0.92f }, { cx - W * 0.06f, H * 0.80f } }, white, 1.f);
    // glow under it
    art::Canvas glow(c.w(), c.h());
    for (int y = 0; y < c.h(); ++y)
        for (int x = 0; x < c.w(); ++x) {
            float a = mask.at(x, y)[3];
            if (a > 0.f) glow.put(x, y, art::rgb(220, 90, 255), a);
        }
    glow.blur(std::max(3, c.w() / 30));
    for (int y = 0; y < c.h(); ++y)
        for (int x = 0; x < c.w(); ++x) {
            float a = glow.at(x, y)[3];
            if (a > 0.001f) c.add(x, y, art::rgb(200, 90, 255), std::min(1.f, a * 1.6f));
        }
    // the fill: white -> pink -> violet down the crest, a light edge
    for (int y = 0; y < c.h(); ++y) {
        float t = static_cast<float>(y) / H;
        art::RGB fill = art::mix(art::mix(art::rgb(255, 255, 255), art::rgb(255, 170, 240), std::clamp((t - 0.15f) / 0.35f, 0.f, 1.f)), art::rgb(170, 90, 255),
            std::clamp((t - 0.5f) / 0.4f, 0.f, 1.f));
        for (int x = 0; x < c.w(); ++x) {
            float a = mask.at(x, y)[3];
            if (a <= 0.f) continue;
            bool edge = x > 1 && y > 1 && x < c.w() - 2 && y < c.h() - 2 &&
                (mask.at(x - 2, y)[3] < 0.5f || mask.at(x + 2, y)[3] < 0.5f || mask.at(x, y - 2)[3] < 0.5f || mask.at(x, y + 2)[3] < 0.5f);
            c.put(x, y, edge ? art::mix(fill, art::rgb(255, 255, 255), 0.6f) : fill, a);
        }
    }
    // the star on the peak
    float sx = cx, sy = H * 0.14f, s = W * 0.13f;
    std::vector<std::pair<float, float>> star;
    for (int i = 0; i < 8; ++i) {
        float a = PI * i / 4.f - PI / 2.f;
        float r = i % 2 == 0 ? s : s * 0.22f;
        star.push_back({ sx + std::cos(a) * r, sy + std::sin(a) * r });
    }
    c.glow(sx, sy, s * 1.6f, art::rgb(255, 230, 255), 0.7f);
    c.polygon(star, art::rgb(255, 255, 255), 1.f);
}

void paintMark(art::Canvas& c) {
    float W = static_cast<float>(c.w()), H = static_cast<float>(c.h());
    float cx = W * 0.5f, cy = H * 0.5f;
    auto hex = [&](float r) {
        std::vector<std::pair<float, float>> p;
        for (int i = 0; i < 6; ++i) {
            float a = PI / 6.f + PI / 3.f * i;   // a point at the top
            p.push_back({ cx + std::cos(a - PI / 2.f + PI / 6.f) * r, cy + std::sin(a - PI / 2.f + PI / 6.f) * r });
        }
        return p;
    };
    // distance to a hexagon's edge (for the rims): sample by polygon coverage at two sizes
    float R = W * 0.44f;
    // 1. a soft outer glow
    c.glow(cx, cy, R * 1.25f, art::rgb(230, 80, 220), 0.55f, 1.6f);
    // 2. the outer rim: a thick hexagon ring, pink at the top -> magenta -> violet at the bottom
    art::Canvas ring(c.w(), c.h());
    ring.polygon(hex(R), art::rgb(255, 255, 255), 1.f);
    art::Canvas inner(c.w(), c.h());
    inner.polygon(hex(R * 0.86f), art::rgb(255, 255, 255), 1.f);
    art::Canvas face(c.w(), c.h());
    face.polygon(hex(R * 0.64f), art::rgb(255, 255, 255), 1.f);
    art::Canvas faceRim(c.w(), c.h());
    faceRim.polygon(hex(R * 0.72f), art::rgb(255, 255, 255), 1.f);
    for (int y = 0; y < c.h(); ++y) {
        float t = static_cast<float>(y) / H;
        art::RGB rimCol = art::mix(art::rgb(255, 190, 245), art::rgb(214, 60, 200), std::clamp((t - 0.2f) / 0.6f, 0.f, 1.f));
        art::RGB rim2 = art::mix(art::rgb(255, 170, 240), art::rgb(200, 70, 230), std::clamp((t - 0.25f) / 0.5f, 0.f, 1.f));
        for (int x = 0; x < c.w(); ++x) {
            float aOuter = ring.at(x, y)[3], aInner = inner.at(x, y)[3], aFace = face.at(x, y)[3], aFaceRim = faceRim.at(x, y)[3];
            if (aOuter <= 0.f) continue;
            // the dark glass between the rims, lighter at the top (liquid glass)
            art::RGB glass = art::mix(art::rgb(90, 30, 90), art::rgb(40, 10, 46), t);
            c.put(x, y, glass, aOuter * 0.95f);
            // outer rim
            c.put(x, y, rimCol, std::clamp(aOuter - aInner, 0.f, 1.f));
            // the inner face's rim
            c.put(x, y, rim2, std::clamp(aFaceRim - aFace, 0.f, 1.f));
            // the inner face: deep plum with a soft light in the middle
            if (aFace > 0.f) {
                float d = std::hypot(x - cx, y - cy) / (R * 0.64f);
                art::RGB fc = art::mix(art::rgb(150, 60, 150), art::rgb(60, 14, 60), std::clamp(d, 0.f, 1.f));
                c.put(x, y, fc, aFace);
            }
        }
    }
    // a second, thinner rim just outside (the emblem's double edge), pink-violet
    {
        art::Canvas outer2(c.w(), c.h());
        outer2.polygon(hex(R * 1.07f), art::rgb(255, 255, 255), 1.f);
        for (int y = 0; y < c.h(); ++y) {
            float t = static_cast<float>(y) / H;
            art::RGB col = art::mix(art::rgb(255, 200, 250), art::rgb(190, 70, 230), t);
            for (int x = 0; x < c.w(); ++x) {
                float a = outer2.at(x, y)[3] - ring.at(x, y)[3];
                if (a > 0.f) c.put(x, y, col, std::min(1.f, a) * 0.85f);
            }
        }
    }
    // faint sakura in the glass between the rims
    {
        art::Rng rng(41);
        for (int i = 0; i < 7; ++i) {
            float a = rng.range(0.f, 6.28f), d = R * rng.range(0.70f, 0.80f);
            float fx = cx + std::cos(a) * d, fy = cy + std::sin(a) * d, s = R * rng.range(0.06f, 0.10f);
            for (int p = 0; p < 5; ++p) {
                float pa = 6.28f * p / 5.f + a;
                c.disc(fx + std::cos(pa) * s * 0.7f, fy + std::sin(pa) * s * 0.7f, s * 0.55f, art::rgb(255, 160, 230), 0.25f, 1.2f);
            }
        }
    }
    // a curved highlight over the top (liquid glass)
    for (int y = 0; y < c.h(); ++y)
        for (int x = 0; x < c.w(); ++x) {
            float a = ring.at(x, y)[3];
            if (a <= 0.f) continue;
            float u = (x - cx) / R, v = (y - (cy - R * 0.55f)) / (R * 0.25f);
            float hl = std::exp(-(u * u * 0.8f + v * v)) * 0.25f;
            c.add(x, y, art::rgb(255, 255, 255), hl * a);
        }
    // 3. the wave (an M): a thick white stroke with its glow
    std::vector<std::pair<float, float>> wave = { { cx - R * 0.40f, cy + R * 0.10f }, { cx - R * 0.20f, cy - R * 0.18f }, { cx, cy + R * 0.06f },
        { cx + R * 0.20f, cy - R * 0.18f }, { cx + R * 0.40f, cy + R * 0.10f } };
    for (size_t i = 0; i + 1 < wave.size(); ++i) {
        c.capsule(wave[i].first, wave[i].second, wave[i + 1].first, wave[i + 1].second, R * 0.12f, art::rgb(255, 150, 240), 0.22f, R * 0.10f, true);
    }
    for (size_t i = 0; i + 1 < wave.size(); ++i) {
        c.capsule(wave[i].first, wave[i].second, wave[i + 1].first, wave[i + 1].second, R * 0.065f, art::rgb(255, 245, 255), 1.f, 1.2f);
    }
    // 4. the dots, bright to dim
    for (int i = 0; i < 7; ++i) {
        float x = cx - R * 0.3f + R * 0.1f * i;
        c.disc(x, cy + R * 0.33f, R * 0.03f, art::mix(art::rgb(255, 230, 255), art::rgb(200, 120, 255), i / 6.f), 1.f, 1.2f);
    }
}

void paintLightStreak(art::Canvas& c) {
    // a long thin glowing wave of light (the shine along the bottom of the centre)
    float W = static_cast<float>(c.w()), H = static_cast<float>(c.h());
    for (int i = 0; i < 300; ++i) {
        float t0 = i / 300.f, t1 = (i + 1) / 300.f;
        auto y = [&](float t) { return H * 0.55f + std::sin(t * PI * 2.2f + 0.4f) * H * 0.22f; };
        float fade = std::sin(PI * t0);
        c.capsule(t0 * W, y(t0), t1 * W, y(t1), H * 0.10f * fade + 0.5f, art::rgb(220, 120, 255), 0.10f * fade, H * 0.12f, true);
        c.capsule(t0 * W, y(t0), t1 * W, y(t1), H * 0.012f * fade + 0.4f, art::rgb(255, 235, 255), 0.9f * fade, 1.f, true);
    }
}

void paintSwoosh(art::Canvas& c) {
    float W = static_cast<float>(c.w()), H = static_cast<float>(c.h());
    float cx = W * 0.5f, cy = H * 0.5f, rx = W * 0.46f, ry = H * 0.30f, tilt = -0.12f;
    // an open ellipse from the lower left, under the word, round to the upper right; widest in the middle
    int steps = 220;
    float a0 = PI * 0.78f, a1 = PI * 2.28f;
    auto at = [&](float a) {
        float x = std::cos(a) * rx, y = std::sin(a) * ry;
        return std::pair<float, float> { cx + x * std::cos(tilt) - y * std::sin(tilt), cy + x * std::sin(tilt) + y * std::cos(tilt) };
    };
    for (int i = 0; i < steps; ++i) {
        float t0 = static_cast<float>(i) / steps, t1 = static_cast<float>(i + 1) / steps;
        auto p0 = at(a0 + (a1 - a0) * t0), p1 = at(a0 + (a1 - a0) * t1);
        float width = std::pow(std::sin(PI * t0), 1.5f) * H * 0.011f + 0.6f;
        c.capsule(p0.first, p0.second, p1.first, p1.second, width * 3.f, art::rgb(220, 90, 255), 0.10f, width * 3.f, true);
        c.capsule(p0.first, p0.second, p1.first, p1.second, width, art::rgb(255, 235, 255), 0.95f, 1.2f, true);
    }
    auto end = at(a1);
    c.glow(end.first, end.second, H * 0.08f, art::rgb(255, 255, 255), 0.8f);
}

}
