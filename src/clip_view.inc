// THE PIECES OF THE CLICK SYNC PAGE (menu.cpp includes this): the big record hexagon, the line that says what happens now, the small film that
// shows what the recorder does with a click, the film strip of the last video and the microphone's level. They only draw.

namespace clipv {
    inline std::string clock(float s) {
        int n = std::max(0, static_cast<int>(s));
        return fmt::format("{}:{:02}", n / 60, n % 60);
    }

    // the key that starts and stops a recording, as the player set it
    inline std::string keyName() {
        auto setting = std::dynamic_pointer_cast<geode::KeybindSettingV3>(Mod::get()->getSetting("bind-clip-record"));
        if (!setting || setting->getValue().empty()) return {};
        return setting->getValue().front().toString();
    }

    inline CCLabelBMFont* plain(char const* font, ccColor3B color, CCPoint anchor) {
        auto* l = CCLabelBMFont::create(" ", font);
        l->setUserData(reinterpret_cast<void*>(1));
        l->setAnchorPoint(anchor);
        l->setColor(color);
        return l;
    }

    // THE RECORD HEXAGON: still = ready, dashes run round it = the next level is recorded, it beats with the microphone = it records, the ring
    // fills = the video is made
    class RecGem : public CCNode {
        CCSprite* m_body = nullptr;
        CCSprite* m_red = nullptr;
        CCSprite* m_ring[2] = { nullptr, nullptr };
        CCNode* m_all = nullptr;
        CCDrawNode* m_draw = nullptr;
        CCLabelBMFont* m_text = nullptr;
        float m_size = 0.f, m_t = 0.f, m_level = 0.f, m_lit = 0.f, m_fill = 0.f, m_turn = 0.f;
        int m_last = -1;
    public:
        static RecGem* create(float size) {
            auto* g = view::made(new RecGem());
            g->m_size = size;
            g->setContentSize({ size, size });
            CCPoint c(size / 2.f, size / 2.f);
            g->m_draw = CCDrawNode::create();
            g->m_draw->setPosition(c);
            g->addChild(g->m_draw, 0);
            for (int i = 0; i < 2; ++i) {
                g->m_ring[i] = live::hexLine(size * (i ? 1.24f : 1.06f), i ? 1.f : 1.8f);
                if (!g->m_ring[i]) continue;
                g->m_ring[i]->setPosition(c);
                g->m_ring[i]->setColor(themeColor({ 255, 156, 228 }));
                g->m_ring[i]->setOpacity(i ? 80 : 190);
                g->addChild(g->m_ring[i], 1);
            }
            g->m_all = CCNode::create();
            g->m_all->setPosition(c);
            g->addChild(g->m_all, 2);
            g->m_body = live::hexGem(size * 0.84f);
            g->m_red = live::hexGem(size * 0.84f, { 255, 60, 96 }, { 190, 14, 74 });
            for (auto* s : { g->m_body, g->m_red }) {
                if (!s) continue;
                s->setRotation(90.f);
                g->m_all->addChild(s);
            }
            if (g->m_red) g->m_red->setOpacity(0);
            g->m_text = plain(synca::fontTitle(), { 255, 250, 255 }, { 0.5f, 0.5f });
            g->m_all->addChild(g->m_text, 3);
            g->update(0.f);
            return g;
        }

