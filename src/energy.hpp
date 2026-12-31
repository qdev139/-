#pragma once
// ENERGY (v1.0.19; a file of its own since v1.0.29): smooth bands of light. Everything here is one list of coloured triangles whose edges fade
// over one point, so no line has steps; the light in it runs along the band, two strands wind round it and sparks travel on them. It costs one
// draw call. The dials, the sliders, the switches, the power button and the stands of the gamemodes are drawn with it.
#include "synca.hpp"
#include "ui_motion.hpp"
#include <vector>
#include <cmath>
#include <algorithm>

namespace synca::energy {
    using namespace cocos2d;
    inline bool on() { return studio.fxLevel >= 1 && motion::on(motion::settings.transitions) && !motion::settings.reduced; }

    struct Vert {
        float x, y;
        ccColor4B c;   // premultiplied: alpha 0 with a colour = light that is added
    };

    // a colour with strength `a`; light = 1 adds it like a glow, 0 paints it over
    inline ccColor4B col(ccColor3B c, float a, float light = 0.f) {
        a = std::clamp(a, 0.f, 1.f);
        return { static_cast<GLubyte>(c.r * a), static_cast<GLubyte>(c.g * a), static_cast<GLubyte>(c.b * a), static_cast<GLubyte>(255.f * a * (1.f - light)) };
    }
    inline ccColor3B mix(ccColor3B a, ccColor3B b, float t) {
        t = std::clamp(t, 0.f, 1.f);
        auto m = [t](GLubyte x, GLubyte y) { return static_cast<GLubyte>(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t); };
        return { m(a.r, b.r), m(a.g, b.g), m(a.b, b.b) };
    }

    struct Mesh {
        std::vector<Vert> v;
        static constexpr float SOFT = 0.9f;
        static constexpr ccColor4B NONE { 0, 0, 0, 0 };

