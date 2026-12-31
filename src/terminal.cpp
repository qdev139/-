#include "terminal.hpp"

#include "engine.hpp"
#include "sora_scene.hpp"
#include "ui_kit.hpp"
#include "ui_motion.hpp"
#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#endif
#include <chrono>

// See terminal.hpp. Cheap on purpose (it is on screen while you play): the glass is one stretched picture, a new line changes ONE label
// (the oldest row moves to the bottom with the new text), the bars are drawn again only after a click, and nothing runs by itself except
// the slow turn of the logo's hexagon (off with animations off).

namespace synca::terminal {

namespace {
    constexpr float W = PANEL_W;
    constexpr float H = PANEL_H;
    constexpr float FIRST_ROW = 71.f;   // from the top
    constexpr float ROW_STEP = 9.4f;
    constexpr float ROW_X = 9.f;
    constexpr size_t BARS = 24;

    struct Row {
        CCNode* node = nullptr;
        CCSprite* gem = nullptr;
        CCLabelBMFont* text = nullptr;
    };

    // the nodes of the panel that is on the level now (they live as long as buf.panel)
    struct Parts {
        CCNode* panel = nullptr;
        CCNode* body = nullptr;
        CCLabelBMFont* stage = nullptr;
        CCLabelBMFont* perf = nullptr;
        CCNode* onPill = nullptr;
        CCNode* offPill = nullptr;
        CCNode* newest = nullptr;   // the light behind the newest line
        CCDrawNode* bars = nullptr;
        std::vector<Row> rows;      // from the oldest line to the newest
        size_t filled = 0;
        uint64_t serial = 0;        // how many lines had been said when the rows were last filled
        std::deque<float> times;
        double lastMs = -1.0;
        long lastTicks = -1;
    };
    Parts parts;

    bool moves() { return motion::settings.quality > 0 && !motion::settings.reduced; }

    ccColor3B lineColor(std::string const& line) {
        auto starts = [&](char const* prefix) { return line.rfind(prefix, 0) == 0; };
        if (starts("SAVED") || starts("MORE TIME")) return { 120, 255, 140 };
        if (starts("ORB") || starts("orb")) return { 90, 220, 255 };
        if (starts("AUTO")) return { 200, 150, 255 };
        if (starts("no save")) return { 175, 175, 190 };
        if (starts("skip") || starts("prediction budget")) return { 255, 180, 80 };
        if (starts("LAG")) return { 255, 150, 90 };
        if (starts("drift")) return { 255, 240, 150 };
        if (starts("ghost killed") || starts("  hitbox")) return { 255, 120, 120 };
        if (starts("perf")) return { 150, 200, 255 };
        if (starts("F6") || starts("stage") || starts("v2") || starts("path") || starts("Click") || starts("CBF")) return { 255, 215, 90 };
        if (starts("pass")) return { 140, 150, 170 };
        if (starts("memory")) return { 255, 150, 220 };
        if (starts("console")) return { 150, 255, 200 };
        return { 255, 255, 255 };
    }

    CCLabelBMFont* plain(char const* text, char const* font, float scale, ccColor3B color, CCPoint at, CCPoint anchor = { 0.f, 0.5f }) {
        auto* label = CCLabelBMFont::create(text, font);
        label->setScale(scale);
        label->setColor(color);
        label->setAnchorPoint(anchor);
        label->setPosition(at);
        return label;
    }

    // a line of the log: made smaller to fit, and cut with "..." where it would get too small to read (it stays whole in the copied log)
    void setLine(CCLabelBMFont* label, std::string const& text, float width, float biggest, float smallest) {
        label->setString(text.c_str());
        float wide = label->getContentSize().width * smallest;
        if (wide > width && text.size() > 12) {
            auto keep = static_cast<size_t>(static_cast<float>(text.size()) * width / wide);
            keep = keep > 14 ? keep - 4 : 10;
            while (keep > 0 && (static_cast<unsigned char>(text[keep]) & 0xC0) == 0x80) --keep;
            label->setString((text.substr(0, keep) + "...").c_str());
        }
        label->limitLabelWidth(width, biggest, smallest * 0.9f);
    }