        void update(float dt) override {
            dt = std::min(dt, 0.05f);
            bool calm = view::still();
            if (!calm) m_t += dt;
            auto now = clip::state();
            bool rec = now == clip::State::Recording, making = now == clip::State::Making, armed = now == clip::State::Armed;
            float k = calm ? 1.f : 1.f - std::exp(-dt * 8.f);
            m_lit += ((rec ? 1.f : 0.f) - m_lit) * k;
            m_level += ((rec ? std::sqrt(std::clamp(clicksync::micLevel(), 0.f, 1.f)) : 0.f) - m_level) * (calm ? 1.f : 1.f - std::exp(-dt * 14.f));
            m_fill += ((making ? clip::progress() : 0.f) - m_fill) * k;
            if (m_red) m_red->setOpacity(static_cast<GLubyte>(255.f * m_lit));
            m_all->setScale(1.f + 0.018f * std::sin(m_t * (rec ? 4.4f : 1.9f)) + 0.10f * m_level);
            m_turn += dt * (calm ? 0.f : making ? 90.f : armed ? 55.f : rec ? 34.f : 12.f);
            if (m_ring[0]) m_ring[0]->setRotation(m_turn);
            if (m_ring[1]) m_ring[1]->setRotation(-m_turn * 0.6f);
            int id = static_cast<int>(now);
            if (m_last != id) {
                if (m_last >= 0 && !calm) live::burst(this, { m_size / 2.f, m_size / 2.f }, m_size * 0.9f, rec || armed);
                m_last = id;
            }
            std::string text = rec ? "STOP" : armed ? "READY" : making ? fmt::format("{:.0f}%", clip::progress() * 100.f) : "REC";
            text = making ? text : synca::trText(text);
            if (text != m_text->getString()) {
                m_text->setString(text.c_str());
                synca::fitLabel(m_text, m_size * 0.56f, m_size * 0.3f, 0.9f, 0.3f);
            }
            m_draw->clear();
            auto line = [&](float r, float from, float to, float thick, ccColor4F color) {
                int steps = std::max(2, static_cast<int>((to - from) * 60.f));
                for (int i = 0; i < steps; ++i) {
                    float a = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps), b = from + (to - from) * static_cast<float>(i + 1) / static_cast<float>(steps);
                    m_draw->drawSegment(view::hexAt(a, r), view::hexAt(b, r), thick, color);
                }
            };
            float r = m_size * 0.68f;
            if (armed) for (int i = 0; i < 3; ++i) line(r, static_cast<float>(i) / 3.f + m_t * 0.22f, static_cast<float>(i) / 3.f + 0.13f + m_t * 0.22f, 1.6f, view::tone(view::good(), 0.95f));
            if (rec) {   // rings of light run outwards, quicker and brighter the louder the microphone is
                for (int i = 0; i < 2; ++i) {
                    float p = calm ? 0.4f : std::fmod(m_t * 0.7f + static_cast<float>(i) * 0.5f, 1.f);
                    line(m_size * (0.5f + 0.32f * p), 0.f, 1.f, 1.2f, view::tone({ 255, 70, 120 }, (1.f - p) * (0.35f + 0.6f * m_level)));
                }
            }
            if (making || m_fill > 0.01f) {
                line(r, 0.f, 1.f, 1.f, view::tone(view::good(), 0.18f));
                line(r, 0.f, std::clamp(m_fill, 0.01f, 1.f), 2.2f, view::tone(view::good(), 1.f));
            }
        }
    };

    // what happens now, and what to do next
    class Now : public CCNode {
        CCLabelBMFont* m_head = nullptr;
        CCLabelBMFont* m_text = nullptr;
        float m_w = 0.f;
        std::string m_a, m_b;
    public:
        static Now* create(float w) {
            auto* n = view::made(new Now());
            n->m_w = w;
            n->m_head = plain(synca::fontTitle(), { 255, 246, 255 }, { 0.f, 0.5f });
            n->addChild(n->m_head);
            n->m_text = plain(synca::fontBody(), themeColor({ 236, 206, 244 }), { 0.f, 1.f });
            n->m_text->setPosition({ 0.f, -20.f });
            n->addChild(n->m_text);
            n->update(0.f);
            return n;
        }
        void update(float) override {
            std::string head, text, key = keyName();
            auto say = [&](char const* with, char const* without) {   // {} = the key
                auto line = synca::trText(key.empty() ? without : with);
                if (auto at = line.find("{}"); at != std::string::npos) line.replace(at, 2, key);
                return line;
            };
            switch (clip::state()) {
                case clip::State::Idle:
                    head = synca::trText("READY FOR YOUR NEXT LEVEL");
                    text = clip::lastError().empty() ? say("Press {}, open a level and play. Press it again: the video is made by itself, with every click where the game took it.", "Press REC, open a level and play. Press STOP: the video is made by itself, with every click where the game took it.")
                        : synca::trText("No video:") + " " + clip::lastError();
                    break;
                case clip::State::Armed:
                    head = synca::trText("NOW OPEN A LEVEL");
                    text = say("The recording starts by itself. {} stops it.", "The recording starts by itself.");
                    break;
                case clip::State::Recording:
                    head = synca::trText("RECORDING") + "  " + clock(clip::seconds());
                    text = say("{} stops it and makes the video.", "STOP makes the video.");
                    break;
                case clip::State::Making:
                    head = synca::trText("MAKING YOUR VIDEO");
                    text = synca::trText("Every click is being put where the game took it.");
                    break;
            }
            if (head != m_a) {
                m_a = head;
                m_head->setString(head.c_str());
                synca::fitLabel(m_head, m_w, 34.f, 0.92f, 0.4f, false);
                m_head->setAnchorPoint({ 0.f, 0.5f });
            }
            if (text != m_b) {
                m_b = text;
                m_text->setString(text.c_str());
                synca::wrapLabel(m_text, m_w, 1.42f);
                m_text->setAnchorPoint({ 0.f, 1.f });
            }
        }
    };

    // THE FILM OF ONE CLICK: your finger is early, the game takes the click later, and in the video its sound moves there with it
    class HowTo : public CCNode {
        CCDrawNode* m_draw = nullptr;
        CCLabelBMFont* m_plus = nullptr;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f;
        static constexpr float LEFT = 104.f, LONG = 4.6f;
        float lane(int i) const { return m_h - 20.f - static_cast<float>(i) * (m_h - 34.f) / 2.f; }
    public:
        static HowTo* create(float w, float h) {
            auto* n = view::made(new HowTo());
            n->m_w = w;
            n->m_h = h;
            n->m_t = view::still() ? 3.6f : 0.f;
            n->m_draw = CCDrawNode::create();
            n->addChild(n->m_draw, 1);
            char const* names[3] = { "Your finger", "The game", "The video" };
            for (int i = 0; i < 3; ++i) {
                auto* l = plain(synca::fontDisplay(), themeColor({ 255, 222, 246 }), { 1.f, 0.5f });
                l->setString(synca::trText(names[i]).c_str());
                synca::fitLabel(l, LEFT - 22.f, 24.f, 0.5f, 0.26f, false);
                l->setAnchorPoint({ 1.f, 0.5f });
                l->setPosition({ LEFT - 14.f, n->lane(i) });
                n->addChild(l, 2);
            }
            n->m_plus = plain(synca::fontDisplay(), { 255, 224, 150 }, { 0.5f, 0.5f });
            n->m_plus->setString("+5t");
            n->m_plus->setScale(0.46f);
            n->addChild(n->m_plus, 3);
            n->update(0.f);
            return n;
        }
        void update(float dt) override {
            if (!view::still()) m_t = std::fmod(m_t + std::min(dt, 0.05f), LONG);
            float room = m_w - LEFT - 10.f, head = LEFT + room * std::clamp(m_t / 3.4f, 0.f, 1.f);
            float fade = std::clamp((LONG - m_t) / 0.5f, 0.f, 1.f) * std::clamp(m_t / 0.2f, 0.f, 1.f);
            m_draw->clear();
            for (int i = 0; i < 3; ++i) {
                m_draw->drawSegment({ LEFT, lane(i) }, { m_w - 10.f, lane(i) }, 0.7f, view::tone(view::good(), 0.28f));
                for (int k = 0; k <= 30; ++k) {
                    float x = LEFT + room * static_cast<float>(k) / 30.f;
                    m_draw->drawSegment({ x, lane(i) - 3.f }, { x, lane(i) + 3.f }, 0.4f, view::tone(view::good(), 0.2f));
                }
            }
            m_draw->drawSegment({ head, lane(2) - 14.f }, { head, lane(0) + 14.f }, 0.7f, view::tone({ 255, 255, 255 }, 0.55f * fade));
            auto hex = [&](CCPoint at, float r, ccColor3B color, float a) {
                std::array<CCPoint, 6> p;
                for (int i = 0; i < 6; ++i) p[static_cast<size_t>(i)] = at + view::hexAt(static_cast<float>(i) / 6.f, r);
                m_draw->drawPolygon(p.data(), 6, view::tone(color, a), 0.6f, view::tone({ 255, 255, 255 }, a * 0.8f));
            };
            // (the first click is early and waits, the second one is on time)
            static constexpr float FINGER[2] = { 0.16f, 0.66f }, GAME[2] = { 0.36f, 0.66f };
            float plus = 0.f;
            for (int c = 0; c < 2; ++c) {
                float x0 = LEFT + room * FINGER[c], x1 = LEFT + room * GAME[c];
                auto since = [&](float x) { return (head - x) / room * 3.4f; };
                float a = since(x0), b = since(x1);
                if (a > 0.f) {
                    float pop = view::ease(a / 0.35f);
                    hex({ x0, lane(0) }, 4.f + 4.f * pop, view::early(), fade);
                    if (a < 0.6f) hex({ x0, lane(0) }, 8.f + 16.f * a, view::early(), fade * 0.4f * (1.f - a / 0.6f));
                }
                if (b > 0.f) {
                    float pop = view::ease(b / 0.35f);
                    hex({ x1, lane(1) }, 4.f + 4.f * pop, view::good(), fade);
                    if (b < 0.6f) hex({ x1, lane(1) }, 8.f + 16.f * b, view::good(), fade * 0.4f * (1.f - b / 0.6f));
                }
                if (c == 0 && a > 0.f) {   // the wait between the two
                    float to = std::min(head, x1);
                    m_draw->drawSegment({ x0, (lane(0) + lane(1)) / 2.f }, { to, (lane(0) + lane(1)) / 2.f }, 0.9f, view::tone({ 255, 210, 120 }, 0.9f * fade));
                    plus = std::clamp(b / 0.3f, 0.f, 1.f) * fade;
                }
                // its sound, as the microphone heard it, glides to where the game took it
                float glide = c == 0 ? view::ease((b - 0.15f) / 0.7f) : 1.f, x = x0 + (x1 - x0) * (b > 0.15f ? glide : 0.f);
                if (a > 0.f) {
                    for (int k = 0; k < 13; ++k) {
                        float fall = std::exp(-static_cast<float>(k) * 0.26f), tall = 12.f * fall * (0.55f + 0.45f * std::abs(std::sin(static_cast<float>(k) * 1.9f)));
                        float bx = x + static_cast<float>(k) * 2.8f;
                        if (bx > head && b < 0.15f) break;
                        m_draw->drawSegment({ bx, lane(2) - tall }, { bx, lane(2) + tall }, 0.85f, view::tone(view::mix({ 255, 255, 255 }, view::good(), 0.55f), 0.95f * fade));
                    }
                }
            }
            m_plus->setPosition({ LEFT + room * (FINGER[0] + GAME[0]) / 2.f, (lane(0) + lane(1)) / 2.f + 10.f });
            m_plus->setOpacity(static_cast<GLubyte>(255.f * plus));
        }
    };

    // the small pictures of a video, one after the other, as one texture
    inline CCTexture2D* pictures(clip::Saved const& s) {
        int n = s.thumbs;
        size_t one = static_cast<size_t>(clip::THUMB_W) * clip::THUMB_H * 3;
        if (n <= 0 || s.strip.size() < one * static_cast<size_t>(n)) return nullptr;
        std::vector<uint8_t> flat(one * static_cast<size_t>(n));
        size_t row = static_cast<size_t>(clip::THUMB_W) * 3;
        for (int i = 0; i < n; ++i) for (int y = 0; y < clip::THUMB_H; ++y)
            std::copy_n(s.strip.data() + one * static_cast<size_t>(i) + row * static_cast<size_t>(y), row, flat.data() + (static_cast<size_t>(y) * static_cast<size_t>(n) + static_cast<size_t>(i)) * row);
        auto* t = new CCTexture2D();
        if (!t->initWithData(flat.data(), kCCTexture2DPixelFormat_RGB888, clip::THUMB_W * n, clip::THUMB_H, CCSize(static_cast<float>(clip::THUMB_W * n), static_cast<float>(clip::THUMB_H)))) {
            t->release();
            return nullptr;
        }
        t->autorelease();
        return t;
    }

    // picture `i` of the strip, `w` points wide
    inline CCSprite* picture(CCTexture2D* t, int i, int of, float w) {
        if (!t || of <= 0) return nullptr;
        auto whole = t->getContentSize();
        float one = whole.width / static_cast<float>(of);
        auto* s = CCSprite::createWithTexture(t, CCRect(one * static_cast<float>(i), 0.f, one, whole.height));
        s->setScale(w / one);
        return s;
    }

    // THE FILM STRIP: the last video from its start to its end; a light runs along it and lifts the picture it passes
    class Film : public CCNode {
        CCDrawNode* m_back = nullptr;
        CCDrawNode* m_top = nullptr;
        std::vector<CCSprite*> m_pictures;
        std::vector<CCSprite*> m_empty;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f, m_one = 0.f;
        static constexpr int N = 12;
        float at(int i) const { return m_one * (static_cast<float>(i) + 0.5f); }
    public:
        static Film* create(float w, float h, clip::Saved const* video) {
            auto* f = view::made(new Film());
            f->m_w = w;
            f->m_h = h;
            f->m_one = w / static_cast<float>(N);
            f->m_back = CCDrawNode::create();
            f->addChild(f->m_back, 0);
            f->m_top = CCDrawNode::create();
            f->addChild(f->m_top, 4);
            ccColor4F none { 0.f, 0.f, 0.f, 0.f };
            f->m_back->drawRect({ 0.f, 0.f }, { w, h }, neonPremul({ 0.03f, 0.01f, 0.05f, 0.82f }), 0.f, none);
            for (float x = 7.f; x < w - 6.f; x += 15.6f) for (float y : { 4.f, h - 9.f }) f->m_back->drawRect({ x, y }, { x + 7.f, y + 5.f }, view::tone(view::good(), 0.34f), 0.f, none);
            auto* t = video ? pictures(*video) : nullptr;
            for (int i = 0; i < N; ++i) {
                CCSprite* s = t ? picture(t, i * video->thumbs / N, video->thumbs, f->m_one - 5.f) : nullptr;
                if (s) f->m_pictures.push_back(s);
                else if (auto* hex = live::hexLine(26.f, 1.4f)) {
                    hex->setColor(themeColor({ 255, 130, 218 }));
                    f->m_empty.push_back(hex);
                    s = hex;
                }
                if (!s) continue;
                s->setPosition({ f->at(i), h / 2.f });
                f->addChild(s, 2);
            }
            f->update(0.f);
            return f;
        }
        void update(float dt) override {
            bool calm = view::still();
            if (!calm) m_t += std::min(dt, 0.05f);
            float head = std::fmod(m_t * 86.f, m_w + 160.f) - 80.f;
            m_top->clear();
            for (size_t i = 0; i < m_pictures.size(); ++i) {
                auto* s = m_pictures[i];
                float near01 = calm ? 0.f : std::exp(-std::pow((s->getPositionX() - head) / (m_one * 0.7f), 2.f));
                s->setScale((m_one - 5.f) / s->getContentSize().width * (1.f + 0.17f * near01));
                s->setZOrder(near01 > 0.5f ? 3 : 2);
                auto light = static_cast<GLubyte>(176.f + 79.f * near01);
                s->setColor(calm ? ccColor3B { 255, 255, 255 } : ccColor3B { light, light, light });
            }
            for (size_t i = 0; i < m_empty.size(); ++i) {
                auto* s = m_empty[i];
                s->setRotation(m_t * 20.f + static_cast<float>(i) * 10.f);
                s->setOpacity(static_cast<GLubyte>(70.f + 60.f * std::sin(m_t * 1.6f - static_cast<float>(i) * 0.55f)));
            }
            if (calm || head < 0.f || head > m_w) return;
            m_top->drawSegment({ head, 0.f }, { head, m_h }, 0.8f, view::tone({ 255, 255, 255 }, 0.85f));
            std::array<CCPoint, 6> p;
            for (float y : { 0.f, m_h }) {
                for (int k = 0; k < 6; ++k) p[static_cast<size_t>(k)] = CCPoint(head, y) + view::hexAt(static_cast<float>(k) / 6.f, 5.f);
                m_top->drawPolygon(p.data(), 6, view::tone(view::good(), 1.f), 0.6f, view::tone({ 255, 255, 255 }, 0.9f));
            }
        }
    };

    // THE MICROPHONE'S LEVEL: a row of hexagons that light up; the bright one is the loudest of the last second
    inline bool micTest = false;
    inline int meters = 0;
    class MicMeter : public CCNode {
        CCDrawNode* m_draw = nullptr;
        CCLabelBMFont* m_text = nullptr;
        float m_w = 0.f, m_level = 0.f, m_peak = 0.f, m_t = 0.f;
        std::string m_shown = "?";
        static constexpr int N = 19;
    public:
        static MicMeter* create(float w) {
            auto* m = view::made(new MicMeter());
            m->m_w = w;
            m->m_draw = CCDrawNode::create();
            m->addChild(m->m_draw);
            m->m_text = plain(synca::fontBody(), themeColor({ 236, 206, 244 }), { 0.f, 1.f });
            m->m_text->setPosition({ 0.f, -18.f });
            m->addChild(m->m_text);
            m->update(0.f);
            return m;
        }
        void onEnter() override {
            CCNode::onEnter();
            ++meters;
        }
        // the page is gone: the test ends and the microphone is closed again (a recording keeps it)
        void onExit() override {
            --meters;
            geode::queueInMainThread([] {
                if (meters > 0 || !micTest) return;
                micTest = false;
                if (clip::state() == clip::State::Idle) clicksync::hold(false);
            });
            CCNode::onExit();
        }
        void update(float dt) override {
            dt = std::min(dt, 0.05f);
            m_t += dt;
            bool on = clicksync::micRunning();
            float now = on ? std::sqrt(std::clamp(clicksync::micLevel(), 0.f, 1.f)) : 0.f;
            m_level += (now - m_level) * (1.f - std::exp(-dt * (now > m_level ? 40.f : 9.f)));
            m_peak = std::max(m_peak - dt * 0.35f, now);
            std::string text;
            if (on) text = clicksync::micNow() + ": " + synca::trText(m_peak < 0.06f ? "very quiet. Click a few times." : m_peak > 0.97f ? "too loud, turn it down." : "I hear you.");
            else if (clicksync::micOpening()) text = synca::trText("Opening the microphone...");
            else text = clicksync::micError().empty() ? synca::trText("TEST MIC shows how loud your clicks are. Nothing is kept.") : clicksync::micError();
            if (text != m_shown) {
                m_shown = text;
                m_text->setString(text.c_str());
                synca::wrapLabel(m_text, m_w, 1.35f);
                m_text->setAnchorPoint({ 0.f, 1.f });
            }
            m_draw->clear();
            float step = m_w / static_cast<float>(N), r = step * 0.46f;
            int peak = static_cast<int>(m_peak * static_cast<float>(N) - 0.01f);
            for (int i = 0; i < N; ++i) {
                float part = static_cast<float>(i) / static_cast<float>(N - 1), lit = std::clamp(m_level * static_cast<float>(N) - static_cast<float>(i), 0.f, 1.f);
                auto color = part > 0.88f ? ccColor3B { 255, 96, 110 } : view::mix(view::early(), view::good(), part);
                std::array<CCPoint, 6> p;
                for (int k = 0; k < 6; ++k) p[static_cast<size_t>(k)] = CCPoint(step * (static_cast<float>(i) + 0.5f), 0.f) + view::hexAt(static_cast<float>(k) / 6.f, r * (1.f + 0.12f * lit));
                float idle = on || view::still() ? 0.16f : 0.13f + 0.07f * std::sin(m_t * 2.f - static_cast<float>(i) * 0.4f);
                bool top = on && i == peak && m_peak > 0.03f;
                m_draw->drawPolygon(p.data(), 6, view::tone(color, top ? 1.f : idle + (0.95f - idle) * lit), 0.4f, view::tone(top ? ccColor3B { 255, 255, 255 } : color, 0.5f + 0.4f * lit));
            }
        }
    };
}
