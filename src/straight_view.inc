// THE PREVIEW OF THE STRAIGHT FLY PAGE (menu.cpp includes this, v1.0.12): a small tunnel with the line, the allowed drift and every click, and your
// own ship that flies through it after each setting you change. What it flies is worked out by the assist itself (straight::rehearse), not drawn
// by hand: the faint line is the same made-up player without the assist.
namespace straightview {
    class Flight : public CCNode {
        view::Light* m_back = nullptr;    // the tunnel (drawn once a change)
        view::Light* m_front = nullptr;   // the way flown so far
        CCNode* m_ship = nullptr;
        CCLabelBMFont* m_result = nullptr;
        CCLabelBMFont* m_tip = nullptr;
        straight::Rehearsal m_run;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f, m_ask = -1.f;
        int m_last = -1;
        bool m_auto = false;
        static constexpr float FLY = 2.8f, REST = 4.5f, VIEW = 150.f;   // seconds, seconds, units shown from the floor to the ceiling

        float left() const { return 16.f; }
        float right() const { return m_w - 16.f; }
        float low() const { return 88.f; }
        float high() const { return m_h - 46.f; }
        float scale() const { return (high() - low()) / VIEW; }
        CCPoint at(float tick, float y) const {
            float n = std::max(1.f, static_cast<float>(m_run.room.size() - 1));
            return CCPoint(left() + (right() - left()) * tick / n, (low() + high()) * 0.5f + y * scale());
        }

        // what the setting you touched last does, in one sentence
        static char const* tipOf(int which) {
            switch (which) {
                case 0: return "Center strength: how long a click may wait to bring you back to the line. 100% = up to 12 ticks.";
                case 1: return "Dead zone: a wait shorter than this is skipped, the click goes at once (white dots).";
                case 2: return "Tight gap size: the assist starts where the tunnel is smaller than this (there the line begins).";
                case 3: return "Allowed drift: the soft band round the line. Inside it the ship is mostly left alone.";
                case 4: return "Line height: moves the line up or down inside the tunnel. 0 = the middle.";
                case 5: return "Look ahead: how far in front the assist looks at the walls.";
                case 6: return "Ship clicks a second: how fast 'Switch the ship for me' clicks. More clicks = a straighter way.";
                case 7: return "Center me in tight gaps: YOU click, and each click waits a few ticks so that you stay on the line.";
                case 8: return "Switch the ship for me: the assist clicks by itself in tight gaps. You only fly the open parts.";
                default: return "Change a setting and your ship flies through with it.";
            }
        }

        void drawBack() {
            auto& m = m_back->mesh;
            m.v.clear();
            auto const& r = m_run;
            int n = static_cast<int>(r.room.size());
            if (n < 8) return;
            using namespace view;
            auto pink = good(), blue = early();
            auto box = [&](float y0, float y1, ccColor4B a, ccColor4B b) { quad4(m, CCPoint(left(), y0), a, CCPoint(right(), y0), a, CCPoint(right(), y1), b, CCPoint(left(), y1), b); };
            float mid = (low() + high()) * 0.5f;
            box(low(), mid, col(NIGHT, 0.92f), col(view::mix(NIGHT, blue, 0.16f), 0.92f));
            box(mid, high(), col(view::mix(NIGHT, blue, 0.16f), 0.92f), col(NIGHT, 0.92f));
            constexpr int STEP = 2, SOFT = 5;
            float half = r.body * 0.5f;
            // the walls, without the steps of the single ticks
            std::vector<CCPoint> floor, roof;
            for (int t = 0;; t = std::min(n - 1, t + STEP)) {
                float lo = 0.f, hi = 0.f;
                int count = 0;
                for (int j = std::max(0, t - SOFT); j <= std::min(n - 1, t + SOFT); ++j, ++count) {
                    lo += std::max(low(), at(0.f, r.room[static_cast<size_t>(j)].first - half).y);
                    hi += std::min(high(), at(0.f, r.room[static_cast<size_t>(j)].second + half).y);
                }
                float x = at(static_cast<float>(t), 0.f).x;
                floor.push_back(CCPoint(x, lo / static_cast<float>(count)));
                roof.push_back(CCPoint(x, hi / static_cast<float>(count)));
                if (t == n - 1) break;
            }
            for (int side = 0; side < 2; ++side) {
                auto const& w = side ? roof : floor;
                float out = side ? high() : low();
                auto deep = col(view::mix(NIGHT, pink, 0.10f), 1.f), lit = col(view::mix(NIGHT, pink, 0.46f), 1.f);
                for (size_t i = 0; i + 1 < w.size(); ++i) quad4(m, CCPoint(w[i].x, out), deep, CCPoint(w[i + 1].x, out), deep, w[i + 1], lit, w[i], lit);
                path(m, w, 1.f, [&](float) { return col(pink, 0.42f, 1.f); }, 15.f);
                path(m, w, 1.f, [&](float) { return col(view::mix(pink, WHITE, 0.45f), 1.f); });
            }
            // the allowed drift, then the line itself (dashes)
            std::vector<CCPoint> line;
            auto flush = [&] {
                float d = std::max(1.2f, static_cast<float>(studio.sfDrift) * 0.5f * scale());
                path(m, line, d, [&](float) { return col(blue, 0.26f); }, 3.f);
                path(m, line, d, [&](float) { return col(blue, 0.28f, 1.f); }, d * 2.f + 12.f);
                for (size_t i = 0; i + 5 < line.size(); i += 8) path(m, { line[i], line[i + 2], line[i + 5] }, 0.7f, [&](float) { return col(WHITE, 0.85f); });
                line.clear();
            };
            for (int t = 0; t < n; t += STEP) {
                float y = r.line[static_cast<size_t>(t)];
                if (std::isnan(y)) flush();
                else line.push_back(at(static_cast<float>(t), y));
            }
            flush();
            path(m, way(r.alone, static_cast<float>(n - 1)), 0.8f, [&](float) { return col(view::late(), 0.62f); });
        }

