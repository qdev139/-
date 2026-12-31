// THE PIECES OF THE CLICK GRAPH AND THE STAGE BANDS (menu.cpp includes this): numbers that count up, the early / late chart, the hexagon
// radar, the level chart, a hexagon ring that fills, and the timeline of the stage bands. All of them only draw (the timeline can be dragged).

namespace view {
    // the point at `t` (0..1) of the way round a hexagon that stands on its point, from the top, clockwise
    inline CCPoint hexAt(float t, float r) {
        t = (t - std::floor(t)) * 6.f;
        int side = std::min(5, static_cast<int>(t));
        float f = t - static_cast<float>(side);
        auto corner = [&](int i) {
            float a = 1.5707963f - 1.0471976f * static_cast<float>(i);
            return CCPoint(std::cos(a) * r, std::sin(a) * r);
        };
        CCPoint a = corner(side), b = corner(side + 1);
        return CCPoint(a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f);
    }
    inline ccColor4F tone(ccColor3B c, float a) { return neonPremul({ c.r / 255.f, c.g / 255.f, c.b / 255.f, a }); }
    inline ccColor3B mix(ccColor3B a, ccColor3B b, float t) {
        auto m = [t](GLubyte x, GLubyte y) { return static_cast<GLubyte>(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t); };
        return { m(a.r, b.r), m(a.g, b.g), m(a.b, b.b) };
    }
    inline float ease(float t) {
        t = std::clamp(t, 0.f, 1.f);
        return 1.f - std::pow(1.f - t, 4.f);
    }
    inline bool still() { return !motion::on(motion::settings.transitions); }
    // colours: early = violet, on time = the theme's pink, late = amber
    inline ccColor3B good() { return themeColor({ 255, 92, 194 }); }
    inline ccColor3B early() {   // the theme's colour turned round the colour wheel by a sixth
        auto c = good();
        float r = c.r / 255.f, g = c.g / 255.f, b = c.b / 255.f, high = std::max({ r, g, b }), low = std::min({ r, g, b }), d = high - low;
        if (d < 0.05f) return { 150, 150, 170 };
        float h = high == r ? (g - b) / d : high == g ? 2.f + (b - r) / d : 4.f + (r - g) / d;
        h = h - 1.05f + 12.f;
        auto part = [&](float n) {
            float k = std::fmod(n + h, 6.f);
            return static_cast<GLubyte>(255.f * (high - d * std::clamp(std::min(k, 4.f - k), 0.f, 1.f)));
        };
        return { part(5.f), part(3.f), part(1.f) };
    }
    inline ccColor3B late() { return { 255, 190, 92 }; }

    template <class T>
    T* made(T* node) {
        if (!node->init()) {
            delete node;
            return nullptr;
        }
        node->autorelease();
        node->scheduleUpdate();
        return node;
    }

    // a number that counts up to its value
    class Count : public CCNode {
        CCLabelBMFont* m_label = nullptr;
        std::function<std::string(double)> m_text;
        double m_to = 0.0;
        float m_t = 0.f, m_delay = 0.f, m_w = 0.f;
        bool m_done = false;
        void show(double v) {
            m_label->setString(m_text(v).c_str());
            synca::fitLabel(m_label, m_w, 44.f, 1.f, 0.36f, false);
            m_label->setAnchorPoint({ 0.f, 0.5f });
        }
    public:
        static Count* create(double to, float w, ccColor3B color, float delay, std::function<std::string(double)> text) {
            auto* c = made(new Count());
            c->m_label = CCLabelBMFont::create("0", synca::fontTitle());
            c->m_label->setColor(color);
            c->m_label->setUserData(reinterpret_cast<void*>(1));
            c->addChild(c->m_label);
            c->m_to = to;
            c->m_w = w;
            c->m_delay = still() ? -9.f : delay;
            c->m_text = std::move(text);
            c->show(still() ? to : 0.0);
            return c;
        }
        void update(float dt) override {
            if (m_done) return;
            m_t += dt;
            float k = ease((m_t - m_delay) / 0.9f);
            if (m_t - m_delay >= 0.9f) k = 1.f, m_done = true;
            show(m_to * static_cast<double>(k));
        }
    };

