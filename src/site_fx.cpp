#include "site_fx.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>

namespace synca {

namespace {

    float lengthOf(CCPoint p) {
        return std::sqrt(p.x * p.x + p.y * p.y);
    }

    float easeInOutCubic(float t) {
        t = std::clamp(t, 0.f, 1.f);
        return t < 0.5f ? 4.f * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) / 2.f;
    }

    // the first `fraction` (0..1) of a polyline, measured by length, the last point cut exactly where the fraction ends
    std::vector<CCPoint> firstPart(std::vector<CCPoint> const& pts, float fraction) {
        if (pts.size() < 2 || fraction <= 0.f) return {};
        if (fraction >= 1.f) return pts;
        float total = 0.f;
        for (size_t i = 1; i < pts.size(); ++i) {
            total += lengthOf({ pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y });
        }
        float want = total * fraction;
        std::vector<CCPoint> out { pts[0] };
        float run = 0.f;
        for (size_t i = 1; i < pts.size(); ++i) {
            float seg = lengthOf({ pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y });
            if (run + seg >= want) {
                float k = seg > 1e-5f ? (want - run) / seg : 0.f;
                out.push_back({ pts[i - 1].x + (pts[i].x - pts[i - 1].x) * k, pts[i - 1].y + (pts[i].y - pts[i - 1].y) * k });
                return out;
            }
            run += seg;
            out.push_back(pts[i]);
        }
        return out;
    }

    CCPoint cubic(CCPoint a, CCPoint b, CCPoint c, CCPoint d, float t) {
        float u = 1.f - t;
        float w0 = u * u * u, w1 = 3.f * u * u * t, w2 = 3.f * u * t * t, w3 = t * t * t;
        return { w0 * a.x + w1 * b.x + w2 * c.x + w3 * d.x, w0 * a.y + w1 * b.y + w2 * c.y + w3 * d.y };
    }

    std::vector<CCPoint> boltChannel(CCPoint a, CCPoint b, float rough, int depth, std::mt19937& rng) {
        auto rnd = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
        std::vector<CCPoint> pts { a, b };
        float amp = lengthOf({ b.x - a.x, b.y - a.y }) * rough;
        for (int d = 0; d < depth; ++d) {
            std::vector<CCPoint> out;
            out.reserve(pts.size() * 2);
            out.push_back(pts[0]);
            for (size_t i = 1; i < pts.size(); ++i) {
                CCPoint p = pts[i - 1], q = pts[i];
                float dx = q.x - p.x, dy = q.y - p.y;
                float len = std::max(1e-4f, std::sqrt(dx * dx + dy * dy));
                float off = rnd(-1.f, 1.f) * amp;
                out.push_back({ (p.x + q.x) * 0.5f - dy / len * off, (p.y + q.y) * 0.5f + dx / len * off });
                out.push_back(q);
            }
            pts.swap(out);
            amp *= 0.52f;
        }
        return pts;
    }

}   // namespace

void drawThickPolyline(CCDrawNode* draw, std::vector<CCPoint> const& p, float hw, ccColor4F color) {
    size_t n = p.size();
    if (!draw || n < 2 || hw <= 0.f) return;
    std::vector<CCPoint> left(n), right(n);
    for (size_t i = 0; i < n; ++i) {
        CCPoint d0 = i > 0 ? CCPoint { p[i].x - p[i - 1].x, p[i].y - p[i - 1].y } : CCPoint { p[1].x - p[0].x, p[1].y - p[0].y };
        CCPoint d1 = i + 1 < n ? CCPoint { p[i + 1].x - p[i].x, p[i + 1].y - p[i].y } : d0;
        float l0 = std::max(1e-4f, lengthOf(d0)), l1 = std::max(1e-4f, lengthOf(d1));
        CCPoint n0 { -d0.y / l0, d0.x / l0 }, n1 { -d1.y / l1, d1.x / l1 };
        CCPoint m { n0.x + n1.x, n0.y + n1.y };
        float ml = lengthOf(m);
        if (ml < 1e-3f) { m = CCPoint(n0.x, n0.y); ml = 1.f; }
        m = CCPoint(m.x / ml, m.y / ml);
        // the corner is pushed out so the band keeps its width, but never more than ~3x (a sharp zigzag must not spike)
        float cosHalf = std::max(0.34f, m.x * n0.x + m.y * n0.y);
        float off = hw / cosHalf;
        left[i] = CCPoint(p[i].x + m.x * off, p[i].y + m.y * off);
        right[i] = CCPoint(p[i].x - m.x * off, p[i].y - m.y * off);
    }
    for (size_t i = 0; i + 1 < n; ++i) {
        std::array<CCPoint, 4> quad { left[i], left[i + 1], right[i + 1], right[i] };
        draw->drawPolygon(quad.data(), 4, color, 0.f, { 0.f, 0.f, 0.f, 0.f });
    }
}

