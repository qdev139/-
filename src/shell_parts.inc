// THE MENU SHELL'S OWN PIECES (the hexagon redesign), included by menu.cpp:
//  1. TabStrip: the row of tabs at the top. Longer than its window, so it scrolls left and right: drag it, use the wheel over it, or the
//     arrows beside it. The bright pill glides to the tab you pick.
//  2. TopGlow: a thin line of light at the top of a list, there only while the list goes on above it.
//  3. HexDial: the hexagon ring of the Gamemodes page. Drag round it to set how many ticks early a mode may press.

// the control the mouse is holding (a slider, the hexagon ring): while there is one, no list scrolls
struct Holding {
    inline static void const* by = nullptr;
    static void take(void const* who) { by = who; }
    static void drop(void const* who) { if (by == who) by = nullptr; }
};

// a scrolling list that leaves the drag to the control you hold (the list took every press that moved up or down by 10 points: a slider let go
// in the middle of a drag)
struct PageList : public geode::ScrollLayer {
    PageList(CCRect const& rect) : geode::ScrollLayer(rect, false, true) {}
    static PageList* create(CCSize size) {
        auto* list = new PageList({ 0.f, 0.f, size.width, size.height });
        list->autorelease();
        list->setStealingTouches(true);
        list->ignoreAnchorPointForPosition(false);
        list->setAnchorPoint({ 0.5f, 0.5f });
        list->setMouseEnabled(false);
        return list;
    }
    float m_edge = 0.f;   // so much of its right side belongs to the scroll bar standing on it
    std::function<bool(CCTouch*)> m_leave;   // (true: this press belongs to something else)
    std::function<void(CCPoint)> m_tap;      // a press that did not move
    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        if (m_edge > 0.f && this->convertToNodeSpace(touch->getLocation()).x > this->getContentWidth() - m_edge) return false;
        if (m_leave && m_leave(touch)) return false;
        return geode::ScrollLayer::ccTouchBegan(touch, event);
    }
    void ccTouchEnded(CCTouch* touch, CCEvent* event) override {
        bool still = touch->getLocation().getDistance(touch->getStartLocation()) < 4.f;
        geode::ScrollLayer::ccTouchEnded(touch, event);
        if (still && m_tap) m_tap(touch->getLocation());
    }
    void ccTouchMoved(CCTouch* touch, CCEvent* event) override {
        if (Holding::by || synca::ui::numberBusy()) return;
        geode::ScrollLayer::ccTouchMoved(touch, event);
    }
};

// while HELP or What's new is open nothing behind it takes a press: the shield takes every press on it first and hands it to the window's own parts
class Shield : public CCNode, public CCTouchDelegate {
    CCTouchDelegate* m_active = nullptr;
public:
    std::function<bool(CCPoint)> m_over;              // does a window cover this place of the screen?
    std::function<CCTouchDelegate*(CCTouch*)> m_first;   // (its scroll bar)
    std::function<std::vector<CCTouchDelegate*>()> m_parts;

    static Shield* create() {
        auto* s = new Shield();
        if (!s->init()) {
            delete s;
            return nullptr;
        }
        s->autorelease();
        return s;
    }
    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        if (!m_over || !m_over(touch->getLocation())) return false;
        m_active = m_first ? m_first(touch) : nullptr;
        if (!m_active) for (auto* part : m_parts()) {
            if (!part || !part->ccTouchBegan(touch, event)) continue;
            m_active = part;
            break;
        }
        return true;
    }
    void ccTouchMoved(CCTouch* touch, CCEvent* event) override {
        if (m_active) m_active->ccTouchMoved(touch, event);
    }
    void ccTouchEnded(CCTouch* touch, CCEvent* event) override {
        if (auto* part = std::exchange(m_active, nullptr)) part->ccTouchEnded(touch, event);
    }
    void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
        if (auto* part = std::exchange(m_active, nullptr)) part->ccTouchCancelled(touch, event);
    }
    void onEnter() override {
        CCNode::onEnter();
        CCTouchDispatcher::get()->addTargetedDelegate(this, -90000, true);
    }
    void onExit() override {
        m_active = nullptr;
        CCNode::onExit();
        CCTouchDispatcher::get()->removeDelegate(this);
    }
};

struct TabEntry {
    int id;             // a page (0..22), 200 = the macro window, 201 = the macro editor
    char const* name;
    int icon;
};

