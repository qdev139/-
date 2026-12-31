// THE CALIBRATION FIELD (menu.cpp includes this): a rhythm game's playfield with hexagons, in three parts (v1.0.19), played with the jump key
// you have in Geometry Dash (Player 1), not with the mouse:
//   CLICK    a ring closes on a hexagon: press the moment they meet
//   HOLD     a slider: press on its head, keep holding while the ball runs, let go at its end (how long you hold)
//   RELEASE  hold early, let go the moment the ring is full
// Three rulers under the field keep every try. The middle of the presses is the answer for Click bias.

// the answers of the last round, so the page can show them again
struct CalibScore {
    double mid[3] = {};
    int count[3] = {};
    bool done = false;
};
class HexField : public CCNode, public CCTouchDelegate {
public:
    enum Part { CLICK, HOLD, RELEASE };
    static constexpr int COUNT[3] = { 8, 4, 4 };
    static constexpr double PERIOD = 0.9, APPEAR = 1.3, LEAD = 1.9, REACH = 0.32, SPAN = 0.9, HOLD_REACH = 0.45, BREAK = 1.2;
    static constexpr size_t ENOUGH = 5;       // presses the answer needs
    std::function<void(double)> m_result;     // the middle of the presses in ms (+ = late)

    static inline CalibScore s_last;

private:
    using Clock = std::chrono::steady_clock;
    struct Light : CCNode {   // the sliders and the rings that fill
        energy::Mesh mesh;
        static Light* create() {
            auto* n = new Light();
            n->init();
            n->autorelease();
            n->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
            return n;
        }
        void draw() override { mesh.draw(this); }
    };
    struct Target {
        CCNode* node = nullptr;
        CCSprite* ring = nullptr;
        CCLabelBMFont* word = nullptr;
        std::vector<CCRGBAProtocol*> parts;
        float ringScale = 1.f;
        int part = CLICK, index = 0;
        double time = 0.0, pressed = 0.0;
        bool begun = false;
        CCPoint at, end, bend;
    };
    struct Ruler {
        CCNode* node = nullptr;
        CCNode* dots = nullptr;
        CCSprite* mean = nullptr;
        CCLabelBMFont* value = nullptr;
        float to = 0.f;
        std::vector<double> off;
    };
    CCNode* m_clip = nullptr;
    float m_w = 1000.f, m_h = 300.f;
    std::vector<Target> m_targets;
    Ruler m_ruler[3];
    std::vector<double> m_press;   // every press: the clicks and the heads of the sliders
    Clock::time_point m_begin {};
    bool m_run = false, m_enabled = true, m_down = false;
    int m_next = 0, m_part = -1, m_missed = 0;
    size_t m_sound = 0;
    std::vector<double> m_beats;
    float m_t = 0.f;
    CCNode* m_idle = nullptr;
    CCSprite* m_idleRing = nullptr;
    float m_idleScale = 1.f;
    CCLabelBMFont* m_big = nullptr;
    CCLabelBMFont* m_small = nullptr;
    Light* m_light = nullptr;
    CCNode* m_dots = nullptr;
    static inline HexField* s_live = nullptr;   // the one that is being played

    static constexpr float SIZE = 84.f, BAR_W = 236.f, BAR_MS = 160.f, FLOOR = 82.f;
    static constexpr int ALL = 16;

    double now() const { return std::chrono::duration<double>(Clock::now() - m_begin).count(); }

    static int partOf(int i) { return i < COUNT[0] ? CLICK : i < COUNT[0] + COUNT[1] ? HOLD : RELEASE; }
    static int within(int i) { return i < COUNT[0] ? i : i < COUNT[0] + COUNT[1] ? i - COUNT[0] : i - COUNT[0] - COUNT[1]; }
    // when a target is due: the press (CLICK, HOLD) or the release (RELEASE)
    static double timeOf(int i) {
        double hold = LEAD + PERIOD * COUNT[0] + BREAK, release = hold + 2.0 * PERIOD * COUNT[1] + BREAK;
        int k = within(i);
        return partOf(i) == CLICK ? LEAD + PERIOD * k : partOf(i) == HOLD ? hold + 2.0 * PERIOD * k : release + 2.0 * PERIOD * k;
    }