        // a flight as points, up to this tick
        std::vector<CCPoint> way(std::vector<float> const& y, float upTo) const {
            std::vector<CCPoint> p;
            int last = static_cast<int>(upTo);
            for (int t = 0; t <= last; t += 2) p.push_back(at(static_cast<float>(t), y[static_cast<size_t>(t)]));
            if (last >= 1 && last + 1 < static_cast<int>(y.size())) {
                float u = upTo - static_cast<float>(last);
                p.push_back(at(upTo, y[static_cast<size_t>(last)] * (1.f - u) + y[static_cast<size_t>(last + 1)] * u));
            }
            return p;
        }

        void legend() {
            ccColor3B colors[] = { view::WHITE, view::early(), view::good(), view::late() };
            float x = left(), room = (right() - left()) / 4.f;
            for (auto const& c : colors) {
                view::gem(m_back->mesh, CCPoint(x + 5.f, 68.f), 4.6f, c);
                x += room;
            }
        }

        void rebuild() {
            m_run = straight::rehearse(m_auto);
            drawBack();
            legend();
            m_t = 0.f;
            bool on = m_auto ? studio.shipGuard : studio.sfOn;
            std::string text = fmt::format("{}: {:.1f}   {}: {:.1f}", synca::trText("Off the line with it"), m_run.offWith, synca::trText("without"), m_run.offAlone);
            if (!m_auto) text += fmt::format("   {}: {}/{}", synca::trText("clicks moved"), m_run.moved, m_run.moved + m_run.kept);
            if (!on) text = synca::trText("This one is OFF now. With it on:") + " " + text;
            m_result->setString(text.c_str());
            synca::fitLabel(m_result, m_w - 32.f, 24.f, 1.6f, 0.4f, false);
            m_result->setAnchorPoint({ 0.f, 0.5f });
            m_tip->setString(synca::trText(tipOf(m_last)).c_str());
            synca::fitLabel(m_tip, m_w - 32.f, 24.f, 1.6f, 0.4f, false);
            m_tip->setAnchorPoint({ 0.f, 0.5f });
        }

        // your way so far: light that is brightest at the ship, a stone at every click
        void drawFront(float upTo) {
            using namespace view;
            auto const& r = m_run;
            auto& m = m_front->mesh;
            m.v.clear();
            auto flown = way(r.with, upTo);
            auto pink = good();
            float now = std::min(1.f, m_t / FLY);
            path(m, flown, 1.2f, [&](float t) { return col(pink, 0.22f + 0.38f * t * t * (now < 1.f ? 1.f : 0.4f), 1.f); }, 15.f);
            path(m, flown, 1.3f, [&](float t) { return col(view::mix(pink, WHITE, now < 1.f ? 0.15f + 0.6f * std::pow(t, 8.f) : 0.2f), 1.f); });
            for (auto const& dot : r.dots) {
                if (static_cast<float>(dot.t) > upTo || std::isnan(r.line[static_cast<size_t>(dot.t)])) continue;
                // pink = the assist moved (or made) this click, white = it went at once
                float fresh = still() ? 0.f : std::max(0.f, 1.f - (upTo - static_cast<float>(dot.t)) / 26.f);
                auto p = at(static_cast<float>(dot.t), r.with[static_cast<size_t>(dot.t)]);
                auto c = dot.assist ? pink : WHITE;
                if (fresh > 0.f) hexPart(m, p, 4.f + 13.f * (1.f - fresh), 0.7f, 0.f, 1.f, [&](float) { return col(c, fresh); });
                gem(m, p, (dot.down ? 4.4f : 3.f) + 2.f * fresh, c);
            }
            if (now >= 1.f || flown.empty() || still()) return;
            // the ship's fire
            auto tail = flown.back() + CCPoint(-14.f, 0.f);
            m.light(tail, 26.f, col(pink, 0.5f, 1.f));
            for (int i = 0; i < 7; ++i) {
                float u = std::fmod(m_t * 2.2f + static_cast<float>(i) * 0.37f, 1.f);
                m.spark(tail + CCPoint(-34.f * u, 7.f * std::sin(static_cast<float>(i) * 2.3f + m_t * 9.f) * u), 6.f * (1.f - u), m_t * 5.f, col(view::mix(pink, WHITE, 0.6f), 1.f - u, 0.4f));
            }
        }