        void tri(CCPoint const& a, ccColor4B ca, CCPoint const& b, ccColor4B cb, CCPoint const& c, ccColor4B cc) {
            v.push_back({ a.x, a.y, ca });
            v.push_back({ b.x, b.y, cb });
            v.push_back({ c.x, c.y, cc });
        }
        void quad(CCPoint const& a, CCPoint const& b, ccColor4B cab, ccColor4B cbb, CCPoint const& a2, CCPoint const& b2, ccColor4B ca2, ccColor4B cb2) {
            tri(a, cab, b, cbb, a2, ca2);
            tri(b, cbb, b2, cb2, a2, ca2);
        }
        // a band along a line: at(t, off) = the point at t, `off` to its side; half(t) = half its width, tone(t) its colour. The edge fades over `soft`
        template <class At, class Half, class Tone>
        void band(std::vector<float> const& ts, At const& at, Half const& half, Tone const& tone, float soft = SOFT) {
            CCPoint last[4];
            ccColor4B lastTone = NONE;
            for (size_t i = 0; i < ts.size(); ++i) {
                float t = ts[i], h = half(t), in = std::max(0.f, h - soft * 0.5f), out = h + soft * 0.5f;
                CCPoint now[4] = { at(t, -out), at(t, -in), at(t, in), at(t, out) };
                ccColor4B c = tone(t);
                if (i) {
                    quad(last[0], now[0], NONE, NONE, last[1], now[1], lastTone, c);
                    quad(last[1], now[1], lastTone, c, last[2], now[2], lastTone, c);
                    quad(last[2], now[2], lastTone, c, last[3], now[3], NONE, NONE);
                }
                for (int k = 0; k < 4; ++k) last[k] = now[k];
                lastTone = c;
            }
        }
        // a round light: bright in the middle, gone at r
        void light(CCPoint const& at, float r, ccColor4B c, int sides = 10) {
            for (int i = 0; i < sides; ++i) {
                float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides), b = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(sides);
                tri(at, c, at + CCPoint(std::cos(a) * r, std::sin(a) * r), NONE, at + CCPoint(std::cos(b) * r, std::sin(b) * r), NONE);
            }
        }
        void disc(CCPoint const& at, float r, ccColor4B c, int sides = 18) {
            float in = std::max(0.f, r - SOFT * 0.5f), out = r + SOFT * 0.5f;
            for (int i = 0; i < sides; ++i) {
                float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides), b = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(sides);
                CCPoint da(std::cos(a), std::sin(a)), db(std::cos(b), std::sin(b));
                tri(at, c, at + da * in, c, at + db * in, c);
                quad(at + da * in, at + db * in, c, c, at + da * out, at + db * out, NONE, NONE);
            }
        }
        // a small four-point star
        void spark(CCPoint const& at, float r, float turn, ccColor4B c) {
            for (int i = 0; i < 4; ++i) {
                float a = turn + 1.5707963f * static_cast<float>(i);
                CCPoint tip(std::cos(a) * r, std::sin(a) * r), side(-std::sin(a) * r * 0.2f, std::cos(a) * r * 0.2f);
                tri(at + side, c, at + tip, NONE, at - side, c);
            }
        }
        void draw(CCNode* node) const {
            if (v.empty()) return;
            node->getShaderProgram()->use();
            node->getShaderProgram()->setUniformsForBuiltins();
            ccGLBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position | kCCVertexAttribFlag_Color);
            glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), &v[0].x);
            glVertexAttribPointer(kCCVertexAttrib_Color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vert), &v[0].c);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(v.size()));
        }
    };

    // even steps from a to b with every corner of a hexagon (sixths) in between, so its points stay sharp
    inline void steps(std::vector<float>& out, float a, float b, int n, bool corners) {
        out.clear();
        for (int i = 0; i <= n; ++i) {
            float t = a + (b - a) * static_cast<float>(i) / static_cast<float>(std::max(1, n));
            if (corners && !out.empty()) {
                float c = std::ceil(out.back() * 6.f + 1e-4f) / 6.f;
                if (c < t - 1e-4f) out.push_back(c);
            }
            out.push_back(t);
        }
    }

    // THE TRAIL of a dial or a slider, up to `shown` (0..1) of a line that is `length` points long. The point: at(t, off)
    template <class At>
    void trail(Mesh& m, At const& at, float length, float shown, float half, bool corners, float time, bool alive, float wind = 0.f, bool track = true) {
        float tight = wind > 0.f ? wind / 6.f : 1.f;   // (a small slider: the strands and sparks stay closer to it)
        static std::vector<float> ts;
        auto a = themeColor({ 255, 74, 178 }), b = themeColor({ 150, 74, 255 }), hot = themeColor({ 255, 206, 240 });
        steps(ts, 0.f, 1.f, corners ? 12 : 24, corners);
        if (track) m.band(ts, at, [&](float) { return half; }, [&](float) { return col({ 255, 255, 255 }, 0.12f); });
        if (shown < 0.003f) return;
        float len = length * shown;
        auto base = [&](float t) { return mix(a, b, t * 0.85f); };
        // how hot the band is at a place: two waves of light that run to the knob, one slow and wide, one quick and thin
        auto heat = [&](float t) {
            if (!alive) return 0.f;
            float s = t * length;
            float w = 0.5f + 0.5f * std::sin(s * 0.040f - time * 4.6f), q = 0.5f + 0.5f * std::sin(s * 0.108f - time * 9.0f + 1.7f * std::sin(time * 0.7f));
            return std::pow(w, 5.f) * 0.75f + std::pow(q, 9.f) * 0.45f;
        };
        // the two strands: their side is a sine, their depth the cosine: behind the band first, in front of it at the end
        float reach = half + (wind > 0.f ? wind : corners ? 8.f : 6.f);
        auto strand = [&](int which, bool front) {
            int n = std::max(4, static_cast<int>(len / 3.4f));
            static std::vector<float> run;
            auto phase = [&](float t) { return t * length * (corners ? 0.074f : 0.090f) * (which ? -1.f : 1.f) - time * (which ? 3.3f : 4.1f) + static_cast<float>(which) * 2.2f; };
            auto calm = [&](float t) { return std::clamp(t * length / 34.f, 0.f, 1.f) * std::clamp((shown - t) * length / 22.f, 0.f, 1.f); };
            auto side = [&](float t, float off) { return at(t, std::sin(phase(t)) * reach * calm(t) + off); };
            auto depth = [&](float t) { return std::cos(phase(t)) * (which ? -1.f : 1.f); };
            auto tone = which ? themeColor({ 196, 128, 255 }) : themeColor({ 255, 168, 230 });
            auto flush = [&] {
                if (run.size() > 1) {
                    m.band(run, side, [&](float t) { return 0.75f + 0.55f * std::max(0.f, depth(t)); },
                        [&](float t) { return col(mix(tone, hot, std::max(0.f, depth(t)) * 0.6f), (front ? 0.30f + 0.65f * std::max(0.f, depth(t)) : 0.30f) * calm(t), front ? 0.35f : 0.f); });
                }
                run.clear();
            };
            run.clear();
            for (int i = 0; i <= n; ++i) {
                float t = shown * static_cast<float>(i) / static_cast<float>(n);
                if (corners && !run.empty()) {
                    float c = std::ceil(run.back() * 6.f + 1e-4f) / 6.f;
                    if (c < t - 1e-4f) run.push_back(c);
                }
                run.push_back(t);
                if ((depth(t) >= 0.f) != front) flush();
            }
            flush();
        };
        if (alive) for (int k = 0; k < 2; ++k) strand(k, false);
        steps(ts, 0.f, shown, std::max(3, static_cast<int>(len / 6.f)), corners);
        // its glow, then the band, then the light line in its middle
        float breath = alive ? 0.85f + 0.15f * std::sin(time * 2.1f) : 0.85f;
        // (a small slider's glow grows out of its left end instead of starting with a hard edge)
        m.band(ts, at, [&](float) { return half; }, [&](float t) { return col(base(t), (0.20f + 0.14f * heat(t)) * breath * (wind > 0.f ? std::clamp(t * length / 16.f, 0.f, 1.f) : 1.f), 1.f); }, half * 2.f + 16.f);
        m.band(ts, at, [&](float t) { return half + 0.9f * heat(t); }, [&](float t) { return col(mix(base(t), hot, 0.75f * heat(t)), 1.f); });
        m.disc(at(0.f, 0.f), half, col(mix(a, hot, 0.75f * heat(0.f)), 1.f));
        m.band(ts, at, [&](float t) { return half * (0.18f + 0.30f * heat(t)); }, [&](float t) { return col(hot, 0.34f + 0.60f * heat(t), 0.5f); }, half * 0.6f);
        if (!alive) return;
        for (int k = 0; k < 2; ++k) strand(k, true);
        // sparks on their way to the knob, winding round the band
        int count = std::clamp(static_cast<int>(len / 38.f), 2, 20);
        for (int i = 0; i < count; ++i) {
            float seed = std::fmod(static_cast<float>(i) * 0.61803f, 1.f);
            float u = std::fmod(seed + time * (0.10f + 0.09f * std::fmod(seed * 7.3f, 1.f)) * 320.f / std::max(120.f, len), 1.f);
            float turn = time * (2.4f + 2.f * seed) + seed * 40.f, fade = std::sin(u * 3.14159f);
            float off = std::sin(turn) * (reach + (3.f + 5.f * seed) * tight), near1 = 0.5f + 0.5f * std::cos(turn);
            auto p = at(u * shown, off);
            float size = (1.6f + 2.2f * seed) * (0.6f + 0.6f * near1);
            m.light(p, size * 2.4f, col(base(u * shown), 0.55f * fade * (0.4f + 0.6f * near1), 1.f), 8);
            m.spark(p, size * 2.2f, turn * 0.5f, col(hot, 0.95f * fade * (0.35f + 0.65f * near1), 0.4f));
        }
        // and a few that circle the knob
        CCPoint knob = at(shown, 0.f);
        for (int i = 0; i < 5; ++i) {
            float seed = static_cast<float>(i) / 5.f, turn = time * 2.7f + seed * 6.2831853f;
            CCPoint p = knob + CCPoint(std::cos(turn) * (17.f + 3.f * std::sin(time * 1.9f + seed * 9.f)) * tight, std::sin(turn) * (9.f + 5.f * std::sin(time * 1.3f)) * tight);
            m.light(p, 4.6f, col(base(shown), 0.6f, 1.f), 8);
            m.spark(p, 4.2f, turn, col(hot, 0.9f, 0.4f));
        }
    }

    // A LOOP OF LIGHT round something closed (at(0) = at(1)); every wave in it fits a whole number of times, so there is no seam. `power` 0..1
    template <class At>
    void loop(Mesh& m, At const& at, float half, float time, bool alive, float power, int winds = 6, float wind = 4.f) {
        constexpr float TAU = 6.2831853f;
        static std::vector<float> ts;
        auto a = themeColor({ 255, 74, 178 }), b = themeColor({ 150, 74, 255 }), hot = themeColor({ 255, 214, 244 });
        steps(ts, 0.f, 1.f, 72, true);
        auto base = [&](float t) { return mix(a, b, 0.5f - 0.5f * std::cos(TAU * t)); };
        auto heat = [&](float t) {
            if (!alive) return 0.35f;
            float w = 0.5f + 0.5f * std::sin(TAU * 2.f * t - time * 3.4f), q = 0.5f + 0.5f * std::sin(TAU * 5.f * t - time * 6.1f);
            return std::pow(w, 4.f) * 0.8f + std::pow(q, 9.f) * 0.4f;
        };
        m.band(ts, at, [&](float) { return half; }, [&](float) { return col({ 255, 255, 255 }, 0.10f + 0.04f * power); });
        if (power < 0.01f) return;
        auto strand = [&](int which) {
            float dir = which ? -1.f : 1.f;
            auto phase = [&](float t) { return TAU * static_cast<float>(winds) * t * dir - time * (which ? 2.6f : 3.3f) + static_cast<float>(which) * 2.2f; };
            auto tone = which ? themeColor({ 196, 128, 255 }) : themeColor({ 255, 168, 230 });
            m.band(ts, [&](float t, float off) { return at(t, std::sin(phase(t)) * wind + off); }, [&](float t) { return 0.45f + 0.45f * std::max(0.f, std::cos(phase(t))); },
                [&](float t) { return col(mix(tone, hot, 0.5f * std::max(0.f, std::cos(phase(t)))), (0.24f + 0.60f * std::max(0.f, std::cos(phase(t)))) * power, 0.35f); });
        };
        m.band(ts, at, [&](float) { return half; }, [&](float t) { return col(base(t), (0.18f + 0.26f * heat(t)) * power, 1.f); }, half * 2.f + 11.f);
        if (alive) strand(1);
        m.band(ts, at, [&](float t) { return half * (0.75f + 0.5f * heat(t)); }, [&](float t) { return col(mix(base(t), hot, 0.8f * heat(t)), power); });
        if (!alive) return;
        strand(0);
        for (int i = 0; i < 9; ++i) {
            float seed = std::fmod(static_cast<float>(i) * 0.61803f, 1.f), u = std::fmod(seed + time * (0.10f + 0.10f * std::fmod(seed * 7.3f, 1.f)), 1.f), turn = time * (2.f + 2.f * seed) + seed * 40.f;
            auto p = at(u, std::sin(turn) * (wind + 3.f));
            float size = 1.1f + 1.3f * seed, near1 = 0.55f + 0.45f * std::cos(turn);
            m.light(p, size * 2.6f, col(base(u), 0.6f * near1 * power, 1.f), 8);
            m.spark(p, size * 2.2f, turn * 0.5f, col(hot, 0.95f * near1 * power, 0.4f));
        }
    }
}