    CCPoint spot(float x, float y) const { return CCPoint(x * m_w, FLOOR + SIZE * 0.5f + y * (m_h - FLOOR - SIZE - 62.f)); }
    void place(Target& t) const {
        static constexpr float P[8][2] = { { .16f, .8f }, { .30f, .1f }, { .46f, .8f }, { .62f, .1f }, { .78f, .8f }, { .88f, .15f }, { .70f, .5f }, { .52f, .3f } };
        static constexpr float S[4][6] = { { .16f, .2f, .27f, 1.3f, .42f, .35f }, { .58f, .85f, .70f, -.35f, .84f, .6f }, { .84f, .1f, .70f, 1.3f, .56f, .3f }, { .42f, .85f, .28f, -.35f, .14f, .6f } };
        static constexpr float R[4] = { .24f, .44f, .62f, .80f };
        int k = within(t.index);
        if (t.part == CLICK) t.at = t.end = t.bend = spot(P[k][0], P[k][1]);
        else if (t.part == HOLD) {
            t.at = spot(S[k][0], S[k][1]);
            t.bend = spot(S[k][2], S[k][3]);
            t.end = spot(S[k][4], S[k][5]);
        }
        else t.at = t.end = t.bend = spot(R[k], k % 2 ? 0.2f : 0.7f);
    }
    static CCPoint curve(Target const& t, float u, float off = 0.f) {
        float v = 1.f - u;
        CCPoint p = t.at * (v * v) + t.bend * (2.f * u * v) + t.end * (u * u);
        if (off == 0.f) return p;
        CCPoint d = (t.bend - t.at) * v + (t.end - t.bend) * u;
        float l = std::max(1e-3f, ccpLength(d));
        return p + CCPoint(-d.y / l, d.x / l) * off;
    }

    static CCLabelBMFont* word(std::string const& text, char const* font, float w, float h, float most, ccColor3B color) {
        auto* l = synca::trLabel(text, font);
        synca::fitLabel(l, w, h, most, 0.2f);
        l->setColor(color);
        l->setUserData(reinterpret_cast<void*>(1));
        return l;
    }
    static void write(CCLabelBMFont* l, char const* text, float w, float h, float most) {
        auto s = synca::trText(text);
        if (s == l->getString()) return;
        l->setString(s.c_str());
        synca::fitLabel(l, w, h, most, 0.2f);
    }