    public:
        static Flight* create(float w, float h) {
            auto* f = view::made(new Flight());
            f->m_w = w;
            f->m_h = h;
            f->m_auto = studio.shipGuard && !studio.sfOn;
            f->m_back = view::Light::create();
            f->addChild(f->m_back, 1);
            f->m_front = view::Light::create();
            f->addChild(f->m_front, 2);
            auto text = [&](float y, ccColor3B color) {
                auto* l = CCLabelBMFont::create(" ", synca::fontBody());
                l->setUserData(reinterpret_cast<void*>(1));
                l->setAnchorPoint({ 0.f, 0.5f });
                l->setPosition({ 16.f, y });
                l->setColor(color);
                f->addChild(l, 4);
                return l;
            };
            f->m_result = text(43.f, { 255, 240, 250 });
            f->m_tip = text(19.f, { 224, 190, 226 });
            char const* names[] = { "The line", "Allowed drift", "Your way with the assist", "Without the assist" };
            float room = (w - 32.f) / 4.f;
            for (int i = 0; i < 4; ++i) {
                auto* l = CCLabelBMFont::create(synca::trText(names[i]).c_str(), synca::fontBody());
                l->setUserData(reinterpret_cast<void*>(1));
                synca::fitLabel(l, room - 20.f, 20.f, 1.4f, 0.4f, false);
                l->setAnchorPoint({ 0.f, 0.5f });
                l->setPosition({ 16.f + room * static_cast<float>(i) + 14.f, 68.f });
                l->setColor({ 236, 214, 238 });
                f->addChild(l, 4);
            }
            // your ship with your cube in it
            f->m_ship = synca::shipIconNode();
            f->m_ship->setScale(f->scale());
            f->m_ship->setVisible(false);
            f->addChild(f->m_ship, 3);
            f->rebuild();
            return f;
        }

        // a setting changed: which one (0..6 the sliders, 7 / 8 the two switches). The ship starts a moment after your hand rests
        void changed(int which) {
            m_last = which;
            if (which == 6 || which == 8) m_auto = true;
            else if (which == 0 || which == 1 || which == 7) m_auto = false;
            m_ask = 0.22f;
        }

        void update(float dt) override {
            dt = std::min(dt, 0.05f);
            if (m_ask > 0.f) {
                m_ask -= dt;
                if (m_ask <= 0.f) rebuild();
            }
            int n = static_cast<int>(m_run.with.size());
            if (n < 8) return;
            if (view::still()) {   // (no animations: the finished flight, the ship at its end)
                drawFront(static_cast<float>(n - 1));
                m_ship->setVisible(true);
                m_ship->setPosition(at(static_cast<float>(n) * 0.94f, m_run.with[static_cast<size_t>(n * 94 / 100)]));
                return;
            }
            m_t += dt;
            if (m_t > FLY + REST) m_t = 0.f;
            float place = m_t / FLY * static_cast<float>(n - 1);
            int now = std::clamp(static_cast<int>(place), 0, n - 1);
            drawFront(std::min(place, static_cast<float>(n - 1)));
            bool flies = m_t <= FLY;
            m_ship->setVisible(flies);
            if (!flies) return;
            float u = place - static_cast<float>(now), a = m_run.with[static_cast<size_t>(now)], b = m_run.with[static_cast<size_t>(std::min(n - 1, now + 1))];
            m_ship->setPosition(at(place, a + (b - a) * u));
            float tilt = m_run.tilt[static_cast<size_t>(now)];
            float want = -std::atan(tilt) * 57.29578f;
            m_ship->setRotation(m_ship->getRotation() + (want - m_ship->getRotation()) * std::min(1.f, dt * 14.f));
        }
    };
}