class TabStrip : public CCNode, public CCTouchDelegate {
public:
    struct Tab {
        int id = 0;
        CCNode* node = nullptr;
        CCSprite* icon = nullptr;
        CCLabelBMFont* label = nullptr;
        CCNode* dot = nullptr;
        CCSprite* gem = nullptr;
        CCSprite* hot = nullptr;
        float x = 0.f, w = 0.f, lit = 0.f, over = 0.f, on = 0.f;
    };
    enum Way { ROW, COLUMN, ARC };   // beside each other, under each other (TOWER), hexagons on a bow (ORBIT)
    std::function<void(int, CCNode*)> m_pick;
    std::vector<Tab> m_items;

private:
    CCNode* m_content = nullptr;
    CCSprite* m_pill = nullptr;
    float m_w = 0.f, m_h = 0.f, m_length = 0.f;
    float m_at = 0.f, m_want = 0.f, m_speed = 0.f;     // the scroll: now, wanted, and what a flick left over
    float m_pillX = 0.f, m_pillW = 0.f, m_pillBase = 1.f, m_pillOwn = 1.f;
    int m_selected = -1;
    bool m_enabled = true, m_held = false, m_dragged = false, m_loud = false, m_anyOver = false;
    float m_startX = 0.f, m_grab = 0.f, m_lastX = 0.f;
    std::chrono::steady_clock::time_point m_lastMove {};

    Way m_way = ROW;
    float seen() const { return m_way == COLUMN ? m_h : m_w; }   // how much of its length is on screen
    float longest() const { return std::max(0.f, m_length - this->seen()); }
    // the bow goes round: `d` from the middle, the short way
    float round() const { return STEP * static_cast<float>(std::max<size_t>(1, m_items.size())); }
    float shortWay(float d) const {
        d = std::fmod(d, this->round());
        return d > this->round() / 2.f ? d - this->round() : d < -this->round() / 2.f ? d + this->round() : d;
    }
    float limit(float v) const { return m_way == ARC ? v : std::clamp(v, 0.f, this->longest()); }
    float along(CCPoint const& p) const { return m_way == COLUMN ? m_h - p.y : p.x; }
    static constexpr float LINE = 33.f, STEP = 76.f, GEM = 44.f;

public:
    static TabStrip* create(float w, float h, std::vector<TabEntry> const& entries, Way way = ROW) {
        auto* t = new TabStrip();
        t->m_way = way;
        if (!t->setup(w, h, entries)) {
            delete t;
            return nullptr;
        }
        t->autorelease();
        return t;
    }

    bool setup(float w, float h, std::vector<TabEntry> const& entries) {
        if (!CCNode::init()) return false;
        m_w = w;
        m_h = h;
        this->setContentSize({ w, h });
        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({ 0.5f, 0.5f });
        m_content = CCNode::create();
        this->addChild(m_content);
        float x = m_way == ROW ? 26.f : m_way == COLUMN ? 8.f : w / 2.f - STEP / 2.f;
        float line = m_way == COLUMN ? LINE : m_way == ARC ? GEM : h;
        for (auto const& e : entries) {
            Tab tab;
            tab.id = e.id;
            tab.label = synca::trLabel(e.name, synca::fontDisplay());
            synca::fitLabel(tab.label, m_way == COLUMN ? w - 58.f : 130.f, m_way == ROW ? h - 14.f : 28.f, m_way == ARC ? 0.7f : 0.58f, 0.32f, false);
            tab.label->setAnchorPoint({ 0.f, 0.5f });
            tab.label->setUserData(reinterpret_cast<void*>(1));   // coloured here every frame, never by themeLabels
            float text = tab.label->getScaledContentSize().width;
            bool live = e.id == 200;
            tab.w = 14.f + 18.f + 7.f + text + 16.f + (live ? 8.f : 0.f);
            if (m_way == COLUMN) tab.w = LINE;
            if (m_way == ARC) tab.w = STEP;
            float wide = m_way == ROW ? tab.w : m_way == COLUMN ? w - 8.f : GEM;
            tab.node = CCNode::create();
            tab.node->setContentSize({ wide, line });
            tab.node->ignoreAnchorPointForPosition(false);
            tab.node->setAnchorPoint({ 0.5f, 0.5f });
            tab.x = x + tab.w / 2.f;
            tab.node->setPosition({ tab.x, h / 2.f });
            if (m_way == ARC) {
                tab.gem = live::hexGem(GEM, { 92, 34, 96 }, { 44, 22, 74 });
                tab.hot = live::hexGem(GEM, { 255, 74, 178 }, { 150, 66, 255 });
                for (auto* g : { tab.gem, tab.hot }) if (g) {
                    g->setRotation(90.f);
                    g->setPosition({ GEM / 2.f, GEM / 2.f });
                    tab.node->addChild(g, -1);
                }
            }
            tab.icon = synca::kit::icon(e.icon, m_way == ARC ? 21.f : 18.f, { 255, 255, 255 });
            if (tab.icon) {
                tab.icon->setPosition({ m_way == ARC ? GEM / 2.f : 23.f, line / 2.f });
                tab.node->addChild(tab.icon);
            }
            tab.label->setPosition({ 39.f, line / 2.f + 1.f });
            if (m_way == ARC) {
                tab.label->setAnchorPoint({ 0.5f, 0.5f });
                tab.label->setPosition({ GEM / 2.f, GEM + 13.f });
            }
            tab.node->addChild(tab.label);
            if (live) {
                // what the bot is doing: green = a macro is loaded, pulsing red = recording, pulsing green = playing
                tab.dot = synca::motion::StatusDot::create([](ccColor3B& c, bool& pulse) {
                    auto s = synca::mc::state();
                    if (s == synca::mc::State::Recording) { c = { 255, 70, 90 }; pulse = true; return true; }
                    if (s == synca::mc::State::Playing) { c = { 90, 255, 140 }; pulse = true; return true; }
                    if (!synca::mc::macro().events.empty()) { c = { 120, 255, 170 }; return true; }
                    return false;
                }, 3.f);
                tab.dot->setPosition({ wide - 12.f, line / 2.f + 6.f });
                tab.node->addChild(tab.dot);
            }
            m_content->addChild(tab.node, 2);
            m_items.push_back(tab);
            x += tab.w + (m_way == ARC ? 0.f : 2.f);
        }
        m_length = x + (m_way == ROW ? 24.f : m_way == COLUMN ? 6.f : w / 2.f - STEP / 2.f);
        this->scheduleUpdate();
        return true;
    }