    Target make(int i, bool idle) {
        Target t;
        t.index = i;
        t.part = idle ? CLICK : partOf(i);
        t.time = timeOf(i);
        if (idle) t.at = CCPoint(m_w / 2.f, FLOOR + (m_h - FLOOR - 60.f) * 0.5f);
        else place(t);
        t.node = CCNode::create();
        t.node->setPosition(t.at);
        this->addChild(t.node, idle ? 5 : 200 - i % 100);
        auto add = [&](CCSprite* s, int z) {
            if (!s) return;
            t.node->addChild(s, z);
            t.parts.push_back(s);
        };
        if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
            glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            glow->setColor(themeColor({ 255, 60, 190 }));
            glow->setScale(SIZE * 2.2f / std::max(1.f, glow->getContentSize().width));
            add(glow, 0);
        }
        add(live::hexGem(SIZE, { 255, 96, 200 }, { 128, 58, 235 }), 1);
        if (auto* dark = live::hexGem(SIZE * 0.72f, { 74, 18, 62 }, { 34, 12, 58 })) add(dark, 2);
        if (auto* line = live::hexLine(SIZE * 1.06f, 3.4f)) add(line, 3);
        if (!idle) {
            bool letters = t.part == RELEASE;
            t.word = letters ? word("HOLD", synca::fontTitle(), SIZE * 0.62f, 24.f, 0.7f, { 255, 255, 255 })
                             : word(fmt::format("{}", within(i) + 1), synca::fontTitle(), SIZE * 0.6f, 42.f, 1.1f, { 255, 255, 255 });
            t.word->setPosition({ 0.f, 1.f });
            t.node->addChild(t.word, 4);
            t.parts.push_back(t.word);
        }
        t.ring = live::hexLine(SIZE * 1.1f, 3.f);
        if (t.ring) {
            t.ring->setColor(themeColor({ 255, 130, 214 }));
            t.ringScale = t.ring->getScale();
            t.node->addChild(t.ring, 5);
        }
        return t;
    }

    static void fade(Target& t, float a) {
        for (auto* p : t.parts) p->setOpacity(static_cast<GLubyte>(255.f * std::clamp(a, 0.f, 1.f)));
    }

    // the line of small hexagons from one target to the next
    void path(CCPoint a, CCPoint b) {
        CCPoint d = b - a;
        float l = std::max(1.f, ccpLength(d));
        int n = static_cast<int>((l - SIZE * 1.3f) / 22.f);
        for (int i = 0; i <= n; ++i) {
            auto* dot = live::hexGem(9.f, { 255, 170, 226 }, { 190, 120, 255 });
            if (!dot) return;
            dot->setPosition(a + d * ((SIZE * 0.65f + 22.f * static_cast<float>(i)) / l));
            dot->setOpacity(0);
            float wait = 0.025f * static_cast<float>(i);
            dot->runAction(CCSequence::create(CCDelayTime::create(wait), CCFadeTo::create(0.16f, 170), CCDelayTime::create(0.45f), CCFadeOut::create(0.28f), CCRemoveSelf::create(), nullptr));
            m_dots->addChild(dot);
        }
    }

    void say(CCPoint const& at, std::string const& text, ccColor3B color) {
        auto* l = word(text, synca::fontTitle(), 170.f, 36.f, 0.8f, color);
        float s = l->getScale();
        l->setPosition(at + CCPoint(0.f, 14.f));
        l->setScale(s * 0.5f);
        l->runAction(CCEaseBackOut::create(CCScaleTo::create(0.2f, s)));
        l->runAction(CCMoveBy::create(0.9f, { 0.f, 34.f }));
        l->runAction(CCSequence::create(CCDelayTime::create(0.5f), CCFadeOut::create(0.35f), CCRemoveSelf::create(), nullptr));
        this->addChild(l, 400);
    }

    static ccColor3B rate(double ms) {
        double a = std::abs(ms);
        if (a <= 18.0) return themeColor({ 255, 150, 226 });
        if (a <= 50.0) return themeColor({ 214, 160, 255 });
        return { 255, 206, 110 };
    }
    static double middle(std::vector<double> v) {
        if (v.empty()) return 0.0;
        std::sort(v.begin(), v.end());
        return (v[(v.size() - 1) / 2] + v[v.size() / 2]) / 2.0;
    }
    static float spotOf(double ms) { return std::clamp(static_cast<float>(ms) / BAR_MS, -1.f, 1.f) * BAR_W / 2.f; }

    // "12 ms late" (the hold: "12 ms too long")
    static std::string tell(int part, double ms) {
        char const* side = part == HOLD ? (ms >= 0.0 ? "too long" : "too short") : (ms >= 0.0 ? "late" : "early");
        return fmt::format("{:.0f} ms {}", std::abs(ms), synca::trText(side));
    }
    void showValue(int part, double ms) {
        auto& r = m_ruler[part];
        r.value->setString(tell(part, ms).c_str());
        synca::fitLabel(r.value, 150.f, 22.f, 1.15f, 0.3f);
        r.to = spotOf(ms);
        if (r.mean) r.mean->setVisible(true);
    }
    void note(int part, double ms) {
        auto& r = m_ruler[part];
        r.off.push_back(ms);
        auto* mark = CCLayerColor::create(ccc4(255, 255, 255, 255), 3.f, 22.f);
        mark->setColor(rate(ms));
        mark->setPosition({ spotOf(ms) - 1.5f, -11.f });
        mark->runAction(CCSequence::create(CCDelayTime::create(1.2f), CCFadeTo::create(1.2f, 120), nullptr));
        r.dots->addChild(mark);
        showValue(part, middle(r.off));
    }

    void headline(std::string const& big, std::string const& small1) {
        m_big->setString(big.c_str());
        synca::fitLabel(m_big, m_w - 80.f, 38.f, 0.85f, 0.3f);
        m_small->setString(small1.c_str());
        synca::fitLabel(m_small, m_w - 80.f, 26.f, 1.35f, 0.4f);
    }
    void partText() {
        static constexpr char const* NAME[3] = { "CLICK", "HOLD", "RELEASE" };
        static constexpr char const* LINE[3] = { "Press the moment the ring lands on the hexagon.", "Press on the hexagon, hold while the ball runs, let go at the end.",
            "Hold it early, let go the moment the ring is full." };
        int part = std::clamp(m_part, 0, 2);
        headline(fmt::format("{} / 3   {}", part + 1, synca::trText(NAME[part])), synca::trText(LINE[part]));
    }

    void clearTargets() {
        for (auto& t : m_targets) t.node->removeFromParent();
        m_targets.clear();
        if (m_light) m_light->mesh.v.clear();
    }

    void showIdle() {
        if (m_idle) return;
        auto t = make(0, true);
        m_idle = t.node;
        m_idleRing = t.ring;
        m_idleScale = t.ringScale;
        if (auto* play = synca::kit::artSprite("fxart-icon-play.png", 30.f)) m_idle->addChild(play, 6);
    }

    void over() {
        m_run = false;
        if (s_live == this) s_live = nullptr;
    }
    void finish() {
        over();
        clearTargets();
        this->runAction(CCSequence::create(CCDelayTime::create(0.25f), CCCallFunc::create(this, callfunc_selector(HexField::onIdle)), nullptr));
        if (m_press.size() < ENOUGH) {
            headline(synca::trText("Too few clicks"), synca::trText("START begins again."));
            return;
        }
        s_last.done = true;
        std::vector<double> const* all[3] = { &m_press, &m_ruler[HOLD].off, &m_ruler[RELEASE].off };
        for (int i = 0; i < 3; ++i) {
            s_last.mid[i] = middle(*all[i]);
            s_last.count[i] = static_cast<int>(all[i]->size());
        }
        synca::say("calibration: press {:+.0f} ms ({}), hold {:+.0f} ms ({}), release {:+.0f} ms ({})", s_last.mid[0], s_last.count[0], s_last.mid[1], s_last.count[1], s_last.mid[2], s_last.count[2]);
        showResult();
        playUiSound("synca-ui-good.wav");
        if (m_result) m_result(s_last.mid[0]);
    }
    void onIdle() {
        if (!m_run) showIdle();
    }

    void shake(Target& t) {
        t.node->stopAllActions();
        t.node->setPosition(t.at);
        t.node->runAction(CCSequence::create(CCMoveBy::create(0.03f, { 7.f, 0.f }), CCMoveBy::create(0.06f, { -14.f, 0.f }), CCMoveBy::create(0.06f, { 11.f, 0.f }), CCMoveTo::create(0.04f, t.at), nullptr));
    }
    // it bursts (hit) or falls down (missed)
    void drop(size_t i, bool hit, CCPoint at) {
        auto t = m_targets[i];
        for (auto* p : t.parts) if (auto* n = dynamic_cast<CCNode*>(p)) n->runAction(CCFadeOut::create(0.24f));
        if (t.ring) t.ring->setVisible(false);
        if (hit) {
            live::burst(this, at, SIZE);
            t.node->runAction(CCSequence::create(CCEaseExponentialOut::create(CCScaleTo::create(0.28f, 1.55f)), CCRemoveSelf::create(), nullptr));
            playUiSound("synca-ui-tick.wav");
        }
        else {
            ++m_missed;
            say(at, synca::trText("MISS"), { 190, 180, 200 });
            t.node->runAction(CCSequence::create(CCSpawn::create(CCMoveBy::create(0.3f, { 0.f, -22.f }), CCRotateBy::create(0.3f, 24.f), nullptr), CCRemoveSelf::create(), nullptr));
        }
        m_targets.erase(m_targets.begin() + static_cast<long>(i));
    }

    void press(double t) {
        for (size_t i = 0; i < m_targets.size(); ++i) {
            auto& target = m_targets[i];
            if (target.begun) continue;
            if (target.part == RELEASE) {
                target.begun = true;
                return;
            }
            double off = t - target.time, ms = off * 1000.0;
            if (off < -REACH) {   // too soon for this one: it shakes its head
                shake(target);
                return;
            }
            m_press.push_back(ms);
            if (target.part == CLICK) {
                note(CLICK, ms);
                say(target.at, fmt::format("{:+.0f} ms", ms), rate(ms));
                drop(i, true, target.at);
            }
            else {
                target.begun = true;
                target.pressed = t;
                live::burst(this, target.at, SIZE * 0.8f);
            }
            return;
        }
    }
    void letGo(double t) {
        for (size_t i = 0; i < m_targets.size(); ++i) {
            auto& target = m_targets[i];
            if (!target.begun) continue;
            if (target.part == HOLD) {
                double off = t - target.pressed - SPAN, ms = off * 1000.0;
                if (off < -HOLD_REACH) {
                    drop(i, false, target.at);
                    return;
                }
                note(HOLD, ms);
                say(target.end, fmt::format("{:+.0f} ms", ms), rate(ms));
                drop(i, true, target.end);
            }
            else {
                double off = t - target.time, ms = off * 1000.0;
                if (off < -REACH) {   // far too early: hold it again
                    target.begun = false;
                    shake(target);
                    return;
                }
                note(RELEASE, ms);
                say(target.at, fmt::format("{:+.0f} ms", ms), rate(ms));
                drop(i, true, target.at);
            }
            return;
        }
    }

    // the sliders and the rings that fill, drawn fresh every frame
    void drawLight(double t) {
        auto& m = m_light->mesh;
        m.v.clear();
        auto edge = themeColor({ 255, 150, 224 }), body = themeColor({ 40, 12, 52 }), hot = themeColor({ 255, 214, 244 });
        static std::vector<float> ts;
        for (size_t k = m_targets.size(); k-- > 0;) {
            auto const& target = m_targets[k];
            float in = std::clamp(static_cast<float>((t - target.time + APPEAR) / APPEAR) * 3.f, 0.f, 1.f);
            if (target.part == HOLD) {
                float grow = 1.f - (1.f - in) * (1.f - in);
                energy::steps(ts, 0.f, std::max(0.01f, grow), 36, false);
                auto at = [&](float u, float off) { return curve(target, u, off); };
                for (int layer = 0; layer < 2; ++layer) {   // (the end caps are part of the shape: both layers get them)
                    float half = layer ? 22.f : 25.f;
                    auto c = layer ? energy::col(body, 0.92f * in) : energy::col(edge, 0.95f * in);
                    m.disc(curve(target, 0.f), half, c, 26);
                    m.disc(curve(target, std::max(0.01f, grow)), half, c, 26);
                    m.band(ts, at, [&](float) { return half; }, [&](float) { return c; });
                }
                float u = std::clamp(static_cast<float>((t - target.time) / SPAN), 0.f, 1.f);
                if (grow >= 1.f) energy::trail(m, at, ccpDistance(target.at, target.end) * 1.2f, target.begun ? u : 0.f, 5.f, false, m_t, energy::on());
                // where to let go
                float beat = 1.f + 0.12f * std::sin(m_t * 7.f);
                m.disc(target.end, 13.f * beat, energy::col(edge, 0.9f * in), 6);
                m.disc(target.end, 8.f * beat, energy::col(body, in), 6);
                if (t >= target.time) {
                    CCPoint ball = curve(target, u);
                    m.light(ball, target.begun ? 62.f : 34.f, energy::col(themeColor({ 255, 74, 178 }), target.begun ? 0.75f : 0.3f, 1.f), 20);
                    m.disc(ball, 19.f, energy::col(target.begun ? hot : ccColor3B { 170, 150, 184 }, 1.f), 6);
                }
            }
            else if (target.part == RELEASE) {
                float full = std::clamp(static_cast<float>(1.0 - (target.time - t) / APPEAR), 0.f, 1.f), r = SIZE * 0.78f;
                CCPoint mid = target.at;
                auto at = [&](float u, float off) {
                    u = std::clamp(u, 0.f, 1.f) * 6.f;
                    int side = std::min(5, static_cast<int>(u));
                    float f = u - static_cast<float>(side), a = 1.5707963f - 1.0471976f * static_cast<float>(side), b = a - 1.0471976f, rr = r + off * 1.1547f;
                    return mid + CCPoint(std::cos(a) + (std::cos(b) - std::cos(a)) * f, std::sin(a) + (std::sin(b) - std::sin(a)) * f) * rr;
                };
                energy::trail(m, at, r * 6.f, full, target.begun ? 4.6f : 2.6f, true, m_t, energy::on() && target.begun);
            }
        }
    }

    static void listen() {
        static bool done = false;
        if (done) return;
        done = true;
        // the key itself, with the moment it went down: before the menu or the game see it
        geode::KeyboardInputEvent().listen([](geode::KeyboardInputData& data) -> bool {
            if (!s_live || !isJump(data.key)) return false;
            if (data.action != geode::KeyboardInputData::Action::Repeat) {
                double age = std::clamp(geode::utils::getInputTimestamp() - data.timestamp, 0.0, 0.05);
                s_live->key(data.action == geode::KeyboardInputData::Action::Press, age);
            }
            return true;
        }).leak();
    }