BoltTree makeBoltTree(CCPoint a, CCPoint b, float width, int forkDepth, std::mt19937& rng) {
    auto rnd = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
    BoltTree bolt;
    bolt.width = width;
    // fewer subdivisions for the forks: they are short and thin, nobody sees the fine zigzag there
    int levels = forkDepth >= 2 ? 6 : (forkDepth == 1 ? 5 : 4);
    bolt.pts = boltChannel(a, b, 0.22f, levels, rng);
    if (forkDepth > 0) {
        int forks = static_cast<int>(rnd(3.f, 5.99f));
        float baseAngle = std::atan2(b.y - a.y, b.x - a.x);
        float reach = lengthOf({ b.x - a.x, b.y - a.y });
        for (int i = 0; i < forks; ++i) {
            size_t at = static_cast<size_t>(rnd(0.12f, 0.8f) * static_cast<float>(bolt.pts.size()));
            at = std::min(at, bolt.pts.size() - 2);
            CCPoint start = bolt.pts[at];
            float angle = baseAngle + (rnd(0.f, 1.f) < 0.5f ? -1.f : 1.f) * rnd(0.35f, 0.95f);
            float len = reach * rnd(0.12f, 0.3f);
            CCPoint end { start.x + std::cos(angle) * len, start.y + std::sin(angle) * len };
            BoltTree fork = makeBoltTree(start, end, width * 0.5f, forkDepth - 1, rng);
            fork.root = at;
            bolt.branches.push_back(std::move(fork));
        }
    }
    return bolt;
}

void drawBoltTree(CCDrawNode* draw, BoltTree const& bolt, float growth, float bright) {
    if (!draw || bolt.pts.size() < 2 || bright <= 0.005f) return;
    size_t n = std::clamp(static_cast<size_t>(static_cast<float>(bolt.pts.size()) * std::clamp(growth, 0.f, 1.f)), size_t { 2 }, bolt.pts.size());
    std::vector<CCPoint> shown(bolt.pts.begin(), bolt.pts.begin() + static_cast<long>(n));
    // glow from wide and faint to narrow and bright, then the white-hot core (the blend adds them up, like light)
    drawThickPolyline(draw, shown, bolt.width * 4.5f, { 1.f, 0.18f, 0.65f, 0.07f * bright });
    drawThickPolyline(draw, shown, bolt.width * 2.25f, { 1.f, 0.36f, 0.78f, 0.16f * bright });
    drawThickPolyline(draw, shown, bolt.width * 1.1f, { 1.f, 0.77f, 0.93f, 0.45f * bright });
    drawThickPolyline(draw, shown, bolt.width * 0.45f, { 1.f, 1.f, 1.f, std::min(1.f, bright) });
    for (auto const& fork : bolt.branches) {
        if (fork.root >= n) continue;
        // a fork starts to grow when the main channel reaches its root
        float k = std::clamp(static_cast<float>(n - fork.root) / std::max(8.f, static_cast<float>(bolt.pts.size()) * 0.25f), 0.f, 1.f);
        drawBoltTree(draw, fork, k, bright * 0.8f);
    }
}

float boltBrightness(float age) {
    if (age < 0.f) return 0.f;
    if (age < 0.11f) return 1.f;   // the leader is growing: full light
    static constexpr float FLICKER[8] = { 0.22f, 0.95f, 0.38f, 0.80f, 0.28f, 0.55f, 0.20f, 0.32f };
    int i = static_cast<int>((age - 0.11f) / 0.055f);
    return i < 8 ? FLICKER[i] * std::exp(-(age - 0.11f) * 2.2f) : 0.f;
}