    bool pointerFree();
    // the two parts of the terminal the mouse can hold; the pause menu lies over them and takes
    // the presses, so on Windows the mouse button itself is read every frame (Holder)
    struct Holder;
    Holder* g_grip = nullptr;
    Holder* g_bar = nullptr;
    Holder* g_held = nullptr;
    struct Holder : public CCLayer {
        virtual bool begin(CCPoint const& at) = 0;
        virtual void move(CCPoint const& at) = 0;
        virtual void end() = 0;
        // (every part above it must be shown)
        bool holds(CCPoint const& at, float more) {
            for (CCNode* node = this; node; node = node->getParent()) if (!node->isVisible()) return false;
            if (!pointerFree() || menuIsOpen()) return false;
            auto p = this->convertToNodeSpace(at);
            auto size = this->getContentSize();
            return p.x >= -more && p.x <= size.width + more && p.y >= -more && p.y <= size.height + more;
        }
        void registerWithTouchDispatcher() override { CCTouchDispatcher::get()->addTargetedDelegate(this, -600, true); }
#ifdef GEODE_IS_WINDOWS
        // (while you play with the mouse shown, a press on it is not a click in the level)
        bool ccTouchBegan(CCTouch* touch, CCEvent*) override { return this->holds(touch->getLocation(), 0.f); }
#else
        bool ccTouchBegan(CCTouch* touch, CCEvent*) override { return this->begin(touch->getLocation()); }
        void ccTouchMoved(CCTouch* touch, CCEvent*) override { this->move(touch->getLocation()); }
        void ccTouchEnded(CCTouch*, CCEvent*) override { this->end(); }
        void ccTouchCancelled(CCTouch*, CCEvent*) override { this->end(); }
#endif
        ~Holder() override {
            if (g_grip == this) g_grip = nullptr;
            if (g_bar == this) g_bar = nullptr;
            if (g_held == this) g_held = nullptr;
        }
    };
    bool g_wasDown = false;
    void followMouse() {
#ifdef GEODE_IS_WINDOWS
        bool down = testButton >= 0 ? testButton > 0 : (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        if (testButton < 0 && down && !g_held) {   // (only in the game's own window)
            DWORD process = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &process);
            if (process != GetCurrentProcessId()) return;
        }
        auto mouse = geode::cocos::getMousePos();
        if (down && !g_wasDown) for (auto* part : { g_grip, g_bar }) if (part && !g_held && part->begin(mouse)) g_held = part;
        if (g_held && down) g_held->move(mouse);
        if (g_held && !down) {
            auto* part = g_held;
            g_held = nullptr;
            part->end();
        }
        g_wasDown = down;
#endif
    }

    // the grip in the lower right corner: drag it to make the terminal bigger or smaller (kept for the next level)
    class ResizeGrip : public Holder {
        CCPoint m_from = CCPointZero;
        float m_startScale = 1.f, m_left = 0.f;
        bool m_dragging = false;

    public:
        static ResizeGrip* create() {
            auto* ret = new ResizeGrip();
            if (ret->init()) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        bool init() override {
            if (!CCLayer::init()) return false;
            this->setContentSize({ 18.f, 18.f });
            this->setTouchEnabled(true);
            g_grip = this;
            return true;
        }

        bool begin(CCPoint const& at) override {
            if (!this->holds(at, 8.f)) return false;
            m_dragging = true;
            m_from = at;
            m_startScale = studio.terminalScale;
            m_left = static_cast<float>(studio.hudOff[2]);
            return true;
        }

        void move(CCPoint const& at) override {
            if (!m_dragging) return;
            float dx = at.x - m_from.x;
            float before = studio.terminalScale;
            studio.terminalScale = std::clamp(m_startScale + dx / 260.f, 0.6f, 1.8f);
            // (it is measured from the right edge: the top left corner stays where it is while the grip moves)
            float grown = studio.terminalScale - before;
            m_left += grown * W;
            studio.hudOff[2] = static_cast<int>(std::lround(m_left));
            applyHudLayout();
        }

        void end() override {
            if (m_dragging) {
                Mod::get()->setSavedValue("studio-terminal-scale", static_cast<double>(studio.terminalScale));
                Mod::get()->setSavedValue<int64_t>("studio-hud-panel-x", studio.hudOff[2]);
            }
            m_dragging = false;
        }
    };

    // may the mouse take hold of the terminal? Not while it is hidden: then every click belongs to the level
    bool pointerFree() {
        auto* layer = PlayLayer::get();
        if (!layer || layer->m_isPaused) return true;
#ifdef GEODE_IS_WINDOWS
        CURSORINFO info {};
        info.cbSize = sizeof(info);
        return GetCursorInfo(&info) && (info.flags & CURSOR_SHOWING);
#else
        return false;
#endif
    }