    CCNode* nodeOf(int id) const {
        for (auto const& t : m_items) if (t.id == id) return t.node;
        return nullptr;
    }

    void setEnabled(bool on) {
        m_enabled = on;
        if (!on) m_held = false;
    }

    // how far the strip still goes to the left (-1) or the right (1), 0..1: the arrows fade with it
    float room(int dir) const { return std::clamp((dir < 0 ? m_want : longest() - m_want) / 30.f, 0.f, 1.f); }

    void scrollBy(float by) {
        m_speed = 0.f;
        m_want = this->limit(m_want + by);
    }

    void select(int id, bool instant) {
        int index = -1;
        for (size_t i = 0; i < m_items.size(); ++i) if (m_items[i].id == id) index = static_cast<int>(i);
        if (index < 0) return;
        auto const& tab = m_items[static_cast<size_t>(index)];
        if (m_way == ARC) m_want = m_at + this->shortWay(tab.x - m_w / 2.f - m_at);
        else m_want = std::clamp(tab.x - this->seen() / 2.f, 0.f, longest());
        m_speed = 0.f;
        if (index == m_selected && !instant) return;
        bool first = m_selected < 0;
        m_selected = index;
        if (m_pill) m_pill->removeFromParent();
        m_pill = m_way == ARC ? nullptr : live::hexBar(m_way == COLUMN ? m_w - 8.f : tab.w, m_way == COLUMN ? LINE - 3.f : m_h - 10.f, live::PILL, { 255, 255, 255 }, { 255, 190, 236 });
        if (m_pill) {
            m_content->addChild(m_pill, 1);
            m_pillBase = m_pill->getScaleX();
            m_pillOwn = tab.w;
        }
        if (first || instant) {
            m_pillX = tab.x;
            m_pillW = tab.w;
            m_at = m_want;
        }
        this->layout(0.f);
    }