    // the mouse in this node's own points, or far away
    inline CCPoint mouseIn(CCNode* node) {
#ifdef GEODE_IS_MOBILE
        (void)node;
        return CCPoint(-9999.f, -9999.f);
#else
        return node->convertToNodeSpace(geode::cocos::getMousePos());
#endif
    }

    // YOUR CLICKS: how many ticks early each of them was. The bright line is the perfect moment; what came too late stands right of it
    class EarlyChart : public CCNode {
        CCDrawNode* m_draw = nullptr;
        CCLabelBMFont* m_tip = nullptr;
        std::array<uint32_t, clickstats::EARLY> m_hist {};
        uint32_t m_late = 0;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f, m_hot = -1.f;
        int m_over = -2;
        float lineX() const { return m_w * 0.82f; }
        float step() const { return (lineX() - 8.f) / static_cast<float>(clickstats::EARLY); }
        // a bar whose top comes to a point
        void bar(float x, float w, float h, ccColor3B c, float a) {
            float tip = std::min(w * 0.5f, h * 0.5f);
            CCPoint v[5] = { CCPoint(x, 0.f), CCPoint(x + w, 0.f), CCPoint(x + w, h - tip), CCPoint(x + w / 2.f, h), CCPoint(x, h - tip) };
            m_draw->drawPolygon(v, 5, tone(c, a), 0.f, tone(c, 0.f));
        }
    public:
        static EarlyChart* create(float w, float h, clickstats::Rec const& rec, CCLabelBMFont* tip) {
            auto* c = made(new EarlyChart());
            c->m_w = w;
            c->m_h = h;
            c->m_hist = rec.hist;
            c->m_late = rec.late;
            c->m_tip = tip;
            c->m_draw = CCDrawNode::create();
            c->addChild(c->m_draw);
            if (still()) c->m_t = 9.f;
            return c;
        }
        void update(float dt) override {
            m_t += dt;
            uint32_t most = std::max(1u, m_late);
            for (auto v : m_hist) most = std::max(most, v);
            auto p = mouseIn(this);
            int over = -2;
            if (p.x >= 0.f && p.x <= m_w && p.y >= -6.f && p.y <= m_h) {
                if (p.x > lineX() + 14.f) over = -1;
                else over = std::clamp(static_cast<int>((lineX() + step() * 0.5f - p.x) / step()), 0, clickstats::EARLY - 1);
            }
            if (over != m_over) {
                m_over = over;
                if (m_tip) {
                    std::string text;
                    if (over == -1) text = fmt::format("{}: {}", synca::trText("Too late to save"), m_late);
                    else if (over == 0) text = fmt::format("{}: {}", synca::trText("On time"), m_hist[0]);
                    else if (over > 0) text = fmt::format("{}{} {}: {}", over, over == clickstats::EARLY - 1 ? "+" : "", synca::trText("ticks early"), m_hist[static_cast<size_t>(over)]);
                    m_tip->setString(text.c_str());
                }
            }
            m_draw->clear();
            for (int i = 1; i <= 4; ++i) {   // quiet lines behind the bars
                float y = m_h * static_cast<float>(i) / 4.f;
                m_draw->drawSegment(CCPoint(0.f, y), CCPoint(m_w, y), 0.4f, tone({ 255, 255, 255 }, 0.05f));
            }
            for (int i = 0; i < clickstats::EARLY; ++i) {
                float k = ease((m_t - 0.15f - 0.018f * static_cast<float>(i)) / 0.7f);
                float part = std::sqrt(static_cast<float>(m_hist[static_cast<size_t>(i)]) / static_cast<float>(most));
                float h = std::max(2.f, part * (m_h - 8.f) * k), w = step() - 2.6f;
                float x = lineX() - step() * (static_cast<float>(i) + 0.5f) + 1.3f - (i == 0 ? 0.f : 0.f);
                auto c = mix(good(), early(), static_cast<float>(i) / static_cast<float>(clickstats::EARLY - 1));
                bool lit = over == i;
                if (h > 4.f) bar(x - 2.f, w + 4.f, h + 2.f, c, lit ? 0.35f : 0.13f);
                bar(x, w, h, lit ? mix(c, { 255, 255, 255 }, 0.35f) : c, m_hist[static_cast<size_t>(i)] ? 0.95f : 0.22f);
            }
            {
                float k = ease((m_t - 0.5f) / 0.7f), part = std::sqrt(static_cast<float>(m_late) / static_cast<float>(most));
                float x = lineX() + 20.f, w = m_w - x - 6.f, h = std::max(2.f, part * (m_h - 8.f) * k);
                if (h > 4.f) bar(x - 2.f, w + 4.f, h + 2.f, late(), over == -1 ? 0.32f : 0.12f);
                bar(x, w, h, over == -1 ? mix(late(), { 255, 255, 255 }, 0.35f) : late(), m_late ? 0.85f : 0.2f);
            }
            // the perfect moment
            float grow = ease(m_t / 0.6f), pulse = 0.5f + 0.5f * std::sin(m_t * 2.6f), x = lineX() + step() * 0.5f + 3.f;
            m_draw->drawSegment(CCPoint(x, -6.f), CCPoint(x, -6.f + (m_h + 12.f) * grow), 4.f + 2.f * pulse, tone(good(), 0.10f));
            m_draw->drawSegment(CCPoint(x, -6.f), CCPoint(x, -6.f + (m_h + 12.f) * grow), 1.1f, tone({ 255, 255, 255 }, 0.95f));
            m_draw->drawSegment(CCPoint(0.f, -1.f), CCPoint(m_w * grow, -1.f), 0.8f, tone({ 255, 255, 255 }, 0.4f));
        }
        float perfectX() const { return lineX() + step() * 0.5f + 3.f; }
    };