// THE FLOWING LINES, PAINTED (v1.52.0). Each of the six curves is painted once into a picture: for every pixel near the curve the STRONGEST
// coverage of any of its segments is kept (never the sum), a wide soft glow under a thin bright line, smooth to the pixel. Drawn as see-through
// quads before, the joints of the segments added up into beads and the line looked dotted. The curve draws itself in through a clip that grows
// from the left, then bobs (the picture moves); a retract shrinks the clip back.
namespace {
    struct SwooshCurve {
        float v[12];
        float width;
        float delay;
    };
    constexpr SwooshCurve SWOOSH_CURVES[6] = {
        { { -40, 560, 260, 640, 520, 300, 820, 380, 1320, 560, 1660, 300 }, 3.0f, 0.10f },
        { { -40, 430, 300, 330, 500, 520, 860, 440, 1300, 240, 1660, 360 }, 2.0f, 0.25f },
        { { -40, 640, 280, 560, 640, 700, 900, 560, 1380, 460, 1660, 560 }, 1.5f, 0.40f },
        { { -40, 300, 340, 420, 560, 200, 900, 300, 1300, 420, 1660, 200 }, 1.5f, 0.55f },
        { { -40, 500, 360, 520, 600, 380, 1000, 520, 1400, 600, 1660, 460 }, 1.0f, 0.70f },
        { { -40, 360, 240, 260, 640, 480, 960, 340, 1420, 300, 1660, 420 }, 1.0f, 0.85f },
    };

    std::vector<CCPoint> swooshPoints(SwooshCurve const& c, float W, float H) {
        float sx = W / 1600.f, sy = H / 720.f;
        auto at = [&](int k) { return CCPoint { c.v[k] * sx, H - c.v[k + 1] * sy }; };
        CCPoint p0 = at(0), c1 = at(2), c2 = at(4), p1 = at(6), c4 = at(8), p2 = at(10);
        CCPoint c3 { 2.f * p1.x - c2.x, 2.f * p1.y - c2.y };
        std::vector<CCPoint> pts;
        for (int i = 0; i <= 64; ++i) pts.push_back(cubic(p0, c1, c2, p1, static_cast<float>(i) / 64.f));
        for (int i = 1; i <= 64; ++i) pts.push_back(cubic(p1, c3, c4, p2, static_cast<float>(i) / 64.f));
        return pts;
    }