    void layout(float dt) {
        auto idle = themeColor({ 238, 214, 248 }), idleIcon = themeColor({ 244, 160, 232 });
        ccColor3B dark { 58, 7, 51 };
        CCPoint mouse { -1000.f, -1000.f };
#ifdef GEODE_IS_WINDOWS
        if (m_enabled) mouse = this->convertToNodeSpace(geode::cocos::getMousePos());
#endif
        bool inside = mouse.x > 0.f && mouse.x < m_w && mouse.y > 0.f && mouse.y < m_h;
        float k = 1.f - std::exp(-dt * 14.f);
        bool any = false;
        if (m_selected >= 0) {
            auto const& tab = m_items[static_cast<size_t>(m_selected)];
            m_pillX += (tab.x - m_pillX) * k;
            m_pillW += (tab.w - m_pillW) * k;
            if (m_pill && m_way == COLUMN) m_pill->setPosition({ m_w / 2.f, m_h - m_pillX + m_at });
            else if (m_pill) {
                // on the way it stretches a little (the further it has to go)
                float stretch = std::min(26.f, std::abs(tab.x - m_pillX) * 0.18f);
                m_pill->setPosition({ m_pillX, m_h / 2.f });
                m_pill->setScaleX(m_pillBase * (m_pillW + stretch) / std::max(1.f, m_pillOwn));
            }
        }
        if (m_way == ROW) m_content->setPositionX(-m_at);
        float at = this->along(mouse);
        for (auto& t : m_items) {
            float lit = m_selected < 0 ? 0.f : std::clamp(1.4f - 1.4f * std::abs(t.x - m_pillX) / std::max(1.f, (t.w + m_pillW) * 0.42f), 0.f, 1.f);
            float left = t.x - t.w / 2.f - m_at, right = this->seen() - (t.x + t.w / 2.f - m_at);
            float edge = std::clamp((std::min(left, right) + (m_way == ARC ? 10.f : 34.f)) / (m_way == ARC ? 130.f : 44.f), 0.f, 1.f);
            bool over = inside && std::abs(at + m_at - t.x) < t.w / 2.f;
            float bow = 0.f;
            if (m_way == ARC) {
                float d = this->shortWay(t.x - m_at - m_w / 2.f);
                bow = d / (m_w / 2.f);
                edge = std::clamp((m_w / 2.f - std::abs(d)) / 130.f, 0.f, 1.f);
                over = inside && std::abs(at - m_w / 2.f - d) < STEP / 2.f;
                bool mine = m_selected >= 0 && &t == &m_items[static_cast<size_t>(m_selected)];
                t.on += ((mine ? 1.f : 0.f) - t.on) * (dt > 0.f ? k : 1.f);
                lit = t.on;
            }
            if (m_way == COLUMN) t.node->setPosition({ m_w / 2.f, m_h - t.x + m_at });
            if (m_way == ARC) t.node->setPosition({ m_w / 2.f + bow * m_w / 2.f, m_h - GEM / 2.f - 26.f - 34.f * bow * bow });
            t.over += ((over ? 1.f : 0.f) - t.over) * (1.f - std::exp(-dt * 16.f));
            auto mix = [&](ccColor3B a) {
                return ccColor3B { static_cast<GLubyte>(a.r + (dark.r - a.r) * lit), static_cast<GLubyte>(a.g + (dark.g - a.g) * lit),
                    static_cast<GLubyte>(a.b + (dark.b - a.b) * lit) };
            };
            auto opacity = static_cast<GLubyte>(255.f * edge * std::min(1.f, 0.74f + 0.26f * std::max(lit, t.over)));
            t.node->setVisible(edge > 0.01f);
            t.node->setScale(1.f + 0.05f * t.over * (1.f - lit));
            t.label->setColor(mix(idle));
            t.label->setOpacity(opacity);
            if (m_way == ARC) {
                // the open page stands bigger in the middle, its name over it
                t.node->setScale((0.98f - 0.2f * std::abs(bow)) + 0.24f * std::max(lit, 0.5f * t.over));
                t.node->setRotation(16.f * bow);
                t.label->setColor(themeColor({ 255, 240, 252 }));
                t.label->setOpacity(static_cast<GLubyte>(255.f * edge * std::max(lit, m_anyOver && !(t.over > 0.5f) ? 0.f : t.over)));
                if (m_anyOver && t.over < 0.5f) t.label->setOpacity(static_cast<GLubyte>(t.label->getOpacity() * 0.25f));
                if (t.gem) t.gem->setOpacity(static_cast<GLubyte>(235.f * edge));
                if (t.hot) t.hot->setOpacity(static_cast<GLubyte>(255.f * edge * std::max(lit, 0.45f * t.over)));
                if (t.icon) {
                    t.icon->setColor(themeColor({ 255, 236, 250 }));
                    t.icon->setOpacity(static_cast<GLubyte>(255.f * edge));
                }
                any = any || (over && lit < 0.5f);
                t.node->setZOrder(lit > 0.5f ? 4 : over ? 3 : 2);
            }
            else if (t.icon) {
                t.icon->setColor(mix(idleIcon));
                t.icon->setOpacity(opacity);
            }
        }
        m_anyOver = any;
    }