    // where your last clicks landed: the middle is the perfect moment, left = early (the further out, the earlier), right = too late
    class Radar : public CCNode {
        CCDrawNode* m_draw = nullptr;
        std::vector<int> m_recent;
        float m_r = 0.f, m_t = 0.f;
    public:
        static Radar* create(float r, std::vector<int> recent) {
            auto* c = made(new Radar());
            c->m_r = r;
            c->m_recent = std::move(recent);
            c->m_draw = CCDrawNode::create();
            c->addChild(c->m_draw);
            if (still()) c->m_t = 9.f;
            return c;
        }
        void update(float dt) override {
            m_t += dt;
            m_draw->clear();
            float grow = ease(m_t / 0.7f), r = m_r * grow;
            auto half = [&](bool left, ccColor4F c) {   // (the hexagon's points at the top and the bottom are on the line in the middle)
                CCPoint v[4];
                for (int i = 0; i < 4; ++i) v[i] = hexAt(left ? 1.f - static_cast<float>(i) / 6.f : static_cast<float>(i) / 6.f, r);
                if (left) std::reverse(v, v + 4);
                m_draw->drawPolygon(v, 4, c, 0.f, c);
            };
            half(true, tone(early(), 0.17f));
            half(false, tone(late(), 0.10f));
            // the beam goes round; its tail melts away
            float turn = m_t * 0.23f;
            for (int i = 0; i < 16; ++i) {
                CCPoint a = hexAt(turn - 0.010f * static_cast<float>(i), r), b = hexAt(turn - 0.010f * static_cast<float>(i + 1), r);
                CCPoint v[3] = { CCPoint(0.f, 0.f), a, b };
                m_draw->drawPolygon(v, 3, tone(good(), 0.30f * (1.f - static_cast<float>(i) / 16.f)), 0.f, tone(good(), 0.f));
            }
            m_draw->drawSegment(CCPoint(0.f, 0.f), hexAt(turn, r), 0.7f, tone({ 255, 255, 255 }, 0.7f));
            for (int ring = 1; ring <= 4; ++ring) {
                float rr = r * static_cast<float>(ring) / 4.f;
                for (int i = 0; i < 6; ++i) m_draw->drawSegment(hexAt(static_cast<float>(i) / 6.f, rr), hexAt(static_cast<float>(i + 1) / 6.f, rr), ring == 4 ? 0.9f : 0.45f, tone({ 255, 255, 255 }, ring == 4 ? 0.6f : 0.26f));
            }
            m_draw->drawSegment(CCPoint(0.f, -r), CCPoint(0.f, r), 0.5f, tone({ 255, 255, 255 }, 0.35f));
            for (size_t i = 0; i < m_recent.size(); ++i) {
                float shown = ease((m_t - 0.4f - 0.012f * static_cast<float>(i)) / 0.4f);
                if (shown <= 0.f) continue;
                int v = m_recent[i];
                float spread = std::fmod(static_cast<float>(i) * 0.6180339f + 0.13f, 1.f);
                bool isLate = v == clickstats::LATE;
                float way = isLate ? 0.05f + 0.40f * spread : 0.95f - 0.40f * spread;
                float far1 = isLate ? 0.62f : 0.05f + 0.90f * std::min(1.f, static_cast<float>(v) / 32.f);
                CCPoint at = hexAt(way, r * far1);
                float behind = turn - way;
                behind -= std::floor(behind);
                float flash = std::max(0.f, 1.f - behind * 3.2f), age = 0.45f + 0.55f * static_cast<float>(i + 1) / static_cast<float>(m_recent.size());
                auto c = isLate ? late() : v == 0 ? good() : mix(good(), early(), std::min(1.f, static_cast<float>(v) / 24.f));
                m_draw->drawDot(at, (4.6f + 3.f * flash) * shown, tone(c, 0.18f + 0.2f * flash));
                m_draw->drawDot(at, (1.9f + 0.9f * flash) * shown, tone(mix(c, { 255, 255, 255 }, 0.35f + 0.6f * flash), age));
            }
        }
    };