    struct Watch : public CCObject {
        void update(float) override { if (g_bar || g_grip) followMouse(); }
    };

    // the head of the terminal: drag it to put the terminal somewhere else, press it twice to send it back to the top right corner
    class MoveBar : public Holder {
        CCPoint m_from = CCPointZero, m_at = CCPointZero;
        bool m_dragging = false, m_moved = false;
        std::chrono::steady_clock::time_point m_last {};

        void keep() {
            Mod::get()->setSavedValue<int64_t>("studio-hud-panel-x", studio.hudOff[2]);
            Mod::get()->setSavedValue<int64_t>("studio-hud-panel-y", studio.hudOff[3]);
        }

    public:
        static MoveBar* create() {
            auto* ret = new MoveBar();
            if (ret->init()) {
                ret->autorelease();
                ret->setContentSize({ W, 28.f });
                ret->setTouchEnabled(true);
                g_bar = ret;
                static Watch* watch = nullptr;   // (a paused level stops the updates of everything in it: this one stands outside)
                if (!watch) {
                    watch = new Watch();
                    CCDirector::get()->getScheduler()->scheduleUpdateForTarget(watch, 0, false);
                }
                return ret;
            }
            delete ret;
            return nullptr;
        }


        bool begin(CCPoint const& at) override {
            if (!buf.panel || !this->holds(at, 0.f)) return false;
            m_dragging = true;
            m_moved = false;
            m_from = at;
            m_at = buf.panel->getPosition();
            return true;
        }

        void move(CCPoint const& at) override {
            if (!m_dragging || !buf.panel) return;
            auto by = at - m_from;
            if (!m_moved && std::abs(by.x) + std::abs(by.y) < 2.f) return;
            m_moved = true;
            auto win = CCDirector::get()->getWinSize();
            float w = W * studio.terminalScale, h = H * studio.terminalScale;
            float x = std::clamp(m_at.x + by.x, 0.f, std::max(0.f, win.width - w)), y = std::clamp(m_at.y + by.y, 0.f, std::max(0.f, win.height - h));
            studio.hudOff[2] = static_cast<int>(std::lround(x - (win.width - w - 8.f)));
            studio.hudOff[3] = static_cast<int>(std::lround(y - (win.height - h - 8.f)));
            applyHudLayout();
        }

        void end() override {
            if (!m_dragging) return;
            m_dragging = false;
            auto now = std::chrono::steady_clock::now();
            if (!m_moved && now - m_last < std::chrono::milliseconds(400)) {
                studio.hudOff[2] = studio.hudOff[3] = 0;
                applyHudLayout();
                m_moved = true;
            }
            m_last = now;
            if (m_moved) keep();
        }
    };

    CCNode* pill(char const* text, bool on) {
        auto* node = CCNode::create();
        auto* bar = live::hexBar(36.f, 12.f, on ? live::PILL : live::GLASS);
        node->addChild(bar);
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->limitLabelWidth(24.f, 0.30f, 0.14f);
        label->setColor(on ? ccColor3B { 255, 255, 255 } : ccColor3B { 198, 170, 214 });
        node->addChild(label, 1);
        return node;
    }

    void layoutRows() {
        for (size_t i = 0; i < parts.rows.size(); ++i) {
            // the rows still empty stand at the front: the first line said is at the top
            size_t empty = parts.rows.size() - parts.filled;
            auto& row = parts.rows[i];
            row.node->setVisible(i >= empty);
            if (i < empty) continue;
            float y = H - FIRST_ROW - ROW_STEP * static_cast<float>(i - empty);
            row.node->setPositionY(y);
            bool last = i + 1 == parts.rows.size();
            // older lines step back a little
            float age = parts.filled > 1 ? static_cast<float>(i - empty) / static_cast<float>(parts.filled - 1) : 1.f;
            row.text->setOpacity(static_cast<GLubyte>(150.f + 105.f * age));
            row.gem->setOpacity(static_cast<GLubyte>(130.f + 125.f * age));
            if (last && parts.newest) {
                parts.newest->setPositionY(y);
                parts.newest->setVisible(true);
            }
        }
        if (!parts.filled && parts.newest) parts.newest->setVisible(false);
    }