    // one curve on a transparent picture of the whole screen (W x H points at s pixels a point)
    CCTexture2D* paintSwoosh(int index, float W, float H, float s) {
        static std::map<std::string, CCTexture2D*> cache;
        std::string key = fmt::format("{}:{:.0f}x{:.0f}:{:.2f}", index, W, H, s);
        if (auto it = cache.find(key); it != cache.end()) return it->second;
        int PW = std::max(2, static_cast<int>(W * s)), PH = std::max(2, static_cast<int>(H * s));
        std::vector<float> glow(static_cast<size_t>(PW) * PH, 0.f), core(static_cast<size_t>(PW) * PH, 0.f);
        auto const& c = SWOOSH_CURVES[index];
        auto pts = swooshPoints(c, W, H);
        float sx = W / 1600.f;
        float hw = std::max(0.5f, c.width * sx * 0.5f) * s;          // the line's half width in pixels
        float gw = hw * 2.6f + 1.5f;                                   // the glow's
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            float ax = pts[i].x * s, ay = (H - pts[i].y) * s, bx = pts[i + 1].x * s, by = (H - pts[i + 1].y) * s;
            int x0 = std::max(0, static_cast<int>(std::floor(std::min(ax, bx) - gw - 1.f)));
            int x1 = std::min(PW - 1, static_cast<int>(std::ceil(std::max(ax, bx) + gw + 1.f)));
            int y0 = std::max(0, static_cast<int>(std::floor(std::min(ay, by) - gw - 1.f)));
            int y1 = std::min(PH - 1, static_cast<int>(std::ceil(std::max(ay, by) + gw + 1.f)));
            float dx = bx - ax, dy = by - ay;
            float len2 = std::max(1e-4f, dx * dx + dy * dy);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    float px = x + 0.5f, py = y + 0.5f;
                    float t = std::clamp(((px - ax) * dx + (py - ay) * dy) / len2, 0.f, 1.f);
                    float ex = ax + dx * t - px, ey = ay + dy * t - py;
                    float d = std::sqrt(ex * ex + ey * ey);
                    size_t at = static_cast<size_t>(y) * PW + x;
                    core[at] = std::max(core[at], std::clamp(hw + 0.5f - d, 0.f, 1.f));
                    float g = std::clamp(1.f - d / gw, 0.f, 1.f);
                    glow[at] = std::max(glow[at], g * g);
                }
            }
        }
        std::vector<uint8_t> rgba(static_cast<size_t>(PW) * PH * 4, 0);
        for (size_t i = 0; i < core.size(); ++i) {
            // a pink glow (10%) under a pale line (42%), the website's colours, put together as one colour per pixel
            float ga = glow[i] * 0.10f, ca = core[i] * 0.42f;
            float a = ca + ga * (1.f - ca);
            if (a <= 0.f) continue;
            float r = (1.f * ca + 1.f * ga * (1.f - ca)) / a;
            float g = (0.82f * ca + 0.55f * ga * (1.f - ca)) / a;
            float b = (0.94f * ca + 0.85f * ga * (1.f - ca)) / a;
            rgba[i * 4 + 0] = static_cast<uint8_t>(std::clamp(r, 0.f, 1.f) * 255.f);
            rgba[i * 4 + 1] = static_cast<uint8_t>(std::clamp(g, 0.f, 1.f) * 255.f);
            rgba[i * 4 + 2] = static_cast<uint8_t>(std::clamp(b, 0.f, 1.f) * 255.f);
            rgba[i * 4 + 3] = static_cast<uint8_t>(std::clamp(a, 0.f, 1.f) * 255.f);
        }
        auto* texture = new CCTexture2D();
        if (!texture->initWithData(rgba.data(), kCCTexture2DPixelFormat_RGBA8888, PW, PH, CCSize(static_cast<float>(PW), static_cast<float>(PH)))) {
            texture->release();
            return nullptr;
        }
        texture->setAntiAliasTexParameters();
        cache[key] = texture;
        return texture;
    }

    class SwooshCanvas : public CCNode {
    public:
        CCClippingNode* clip[6] {};
        CCLayerColor* stencil[6] {};
        CCSprite* sprite[6] {};
        float W = 0.f, H = 0.f;

        static SwooshCanvas* create(float w, float h) {
            auto* ret = new SwooshCanvas();
            if (ret->init(w, h)) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        bool init(float w, float h) {
            if (!CCNode::init()) return false;
            W = w;
            H = h;
            float csf = CCDirector::get()->getContentScaleFactor();
            float s = std::min({ 2.f, csf, 2048.f / std::max(1.f, w), 2048.f / std::max(1.f, h) });
            for (int i = 0; i < 6; ++i) {
                stencil[i] = CCLayerColor::create(ccc4(255, 255, 255, 255), 0.f, h + 40.f);
                stencil[i]->setPosition({ 0.f, -20.f });
                clip[i] = CCClippingNode::create(stencil[i]);
                this->addChild(clip[i]);
                if (auto* texture = paintSwoosh(i, w, h, s)) {
                    sprite[i] = CCSprite::createWithTexture(texture);
                    sprite[i]->setAnchorPoint({ 0.f, 0.f });
                    sprite[i]->setScale(csf / s);
                    sprite[i]->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
                    clip[i]->addChild(sprite[i]);
                }
            }
            return true;
        }

        void update(float time, float alpha, float retract) {
            for (int i = 0; i < 6; ++i) {
                if (!sprite[i]) continue;
                auto const& c = SWOOSH_CURVES[i];
                float progress = easeInOutCubic((time - c.delay) / 1.7f);
                if (retract > 0.f) {
                    float left = std::clamp((1.f - retract) * 1.5f - static_cast<float>(i) * 0.1f, 0.f, 1.f);
                    progress = std::min(progress, easeInOutCubic(left));
                }
                stencil[i]->setContentSize({ std::max(0.f, progress) * (W + 40.f), H + 40.f });
                float bob = progress >= 1.f ? std::sin(time * 0.45f + static_cast<float>(i) * 1.3f) * H * 0.012f : 0.f;
                sprite[i]->setPositionY(bob);
                sprite[i]->setOpacity(static_cast<GLubyte>(std::clamp(alpha, 0.f, 1.f) * 255.f));
            }
        }
    };
}

void drawSwooshes(CCDrawNode* draw, float W, float H, float time, float alpha, float retract) {
    if (!draw) return;
    // the painted curves live as a child of the draw node the caller already has (its own clear() does not touch them)
    auto* canvas = static_cast<SwooshCanvas*>(draw->getChildByTag(7700));
    if (canvas && (std::abs(canvas->W - W) > 0.5f || std::abs(canvas->H - H) > 0.5f)) {
        canvas->removeFromParentAndCleanup(true);
        canvas = nullptr;
    }
    if (!canvas) {
        canvas = SwooshCanvas::create(W, H);
        if (!canvas) return;
        draw->addChild(canvas, 0, 7700);
    }
    canvas->setVisible(alpha > 0.f && retract < 1.f);
    canvas->update(time, alpha, retract);
}