    void update(float dt) override {
        dt = std::min(dt, 0.05f);
        if (!m_held && std::abs(m_speed) > 4.f) {
            m_want = this->limit(m_want + m_speed * dt);
            m_speed *= std::exp(-dt * 4.5f);
        }
        m_at += (m_want - m_at) * (1.f - std::exp(-dt * (m_held ? 40.f : 11.f)));
        this->layout(dt);
    }

    void visit() override {
        if (!m_bVisible) return;
        auto* view = CCDirector::get()->getOpenGLView();
        float up = m_way == COLUMN ? 0.f : 14.f;
        CCPoint a = this->convertToWorldSpace({ 0.f, -up }), b = this->convertToWorldSpace({ m_w, m_h + up });
        if (view) {
            glEnable(GL_SCISSOR_TEST);
            view->setScissorInPoints(std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y));
        }
        CCNode::visit();
        if (view) glDisable(GL_SCISSOR_TEST);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!m_enabled || !geode::cocos::nodeIsVisible(this)) return false;
        auto p = this->convertToNodeSpace(touch->getLocation());
        if (p.x < 0.f || p.x > m_w || p.y < -4.f || p.y > m_h + 4.f) return false;
        m_held = true;
        m_dragged = false;
        if (m_way == ARC) {   // (between the hexagons the page under them stays in reach)
            bool on = false;
            for (auto const& t : m_items) on = on || (t.node->isVisible() && t.node->getPosition().getDistance(p) < GEM * 0.72f);
            if (!on) {
                m_held = false;
                return false;
            }
        }
        m_startX = m_lastX = this->along(p);
        m_grab = m_want;
        m_speed = 0.f;
        m_lastMove = std::chrono::steady_clock::now();
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (!m_held) return;
        float at = this->along(this->convertToNodeSpace(touch->getLocation()));
        if (!m_dragged && std::abs(at - m_startX) < 6.f) return;
        m_dragged = true;
        m_want = this->limit(m_grab - (at - m_startX));
        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - m_lastMove).count();
        if (dt > 0.001f) {
            m_speed = m_speed * 0.6f + (m_lastX - at) / dt * 0.4f;
            m_lastX = at;
            m_lastMove = now;
        }
    }

    void ccTouchEnded(CCTouch* touch, CCEvent*) override {
        if (!m_held) return;
        m_held = false;
        float still = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_lastMove).count();
        m_speed = m_dragged && still < 0.09f ? std::clamp(m_speed, -2600.f, 2600.f) : 0.f;
        if (m_dragged) return;
        float at = this->along(this->convertToNodeSpace(touch->getLocation()));
        for (auto const& t : m_items) {
            if (std::abs(m_way == ARC ? this->shortWay(t.x - m_at - m_w / 2.f) + m_w / 2.f - at : at + m_at - t.x) > t.w / 2.f + 1.f) continue;
            auto pick = m_pick;
            if (pick) pick(t.id, t.node);
            return;
        }
    }

    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        m_held = false;
        m_speed = 0.f;
    }

    void onEnter() override {
        CCNode::onEnter();
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority, true);
    }

    void onExit() override {
        CCNode::onExit();
        CCTouchDispatcher::get()->removeDelegate(this);
    }
};

class TopGlow : public CCNode {
    ScrollLayer* m_list = nullptr;
    CCLayerGradient* m_half[2] = { nullptr, nullptr };
    float m_shown = 0.f;
public:
    static TopGlow* create(ScrollLayer* list, float w) {
        auto* g = new TopGlow();
        if (!g->init()) {
            delete g;
            return nullptr;
        }
        g->autorelease();
        g->m_list = list;
        auto c = themeColor({ 255, 120, 214 });
        for (int i = 0; i < 2; ++i) {
            g->m_half[i] = CCLayerGradient::create(ccc4(c.r, c.g, c.b, i ? 255 : 0), ccc4(c.r, c.g, c.b, i ? 0 : 255), { 1.f, 0.f });
            g->m_half[i]->setContentSize({ w / 2.f, 1.4f });
            g->m_half[i]->setPosition({ i ? 0.f : -w / 2.f, 0.f });
            g->m_half[i]->setOpacity(0);
            g->addChild(g->m_half[i]);
        }
        g->scheduleUpdate();
        return g;
    }
    void update(float dt) override {
        bool on = m_list && m_list->isVisible();
        float above = 0.f;
        if (on) above = m_list->m_contentLayer->getContentHeight() + m_list->m_contentLayer->getPositionY() - m_list->getContentHeight();
        m_shown += (std::clamp(above / 24.f, 0.f, 1.f) - m_shown) * (1.f - std::exp(-dt * 12.f));
        for (auto* h : m_half) h->setOpacity(static_cast<GLubyte>(m_shown * 210.f));
    }
};