    // the whole level from left to right: your clicks, the ones the buffer moved, and under the line where you died
    class PlaceChart : public CCNode {
        CCDrawNode* m_draw = nullptr;
        CCLabelBMFont* m_tip = nullptr;
        clickstats::Rec m_rec;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f;
        int m_over = -2;
    public:
        static PlaceChart* create(float w, float h, clickstats::Rec const& rec, CCLabelBMFont* tip) {
            auto* c = made(new PlaceChart());
            c->m_w = w;
            c->m_h = h;
            c->m_rec = rec;
            c->m_tip = tip;
            c->m_draw = CCDrawNode::create();
            c->addChild(c->m_draw);
            if (still()) c->m_t = 9.f;
            return c;
        }
        void update(float dt) override {
            m_t += dt;
            uint32_t most = 1, mostDeaths = 1;
            for (auto v : m_rec.where) most = std::max(most, v);
            for (auto v : m_rec.whereDeaths) mostDeaths = std::max(mostDeaths, v);
            float step = m_w / static_cast<float>(clickstats::PLACES), down = m_h * 0.28f, up = m_h - down;
            auto p = mouseIn(this);
            int over = p.x >= 0.f && p.x < m_w && p.y >= 0.f && p.y <= m_h ? static_cast<int>(p.x / step) : -1;
            if (over != m_over) {
                m_over = over;
                if (m_tip) {
                    size_t i = static_cast<size_t>(std::max(0, over));
                    m_tip->setString(over < 0 ? "" : fmt::format("{}%:  {} {},  {} {},  {} {}", over * 100 / clickstats::PLACES, m_rec.where[i], synca::trText("clicks"),
                        m_rec.whereMoved[i], synca::trText("moved"), m_rec.whereDeaths[i], synca::trText("deaths")).c_str());
                }
            }
            m_draw->clear();
            for (int i = 0; i < clickstats::PLACES; ++i) {
                size_t n = static_cast<size_t>(i);
                float k = ease((m_t - 0.15f - 0.010f * static_cast<float>(i)) / 0.7f), x = step * static_cast<float>(i) + 1.f, w = step - 2.f;
                float all = std::max(1.5f, static_cast<float>(m_rec.where[n]) / static_cast<float>(most) * (up - 6.f)) * k;
                float moved = m_rec.where[n] ? all * static_cast<float>(m_rec.whereMoved[n]) / static_cast<float>(m_rec.where[n]) : 0.f;
                float dead = static_cast<float>(m_rec.whereDeaths[n]) / static_cast<float>(mostDeaths) * (down - 6.f) * k;
                bool lit = over == i;
                m_draw->drawRect(CCPoint(x, down), CCPoint(x + w, down + all), tone(early(), lit ? 0.75f : 0.42f), 0.f, tone(early(), 0.f));
                if (moved > 0.5f) m_draw->drawRect(CCPoint(x, down), CCPoint(x + w, down + moved), tone(lit ? mix(good(), { 255, 255, 255 }, 0.3f) : good(), 0.95f), 0.f, tone(good(), 0.f));
                if (dead > 0.5f) m_draw->drawRect(CCPoint(x, down - 3.f - dead), CCPoint(x + w, down - 3.f), tone(late(), lit ? 1.f : 0.8f), 0.f, tone(late(), 0.f));
            }
            m_draw->drawSegment(CCPoint(0.f, down - 1.5f), CCPoint(m_w * ease(m_t / 0.6f), down - 1.5f), 0.7f, tone({ 255, 255, 255 }, 0.45f));
            // a light runs through the level
            float run = std::fmod(m_t * 0.16f, 1.25f);
            if (run < 1.f) m_draw->drawSegment(CCPoint(m_w * run, 2.f), CCPoint(m_w * run, m_h), 0.6f, tone({ 255, 255, 255 }, 0.28f * std::sin(run * 3.14159f)));
        }
    };