[[maybe_unused]] static void drawSwooshesOld(CCDrawNode* draw, float W, float H, float time, float alpha, float retract) {
    if (!draw || alpha <= 0.f || retract >= 1.f) return;
    // the website's six curves (svg 1600 x 720, y down): start, control 1, control 2, middle, control 4, end, and a width and delay
    struct Curve { float v[12]; float width; float delay; };
    static constexpr Curve CURVES[6] = {
        { { -40, 560, 260, 640, 520, 300, 820, 380, 1320, 560, 1660, 300 }, 3.0f, 0.10f },
        { { -40, 430, 300, 330, 500, 520, 860, 440, 1300, 240, 1660, 360 }, 2.0f, 0.25f },
        { { -40, 640, 280, 560, 640, 700, 900, 560, 1380, 460, 1660, 560 }, 1.5f, 0.40f },
        { { -40, 300, 340, 420, 560, 200, 900, 300, 1300, 420, 1660, 200 }, 1.5f, 0.55f },
        { { -40, 500, 360, 520, 600, 380, 1000, 520, 1400, 600, 1660, 460 }, 1.0f, 0.70f },
        { { -40, 360, 240, 260, 640, 480, 960, 340, 1420, 300, 1660, 420 }, 1.0f, 0.85f },
    };
    float sx = W / 1600.f, sy = H / 720.f;
    int index = 0;
    for (auto const& c : CURVES) {
        float progress = easeInOutCubic((time - c.delay) / 1.7f);
        if (retract > 0.f) {
            // the reverse of the opening: the last curve starts first, the first one last, all gone at retract 1
            float left = std::clamp((1.f - retract) * 1.5f - static_cast<float>(index) * 0.1f, 0.f, 1.f);
            progress = std::min(progress, easeInOutCubic(left));
        }
        if (progress > 0.f) {
            float bob = progress >= 1.f ? std::sin(time * 0.45f + static_cast<float>(index) * 1.3f) * H * 0.012f : 0.f;
            auto at = [&](int k) { return CCPoint { c.v[k] * sx, H - c.v[k + 1] * sy + bob }; };
            CCPoint p0 = at(0), c1 = at(2), c2 = at(4), p1 = at(6), c4 = at(8), p2 = at(10);
            CCPoint c3 { 2.f * p1.x - c2.x, 2.f * p1.y - c2.y };   // the smooth join of the second half (svg "S")
            std::vector<CCPoint> pts;
            for (int i = 0; i <= 48; ++i) pts.push_back(cubic(p0, c1, c2, p1, static_cast<float>(i) / 48.f));
            for (int i = 1; i <= 48; ++i) pts.push_back(cubic(p1, c3, c4, p2, static_cast<float>(i) / 48.f));
            auto part = firstPart(pts, progress);
            float hw = std::max(0.5f, c.width * sx * 0.5f);
            // a faint wide band under a thin bright line: the soft glow of the website's lines
            drawThickPolyline(draw, part, hw * 2.6f, { 1.f, 0.55f, 0.85f, 0.10f * alpha });
            drawThickPolyline(draw, part, hw, { 1.f, 0.82f, 0.94f, 0.42f * alpha });
        }
        ++index;
    }
}

