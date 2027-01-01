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
    inline ccColor3B earlyText() { return mix(early(), { 255, 255, 255 }, 0.45f); }   // (the violet itself is too dark to read)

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
        float m_anchor = 0.f;
        void show(double v) {
            m_label->setString(m_text(v).c_str());
            synca::fitLabel(m_label, m_w, 44.f, 1.f, 0.36f, false);
            m_label->setAnchorPoint({ m_anchor, 0.5f });
        }
    public:
        void centre() {
            m_anchor = 0.5f;
            m_label->setAnchorPoint({ m_anchor, 0.5f });
        }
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

    // v1.0.39 THE LIGHT OF THE CHARTS: soft edges and glows in one draw call (energy.hpp)
    class Light : public CCNode {
    public:
        energy::Mesh mesh;
        static Light* create() {
            auto* l = new Light();
            if (!l->init()) {
                delete l;
                return nullptr;
            }
            l->autorelease();
            l->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
            return l;
        }
        void draw() override { mesh.draw(this); }
    };
    using energy::col;
    constexpr ccColor3B WHITE { 255, 255, 255 }, NIGHT { 16, 6, 26 };

    // four corners, one after the other, each with its colour
    inline void quad4(energy::Mesh& m, CCPoint a, ccColor4B ca, CCPoint b, ccColor4B cb, CCPoint c, ccColor4B cc, CCPoint d, ccColor4B cd) { m.quad(a, b, ca, cb, d, c, cd, cc); }
    // a line through points; tone(0..1) = its colour on the way
    template <class Tone>
    void path(energy::Mesh& m, std::vector<CCPoint> const& p, float half, Tone const& tone, float soft = energy::Mesh::SOFT) {
        if (p.size() < 2) return;
        std::vector<float> ts(p.size());
        for (size_t i = 0; i < p.size(); ++i) ts[i] = static_cast<float>(i);
        float last = static_cast<float>(p.size() - 1);
        m.band(ts, [&](float t, float off) {
            auto i = static_cast<size_t>(t);
            CCPoint d = p[std::min(i + 1, p.size() - 1)] - p[i ? i - 1 : 0];
            float l = std::max(0.001f, ccpLength(d));
            return p[i] + CCPoint(-d.y / l * off, d.x / l * off);
        }, [&](float) { return half; }, [&](float t) { return tone(t / last); }, soft);
    }
    inline void segment(energy::Mesh& m, CCPoint a, CCPoint b, float half, ccColor4B c, float soft = energy::Mesh::SOFT) {
        path(m, { a, b }, half, [&](float) { return c; }, soft);
    }
    // a part (from .. to, 0..1) of a hexagon ring round `at`
    template <class Tone>
    void hexPart(energy::Mesh& m, CCPoint at, float r, float half, float from, float to, Tone const& tone, float soft = energy::Mesh::SOFT) {
        static std::vector<float> ts;
        energy::steps(ts, from, to, std::max(2, static_cast<int>((to - from) * 36.f)), true);
        m.band(ts, [&](float t, float off) { return at + hexAt(t, r + off); }, [&](float) { return half; }, tone, soft);
    }
    inline void hexFill(energy::Mesh& m, CCPoint at, float r, ccColor4B middle, ccColor4B edge) {
        for (int i = 0; i < 6; ++i) m.tri(at, middle, at + hexAt(static_cast<float>(i) / 6.f, r), edge, at + hexAt(static_cast<float>(i + 1) / 6.f, r), edge);
    }
    // a small cut stone: light left, dark right
    inline void gem(energy::Mesh& m, CCPoint at, float r, ccColor3B c, float a = 1.f) {
        m.light(at, r * 2.6f, col(c, 0.5f * a, 1.f));
        for (int i = 0; i < 6; ++i) {
            float lit = i >= 3 ? 0.45f - 0.10f * static_cast<float>(5 - i) : 0.f;
            auto tone = col(lit > 0.f ? mix(c, WHITE, lit) : mix(c, NIGHT, 0.18f * static_cast<float>(i)), a);
            m.tri(at, col(mix(c, WHITE, 0.35f), a), at + hexAt(static_cast<float>(i) / 6.f, r), tone, at + hexAt(static_cast<float>(i + 1) / 6.f, r), tone);
        }
    }
    // a column with a lit and a dark side, a lid, its glow and its mirror on the floor
    inline void column(energy::Mesh& m, float x, float w, float h, ccColor3B c, float a, bool lit) {
        float d = std::min(5.f, w * 0.28f), mid = x + w * 0.5f;
        auto left = lit ? mix(c, WHITE, 0.45f) : mix(c, WHITE, 0.14f), right = mix(c, NIGHT, lit ? 0.15f : 0.42f);
        m.light(CCPoint(mid, h), w * (lit ? 2.6f : 1.7f), col(c, (lit ? 0.55f : 0.30f) * a, 1.f));
        auto side = [&](float x0, float y0, float x1, float y1, ccColor3B tone) {
            quad4(m, CCPoint(x0, y0), col(mix(tone, NIGHT, 0.55f), 0.55f * a), CCPoint(x1, y1), col(mix(tone, NIGHT, 0.55f), 0.55f * a), CCPoint(x1, h + y1), col(tone, a), CCPoint(x0, h + y0), col(tone, a));
            quad4(m, CCPoint(x0, y0 - 1.f), col(tone, 0.20f * a), CCPoint(x1, y1 - 1.f), col(tone, 0.20f * a), CCPoint(x1, y1 - std::min(13.f, h)), col(tone, 0.f), CCPoint(x0, y0 - std::min(13.f, h)), col(tone, 0.f));
        };
        side(x, 0.f, mid, -d, left);
        side(mid, -d, x + w, 0.f, right);
        quad4(m, CCPoint(x, h), col(mix(c, WHITE, 0.45f), a), CCPoint(mid, h - d), col(mix(c, WHITE, 0.25f), a), CCPoint(x + w, h), col(mix(c, WHITE, 0.55f), a), CCPoint(mid, h + d), col(mix(c, WHITE, 0.80f), a));
    }

    // YOUR CLICKS: how many ticks early each of them was. The bright line is the perfect moment; what came too late stands right of it
    class EarlyChart : public CCNode {
        Light* m_lit = nullptr;
        CCLabelBMFont* m_tip = nullptr;
        std::array<uint32_t, clickstats::EARLY> m_hist {};
        uint32_t m_late = 0;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f;
        int m_over = -2;
        float lineX() const { return m_w * 0.86f; }
        float step() const { return (lineX() - 8.f) / static_cast<float>(clickstats::EARLY); }
    public:
        static EarlyChart* create(float w, float h, clickstats::Rec const& rec, CCLabelBMFont* tip) {
            auto* c = made(new EarlyChart());
            c->m_w = w;
            c->m_h = h;
            c->m_hist = rec.hist;
            c->m_late = rec.late;
            c->m_tip = tip;
            c->addChild(c->m_lit = Light::create());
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
                if (p.x > perfectX()) over = -1;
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
            auto& m = m_lit->mesh;
            m.v.clear();
            float x = perfectX(), tall = m_h - 14.f;
            // the two sides: how good it is there
            quad4(m, CCPoint(0.f, 0.f), col(early(), 0.20f), CCPoint(x, 0.f), col(good(), 0.34f), CCPoint(x, m_h), col(good(), 0.f), CCPoint(0.f, m_h), col(early(), 0.f));
            quad4(m, CCPoint(x, 0.f), col(late(), 0.30f), CCPoint(m_w, 0.f), col(late(), 0.12f), CCPoint(m_w, m_h), col(late(), 0.f), CCPoint(x, m_h), col(late(), 0.f));
            for (int i = 1; i <= 4; ++i) {
                float y = tall * static_cast<float>(i) / 4.f;
                path(m, { CCPoint(0.f, y), CCPoint(m_w * 0.5f, y), CCPoint(m_w, y) }, 0.35f, [](float t) { return col(WHITE, 0.16f * std::sin(t * 3.14159f)); });
            }
            for (int i = clickstats::EARLY - 1; i >= 0; --i) {
                auto n = static_cast<size_t>(i);
                float k = ease((m_t - 0.15f - 0.018f * static_cast<float>(i)) / 0.7f), w = step() - 4.f, at = lineX() - step() * (static_cast<float>(i) + 0.5f) + 2.f;
                auto c = mix(good(), early(), static_cast<float>(i) / static_cast<float>(clickstats::EARLY - 1));
                if (!m_hist[n]) {   // (none: only its place on the floor)
                    hexFill(m, CCPoint(at + w * 0.5f, 1.f), over == i ? 3.4f : 2.f, col(c, over == i ? 0.8f : 0.38f), col(c, 0.1f));
                    continue;
                }
                column(m, at, w, std::max(5.f, std::sqrt(static_cast<float>(m_hist[n]) / static_cast<float>(most)) * tall * k), c, 1.f, over == i);
            }
            if (m_late) {
                float w = step() * 1.7f, k = ease((m_t - 0.5f) / 0.7f);
                column(m, (x + m_w - w) * 0.5f, w, std::max(5.f, std::sqrt(static_cast<float>(m_late) / static_cast<float>(most)) * tall * k), late(), 1.f, over == -1);
            }
            // the perfect moment: a beam with light that rises in it
            float grow = ease(m_t / 0.6f), pulse = 0.5f + 0.5f * std::sin(m_t * 2.6f), top = (m_h + 6.f) * grow;
            segment(m, CCPoint(x, -6.f), CCPoint(x, top), 1.f, col(good(), 0.34f + 0.16f * pulse, 1.f), 16.f);
            segment(m, CCPoint(x, -6.f), CCPoint(x, top), 0.8f, col(WHITE, 0.95f));
            if (energy::on()) for (int i = 0; i < 4; ++i) {
                float u = std::fmod(m_t * 0.28f + static_cast<float>(i) * 0.25f, 1.f);
                m.spark(CCPoint(x, -6.f + top * u), 5.f, m_t * 2.f + static_cast<float>(i), col(WHITE, 0.9f * std::sin(u * 3.14159f), 0.4f));
            }
            gem(m, CCPoint(x, top), 5.f, good());
        }
        float perfectX() const { return lineX() + step() * 0.5f + 3.f; }
    };

    // where your last clicks landed: the middle is the perfect moment, left = early (the further out, the earlier), right = too late
    class Radar : public CCNode {
        Light* m_lit = nullptr;
        std::vector<int> m_recent;
        float m_r = 0.f, m_t = 0.f;
    public:
        static Radar* create(float r, std::vector<int> recent) {
            auto* c = made(new Radar());
            c->m_r = r;
            c->m_recent = std::move(recent);
            c->addChild(c->m_lit = Light::create());
            if (still()) c->m_t = 9.f;
            return c;
        }
        void update(float dt) override {
            m_t += dt;
            auto& m = m_lit->mesh;
            m.v.clear();
            CCPoint const mid(0.f, 0.f);
            float r = m_r * ease(m_t / 0.7f), turn = m_t * 0.23f;
            for (int i = 0; i < 6; ++i) {   // (the first three sides are on the right)
                auto c = i < 3 ? late() : early();
                m.tri(mid, col(NIGHT, 0.55f), hexAt(static_cast<float>(i) / 6.f, r), col(mix(NIGHT, c, 0.55f), 0.62f), hexAt(static_cast<float>(i + 1) / 6.f, r), col(mix(NIGHT, c, 0.55f), 0.62f));
            }
            for (int ring = 1; ring <= 3; ++ring) {
                float beat = 0.5f + 0.5f * std::sin(m_t * 1.8f - static_cast<float>(ring) * 1.1f);
                hexPart(m, mid, r * static_cast<float>(ring) / 4.f, 0.4f, 0.f, 1.f, [&](float) { return col(WHITE, 0.14f + 0.18f * beat); });
            }
            for (int i = 0; i < 6; ++i) segment(m, hexAt(static_cast<float>(i) / 6.f, r * 0.25f), hexAt(static_cast<float>(i) / 6.f, r), 0.25f, col(WHITE, i % 3 ? 0.10f : 0.34f));
            // the beam goes round; its tail melts away
            for (int i = 0; i < 20; ++i) {
                float a = 0.34f * (1.f - static_cast<float>(i) / 20.f);
                m.tri(mid, col(good(), a * 0.3f, 0.6f), hexAt(turn - 0.010f * static_cast<float>(i), r), col(good(), a, 0.6f), hexAt(turn - 0.010f * static_cast<float>(i + 1), r), col(good(), a, 0.6f));
            }
            segment(m, mid, hexAt(turn, r), 0.5f, col(WHITE, 0.8f));
            hexPart(m, mid, r, 1.f, 0.f, 1.f, [&](float t) { return col(mix(t < 0.5f ? late() : early(), WHITE, 0.25f), 0.35f, 1.f); }, 11.f);
            hexPart(m, mid, r, 1.1f, 0.f, 1.f, [&](float t) {
                float gone = turn - t;
                gone -= std::floor(gone);
                return col(mix(t < 0.5f ? late() : early(), WHITE, 0.25f + 0.65f * std::max(0.f, 1.f - gone * 4.f)), 0.95f);
            });
            for (size_t i = 0; i < m_recent.size(); ++i) {
                float shown = ease((m_t - 0.4f - 0.012f * static_cast<float>(i)) / 0.4f);
                if (shown <= 0.f) continue;
                int v = m_recent[i];
                float spread = std::fmod(static_cast<float>(i) * 0.6180339f + 0.13f, 1.f);
                bool isLate = v == clickstats::LATE;
                float way = isLate ? 0.05f + 0.40f * spread : 0.95f - 0.40f * spread;
                float far1 = isLate ? 0.62f : 0.05f + 0.90f * std::min(1.f, static_cast<float>(v) / 32.f);
                float behind = turn - way;
                behind -= std::floor(behind);
                float flash = std::max(0.f, 1.f - behind * 3.2f), age = 0.45f + 0.55f * static_cast<float>(i + 1) / static_cast<float>(m_recent.size());
                gem(m, hexAt(way, r * far1), (2.3f + 1.3f * flash) * shown, mix(isLate ? late() : v == 0 ? good() : mix(good(), early(), std::min(1.f, static_cast<float>(v) / 24.f)), WHITE, 0.15f + 0.5f * flash), age);
            }
            float beat = std::fmod(m_t * 0.55f, 1.f);
            hexPart(m, mid, 5.f + 17.f * beat, 0.6f, 0.f, 1.f, [&](float) { return col(good(), 0.7f * (1.f - beat)); });
            m.spark(mid, 9.f, m_t * 0.6f, col(WHITE, 0.95f, 0.4f));
        }
    };

    // the whole level from left to right: your clicks as a range of hills, the ones the buffer moved in front of it, and under the floor where you died
    class PlaceChart : public CCNode {
        Light* m_lit = nullptr;
        CCLabelBMFont* m_tip = nullptr;
        clickstats::Rec m_rec;
        std::vector<float> m_all, m_moved;   // soft, 0..1
        float m_w = 0.f, m_h = 0.f, m_t = 0.f;
        int m_over = -2;
        static constexpr int SAMPLES = 150;
    public:
        static PlaceChart* create(float w, float h, clickstats::Rec const& rec, CCLabelBMFont* tip) {
            auto* c = made(new PlaceChart());
            c->m_w = w;
            c->m_h = h;
            c->m_rec = rec;
            c->m_tip = tip;
            c->addChild(c->m_lit = Light::create());
            float most = 0.001f;
            for (int i = 0; i <= SAMPLES; ++i) {
                float at = static_cast<float>(i) / SAMPLES * static_cast<float>(clickstats::PLACES) - 0.5f, all = 0.f, moved = 0.f;
                for (int n = 0; n < clickstats::PLACES; ++n) {
                    float d = (static_cast<float>(n) - at) / 0.62f, share = std::exp(-0.5f * d * d);
                    all += share * static_cast<float>(rec.where[static_cast<size_t>(n)]);
                    moved += share * static_cast<float>(rec.whereMoved[static_cast<size_t>(n)]);
                }
                c->m_all.push_back(all);
                c->m_moved.push_back(moved);
                most = std::max(most, all);
            }
            for (auto& v : c->m_all) v /= most;
            for (auto& v : c->m_moved) v /= most;
            if (still()) c->m_t = 9.f;
            return c;
        }
        void update(float dt) override {
            m_t += dt;
            uint32_t mostDeaths = 1;
            for (auto v : m_rec.whereDeaths) mostDeaths = std::max(mostDeaths, v);
            float step = m_w / static_cast<float>(clickstats::PLACES), down = m_h * 0.28f, up = m_h - down - 8.f;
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
            auto& m = m_lit->mesh;
            m.v.clear();
            if (over >= 0) quad4(m, CCPoint(step * over, 0.f), col(WHITE, 0.02f), CCPoint(step * (over + 1), 0.f), col(WHITE, 0.02f), CCPoint(step * (over + 1), m_h), col(WHITE, 0.16f), CCPoint(step * over, m_h), col(WHITE, 0.16f));
            for (int i = 0; i <= 10; ++i) {
                float x = m_w * static_cast<float>(i) / 10.f;
                segment(m, CCPoint(x, down), CCPoint(x, m_h), 0.3f, col(WHITE, 0.07f));
            }
            auto hills = [&](std::vector<float> const& v, ccColor3B c, float fill, float delay) {
                std::vector<CCPoint> line;
                for (int i = 0; i <= SAMPLES; ++i) {
                    float u = static_cast<float>(i) / SAMPLES;
                    line.push_back(CCPoint(m_w * u, down + 1.f + v[static_cast<size_t>(i)] * up * ease((m_t - delay - 0.5f * u) / 0.8f)));
                }
                for (size_t i = 0; i + 1 < line.size(); ++i) {
                    auto a = line[i], b = line[i + 1];
                    quad4(m, CCPoint(a.x, down), col(mix(NIGHT, c, 0.35f), fill * 0.55f), CCPoint(b.x, down), col(mix(NIGHT, c, 0.35f), fill * 0.55f), b, col(c, fill), a, col(c, fill));
                }
                path(m, line, 0.8f, [&](float) { return col(c, 0.30f, 1.f); }, 12.f);
                path(m, line, 0.9f, [&](float t) {
                    float run = energy::on() ? std::pow(0.5f + 0.5f * std::sin(t * 12.f - m_t * 2.4f), 8.f) : 0.f;
                    return col(mix(mix(c, WHITE, 0.25f), WHITE, run), 0.95f);
                });
            };
            hills(m_all, early(), 0.62f, 0.1f);
            hills(m_moved, good(), 0.80f, 0.3f);
            // the level itself
            path(m, { CCPoint(0.f, down), CCPoint(m_w * 0.5f, down), CCPoint(m_w, down) }, 0.8f, [&](float) { return col(WHITE, 0.55f); });
            for (int i = 0; i <= 10; ++i) hexFill(m, CCPoint(m_w * static_cast<float>(i) / 10.f, down), 3.2f, col(WHITE, 0.95f), col(good(), 0.9f));
            // where you died: a stone that hangs from it, the lower the more often
            for (int i = 0; i < clickstats::PLACES; ++i) {
                auto n = static_cast<size_t>(i);
                if (!m_rec.whereDeaths[n]) continue;
                float k = ease((m_t - 0.5f - 0.012f * static_cast<float>(i)) / 0.7f), part = static_cast<float>(m_rec.whereDeaths[n]) / static_cast<float>(mostDeaths);
                float x = step * (static_cast<float>(i) + 0.5f), y = down - (10.f + part * (down - 20.f)) * k;
                path(m, { CCPoint(x, down), CCPoint(x, y) }, 0.5f, [&](float t) { return col(late(), 0.2f + 0.7f * t); });
                gem(m, CCPoint(x, y), (over == i ? 7.f : 4.2f + 1.8f * part) * k, late());
            }
        }
    };

    // a hexagon ring that fills up, in the light of the big dials. `mark` = a second value, a small stone outside of it
    class Dial : public CCNode {
        Light* m_lit = nullptr;
        std::function<float()> m_get, m_mark;
        float m_r = 0.f, m_half = 2.6f, m_shown = 0.f, m_marked = 0.f, m_t = 0.f, m_delay = 0.f;
    public:
        ccColor3B markColor = WHITE;
        static Dial* create(float r, float delay, std::function<float()> get, std::function<float()> mark = {}, float half = 2.6f) {
            auto* d = made(new Dial());
            d->m_r = r;
            d->m_half = half;
            d->m_delay = delay;
            d->m_get = std::move(get);
            d->m_mark = std::move(mark);
            d->addChild(d->m_lit = Light::create());
            return d;
        }
        void update(float dt) override {
            if (!geode::cocos::nodeIsVisible(this)) return;
            m_t += std::min(dt, 0.05f);
            float k = still() ? 1.f : m_t < m_delay ? 0.f : 1.f - std::exp(-std::min(dt, 0.05f) * 5.f);
            m_shown += (std::clamp(m_get(), 0.f, 1.f) - m_shown) * k;
            auto& m = m_lit->mesh;
            m.v.clear();
            CCPoint const mid(0.f, 0.f);
            bool empty = m_shown < 0.004f;
            hexFill(m, mid, m_r, col(NIGHT, empty ? 0.25f : 0.62f), col(mix(NIGHT, good(), empty ? 0.10f : 0.32f), empty ? 0.30f : 0.70f));
            hexPart(m, mid, m_r * 0.80f, 0.3f, 0.f, 1.f, [&](float) { return col(WHITE, empty ? 0.08f : 0.20f); });
            energy::trail(m, [&](float t, float off) { return hexAt(t, m_r + off); }, m_r * 6.f, m_shown, m_half, true, m_t, energy::on() && m_shown > 0.07f, 4.f);   // (on a short piece the sparks are only a heap)
            if (!m_mark) return;
            m_marked += (std::clamp(m_mark(), 0.f, 0.999f) - m_marked) * k;
            if (m_marked > m_shown + 0.004f) hexPart(m, mid, m_r, m_half, m_shown, m_marked, [&](float) { return col(markColor, 0.42f); });
            if (m_marked > 0.004f) gem(m, hexAt(m_marked, m_r + m_half + 7.f), 3.4f, markColor);
        }
    };

    // a hexagon ring in parts (what came before a death)
    class Shares : public CCNode {
        Light* m_lit = nullptr;
        std::vector<std::pair<float, ccColor3B>> m_part;
        float m_r = 0.f, m_t = 0.f;
    public:
        static Shares* create(float r, std::vector<std::pair<float, ccColor3B>> part) {
            auto* s = made(new Shares());
            s->m_r = r;
            s->m_part = std::move(part);
            s->addChild(s->m_lit = Light::create());
            if (still()) s->m_t = 9.f;
            return s;
        }
        void update(float dt) override {
            m_t += dt;
            auto& m = m_lit->mesh;
            m.v.clear();
            CCPoint const mid(0.f, 0.f);
            float all = 0.f, at = 0.f, grow = ease((m_t - 0.15f) / 0.9f);
            int parts = 0;
            for (auto const& [v, c] : m_part) all += v, parts += v > 0.f;
            hexFill(m, mid, m_r, col(NIGHT, 0.6f), col(mix(NIGHT, good(), 0.3f), 0.6f));
            hexPart(m, mid, m_r, 6.f, 0.f, 1.f, [](float) { return col(WHITE, 0.09f); });
            if (all <= 0.f) return;
            for (auto const& [v, c] : m_part) {
                if (v <= 0.f) continue;
                float gap = parts > 1 ? 0.012f : 0.f, from = at + gap, to = at + v / all * grow - gap;
                at += v / all * grow;
                if (to <= from) continue;
                auto tone = c;
                hexPart(m, mid, m_r, 6.f, from, to, [&](float) { return col(tone, 0.30f, 1.f); }, 20.f);
                hexPart(m, mid, m_r - 3.f, 3.f, from, to, [&](float) { return col(mix(tone, NIGHT, 0.45f), 1.f); });   // (the inside edge lies in the dark)
                hexPart(m, mid, m_r + 2.f, 4.f, from, to, [&](float t) {
                    float run = energy::on() ? std::pow(0.5f + 0.5f * std::sin(t * 12.566f - m_t * 2.f), 6.f) : 0.f;
                    return col(mix(tone, WHITE, 0.10f + 0.5f * run), 1.f);
                });
            }
        }
    };

    // THE RHYTHM: how long you held and let go in your last clicks, as columns with your usual one as a line. Nothing yet = a sketch of what comes
    class Rhythm : public CCNode {
        Light* m_lit = nullptr;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f;
        std::array<float, 14> m_tall {};
        std::array<float, 2> m_line {};
    public:
        static Rhythm* create(float w, float h) {
            auto* r = made(new Rhythm());
            r->m_w = w;
            r->m_h = h;
            r->addChild(r->m_lit = Light::create());
            return r;
        }
        float half() const { return (m_w - 40.f) * 0.5f; }
        void update(float dt) override {
            m_t += dt;
            float scale = std::max(0.25f, stepScale()), most = 20.f, k = still() ? 1.f : 1.f - std::exp(-std::min(dt, 0.05f) * 9.f);
            auto ticks = [&](int steps) { return static_cast<float>(steps) / scale; };
            int count[2] = { std::min(7, buf.altDownSampleCount), std::min(7, buf.altUpSampleCount) };
            auto sample = [&](int side, int i) { return ticks(side ? buf.altUpSamples[static_cast<size_t>(i)] : buf.altDownSamples[static_cast<size_t>(i)]); };
            float usual[2] = { ticks(buf.altDownEvery), ticks(buf.altUpEvery) };
            for (int s = 0; s < 2; ++s) {
                for (int i = 0; i < count[s]; ++i) most = std::max(most, sample(s, i));
                if (count[s]) most = std::max(most, usual[s]);
            }
            auto& m = m_lit->mesh;
            m.v.clear();
            for (int s = 0; s < 2; ++s) {
                float x0 = s ? half() + 40.f : 0.f, step = half() / 7.f;
                auto c = s ? good() : early();
                quad4(m, CCPoint(x0, 0.f), col(c, 0.24f), CCPoint(x0 + half(), 0.f), col(c, 0.24f), CCPoint(x0 + half(), m_h), col(c, 0.f), CCPoint(x0, m_h), col(c, 0.f));
                path(m, { CCPoint(x0, 0.f), CCPoint(x0 + half(), 0.f) }, 0.7f, [&](float) { return col(mix(c, WHITE, 0.5f), 0.7f); });
                for (int i = 0; i < 7; ++i) {
                    bool there = i < count[s];
                    auto& tall = m_tall[static_cast<size_t>(s * 7 + i)];
                    float want = there ? sample(s, i) / most : count[s] ? 0.f : 0.42f + 0.14f * std::sin(m_t * 1.6f + static_cast<float>(i) * 0.9f + static_cast<float>(s) * 2.f);
                    tall += (want - tall) * k;
                    if (tall > 0.01f) column(m, x0 + step * static_cast<float>(i) + step * 0.16f, step * 0.68f, tall * (m_h - 16.f), c, there ? 1.f : 0.16f, false);
                }
                auto& line = m_line[static_cast<size_t>(s)];
                line += ((count[s] ? usual[s] / most : 0.f) - line) * k;
                if (!count[s]) continue;
                float y = line * (m_h - 16.f);
                segment(m, CCPoint(x0, y), CCPoint(x0 + half(), y), 0.8f, col(late(), 0.35f, 1.f), 12.f);
                segment(m, CCPoint(x0, y), CCPoint(x0 + half(), y), 0.9f, col(mix(late(), WHITE, 0.35f), 1.f));
                gem(m, CCPoint(x0 + half(), y), 4.5f, late());
            }
        }
    };

    // LATE CLICK, SEEN (every gamemode but the wave): your press, the one that is played in its place, and the hit it gets you past
    class LateDemo : public CCNode {
        Light* m_lit = nullptr;
        std::function<float()> m_ticks;
        CCLabelBMFont* m_name = nullptr;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f, m_back = 0.f;
        float pressX() const { return m_w * 0.66f; }
        float tick() const { return m_w * 0.54f / 16.f; }
    public:
        // `name` = the label that stays under the earlier press
        static LateDemo* create(float w, float h, CCLabelBMFont* name, std::function<float()> ticks) {
            auto* l = made(new LateDemo());
            l->m_w = w;
            l->m_h = h;
            l->m_name = name;
            l->m_ticks = std::move(ticks);
            l->m_back = l->m_ticks();
            l->addChild(l->m_lit = Light::create());
            return l;
        }
        float press() const { return pressX(); }
        float hit() const { return pressX() + tick() * 5.f; }
        void update(float dt) override {
            m_t += std::min(dt, 0.05f);
            m_back += (m_ticks() - m_back) * (still() ? 1.f : 1.f - std::exp(-std::min(dt, 0.05f) * 8.f));
            auto& m = m_lit->mesh;
            m.v.clear();
            float y = 12.f, x = pressX(), to = x - tick() * m_back, red = hit();
            float u = still() ? 0.75f : std::fmod(m_t / 3.f, 1.f), go = ease(std::clamp((u - 0.12f) / 0.4f, 0.f, 1.f)), out = std::clamp((1.f - u) / 0.1f, 0.f, 1.f);
            quad4(m, CCPoint(to, y), col(good(), 0.34f), CCPoint(x, y), col(late(), 0.30f), CCPoint(x, m_h), col(late(), 0.f), CCPoint(to, m_h), col(good(), 0.f));
            path(m, { CCPoint(0.f, y), CCPoint(m_w * 0.5f, y), CCPoint(m_w, y) }, 0.7f, [](float t) { return col(WHITE, 0.15f + 0.45f * std::sin(t * 3.14159f)); });
            for (int i = -18; i <= 8; ++i) {
                float at = x + tick() * static_cast<float>(i);
                if (at < 4.f || at > m_w - 4.f) continue;
                segment(m, CCPoint(at, y), CCPoint(at, y + (i % 4 ? 4.f : 8.f)), 0.35f, col(WHITE, i % 4 ? 0.25f : 0.6f));
            }
            // the way back in time
            std::vector<CCPoint> arc;
            for (int i = 0; i <= 28; ++i) {
                float t = go * static_cast<float>(i) / 28.f;
                arc.push_back(CCPoint(x + (to - x) * t, y + 8.f + std::sin(t * 3.14159f) * (m_h - y - 16.f)));
            }
            path(m, arc, 1.2f, [&](float t) { return col(mix(late(), good(), t * go), 0.35f * out, 1.f); }, 14.f);
            path(m, arc, 1.1f, [&](float t) { return col(mix(mix(late(), good(), t * go), WHITE, 0.3f * t), (0.25f + 0.75f * t) * out); });
            if (go > 0.01f && go < 0.99f) m.spark(arc.back(), 13.f, m_t * 4.f, col(WHITE, 0.95f, 0.3f));
            ccColor3B const hurt { 255, 76, 96 };
            m.light(CCPoint(red, y + 12.f), 34.f, col(hurt, 0.35f, 1.f));
            m.tri(CCPoint(red - 10.f, y), col(mix(hurt, NIGHT, 0.5f), 1.f), CCPoint(red, y + 26.f), col(mix(hurt, WHITE, 0.4f), 1.f), CCPoint(red + 10.f, y), col(hurt, 1.f));
            gem(m, CCPoint(x, y + 8.f), 7.f, late(), 1.f - 0.55f * go * out);
            float ring = std::clamp((u - 0.45f) / 0.25f, 0.f, 1.f);
            if (ring > 0.f && ring < 1.f) hexPart(m, CCPoint(to, y + 8.f), 8.f + 22.f * ring, 1.f, 0.f, 1.f, [&](float) { return col(good(), 1.f - ring); });
            gem(m, CCPoint(to, y + 8.f), 8.f, good(), 0.3f + 0.7f * std::clamp((u - 0.4f) / 0.08f, 0.f, 1.f) * out);
            if (m_name) m_name->setPositionX(std::min(to, x - 78.f));
        }
    };

    // LATE CLICK, THE WAVE (the owner's picture of it, v1.0.41): the press comes too late for the blocks ahead, so the climb gets steeper until it is
    // back on the way. Points are pixels of that picture: a block is 100 wide, y goes down
    class BendFilm : public CCNode {
        Light* m_lit = nullptr;
        CCNode* m_icon = nullptr;
        CCLabelBMFont *m_press = nullptr, *m_hit = nullptr, *m_steep = nullptr;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f, m_turn = 0.f;
        static constexpr float LEFT = -300.f, WIDE = 1368.f, LOW = 530.f;
        static constexpr ccColor3B SAVED { 92, 255, 150 };
        static constexpr float PRESS = 418.f, JOIN = 458.f, HIT = 469.f;
        float k() const { return m_w / WIDE; }
        CCPoint at(float px, float py) const { return CCPoint((px - LEFT) * k(), (LOW - py) * k()); }
        static std::vector<CCPoint> const& way() {
            static std::vector<CCPoint> const w { { -300.f, 345.f }, { -235.f, 280.f }, { -10.f, 505.f }, { 215.f, 280.f }, { PRESS, 483.f }, { JOIN, 387.f },
                { 575.f, 270.f }, { 810.f, 505.f }, { 1068.f, 247.f } };
            return w;
        }
        static float heightAt(float x, float* slope = nullptr) {
            auto const& w = way();
            size_t i = 1;
            while (i + 1 < w.size() && w[i].x < x) ++i;
            float s = (w[i].y - w[i - 1].y) / (w[i].x - w[i - 1].x);
            if (slope) *slope = s;
            return w[i - 1].y + s * (x - w[i - 1].x);
        }
        // a wall of blocks between two edges (a picture's pixels), lit at its outline; it goes out of the picture at `open`
        void wall(float x0, float x1, float edge, bool hangs, float lit) {
            auto& m = m_lit->mesh;
            float open = hangs ? LOW - m_h / k() : LOW, dir = hangs ? -1.f : 1.f;
            auto c = mix(good(), WHITE, 0.55f);
            quad4(m, at(x0, edge), col(mix(good(), NIGHT, 0.45f), 0.55f), at(x1, edge), col(mix(good(), NIGHT, 0.45f), 0.55f), at(x1, open), col(good(), 0.05f), at(x0, open), col(good(), 0.05f));
            auto edgeLine = [&](CCPoint a, CCPoint b, float from, float to) {
                path(m, { a, b }, 1.2f, [&](float t) { return col(c, 0.30f * (from + (to - from) * t) * (1.f + lit), 1.f); }, 11.f);
                path(m, { a, b }, 0.8f, [&](float t) { return col(mix(c, WHITE, 0.6f), from + (to - from) * t); });
            };
            edgeLine(at(x0, edge), at(x1, edge), 1.f, 1.f);
            for (float x = x0; x <= x1 + 1.f; x += 100.f) edgeLine(at(x, edge), at(x, open), x == x0 || x >= x1 - 1.f ? 1.f : 0.45f, 0.1f);
            for (float y = edge + dir * 100.f; (open - y) * dir > 8.f; y += dir * 100.f) edgeLine(at(x0, y), at(x1, y), 0.45f, 0.45f);
            for (float x = x0; x < x1 - 1.f; x += 100.f) {   // the small spikes
                CCPoint a = at(x + 6.f, edge), b = at(x + 94.f, edge), tip = at(x + 50.f, edge - dir * 40.f);
                m.light((a + b + tip) / 3.f, 22.f, col(c, 0.22f, 1.f));
                m.tri(a, col(NIGHT, 0.95f), tip, col(NIGHT, 0.95f), b, col(NIGHT, 0.95f));
                path(m, { a, tip, b }, 0.8f, [&](float) { return col(mix(c, WHITE, 0.6f), 1.f); });
            }
        }
        CCLabelBMFont* word(char const* text, float px, float py, ccColor3B c) {
            auto* l = synca::trLabel(text, synca::fontDisplay());
            l->setScale(0.5f);
            l->setColor(c);
            l->setPosition(at(px, py));
            this->addChild(l, 4);
            return l;
        }
    public:
        static BendFilm* create(float w, float h) {
            auto* f = made(new BendFilm());
            f->m_w = w;
            f->m_h = h;
            f->addChild(f->m_lit = Light::create(), 0);
            if ((f->m_icon = synca::modeIconNode(4))) {
                f->m_icon->setScale(0.95f);
                f->addChild(f->m_icon, 2);
            }
            f->m_press = f->word("Your press", 300.f, 500.f, late());
            f->m_hit = f->word("The hit", 595.f, 492.f, { 255, 130, 144 });
            f->m_steep = f->word("Steeper", 384.f, 372.f, mix(SAVED, WHITE, 0.25f));
            f->update(0.f);
            return f;
        }
        void update(float dt) override {
            constexpr float SPEED = 310.f, STOP = 1.1f, REST = 0.9f;
            m_t += std::min(dt, 0.05f);
            float before = (PRESS - LEFT) / SPEED, whole = WIDE / SPEED + STOP + REST, u = still() ? before + STOP + 1.6f : std::fmod(m_t, whole);
            // the film stands still at the press and shows what would happen
            float look = std::clamp((u - before) / STOP, 0.f, 1.f), x = LEFT + SPEED * (u < before ? u : before + std::max(0.f, u - before - STOP));
            float fade = still() ? 1.f : std::clamp(u / 0.25f, 0.f, 1.f) * std::clamp((whole - u) / 0.4f, 0.f, 1.f);
            bool pressed = u >= before;
            float end = std::min(x, LEFT + WIDE), steep = std::clamp((x - PRESS) / (JOIN - PRESS), 0.f, 1.f);
            auto& m = m_lit->mesh;
            m.v.clear();
            wall(-60.f, 40.f, 350.f, true, 0.f);
            wall(260.f, 460.f, 288.f, true, 0.f);
            wall(760.f, 860.f, 350.f, true, 0.f);
            ccColor3B const hurt { 255, 76, 96 };
            float struck = std::clamp((look - 0.45f) / 0.15f, 0.f, 1.f);
            wall(487.f, 687.f, 440.f, false, struck * (1.f - steep));
            // the way so far, the steep part of it in its own colour
            std::vector<CCPoint> line;
            auto draw = [&](float from, float to, ccColor3B c, float half, float power) {
                if (to <= from) return;
                line = { at(from, heightAt(from)) };
                for (auto const& p : way()) if (p.x > from && p.x < to) line.push_back(at(p.x, p.y));
                line.push_back(at(to, heightAt(to)));
                for (size_t i = 1; i < line.size(); ++i) {   // (piece by piece: a wave's corners are sharp)
                    segment(m, line[i - 1], line[i], half + 1.f, col(c, 0.30f * power * fade, 1.f), 12.f);
                    segment(m, line[i - 1], line[i], half, col(mix(c, WHITE, 0.35f), fade));
                }
                for (size_t i = 1; i + 1 < line.size(); ++i) m.disc(line[i], half, col(mix(c, WHITE, 0.35f), fade), 10);
            };
            auto trail = mix(good(), WHITE, 0.30f);
            draw(LEFT, std::min(end, PRESS), trail, 2.6f, 0.8f);
            draw(JOIN, end, trail, 2.6f, 0.8f);
            draw(PRESS, std::min(end, JOIN), SAVED, 3.2f, 1.6f);
            if (pressed) {
                // without it: 45 degrees, into the blocks
                float py = heightAt(PRESS), reach = PRESS + (HIT - PRESS) * std::clamp(look / 0.45f, 0.f, 1.f);
                float seen = fade * (x > PRESS + 1.f ? 0.75f : 1.f);
                segment(m, at(PRESS, py), at(reach, py - (reach - PRESS)), 3.f, col(hurt, 0.35f * seen, 1.f), 11.f);
                segment(m, at(PRESS, py), at(reach, py - (reach - PRESS)), 1.7f, col(mix(hurt, WHITE, 0.25f), seen));
                if (struck > 0.f) {
                    CCPoint h = at(HIT, py - (HIT - PRESS));
                    float r = 9.f + 6.f * (1.f - struck);
                    m.light(h, 30.f, col(hurt, 0.55f * seen, 1.f), 18);
                    segment(m, h + CCPoint(-r, -r), h + CCPoint(r, r), 1.5f, col(mix(hurt, WHITE, 0.5f), seen));
                    segment(m, h + CCPoint(-r, r), h + CCPoint(r, -r), 1.5f, col(mix(hurt, WHITE, 0.5f), seen));
                }
                gem(m, at(PRESS, py), 5.f, late(), fade);
                if (float ring = std::clamp((u - before) / 0.5f, 0.f, 1.f); ring < 1.f) hexPart(m, at(PRESS, py), 6.f + 22.f * ease(ring), 1.1f, 0.f, 1.f, [&](float) { return col(late(), 1.f - ring); });
            }
            auto shine = [&](CCLabelBMFont* l, float a) { l->setOpacity(static_cast<GLubyte>(255.f * std::clamp(a, 0.f, 1.f) * fade)); };
            shine(m_press, (u - before) / 0.2f);
            shine(m_hit, struck);
            shine(m_steep, steep);
            if (!m_icon) return;
            float slope = 0.f, h = heightAt(std::min(x, LEFT + WIDE - 1.f), &slope), want = std::atan(slope) * 57.29578f;
            m_turn += (want - m_turn) * (dt > 0.f ? std::min(1.f, dt * 26.f) : 1.f);
            m_icon->setRotation(m_turn);
            m_icon->setPosition(at(x, h));
            m_icon->setVisible(x < LEFT + WIDE - 2.f);
        }
    };

    // THE CURSOR'S LIGHT (v1.0.41): a soft glow that follows the mouse with a tail behind it, and what a click does: a flash, two hexagon waves that run
    // out of it, rays to the corners and sparks that fly with them. One draw call
    class CursorLight : public CCNode {
        struct Click {
            CCPoint at;
            float t = 0.f, turn = 0.f;
        };
        Light* m_lit = nullptr;
        std::vector<Click> m_clicks;
        CCPoint m_mouse, m_at, m_tail;
        float m_t = 0.f, m_power = 0.f;
        bool m_seen = false, m_down = false;
        static constexpr float LONG = 0.62f;
    public:
        static CursorLight* create() {
            auto* c = made(new CursorLight());
            c->addChild(c->m_lit = Light::create());
            return c;
        }
        void mouse(CCPoint at, bool down) {
            if (!m_seen) m_at = m_tail = at;
            m_seen = true;
            m_mouse = at;
            m_down = down;
        }
        void click(CCPoint at) {
            if (m_clicks.size() >= 8) m_clicks.erase(m_clicks.begin());
            m_clicks.push_back({ at, 0.f, static_cast<float>(std::rand() % 628) / 100.f });
        }
        void update(float dt) override {
            dt = std::min(dt, 0.05f);
            m_t += dt;
            auto& m = m_lit->mesh;
            m.v.clear();
            auto c = good(), second = early();
            if (m_seen) {
                m_at = m_at + (m_mouse - m_at) * (1.f - std::exp(-dt * 22.f));
                m_tail = m_tail + (m_at - m_tail) * (1.f - std::exp(-dt * 7.f));
                m_power += ((m_down ? 1.f : 0.f) - m_power) * (1.f - std::exp(-dt * 16.f));
                float breath = 0.5f + 0.5f * std::sin(m_t * 2.6f), away = ccpLength(m_at - m_tail);
                m.light(m_at, 78.f + 8.f * breath + 26.f * m_power, col(c, 0.20f + 0.05f * breath + 0.10f * m_power, 1.f), 36);
                m.light(m_at, 30.f + 3.f * breath - 8.f * m_power, col(mix(c, WHITE, 0.45f), 0.26f + 0.30f * m_power, 1.f), 28);
                if (away > 3.f) {
                    std::vector<CCPoint> tail;
                    for (int i = 0; i <= 12; ++i) tail.push_back(m_tail + (m_at - m_tail) * (static_cast<float>(i) / 12.f));
                    float show = std::min(1.f, away / 60.f);
                    path(m, tail, 2.f, [&](float t) { return col(mix(second, c, t), 0.42f * t * t * show, 1.f); }, 26.f);
                    path(m, tail, 0.7f, [&](float t) { return col(mix(c, WHITE, 0.6f * t), 0.55f * t * t * show, 1.f); }, 3.f);
                }
            }
            std::erase_if(m_clicks, [&](Click& k) { return (k.t += dt) >= LONG; });
            for (auto const& k : m_clicks) {
                float u = k.t / LONG, out = ease(u), gone = (1.f - u) * (1.f - u);
                m.light(k.at, 20.f + 44.f * out, col(mix(c, WHITE, 0.5f), 0.75f * gone * gone, 1.f), 28);
                // the two waves: the second starts later and is turned by half a corner
                auto wave = [&](float v, float r, float half, ccColor3B tone, float turn) {
                    if (v <= 0.f || v >= 1.f) return;
                    float e = ease(v), a = (1.f - v) * (1.f - v);
                    hexPart(m, k.at, 5.f + r * e, half, turn, turn + 1.f, [&](float) { return col(tone, 0.45f * a, 1.f); }, 11.f);
                    hexPart(m, k.at, 5.f + r * e, half * (1.f - 0.6f * v), turn, turn + 1.f, [&](float) { return col(mix(tone, WHITE, 0.45f), a); });
                };
                wave(u / 0.85f, 40.f, 1.5f, c, 0.f);
                wave((u - 0.14f) / 0.86f, 25.f, 1.0f, second, 0.f);
                for (int i = 0; i < 6; ++i) {
                    CCPoint way = hexAt(static_cast<float>(i) / 6.f, 1.f);
                    CCPoint a = k.at + way * (10.f + 36.f * ease(u * 1.1f)), b = k.at + way * (16.f + 52.f * out);
                    path(m, { a, b }, 1.1f * (1.f - u), [&](float t) { return col(mix(c, WHITE, 0.3f + 0.6f * t), gone * (0.3f + 0.7f * t), 0.4f); });
                }
                for (int i = 0; i < 9; ++i) {   // the sparks: each its own way, falling a little
                    float a = k.turn + 2.39996f * static_cast<float>(i), reach = 26.f + 34.f * std::fmod(static_cast<float>(i) * 0.618f + k.turn, 1.f);
                    CCPoint p = k.at + CCPoint(std::cos(a) * reach * out, std::sin(a) * reach * out - 16.f * u * u);
                    m.spark(p, (4.f + 3.f * std::fmod(static_cast<float>(i) * 0.37f, 1.f)) * (1.f - 0.7f * u), a + u * 3.f, col(i % 3 == 0 ? WHITE : i % 3 == 1 ? mix(c, WHITE, 0.3f) : mix(second, WHITE, 0.3f), 1.f - u * u, 0.4f));
                }
            }
        }
    };

    // THE CAT IN THE CORNER (v1.0.41): its dots glow in a slow pulse, more under the mouse
    class GlowCat : public CCNode {
        CCNodeRGBA* m_glow = nullptr;
        float m_t = 0.f, m_over = 0.f;
    public:
        static GlowCat* create(float height) {
            auto* mark = synca::brand::cat(height);
            if (!mark) return nullptr;
            auto* g = made(new GlowCat());
            auto size = mark->getContentSize();
            g->setContentSize(size);
            g->setAnchorPoint({ 0.5f, 0.5f });
            mark->setPosition(size / 2.f);
            g->addChild(mark, 1);
            if ((g->m_glow = typeinfo_cast<CCNodeRGBA*>(synca::brand::catGlow(height)))) {
                g->m_glow->setPosition(size / 2.f);
                g->addChild(g->m_glow, 0);
            }
            return g;
        }
        void update(float dt) override {
            if (!m_glow) return;
            m_t += std::min(dt, 0.05f);
            auto size = this->getContentSize();
            bool over = CCRect(0.f, 0.f, size.width, size.height).containsPoint(mouseIn(this));
            m_over += ((over ? 1.f : 0.f) - m_over) * std::min(1.f, dt * 10.f);
            float pulse = still() ? 0.5f : 0.5f - 0.5f * std::cos(m_t * 2.4f);
            m_glow->setOpacity(static_cast<GLubyte>(255.f * std::min(1.f, 0.16f + 0.56f * pulse + 0.35f * m_over)));
        }
    };

    // where a band lies in the level, small (on its card)
    class BandStrip : public CCNode {
        Light* m_lit = nullptr;
        ccColor3B m_color;
        int m_band = 0;
        float m_w = 0.f, m_t = 0.f, m_from = 0.f, m_to = 0.f;
    public:
        static BandStrip* create(float w, int band, ccColor3B color) {
            auto* s = made(new BandStrip());
            s->m_w = w;
            s->m_band = band;
            s->m_color = color;
            s->addChild(s->m_lit = Light::create());
            return s;
        }
        void update(float dt) override {
            m_t += dt;
            float k = still() ? 1.f : 1.f - std::exp(-std::min(dt, 0.05f) * 10.f);
            m_from += (static_cast<float>(studio.bandStart[m_band]) / 100.f - m_from) * k;
            m_to += (static_cast<float>(studio.bandEnd[m_band]) / 100.f - m_to) * k;
            auto& m = m_lit->mesh;
            m.v.clear();
            segment(m, CCPoint(0.f, 0.f), CCPoint(m_w, 0.f), 1.6f, col(WHITE, 0.10f));
            if (m_to - m_from < 0.003f) return;
            std::vector<CCPoint> line;
            for (int i = 0; i <= 24; ++i) line.push_back(CCPoint(m_w * (m_from + (m_to - m_from) * static_cast<float>(i) / 24.f), 0.f));
            path(m, line, 1.6f, [&](float) { return col(m_color, 0.45f, 1.f); }, 13.f);
            path(m, line, 1.8f, [&](float t) { return col(mix(m_color, WHITE, 0.15f + (energy::on() ? 0.6f * std::pow(0.5f + 0.5f * std::sin(t * 7.f - m_t * 3.f), 6.f) : 0.f)), 1.f); });
            gem(m, line.front(), 3.6f, m_color);
            gem(m, line.back(), 3.6f, m_color);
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
        Light* m_lit = nullptr;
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
        // a stone plate with pointed ends: its edge below, its body, the lit upper half, a light that runs over it
        void plate(float a, float b, ccColor3B c, bool lit, float breath) {
            auto& m = m_lit->mesh;
            float tip = std::min(13.f, (b - a) / 2.f), h = TALL / 2.f;
            std::vector<CCPoint> round = { CCPoint(a, 0.f), CCPoint(a + tip, h), CCPoint(b - tip, h), CCPoint(b, 0.f), CCPoint(b - tip, -h), CCPoint(a + tip, -h), CCPoint(a, 0.f) };
            path(m, round, 1.f, [&](float) { return col(c, (lit ? 0.55f : 0.28f) + 0.2f * breath, 1.f); }, lit ? 24.f : 17.f);
            auto half = [&](float y, float down, ccColor3B edge, ccColor3B middle) {
                quad4(m, CCPoint(a, down), col(middle, 1.f), CCPoint(b, down), col(middle, 1.f), CCPoint(b - tip, y + down), col(edge, 1.f), CCPoint(a + tip, y + down), col(edge, 1.f));
            };
            auto dark = mix(c, NIGHT, 0.72f);
            half(-h, -5.f, dark, dark);   // (how thick it is)
            quad4(m, CCPoint(a, 0.f), col(dark, 1.f), CCPoint(a, -5.f), col(dark, 1.f), CCPoint(b, -5.f), col(dark, 1.f), CCPoint(b, 0.f), col(dark, 1.f));
            half(-h, 0.f, mix(c, NIGHT, 0.55f), mix(c, NIGHT, 0.22f));
            half(h, 0.f, mix(c, WHITE, lit ? 0.50f : 0.30f), mix(c, NIGHT, 0.05f));
            if (energy::on() && b - a > 30.f) {
                float w = 26.f, run = a + tip + (b - a - 2.f * tip + w) * std::fmod(m_t * 0.22f + a * 0.003f, 1.f);
                float x0 = std::clamp(run - w, a + tip, b - tip), x1 = std::clamp(run, a + tip, b - tip), mid = (x0 + x1) * 0.5f;
                quad4(m, CCPoint(x0, -h), col(WHITE, 0.f), CCPoint(mid, -h), col(WHITE, 0.10f, 0.5f), CCPoint(mid, h), col(WHITE, 0.34f, 0.5f), CCPoint(x0, h), col(WHITE, 0.f));
                quad4(m, CCPoint(mid, -h), col(WHITE, 0.10f, 0.5f), CCPoint(x1, -h), col(WHITE, 0.f), CCPoint(x1, h), col(WHITE, 0.f), CCPoint(mid, h), col(WHITE, 0.34f, 0.5f));
            }
            path(m, round, 0.7f, [&](float) { return col(mix(c, WHITE, lit ? 0.85f : 0.5f), 0.95f); });
        }    public:
        static BandLine* create(float w, CCNode* clip) {
            auto* c = made(new BandLine());
            c->m_w = w;
            c->m_clip = clip;
            c->addChild(c->m_lit = Light::create());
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
            auto& m = m_lit->mesh;
            m.v.clear();
            // the whole level
            segment(m, CCPoint(0.f, 0.f), CCPoint(m_w, 0.f), 5.f, col(NIGHT, 0.8f));
            segment(m, CCPoint(0.f, 0.f), CCPoint(m_w, 0.f), 1.f, col(good(), 0.35f, 1.f), 18.f);
            segment(m, CCPoint(0.f, 0.f), CCPoint(m_w, 0.f), 0.8f, col(WHITE, 0.45f));
            for (int p = 0; p <= 100; p += 5) {
                CCPoint at(x(static_cast<float>(p)), -TALL / 2.f - 7.f);
                if (p % 10) segment(m, at, at + CCPoint(0.f, 3.f), 0.3f, col(WHITE, 0.35f));
                else hexFill(m, at + CCPoint(0.f, 1.f), 2.4f, col(WHITE, 0.9f), col(good(), 0.8f));
            }            auto mouse = mouseIn(this);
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
                plate(a, b, c, lit, breath);
                for (int side = 0; side < 2 && b - a > 34.f; ++side) {   // the two handles
                    float hx = side ? b - 10.f : a + 10.f;
                    for (int s = -1; s <= 1; s += 2) segment(m, CCPoint(hx + 1.7f * static_cast<float>(s), -6.f), CCPoint(hx + 1.7f * static_cast<float>(s), 6.f), 0.5f, col(WHITE, lit ? 0.95f : 0.6f));
                }                std::string text = b - a > 96.f && m_name ? m_name(i) : fmt::format("{}", i + 1);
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
                segment(m, CCPoint(px, -TALL / 2.f - 4.f), CCPoint(px, TALL / 2.f + 8.f), 0.8f, col(WHITE, 0.95f));
                segment(m, CCPoint(px, -TALL / 2.f - 4.f), CCPoint(px, TALL / 2.f + 8.f), 0.8f, col(good(), 0.5f, 1.f), 14.f);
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