    // a hexagon ring that fills up to `part`
    class Ring : public CCNode {
        CCDrawNode* m_draw = nullptr;
        float m_r = 0.f, m_part = 0.f, m_t = 0.f, m_delay = 0.f;
        bool m_done = false;
    public:
        static Ring* create(float r, float part, float delay) {
            auto* c = made(new Ring());
            c->m_r = r;
            c->m_part = std::clamp(part, 0.f, 1.f);
            c->m_delay = still() ? -9.f : delay;
            c->m_draw = CCDrawNode::create();
            c->addChild(c->m_draw);
            return c;
        }
        void update(float dt) override {
            if (m_done) return;
            m_t += dt;
            m_done = m_t - m_delay > 1.f;
            float k = m_part * ease((m_t - m_delay) / 1.f);
            m_draw->clear();
            for (int i = 0; i < 6; ++i) m_draw->drawSegment(hexAt(static_cast<float>(i) / 6.f, m_r), hexAt(static_cast<float>(i + 1) / 6.f, m_r), 2.2f, tone({ 255, 255, 255 }, 0.13f));
            int steps = static_cast<int>(std::ceil(k * 48.f));
            for (int i = 0; i < steps; ++i) {
                float a = k * static_cast<float>(i) / static_cast<float>(steps), b = k * static_cast<float>(i + 1) / static_cast<float>(steps);
                m_draw->drawSegment(hexAt(a, m_r), hexAt(b == 1.f ? 0.9999f : b, m_r), 2.4f, tone(mix(good(), early(), a), 1.f));
            }
        }
    };