    void drawBars() {
        parts.bars->clear();
        constexpr float BW = 2.2f, GAP = 0.8f, BH = 11.f;
        float most = 2.f;   // (never drawn taller than they are: 2 ms is a full bar until something takes longer)
        for (float t : parts.times) most = std::max(most, t);
        ccColor4F none { 0.f, 0.f, 0.f, 0.f };
        auto fast = themeColor({ 255, 110, 208 });
        float x = static_cast<float>(BARS - parts.times.size()) * (BW + GAP);
        for (float t : parts.times) {
            float h = std::max(0.8f, t / most * BH);
            ccColor4F c = t > 12.f ? ccColor4F { 1.f, 0.38f, 0.38f, 0.95f } : t > 6.f ? ccColor4F { 1.f, 0.72f, 0.30f, 0.95f }
                : ccColor4F { fast.r / 255.f, fast.g / 255.f, fast.b / 255.f, 0.90f };
            parts.bars->drawRect({ x, 0.f }, { x + BW, h }, neonPremul(c), 0.f, none);
            x += BW + GAP;
        }
    }
}

ccColor3B colorOf(std::string const& line) { return lineColor(line); }

int kindOf(std::string const& line) {
    auto starts = [&](std::initializer_list<char const*> list) {
        for (auto* prefix : list) if (line.rfind(prefix, 0) == 0) return true;
        return false;
    };
    if (starts({ "drift" })) return std::atof(line.c_str() + 6) >= 1.0 ? 2 : 0;   // ("drift 0.0u": the ghost was right)
    if (starts({ "no save", "LAG", "prediction budget", "PREDICTION BROKEN", "skip", "ghost killed", "  hitbox", "GATE", "gate:", "SCHED: refused",
        "watchdog", "delivery check", "death ", "DEATH ", "LATE RESCUE refused", "LATE CHECK", "memory: the file was empty", "memory: the ghost was wrong",
        "memory: died", "the real run left", "orb safety", "console NOT", "AUTO SAVE: died" })) return 2;
    if (starts({ "SAVED", "ORB ", "MORE TIME", "LATE RESCUE applied", "centred", "spam assist: pressed", "spam assist: released",
        "TRAIN", "orb: inside", "ledge: jump", "SHIP GUARD", "CRASH-PROOF", "auto assist: the game was still", "spam assist FULL:" })) return 1;
    if (starts({ "spam control:" }) && line.find(" +") != std::string::npos && line.find("no wait") == std::string::npos) return 1;
    return 0;
}

void build(CCNode* level) {
    if (!level) return;
    parts = {};
    auto win = CCDirector::get()->getWinSize();
    auto theme = currentMenuTheme();

    auto* panel = CCNode::create();
    panel->setID("terminal"_spr);
    panel->setPosition({ 8.f, win.height - H - 8.f });
    panel->setZOrder(1000);
    buf.panel = panel;
    parts.panel = panel;

    // everything stands in a body whose anchor is the middle: opening swings the body, the panel keeps your size and place
    auto* body = CCNode::create();
    body->setContentSize({ W, H });
    body->ignoreAnchorPointForPosition(false);
    body->setAnchorPoint({ 0.5f, 0.5f });
    body->setPosition({ W / 2.f, H / 2.f });
    panel->addChild(body);
    parts.body = body;

    auto* glass = live::cardPanel(W, H, false);
    glass->setPosition({ W / 2.f, H / 2.f });
    body->addChild(glass, -2);
    body->addChild(windowPlate(W, H, 0.62f), -3);   // (the level stays visible behind it, its text does not fight with ours)
    for (int i = 0; i < 2; ++i) {   // the two hexagons on the cut corners
        auto* gem = live::hexGem(i ? 8.f : 11.f);
        gem->setPosition(i ? CCPoint(W - 4.5f, 4.5f) : CCPoint(4.5f, H - 4.5f));
        body->addChild(gem, 3);
    }

    // ---- the head: the logo in a turning hexagon, the text logo, TERMINAL, ON / OFF
    constexpr float HEAD = 16.f;
    if (auto* ring = live::hexLine(21.f, 1.1f)) {
        ring->setPosition({ 22.f, H - HEAD });
        ring->setColor(themeColor({ 255, 140, 220 }));
        body->addChild(ring, 1);
        if (moves()) ring->runAction(CCRepeatForever::create(CCRotateBy::create(24.f, 360.f)));
    }
    if (auto* mark = CCSprite::create("synca-mark.png"_spr)) {
        mark->setScale(15.f / std::max(1.f, mark->getContentSize().width));
        mark->setPosition({ 22.f, H - HEAD });
        body->addChild(mark, 2);
    }
    float x = 36.f;
    if (auto* word = kit::artSprite("fxart-logo.png", 48.f)) {
        word->setAnchorPoint({ 0.f, 0.5f });
        word->setPosition({ x, H - HEAD });
        body->addChild(word, 2);
        x += 52.f;
    }
    else {
        x += 4.f;
    }
    {
        auto* title = synca::trLabel("TERMINAL", synca::fontDisplay());
        title->setAnchorPoint({ 0.f, 0.5f });
        title->limitLabelWidth(66.f, 0.38f, 0.2f);
        title->setColor(theme.soft);
        title->setPosition({ x, H - HEAD - 0.5f });
        body->addChild(title, 2);
    }
    body->addChild(plain(Mod::get()->getVersion().toVString().c_str(), "chatFont.fnt", 0.32f, themeColor({ 214, 176, 230 }), { W - 50.f, H - HEAD }, { 1.f, 0.5f }), 2);
    parts.onPill = pill("ON", true);
    parts.offPill = pill("OFF", false);
    for (auto* p : { parts.onPill, parts.offPill }) {
        p->setPosition({ W - 27.f, H - HEAD });
        body->addChild(p, 2);
    }

    // ---- the stage on its bar, the last click's cost and the bars of the clicks before it
    if (auto* bar = live::hexBar(W - 14.f, 14.f, live::GLASS)) {
        bar->setPosition({ W / 2.f, H - 35.f });
        body->addChild(bar);
    }
    parts.stage = plain("", synca::fontDisplay(), 0.36f, themeColor({ 255, 206, 242 }), { W / 2.f, H - 35.f }, { 0.5f, 0.5f });
    body->addChild(parts.stage, 1);
    parts.perf = plain("", "chatFont.fnt", 0.36f, theme.soft, { ROW_X, H - 48.5f });
    body->addChild(parts.perf, 1);
    parts.bars = CCDrawNode::create();
    parts.bars->setPosition({ W - 9.f - static_cast<float>(BARS) * 3.f, H - 54.f });
    body->addChild(parts.bars, 1);

    // ---- what the colours on the level mean
    struct Entry {
        char const* label;
        ccColor3B color;
    };
    Entry const legend[] = {
        { "PATH", theme.accent }, { "NOW", { 255, 118, 112 } }, { "BUF", { 255, 185, 229 } },
        { "FIRE", { 255, 219, 140 } }, { "DEATH", { 255, 117, 147 } }, { "MEM", { 255, 191, 133 } },
    };
    float at = ROW_X + 2.f;
    for (auto const& entry : legend) {
        auto* gem = live::hexGem(5.f, { 255, 255, 255 }, { 255, 255, 255 });
        gem->setColor(entry.color);
        gem->setPosition({ at, H - 59.5f });
        body->addChild(gem, 1);
        auto* label = plain(entry.label, "chatFont.fnt", 0.31f, entry.color, { at + 5.f, H - 59.5f });
        body->addChild(label, 1);
        at += 5.f + label->getScaledContentSize().width + 9.f;
    }
    auto line = themeColor({ 255, 120, 214 });
    if (auto* rule = CCLayerGradient::create(ccc4(line.r, line.g, line.b, 150), ccc4(line.r, line.g, line.b, 0), { 1.f, 0.f })) {
        rule->setContentSize({ W - 16.f, 0.8f });
        rule->setPosition({ 8.f, H - 65.5f });
        body->addChild(rule);
    }

    // ---- the lines
    if (auto* light = live::hexBar(W - 10.f, 9.f, live::FADED)) {
        light->setPositionX(W / 2.f);
        light->setVisible(false);
        body->addChild(light);
        parts.newest = light;
    }
    for (size_t i = 0; i < PANEL_LINES; ++i) {
        Row row;
        row.node = CCNode::create();
        row.node->setPositionX(ROW_X);
        body->addChild(row.node, 1);
        row.gem = live::hexGem(4.6f, { 255, 255, 255 }, { 255, 255, 255 });
        row.gem->setPositionX(2.f);
        row.node->addChild(row.gem);
        row.text = plain("", "chatFont.fnt", 0.34f, { 255, 255, 255 }, { 7.f, 0.f });
        row.node->addChild(row.text);
        parts.rows.push_back(row);
    }

    // ---- the keys, and the grip that resizes it
    auto* mod = Mod::get();
    auto keyName = [mod](char const* key) {
        auto binds = mod->getSettingValue<std::vector<Keybind>>(key);
        return binds.empty() ? std::string("-") : binds.front().toString();
    };
    std::string keys;
    if (auto k = keyName("bind-export"); k != "-") keys += k + "  COPY LOG      ";
    if (auto k = keyName("bind-console"); k != "-") keys += k + "  HIDE";
    if (keys.empty()) keys = " ";
    auto* hint = plain(keys.c_str(), "chatFont.fnt", 0.30f,
        themeColor({ 226, 180, 220 }), { ROW_X, 7.5f });
    hint->limitLabelWidth(W - 44.f, 0.30f, 0.18f);
    body->addChild(hint, 1);
    if (auto* bar = MoveBar::create()) {
        bar->setPosition({ 0.f, H - 28.f });
        body->addChild(bar, 6);
    }
    if (auto* grip = ResizeGrip::create()) {
        grip->setPosition({ W - 26.f, 1.f });
        auto* icon = live::hexLine(12.f, 1.2f);
        icon->setColor(themeColor({ 255, 150, 226 }));
        icon->setPosition({ 9.f, 8.f });
        grip->addChild(icon);
        auto* arrows = CCDrawNode::create();
        for (int k = 0; k < 2; ++k) {
            float o = k ? 1.6f : -0.6f;
            arrows->drawSegment({ 9.f - 1.6f + o, 8.f - 2.f }, { 9.f + 2.f, 8.f + 1.6f - o }, 0.4f, neonPremul({ 1.f, 1.f, 1.f, 0.9f }));
        }
        grip->addChild(arrows, 1);
        body->addChild(grip, 6);
    }

    // the lines said before this level opened
    parts.serial = buf.logSerial - std::min<uint64_t>(buf.logSerial, buf.logLines.size());
    level->addChild(panel);
    applyHudLayout();
    panel->setVisible(false);   // (refresh shows it, with its entrance, when it is on)
    refresh();
}

void refresh() {
    if (!buf.panel || parts.panel != buf.panel) return;
    bool was = buf.panel->isVisible();
    buf.panel->setVisible(buf.panelOpen);
    if (!buf.panelOpen) return;
    if (!was) {
        parts.body->stopAllActions();
        parts.body->setScale(1.f);
        if (moves()) {
            // it unfolds from a line of light
            parts.body->setScaleX(0.86f);
            parts.body->setScaleY(0.05f);
            parts.body->runAction(CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.26f), 1.f, 1.f)));
        }
    }

    parts.onPill->setVisible(buf.enabled);
    parts.offPill->setVisible(!buf.enabled);
    if (auto text = stageText(); text != parts.stage->getString()) {
        parts.stage->setString(text.c_str());
        parts.stage->limitLabelWidth(W - 34.f, 0.36f, 0.16f);
    }
    if (buf.lastPerfMs != parts.lastMs || buf.lastPerfTicks != parts.lastTicks) {
        parts.lastMs = buf.lastPerfMs;
        parts.lastTicks = buf.lastPerfTicks;
        parts.perf->setString(fmt::format("LAST  {:.2f} ms   {} runs   {} ticks", buf.lastPerfMs, buf.lastPerfRuns, buf.lastPerfTicks).c_str());
        parts.perf->limitLabelWidth(W - 34.f - static_cast<float>(BARS) * 3.f, 0.36f, 0.2f);
        if (buf.lastPerfMs > 0.0) parts.times.push_back(static_cast<float>(buf.lastPerfMs));
        while (parts.times.size() > BARS) parts.times.pop_front();
        drawBars();
    }

    uint64_t fresh = std::min<uint64_t>({ buf.logSerial - parts.serial, parts.rows.size(), buf.logLines.size() });
    parts.serial = buf.logSerial;
    if (!fresh) return;
    for (uint64_t k = 0; k < fresh; ++k) {
        auto const& text = buf.logLines[buf.logLines.size() - fresh + k];
        std::rotate(parts.rows.begin(), parts.rows.begin() + 1, parts.rows.end());
        auto& row = parts.rows.back();
        auto color = lineColor(text);
        setLine(row.text, text, W - ROW_X - 18.f, 0.37f, 0.29f);
        row.text->setColor(color);
        row.gem->setColor(color);
        row.node->stopAllActions();
        row.node->setPositionX(ROW_X);
        if (was && moves()) {
            row.node->setPositionX(ROW_X + 14.f);
            row.node->runAction(CCEaseOut::create(CCMoveBy::create(0.14f, { -14.f, 0.f }), 2.5f));
        }
        parts.filled = std::min(parts.filled + 1, parts.rows.size());
    }
    layoutRows();
}

}