// THE LIGHT OF A NORMAL SLIDER: the flowing band of the big hexagon laid flat, one or two turning hexagons as its handles. It only draws; the
// slider tells it where its values are (aim), or it follows a geode::SliderNode (follow). Its left end is this node's place.
class SliderLight : public CCNode {
    energy::Mesh m_mesh;
    CCSprite* m_knob[2] = {};
    float m_width = 100.f, m_size = 20.f, m_time = 0.f, m_wait = 0.f, m_phase = 0.f;
    float m_to[2] = {}, m_at[2] = { -1.f, -1.f }, m_swell[2] = {}, m_base[2] = {};
    bool m_two = false, m_dirty = true;
    int m_held = -1;
    CCNode* m_list = nullptr;   // the list it scrolls in: out of its window nothing is worked out
    geode::SliderNode* m_slider = nullptr;

    bool inSight() {
        if (!geode::cocos::nodeIsVisible(this)) return false;
        if (!m_list) return true;
        float y = this->convertToWorldSpace({ 0.f, 0.f }).y, a = m_list->convertToWorldSpace({ 0.f, 0.f }).y, b = m_list->convertToWorldSpace({ 0.f, m_list->getContentSize().height }).y;
        float room = std::abs(b - a) * 0.06f + 4.f;
        return y > std::min(a, b) - room && y < std::max(a, b) + room;
    }

    void redraw() {
        m_mesh.v.clear();
        bool tiny = m_width < 110.f;
        float half = tiny ? 2.5f : 3.2f, from = m_two ? m_at[0] : 0.f;
        static std::vector<float> ts;
        energy::steps(ts, 0.f, 1.f, 8, false);
        auto line = [&](float t, float off) { return CCPoint(t * m_width, off); };
        auto rim = themeColor({ 255, 160, 226 }), deep = themeColor({ 24, 8, 36 });
        // the empty track: a dark groove with a thin edge, round at both ends
        for (int k = 0; k < 2; ++k) {
            float wide = half + (k ? 0.2f : 1.1f);
            auto tone = k ? energy::col(deep, 1.f) : energy::col(energy::mix(deep, rim, 0.34f), 1.f);
            m_mesh.disc({ 0.f, 0.f }, wide, tone, 12);
            m_mesh.disc({ m_width, 0.f }, wide, tone, 12);
            m_mesh.band(ts, line, [&](float) { return wide; }, [&](float) { return tone; });
        }
        energy::trail(m_mesh, [&](float t, float off) { return CCPoint(from + t * m_width, off); }, m_width, std::clamp((m_at[1] - from) / m_width, 0.f, 1.f), half, false, m_time,
            energy::on(), tiny ? 3.4f : 4.8f, false);
        m_dirty = false;
    }

public:
    static SliderLight* create(float width) {
        auto* s = new SliderLight();
        if (!s->init()) {
            delete s;
            return nullptr;
        }
        s->autorelease();
        s->m_width = std::max(1.f, width);
        s->m_size = width < 110.f ? 17.f : 20.f;
        static int count = 0;
        s->m_phase = static_cast<float>(count++ % 7) / 7.f / 60.f;   // (the lights of a page are not all worked out in the same frame)
        s->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
        for (int i = 0; i < 2; ++i) {
            if (!(s->m_knob[i] = live::hexGem(s->m_size, { 255, 255, 255 }, { 255, 206, 240 }))) continue;
            s->m_base[i] = s->m_knob[i]->getScale();
            s->m_knob[i]->setVisible(i == 1);
            s->addChild(s->m_knob[i], 2);
        }
        s->scheduleUpdate();
        return s;
    }

    void follow(geode::SliderNode* slider) { m_slider = slider; }
    void setLength(float width) {
        m_width = std::max(1.f, width);
        m_at[0] = m_at[1] = -1.f;
    }
    // `held`: the handle in the hand (0 = the low one, 1 = the high one, -1 = none)
    void aim(float low, float high, bool two, int held) {
        m_to[0] = low;
        m_to[1] = high;
        m_held = held;
        if (two != m_two) m_dirty = true;
        m_two = two;
        if (m_knob[0]) m_knob[0]->setVisible(two);
    }