    // THE STAGE BANDS ON THE LEVEL: a line from 0 to 100 %. Take a band's end to make it longer or shorter, its middle to move it
    class BandLine : public CCNode, public CCTouchDelegate {
    public:
        std::function<void(int)> m_pick;             // a band was pressed
        std::function<void(int, bool)> m_changed;    // its place changed (true = you let go)
        std::function<std::string(int)> m_name;
        static ccColor3B color(int band) {
            static constexpr ccColor3B C[10] = { { 255, 84, 184 }, { 160, 98, 255 }, { 88, 140, 255 }, { 78, 210, 255 }, { 92, 236, 176 }, { 186, 236, 92 },
                { 255, 212, 92 }, { 255, 152, 82 }, { 255, 104, 108 }, { 232, 124, 255 } };
            return C[((band % 10) + 10) % 10];
        }
    private:
        static constexpr float TALL = 40.f;
        CCDrawNode* m_draw = nullptr;
        CCNode* m_clip = nullptr;
        std::array<CCLabelBMFont*, PROGRESS_BANDS> m_names {};
        std::array<float, PROGRESS_BANDS> m_from {}, m_to {};
        std::array<std::string, PROGRESS_BANDS> m_said {};
        CCSprite* m_here = nullptr;
        CCLabelBMFont* m_hereText = nullptr;
        float m_w = 0.f, m_t = 0.f;
        int m_held = -1, m_part = 0, m_low = 0, m_high = 100, m_len = 0;
        float m_grab = 0.f;
        bool m_enabled = true;
        int m_chosen = -1;

        float x(float percent) const { return percent / 100.f * m_w; }
        void block(float a, float b, ccColor3B c, float alpha, float grow) {
            float tip = std::min(12.f, (b - a) / 2.f), h = TALL / 2.f + grow;
            CCPoint v[6] = { CCPoint(a - grow, 0.f), CCPoint(a + tip, -h), CCPoint(b - tip, -h), CCPoint(b + grow, 0.f), CCPoint(b - tip, h), CCPoint(a + tip, h) };
            m_draw->drawPolygon(v, 6, tone(c, alpha), 0.f, tone(c, 0.f));
        }
    public:
        static BandLine* create(float w, CCNode* clip) {
            auto* c = made(new BandLine());
            c->m_w = w;
            c->m_clip = clip;
            c->m_draw = CCDrawNode::create();
            c->addChild(c->m_draw);
            for (int i = 0; i < PROGRESS_BANDS; ++i) {
                auto n = static_cast<size_t>(i);
                c->m_from[n] = static_cast<float>(studio.bandStart[i]);
                c->m_to[n] = static_cast<float>(studio.bandEnd[i]);
                c->m_names[n] = CCLabelBMFont::create(" ", synca::fontDisplay());
                c->m_names[n]->setUserData(reinterpret_cast<void*>(1));
                c->addChild(c->m_names[n], 3);
            }
            for (int p = 0; p <= 100; p += 10) {
                auto* l = CCLabelBMFont::create(fmt::format("{}%", p).c_str(), synca::fontDisplay());
                l->setScale(0.36f);
                l->setColor(themeColor({ 236, 196, 232 }));
                l->setUserData(reinterpret_cast<void*>(1));
                l->setPosition({ c->x(static_cast<float>(p)), -TALL / 2.f - 16.f });
                c->addChild(l, 2);
            }
            if ((c->m_here = live::hexGem(17.f, { 255, 255, 255 }, { 255, 214, 242 }))) c->addChild(c->m_here, 5);
            c->m_hereText = CCLabelBMFont::create("", synca::fontDisplay());
            c->m_hereText->setScale(0.4f);
            c->m_hereText->setUserData(reinterpret_cast<void*>(1));
            c->addChild(c->m_hereText, 5);
            return c;
        }
        void setEnabled(bool on) {
            m_enabled = on;
            if (!on) letGo();
        }
        void choose(int band) { m_chosen = band; }