void drawHexStrokes(CCDrawNode* draw, CCPoint center, float size, float time, float alpha) {
    if (!draw || alpha <= 0.f) return;
    float s = size / 1000.f;
    auto map = [&](float x, float y) { return CCPoint { center.x + (x - 500.f) * s, center.y - (y - 500.f) * s }; };
    struct Stroke { std::vector<CCPoint> pts; float width; ccColor4F color; float delay; bool closed; };
    auto poly = [&](std::vector<std::pair<float, float>> const& v, bool closed) {
        std::vector<CCPoint> out;
        // a closed shape starts in the middle of its first edge, so the point where it closes is a straight piece, not a notch
        if (closed) out.push_back(map((v[0].first + v[1].first) * 0.5f, (v[0].second + v[1].second) * 0.5f));
        for (size_t i = closed ? 1 : 0; i < v.size(); ++i) out.push_back(map(v[i].first, v[i].second));
        if (closed) {
            out.push_back(map(v[0].first, v[0].second));
            out.push_back(map((v[0].first + v[1].first) * 0.5f, (v[0].second + v[1].second) * 0.5f));
        }
        return out;
    };
    std::vector<Stroke> strokes;
    strokes.push_back({ poly({ { 500, 64 }, { 877.6f, 282 }, { 877.6f, 718 }, { 500, 936 }, { 122.4f, 718 }, { 122.4f, 282 } }, true), 30.f,
        { 0.07f, 0.01f, 0.05f, 0.9f }, 0.15f, true });
    strokes.push_back({ poly({ { 500, 95 }, { 850, 297 }, { 850, 703 }, { 500, 905 }, { 150, 703 }, { 150, 297 } }, true), 22.f,
        { 1.f, 0.5f, 0.82f, 1.f }, 0.30f, true });
    strokes.push_back({ poly({ { 500, 242 }, { 727, 372 }, { 727, 628 }, { 500, 758 }, { 273, 628 }, { 273, 372 } }, true), 18.f,
        { 1.f, 0.5f, 0.82f, 1.f }, 0.70f, true });
    strokes.push_back({ poly({ { 357, 513 }, { 430, 405 }, { 500, 494 }, { 572, 405 }, { 645, 508 } }, false), 30.f,
        { 1.f, 1.f, 1.f, 1.f }, 1.05f, false });
    for (auto const& st : strokes) {
        float progress = easeInOutCubic((time - st.delay) / 1.1f);
        if (progress <= 0.f) continue;
        auto part = firstPart(st.pts, progress);
        ccColor4F color = st.color;
        color.a *= alpha;
        drawThickPolyline(draw, part, st.width * s * 0.5f, color);
    }
}

void drawRing(CCDrawNode* draw, CCPoint center, float radius, float halfWidth, float alpha) {
    if (!draw || alpha <= 0.f || radius <= 0.5f) return;
    std::vector<CCPoint> pts;
    constexpr int STEPS = 72;
    for (int i = 0; i <= STEPS; ++i) {
        float a = 6.2831853f * static_cast<float>(i) / STEPS;
        pts.push_back({ center.x + radius * std::cos(a), center.y + radius * std::sin(a) });
    }
    drawThickPolyline(draw, pts, halfWidth * 2.4f, { 1.f, 0.4f, 0.8f, 0.18f * alpha });
    drawThickPolyline(draw, pts, halfWidth, { 1.f, 0.85f, 0.96f, 0.85f * alpha });
}

}   // namespace synca

namespace synca {

void drawSiteGradient(CCDrawNode* draw, float W, float H, float alpha, float topShade) {
    if (!draw || alpha <= 0.f) return;
    // the page colours of the website, from the top: #d91c8e, #8a1060, #4a0b3a, #240520, #0e0210, then black-ish
    struct Stop { float at; float r, g, b; };
    static constexpr Stop STOPS[6] = { { 0.00f, 217, 28, 142 }, { 0.09f, 138, 16, 96 }, { 0.22f, 74, 11, 58 }, { 0.38f, 36, 5, 32 },
        { 0.58f, 14, 2, 16 }, { 1.00f, 10, 2, 12 } };
    constexpr int BANDS = 96;
    for (int i = 0; i < BANDS; ++i) {
        float t = (static_cast<float>(i) + 0.5f) / BANDS;
        int s = 0;
        while (s < 4 && t > STOPS[s + 1].at) ++s;
        float u = std::clamp((t - STOPS[s].at) / (STOPS[s + 1].at - STOPS[s].at), 0.f, 1.f);
        float shade = (t < 0.4f ? topShade : 1.f);
        ccColor4F c { (STOPS[s].r + (STOPS[s + 1].r - STOPS[s].r) * u) / 255.f * shade, (STOPS[s].g + (STOPS[s + 1].g - STOPS[s].g) * u) / 255.f * shade,
            (STOPS[s].b + (STOPS[s + 1].b - STOPS[s].b) * u) / 255.f * shade, alpha };
        float y0 = H - H * static_cast<float>(i) / BANDS, y1 = H - H * static_cast<float>(i + 1) / BANDS - 0.6f;   // a hair of overlap, no seams
        std::array<CCPoint, 4> quad { CCPoint(0.f, y0), CCPoint(W, y0), CCPoint(W, y1), CCPoint(0.f, y1) };
        draw->drawPolygon(quad.data(), 4, c, 0.f, { 0.f, 0.f, 0.f, 0.f });
    }
}

}   // namespace synca