    void update(float dt) override {
        float step = std::min(dt, 0.05f);
        if (m_slider) {
            auto* thumb = m_slider->getThumb();
            float x = std::clamp(thumb->getPositionX(), 0.f, m_width);
            this->setPositionY(thumb->getPositionY());
            aim(0.f, x, false, Holding::by == m_slider ? 1 : -1);
            // the (invisible) thumb's touch box covers the whole bar whatever the value, never the number field beside it: a press anywhere
            // on the bar takes it, and dragging moves the value
            float box = m_width + 16.f;
            thumb->setContentSize({ box, 30.f });
            thumb->setAnchorPoint({ std::clamp((thumb->getPositionX() + 8.f) / box, 0.f, 1.f), 0.5f });
        }
        bool still = motion::settings.quality == 0, alive = energy::on();
        if (alive) m_time += step;
        for (int i = 0; i < 2; ++i) {
            if (m_at[i] < 0.f || still) {
                if (m_at[i] != m_to[i]) m_dirty = true;
                m_at[i] = m_to[i];
            }
            else if (m_at[i] != m_to[i]) {   // it glides to its value (the values are steps)
                m_at[i] += (m_to[i] - m_at[i]) * (1.f - std::exp(-step * 17.f));
                if (std::abs(m_to[i] - m_at[i]) < 0.05f) m_at[i] = m_to[i];
                m_dirty = true;
            }
            m_swell[i] += ((m_held == i ? 1.f : 0.f) - m_swell[i]) * (still ? 1.f : 1.f - std::exp(-step * 14.f));
            if (!m_knob[i]) continue;
            m_knob[i]->setPosition({ m_at[i], 0.f });
            m_knob[i]->setScale(m_base[i] * (1.f + 0.22f * m_swell[i]));
            if (alive) m_knob[i]->setRotation(m_knob[i]->getRotation() + step * (24.f + 200.f * m_swell[i]));
        }
        m_wait -= dt;
        if (!m_dirty && (!alive || m_wait > 0.f)) return;
        if (!inSight()) return;
        m_wait = 1.f / (m_held >= 0 ? 120.f : 60.f) + m_phase;
        m_phase = 0.f;
        redraw();
    }

    void draw() override { m_mesh.draw(this); }

    void onEnter() override {
        CCNode::onEnter();
        m_list = nullptr;
        for (auto* p = this->getParent(); p && !m_list; p = p->getParent()) if (typeinfo_cast<CCScrollLayerExt*>(p)) m_list = p;
    }
    void onExit() override {
        if (m_slider) Holding::drop(m_slider);
        CCNode::onExit();
    }
};

class HexDial : public CCNode, public CCTouchDelegate {
public:
    std::function<int()> m_get;         // the value now
    std::function<int()> m_most;        // the highest value
    std::function<void(int)> m_set;     // called while you drag

private:
    float m_r = 100.f, m_shown = 0.f, m_drawn = -1.f;
    float m_flat = 0.f;      // > 0: no hexagon but a straight slider this long
    float m_time = 0.f, m_wait = 0.f;
    CCPoint m_corner[7];
    energy::Mesh m_mesh;
    CCSprite* m_knob = nullptr;
    CCNode* m_clip = nullptr;
    bool m_held = false, m_enabled = true;
    float m_angleAt = 0.f;

    // the point at `t` (0..1) of the way round, from the top, clockwise; `off` points outside the line (a hexagon that much bigger, so its
    // corners stay corners)
    CCPoint at(float t, float off) const {
        t = std::clamp(t, 0.f, 1.f);
        if (m_flat > 0.f) return CCPoint(t * m_flat, off);
        t *= 6.f;
        int side = std::min(5, static_cast<int>(t));
        float f = t - static_cast<float>(side), r = m_r + off * 1.1547005f;
        return (m_corner[side] + (m_corner[side + 1] - m_corner[side]) * f) * r;
    }

    float nearest(CCPoint p, float& distance) const {
        float best = 0.f;
        distance = 1e9f;
        for (int i = 0; i <= 240; ++i) {
            float t = static_cast<float>(i) / 240.f;
            auto q = at(t, 0.f);
            float d = std::hypot(q.x - p.x, q.y - p.y);
            if (d < distance) {
                distance = d;
                best = t;
            }
        }
        return best;
    }