        void update(float dt) override {
            m_t += dt;
            float k = 1.f - std::exp(-std::min(dt, 0.05f) * (m_held >= 0 ? 30.f : 12.f));
            m_draw->clear();
            // the whole level
            {
                float h = 5.f;
                CCPoint v[6] = { CCPoint(-h, 0.f), CCPoint(0.f, -h), CCPoint(m_w, -h), CCPoint(m_w + h, 0.f), CCPoint(m_w, h), CCPoint(0.f, h) };
                m_draw->drawPolygon(v, 6, tone({ 255, 255, 255 }, 0.14f), 0.f, tone({ 255, 255, 255 }, 0.f));
            }
            for (int p = 0; p <= 100; p += 5) m_draw->drawSegment(CCPoint(x(static_cast<float>(p)), -TALL / 2.f - 7.f), CCPoint(x(static_cast<float>(p)), -TALL / 2.f - (p % 10 ? 4.f : 1.f)), 0.5f, tone({ 255, 255, 255 }, 0.35f));
            auto mouse = mouseIn(this);
            int over = m_held;
            if (over < 0 && m_enabled && std::abs(mouse.y) < TALL / 2.f + 4.f) over = at(mouse.x);
            for (int i = 0; i < PROGRESS_BANDS; ++i) {
                auto n = static_cast<size_t>(i);
                float from = static_cast<float>(studio.bandStart[i]), to = static_cast<float>(studio.bandEnd[i]);
                m_from[n] += (from - m_from[n]) * k;
                m_to[n] += (to - m_to[n]) * k;
                bool there = i < studio.bandCount && m_to[n] - m_from[n] > 0.3f;
                m_names[n]->setVisible(there);
                if (!there) continue;
                float a = x(m_from[n]), b = x(m_to[n]);
                auto c = studio.progressStageBands ? color(i) : mix(color(i), { 120, 112, 132 }, 0.75f);
                bool lit = over == i || m_chosen == i;
                float breath = m_chosen == i ? 0.5f + 0.5f * std::sin(m_t * 3.f) : 0.f;
                block(a, b, c, lit ? 0.22f + 0.1f * breath : 0.12f, 5.f + 2.f * breath);
                block(a, b, mix(c, { 24, 8, 34 }, 0.28f), 0.96f, 0.f);
                {   // a light upper half and the two handles
                    float tip = std::min(12.f, (b - a) / 2.f);
                    CCPoint v[4] = { CCPoint(a, 0.f), CCPoint(b, 0.f), CCPoint(b - tip, TALL / 2.f), CCPoint(a + tip, TALL / 2.f) };
                    m_draw->drawPolygon(v, 4, tone(mix(c, { 255, 255, 255 }, 0.35f), 0.42f), 0.f, tone(c, 0.f));
                    for (int side = 0; side < 2; ++side) {
                        float hx = side ? b - 9.f : a + 9.f;
                        if (b - a > 34.f) for (int s = -1; s <= 1; s += 2) m_draw->drawSegment(CCPoint(hx + 1.7f * static_cast<float>(s), -6.f), CCPoint(hx + 1.7f * static_cast<float>(s), 6.f), 0.7f, tone({ 255, 255, 255 }, lit ? 0.95f : 0.55f));
                    }
                }
                std::string text = b - a > 96.f && m_name ? m_name(i) : fmt::format("{}", i + 1);
                if (text != m_said[n]) {
                    m_said[n] = text;
                    m_names[n]->setString(text.c_str());
                }
                m_names[n]->setScale(std::min(0.52f, std::max(0.1f, (b - a - 34.f)) / std::max(1.f, m_names[n]->getContentSize().width)));
                if (b - a <= 60.f) m_names[n]->setScale(std::min(0.46f, (b - a - 4.f) / std::max(1.f, m_names[n]->getContentSize().width)));
                m_names[n]->setPosition({ (a + b) / 2.f, 0.f });
            }
            // where you are in the level
            auto* layer = GameManager::get()->m_playLayer;
            bool here = layer && !layer->m_isPlatformer && layer->m_levelLength > 0.f;
            if (m_here) m_here->setVisible(here);
            m_hereText->setVisible(here);
            if (here) {
                float percent = std::clamp(layer->getCurrentPercent(), 0.f, 100.f), px = x(percent);
                m_draw->drawSegment(CCPoint(px, -TALL / 2.f - 4.f), CCPoint(px, TALL / 2.f + 8.f), 1.f, tone({ 255, 255, 255 }, 0.9f));
                if (m_here) m_here->setPosition({ px, TALL / 2.f + 12.f + 1.5f * std::sin(m_t * 4.f) });
                m_hereText->setString(fmt::format("{} {:.0f}%", synca::trText("You are here"), percent).c_str());
                m_hereText->setAnchorPoint({ percent > 80.f ? 1.f : 0.f, 0.5f });
                m_hereText->setPosition({ px + (percent > 80.f ? -14.f : 14.f), TALL / 2.f + 13.f });
            }
        }

