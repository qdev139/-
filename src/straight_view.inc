// THE PREVIEW OF THE STRAIGHT FLY PAGE (menu.cpp includes this, v1.0.12): a small tunnel with the line, the allowed drift and every click, and your
// own ship that flies through it after each setting you change. What it flies is worked out by the assist itself (straight::rehearse), not drawn
// by hand: the faint line is the same made-up player without the assist.
namespace straightview {
    class Flight : public CCNode {
        CCDrawNode* m_back = nullptr;    // the tunnel (drawn once a change)
        CCDrawNode* m_front = nullptr;   // the way flown so far
        CCNode* m_ship = nullptr;
        CCLabelBMFont* m_result = nullptr;
        CCLabelBMFont* m_tip = nullptr;
        straight::Rehearsal m_run;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f, m_ask = -1.f;
        int m_drawn = -1, m_last = -1;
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
            m_back->clear();
            auto const& r = m_run;
            int n = static_cast<int>(r.room.size());
            if (n < 8) return;
            ccColor4F none { 0.f, 0.f, 0.f, 0.f };
            auto pink = view::good();
            // (full colours, each piece a little over the next one: half clear pieces show their seams as stripes)
            ccColor3B dark { 14, 5, 16 }, wall = view::mix(dark, pink, 0.24f), soft = view::mix(dark, view::early(), 0.42f);
            m_back->drawRect(CCPoint(left(), low()), CCPoint(right(), high()), view::tone(wall, 1.f), 0.f, none);
            auto quad = [&](CCPoint a, CCPoint b, CCPoint c, CCPoint d, ccColor3B color) {
                CCPoint v[4] = { a, b, c, d };
                m_back->drawPolygon(v, 4, view::tone(color, 1.f), 0.f, none);
            };            constexpr int STEP = 4;
            constexpr float OVER = 0.6f;
            float half = r.body * 0.5f, drift = static_cast<float>(studio.sfDrift) * 0.5f;
            for (int t = 0; t + 1 < n; t += STEP) {
                int u = std::min(n - 1, t + STEP);
                auto [lo, hi] = r.room[static_cast<size_t>(t)];
                float floorY = std::max(low(), at(0.f, lo - half).y), roofY = std::min(high(), at(0.f, hi + half).y);
                float x1 = at(static_cast<float>(t), 0.f).x, x2 = at(static_cast<float>(u), 0.f).x;
                x2 = std::min(right(), x2 + OVER);
                quad(CCPoint(x1, floorY), CCPoint(x2, floorY), CCPoint(x2, roofY), CCPoint(x1, roofY), dark);
                m_back->drawRect(CCPoint(x1, floorY - 1.4f), CCPoint(x2, floorY), view::tone(pink, 0.85f), 0.f, none);
                m_back->drawRect(CCPoint(x1, roofY), CCPoint(x2, roofY + 1.4f), view::tone(pink, 0.85f), 0.f, none);
                float a = r.line[static_cast<size_t>(t)], b = r.line[static_cast<size_t>(u)];
                if (std::isnan(a)) continue;
                if (std::isnan(b)) b = a;
                // the allowed drift, then the line itself (dashes)
                float d = std::max(0.8f, drift * scale());
                CCPoint p = at(static_cast<float>(t), a), q = at(static_cast<float>(u), b);
                float end = std::min(right(), q.x + OVER);
                quad(CCPoint(p.x, p.y - d), CCPoint(end, q.y - d), CCPoint(end, q.y + d), CCPoint(p.x, p.y + d), soft);
            }
            for (int t = 0; t + STEP < n; t += STEP) {   // the line itself (dashes, over the band)
                float a = r.line[static_cast<size_t>(t)], b = r.line[static_cast<size_t>(t + STEP)];
                if (!std::isnan(a) && !std::isnan(b) && (t / STEP) % 3 != 2) m_back->drawSegment(at(static_cast<float>(t), a), at(static_cast<float>(t + STEP), b), 0.8f, view::tone({ 255, 255, 255 }, 0.6f));
            }            for (int t = 0; t + 3 < n; t += 3) m_back->drawSegment(at(static_cast<float>(t), r.alone[static_cast<size_t>(t)]), at(static_cast<float>(t + 3), r.alone[static_cast<size_t>(t + 3)]), 0.8f, view::tone(view::late(), 0.6f));
        }

        void legend() {
            struct Part { char const* text; ccColor3B color; };
            Part parts[] = { { "The line", { 255, 255, 255 } }, { "Allowed drift", view::early() }, { "Your way with the assist", view::good() }, { "Without the assist", view::late() } };
            float x = left(), room = (right() - left()) / 4.f;
            for (auto const& p : parts) {
                m_back->drawDot(CCPoint(x + 5.f, 68.f), 3.6f, view::tone(p.color, 0.95f));
                x += room;
            }
        }

        void rebuild() {
            m_run = straight::rehearse(m_auto);
            drawBack();
            legend();
            m_t = 0.f;
            m_drawn = -1;
            m_front->clear();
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

        void drawFront(int upTo) {
            auto const& r = m_run;
            for (int t = std::max(0, m_drawn); t < upTo; ++t) {
                m_front->drawSegment(at(static_cast<float>(t), r.with[static_cast<size_t>(t)]), at(static_cast<float>(t + 1), r.with[static_cast<size_t>(t + 1)]), 1.3f, view::tone(view::good(), 0.95f));
                for (auto const& dot : r.dots) {
                    if (dot.t != t || std::isnan(r.line[static_cast<size_t>(t)])) continue;
                    // pink = the assist moved (or made) this click, white = it went at once
                    m_front->drawDot(at(static_cast<float>(t), r.with[static_cast<size_t>(t)]), dot.down ? 3.4f : 2.4f, view::tone(dot.assist ? view::good() : ccColor3B { 255, 255, 255 }, 1.f));
                }
            }
            m_drawn = std::max(m_drawn, upTo);
        }

    public:
        static Flight* create(float w, float h) {
            auto* f = view::made(new Flight());
            f->m_w = w;
            f->m_h = h;
            f->m_auto = studio.shipGuard && !studio.sfOn;
            f->m_back = CCDrawNode::create();
            f->addChild(f->m_back, 1);
            f->m_front = CCDrawNode::create();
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
                if (m_drawn < n - 1) drawFront(n - 1);
                m_ship->setVisible(true);
                m_ship->setPosition(at(static_cast<float>(n) * 0.94f, m_run.with[static_cast<size_t>(n * 94 / 100)]));
                return;
            }
            m_t += dt;
            if (m_t > FLY + REST) {
                m_t = 0.f;
                m_drawn = -1;
                m_front->clear();
            }
            float place = m_t / FLY * static_cast<float>(n - 1);
            int now = std::clamp(static_cast<int>(place), 0, n - 1);
            if (now > m_drawn) drawFront(std::min(now, n - 1));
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