    void redraw() {
        m_mesh.v.clear();
        auto place = [this](float t, float off) { return at(t, off); };
        if (m_flat > 0.f) {   // the marks under the slider, lit up to your number
            auto lit = themeColor({ 255, 150, 224 });
            for (int i = 0; i <= 12; ++i) {
                float t = static_cast<float>(i) / 12.f, x = t * m_flat, h = i % 3 ? 5.f : 9.f;
                std::vector<float> ts { 0.f, 1.f };
                auto tone = t <= m_shown + 0.002f ? energy::col(lit, 0.95f) : energy::col({ 255, 255, 255 }, 0.22f);
                m_mesh.band(ts, [&](float u, float off) { return CCPoint(x + off, -18.f - h * u); }, [](float) { return 0.8f; }, [&](float) { return tone; });
            }
        }
        else {
            auto thin = themeColor({ 255, 160, 226 });
            std::vector<float> ts;
            energy::steps(ts, 0.f, 1.f, 12, true);
            m_mesh.band(ts, [this](float t, float off) { return at(t, off - m_r * 0.30f * 0.8660254f); }, [](float) { return 0.6f; }, [&](float) { return energy::col(thin, 0.45f); });
        }
        energy::trail(m_mesh, place, m_flat > 0.f ? m_flat : m_r * 6.f, m_shown, m_flat > 0.f ? 3.6f : std::clamp(m_r * 0.032f, 3.f, 4.6f), m_flat <= 0.f, m_time, energy::on());
        m_knob->setPosition(at(m_shown, 0.f));
        m_drawn = m_shown;
    }

public:
    static HexDial* line(float length, CCNode* clip) {
        auto* d = create(1.f, clip);
        if (d) d->m_flat = length;
        return d;
    }

    static HexDial* create(float radius, CCNode* clip) {
        auto* d = new HexDial();
        if (!d->init()) {
            delete d;
            return nullptr;
        }
        d->autorelease();
        d->m_r = radius;
        d->m_clip = clip;
        d->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
        for (int i = 0; i < 7; ++i) {
            float a = 1.5707963f - 1.0471976f * static_cast<float>(i);
            d->m_corner[i] = CCPoint(std::cos(a), std::sin(a));
        }
        d->m_knob = live::hexGem(25.f, { 255, 255, 255 }, { 255, 206, 240 });
        d->addChild(d->m_knob, 2);
        d->scheduleUpdate();
        return d;
    }

    void setEnabled(bool on) {
        m_enabled = on;
        if (!on) letGo();
    }

    void letGo() {
        m_held = false;
        Holding::drop(this);
    }

    void update(float dt) override {
        if (!m_get || !m_most) return;
        float want = static_cast<float>(m_get()) / static_cast<float>(std::max(1, m_most()));
        m_shown += (want - m_shown) * (1.f - std::exp(-std::min(dt, 0.05f) * (m_held ? 26.f : 10.f)));
        if (std::abs(want - m_shown) < 0.0008f) m_shown = want;
        bool alive = energy::on();
        if (alive) {
            m_time += std::min(dt, 0.05f);
            float turn = m_held ? 1.f : 0.f;
            m_knob->setRotation(m_knob->getRotation() + dt * (24.f + 200.f * turn));
        }
        // the light is worked out 120 times a second at most, and never for a dial nobody sees
        m_wait -= dt;
        if (std::abs(m_shown - m_drawn) > 0.0006f || (alive && m_wait <= 0.f && geode::cocos::nodeIsVisible(this))) {
            m_wait = 1.f / 120.f;
            redraw();
        }
    }

    void draw() override { m_mesh.draw(this); }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        if (!m_enabled || !m_set || !m_most || !geode::cocos::nodeIsVisible(this)) return false;
        if (m_clip && !synca::theme::screenRect(m_clip).containsPoint(touch->getLocation())) return false;
        float distance = 0.f;
        m_angleAt = nearest(this->convertToNodeSpace(touch->getLocation()), distance);
        if (distance > 22.f) return false;
        m_held = true;
        Holding::take(this);
        m_set(static_cast<int>(std::lround(m_angleAt * static_cast<float>(m_most()))));
        (void)event;
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (!m_held) return;
        float distance = 0.f;
        float t = nearest(this->convertToNodeSpace(touch->getLocation()), distance);
        if (m_flat <= 0.f && std::abs(t - m_angleAt) > 0.5f) t = m_angleAt > 0.5f ? 1.f : 0.f;   // over the top: it stops at the end, never jumps round
        m_angleAt = t;
        m_set(static_cast<int>(std::lround(t * static_cast<float>(m_most()))));
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override { letGo(); }
    void ccTouchCancelled(CCTouch*, CCEvent*) override { letGo(); }

    void onEnter() override {
        CCNode::onEnter();
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority - 1, true);
    }

    void onExit() override {
        letGo();
        CCNode::onExit();
        CCTouchDispatcher::get()->removeDelegate(this);
    }
};