public:
    // Player 1's jump in Geometry Dash's own key settings
    static bool isJump(enumKeyCodes key) {
#ifdef SYNCA_GD2091
        if (auto* binds = GJKeybindManager::sharedState()) {
            auto actions = binds->actionsForKey(key, false, false, false);
            return std::find(actions.begin(), actions.end(), static_cast<int>(GJActionID::Player1Jump)) != actions.end();
        }
#endif
        return key == KEY_Space || key == KEY_Up || key == KEY_W || key == CONTROLLER_A || key == CONTROLLER_Up;
    }
    static std::string jumpName() {
#ifdef SYNCA_GD2091
        if (auto* binds = GJKeybindManager::sharedState()) {
            std::string all;
            int n = 0;
            for (int chord : binds->chordsForAction(static_cast<int>(GJActionID::Player1Jump))) {
                if (GJKeybindManager::isControllerChord(chord)) continue;
                std::string name = GJKeybindManager::chordToString(chord);
                // (an arrow is a picture in the game: our fonts have no letter for it)
                if (std::any_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) > 126 || c < 32; })) name = "Up";
                if (name.empty() || n >= 3) continue;
                all += (n++ ? " / " : "") + name;
            }
            if (!all.empty()) return all;
        }
#endif
        return "Space";
    }

    static HexField* create(float w, float h, CCNode* clip) {
        auto* f = new HexField();
        if (!f->init()) {
            delete f;
            return nullptr;
        }
        f->autorelease();
        if (!IS_PHONE) listen();
        f->m_w = w;
        f->m_h = h;
        f->m_clip = clip;
        f->setContentSize({ w, h });
        f->m_dots = CCNode::create();
        f->addChild(f->m_dots, 3);
        f->m_light = Light::create();
        f->addChild(f->m_light, 4);
        f->m_big = word("", synca::fontTitle(), w - 80.f, 38.f, 0.85f, { 255, 255, 255 });
        f->m_big->setPosition({ w / 2.f, h - 20.f });
        f->addChild(f->m_big, 300);
        f->m_small = word("", synca::fontBody(), w - 80.f, 26.f, 1.35f, themeColor({ 255, 200, 238 }));
        f->m_small->setPosition({ w / 2.f, h - 47.f });
        f->addChild(f->m_small, 300);
        // the rulers: early left, late right, the closer to the middle the better
        static constexpr char const* NAME[3] = { "CLICK", "HOLD", "RELEASE" };
        static constexpr char const* SIDE[3][2] = { { "EARLY", "LATE" }, { "SHORT", "LONG" }, { "EARLY", "LATE" } };
        struct Zone { float ms; ccColor3B c; GLubyte a; };
        Zone const zones[3] = { { BAR_MS, { 255, 206, 110 }, 70 }, { 50.f, themeColor({ 170, 96, 255 }), 170 }, { 18.f, themeColor({ 255, 84, 190 }), 255 } };
        for (int k = 0; k < 3; ++k) {
            auto& r = f->m_ruler[k];
            r.node = CCNode::create();
            r.node->setPosition({ w * (static_cast<float>(k) * 2.f + 1.f) / 6.f, 18.f });
            f->addChild(r.node, 6);
            for (int i = 0; i < 3; ++i) {
                if (auto* z = live::hexBar(zones[i].ms / BAR_MS * BAR_W, 9.f, live::PILL, { 255, 255, 255 }, { 255, 255, 255 })) {
                    z->setColor(zones[i].c);
                    z->setOpacity(zones[i].a);
                    r.node->addChild(z, i);
                }
            }
            r.dots = CCNode::create();
            r.node->addChild(r.dots, 3);
            auto* mid = CCLayerColor::create(ccc4(255, 255, 255, 230), 2.f, 26.f);
            mid->setPosition({ -1.f, -13.f });
            r.node->addChild(mid, 4);
            for (int side = 0; side < 2; ++side) {
                auto* l = word(SIDE[k][side], synca::fontDisplay(), 44.f, 18.f, 0.36f, { 226, 200, 236 });
                l->setAnchorPoint({ side ? 0.f : 1.f, 0.5f });
                l->setPosition({ (BAR_W / 2.f + 8.f) * (side ? 1.f : -1.f), 0.f });
                r.node->addChild(l, 4);
            }
            auto* name = word(NAME[k], synca::fontDisplay(), 90.f, 24.f, 0.5f, themeColor({ 255, 170, 226 }));
            name->setAnchorPoint({ 0.f, 0.5f });
            name->setPosition({ -BAR_W / 2.f, 38.f });
            r.node->addChild(name, 4);
            r.value = word("", synca::fontBody(), 150.f, 22.f, 1.15f, { 255, 255, 255 });
            r.value->setAnchorPoint({ 1.f, 0.5f });
            r.value->setPosition({ BAR_W / 2.f, 38.f });
            r.node->addChild(r.value, 4);
            if ((r.mean = live::hexGem(14.f, { 255, 255, 255 }, { 255, 206, 240 }))) {
                r.mean->setPosition({ 0.f, 19.f });
                r.mean->setVisible(false);
                r.node->addChild(r.mean, 5);
            }
        }
        f->showIdle();
        f->headline(synca::trText("Click, hold and release"), IS_PHONE ? synca::trText("START, then tap the field.")
            : fmt::format("{} {}", synca::trText("START, then play it with your jump key:"), jumpName()));
        f->scheduleUpdate();
        return f;
    }
    ~HexField() override {
        if (s_live == this) s_live = nullptr;
    }

    void showResult() {
        double ms = s_last.mid[0];
        for (int i = 0; i < 3; ++i) if (s_last.count[i] > 0) showValue(i, s_last.mid[i]);
        headline(fmt::format("{} {:.0f} ms {}", synca::trText("You click"), std::abs(ms), synca::trText(ms >= 0.0 ? "late" : "early")),
            fmt::format("= {:+.1f} {}.  {}", ms * 0.24, synca::trText("ticks"), synca::trText("APPLY puts it into Click bias.")));
    }
    void setText(std::string const& big, std::string const& small1) { headline(big, small1); }

    bool running() const { return m_run; }

    void start() {
        clearTargets();
        if (m_idle) {
            m_idle->runAction(CCSequence::create(CCSpawn::create(CCEaseExponentialOut::create(CCScaleTo::create(0.25f, 1.6f)), CCFadeOut::create(0.2f), nullptr), CCRemoveSelf::create(), nullptr));
            live::burst(this, m_idle->getPosition(), SIZE);
            m_idle->setVisible(false);
            m_idle = nullptr;
            m_idleRing = nullptr;
        }
        for (auto& r : m_ruler) {
            r.dots->removeAllChildren();
            r.off.clear();
            r.to = 0.f;
            r.value->setString("");
            if (r.mean) r.mean->setVisible(false);
        }
        m_press.clear();
        m_next = m_missed = 0;
        m_part = -1;
        m_down = false;
        // the beats you hear: every press, and every release you are asked for
        m_beats.clear();
        m_sound = 0;
        for (int i = 0; i < ALL; ++i) {
            m_beats.push_back(timeOf(i));
            if (partOf(i) == HOLD) m_beats.push_back(timeOf(i) + SPAN);
        }
        m_begin = Clock::now();
        m_run = true;
        s_live = this;
        m_part = 0;
        partText();
    }

    void stop() {
        if (!m_run) return;
        over();
        clearTargets();
        showIdle();
        headline(synca::trText("Stopped"), synca::trText("START begins again."));
    }

    // your jump key went down or up, `age` seconds ago (a key can come in two ways: the same state twice counts once)
    void key(bool down, double age = 0.0) {
        if (!m_run || down == m_down) return;
        m_down = down;
        if (down) press(now() - age);
        else letGo(now() - age);
    }

    void update(float dt) override {
        m_t += std::min(dt, 0.05f);
        for (auto& r : m_ruler) if (r.mean && r.mean->isVisible()) {
            float x = r.mean->getPositionX();
            r.mean->setPositionX(x + (r.to - x) * (1.f - std::exp(-std::min(dt, 0.05f) * 9.f)));
        }
        if (m_idle && m_idleRing) {
            float p = std::fmod(m_t, 1.6f) / 1.2f;
            m_idleRing->setScale(m_idleScale * (1.f + 1.4f * std::max(0.f, 1.f - p)));
            m_idleRing->setOpacity(static_cast<GLubyte>(255.f * std::clamp(p * 1.6f, 0.f, 1.f) * (p > 1.f ? std::max(0.f, 1.f - (p - 1.f) * 3.f) : 1.f)));
            m_idle->setScale(1.f + (p > 1.f ? 0.06f * std::max(0.f, 1.f - (p - 1.f) * 3.f) : 0.f));
        }
        if (!m_run) return;
        double t = now();
        while (m_sound < m_beats.size() && t > m_beats[m_sound]) {
            ++m_sound;
            FMODAudioEngine::sharedEngine()->playEffect("playSound_01.ogg");
        }
        while (m_next < ALL && t > timeOf(m_next) - APPEAR) {
            auto made = make(m_next, false);
            if (made.part != m_part) {
                m_part = made.part;
                partText();
            }
            else if (m_next > 0) {
                Target before;
                before.index = m_next - 1;
                before.part = partOf(m_next - 1);
                place(before);
                path(before.end, made.at);
            }
            if (made.part == RELEASE && m_down) made.begun = true;
            fade(made, 0.f);
            m_targets.push_back(made);
            ++m_next;
        }
        for (size_t i = 0; i < m_targets.size();) {
            auto& target = m_targets[i];
            double left = target.time - t;
            float p = std::clamp(static_cast<float>(1.0 - left / APPEAR), 0.f, 1.f), in = std::clamp(p * 3.f, 0.f, 1.f);
            bool late = target.part == HOLD && target.begun ? t - target.pressed - SPAN > HOLD_REACH : left < -REACH;
            if (late) {
                drop(i, false, target.part == HOLD && target.begun ? target.end : target.at);
                if (m_missed >= 6 && m_press.empty()) {   // nobody there
                    stop();
                    return;
                }
                continue;
            }
            fade(target, target.part == HOLD && target.begun ? std::max(0.35f, 1.f - static_cast<float>(t - target.pressed) * 5.f) : in);
            target.node->setScale(0.86f + 0.14f * in + (left < 0.0 && target.part == CLICK ? 0.05f : 0.f) + (target.begun && target.part == RELEASE ? 0.05f : 0.f));
            if (target.part == RELEASE && target.word) write(target.word, target.begun ? "LET GO" : "HOLD", SIZE * 0.62f, 24.f, 0.7f);
            if (target.ring) {
                target.ring->setVisible(target.part != RELEASE && !target.begun);
                target.ring->setScale(target.ringScale * (1.f + 2.1f * static_cast<float>(std::clamp(left / APPEAR, 0.0, 1.0))));
                target.ring->setOpacity(static_cast<GLubyte>(230.f * std::clamp(p * 2.f, 0.f, 1.f) * (left < 0.0 ? 0.35f : 1.f)));
            }
            ++i;
        }
        drawLight(t);
        if (m_next >= ALL && m_targets.empty()) finish();
    }

    void setEnabled(bool on) {
        m_enabled = on;
        if (!on) stop();
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!m_enabled || !geode::cocos::nodeIsVisible(this)) return false;
        if (m_clip && !synca::theme::screenRect(m_clip).containsPoint(touch->getLocation())) return false;
        auto p = this->convertToNodeSpace(touch->getLocation());
        if (p.x < 0.f || p.y < 0.f || p.x > m_w || p.y > m_h) return false;
        if (m_run) {   // the mouse does not count: only a finger is a jump key
            if (IS_PHONE) key(true);
            return true;
        }
        if (!m_idle || ccpDistance(p, m_idle->getPosition()) > SIZE * 0.75f) return false;
        start();
        return true;
    }
    void ccTouchEnded(CCTouch*, CCEvent*) override {
        if (IS_PHONE) key(false);
    }
    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        if (IS_PHONE) key(false);
    }

    void onEnter() override {
        CCNode::onEnter();
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority - 1, true);
    }
    void onExit() override {
        CCNode::onExit();
        over();
        CCTouchDispatcher::get()->removeDelegate(this);
    }
};