        // the band at this place (the last one wins where two lie over each other, like in the level)
        int at(float px) const {
            int found = -1;
            for (int i = 0; i < studio.bandCount; ++i) {
                if (studio.bandEnd[i] <= studio.bandStart[i]) continue;
                if (px >= x(static_cast<float>(studio.bandStart[i])) - 7.f && px <= x(static_cast<float>(studio.bandEnd[i])) + 7.f) found = i;
            }
            return found;
        }

        bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
            if (!m_enabled || !geode::cocos::nodeIsVisible(this)) return false;
            if (m_clip && !synca::theme::screenRect(m_clip).containsPoint(touch->getLocation())) return false;
            auto p = this->convertToNodeSpace(touch->getLocation());
            if (std::abs(p.y) > TALL / 2.f + 5.f) return false;
            int band = at(p.x);
            if (band < 0) return false;
            float a = x(static_cast<float>(studio.bandStart[band])), b = x(static_cast<float>(studio.bandEnd[band]));
            float reach = std::min(16.f, (b - a) / 3.f);
            m_part = p.x < a + reach ? 1 : p.x > b - reach ? 2 : 0;
            m_held = band;
            m_chosen = band;
            m_len = studio.bandEnd[band] - studio.bandStart[band];
            m_grab = p.x - a;
            // it stops at its neighbours
            m_low = 0;
            m_high = 100;
            for (int i = 0; i < studio.bandCount; ++i) {
                if (i == band || studio.bandEnd[i] <= studio.bandStart[i]) continue;
                if (studio.bandEnd[i] <= studio.bandStart[band]) m_low = std::max(m_low, studio.bandEnd[i]);
                if (studio.bandStart[i] >= studio.bandEnd[band]) m_high = std::min(m_high, studio.bandStart[i]);
            }
            Holding::take(this);
            if (m_pick) m_pick(band);
            return true;
        }
        void ccTouchMoved(CCTouch* touch, CCEvent*) override {
            if (m_held < 0) return;
            float px = this->convertToNodeSpace(touch->getLocation()).x;
            int& from = studio.bandStart[m_held];
            int& to = studio.bandEnd[m_held];
            int wasFrom = from, wasTo = to;
            if (m_part == 0) {
                from = std::clamp(static_cast<int>(std::lround((px - m_grab) / m_w * 100.f)), m_low, std::max(m_low, m_high - m_len));
                to = from + m_len;
            }
            else if (m_part == 1) from = std::clamp(static_cast<int>(std::lround(px / m_w * 100.f)), m_low, to - 1);
            else to = std::clamp(static_cast<int>(std::lround(px / m_w * 100.f)), from + 1, m_high);
            if ((from != wasFrom || to != wasTo) && m_changed) m_changed(m_held, false);
        }
        void letGo() {
            int band = m_held;
            m_held = -1;
            Holding::drop(this);
            if (band >= 0 && m_changed) m_changed(band, true);
        }
        void ccTouchEnded(CCTouch*, CCEvent*) override { letGo(); }
        void ccTouchCancelled(CCTouch*, CCEvent*) override { letGo(); }
        void onEnter() override {
            CCNode::onEnter();
            CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority - 1, true);
        }
        void onExit() override {
            m_held = -1;
            Holding::drop(this);
            CCNode::onExit();
            CCTouchDispatcher::get()->removeDelegate(this);
        }
    };
}
