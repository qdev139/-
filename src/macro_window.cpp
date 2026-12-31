#include "ui_kit.hpp"
#include "sora_scene.hpp"
#include "ui_art.hpp"
#include "crash_guard.hpp"
#include "stepper.hpp"
#include "ui_motion.hpp"
#include "theme_view.hpp"
#include "macro.hpp"
#include "late_save.hpp"
#include "macro_guide.hpp"
#include "macro_session.hpp"
#include "macro_window.hpp"
#include "render.hpp"
#include "stepper.hpp"
#include "ui_number.hpp"
#include "energy.hpp"

#include <Geode/fmod/fmod.hpp>
#include <Geode/utils/cocos.hpp>
#include <functional>

// THE MACRO WINDOW (v1.60.0). See macro_window.hpp.
//
// One window of its own over everything (z 10550: under the path editor, over the Synca menu), dragged by its title bar. It takes only the
// clicks that land on it, so it can stay open while you play. Every control writes the same saved value the Synca menu does and reloads
// the module that reads it, so both stay in step. Live lines are read again five times a second.

using namespace synca;

// ---------------------------------------------------------------- the speedhack
namespace synca::mc::tools {
    namespace {
        float g_speed = -1.f;
        int g_follow = -1;
    }

    float speed() {
        if (g_speed < 0.f) g_speed = std::clamp(static_cast<float>(Mod::get()->getSavedValue<double>("bot-speed", 1.0)), 0.1f, 4.f);
        return g_speed;
    }

    bool musicFollows() {
        if (g_follow < 0) g_follow = Mod::get()->getSavedValue<bool>("bot-speed-music", true) ? 1 : 0;
        return g_follow == 1;
    }

    void applyPitch(bool inLevel) {
        auto* fmod = FMODAudioEngine::sharedEngine();
        if (!fmod || !fmod->m_system) return;
        FMOD::ChannelGroup* master = nullptr;
        if (fmod->m_system->getMasterChannelGroup(&master) == FMOD_OK && master) {
            master->setPitch(inLevel && musicFollows() ? speed() : 1.f);
        }
    }

    void setSpeed(float value) {
        g_speed = std::clamp(std::round(value * 100.f) / 100.f, 0.1f, 4.f);
        Mod::get()->setSavedValue<double>("bot-speed", g_speed);
        applyPitch(GameManager::get()->m_playLayer != nullptr);
    }

    void setMusicFollows(bool on) {
        g_follow = on ? 1 : 0;
        Mod::get()->setSavedValue("bot-speed-music", on);
        applyPitch(GameManager::get()->m_playLayer != nullptr);
    }

    float scaledDt(float dt) {
        float s = speed();
        if (s == 1.f) return dt;
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer || layer->m_isPaused) return dt;   // menus and the pause menu at normal speed
        return dt * s;
    }
}

namespace {

    constexpr float W = 500.f, H = 300.f;
    constexpr float SIDE_W = 104.f;
    constexpr float HEAD_H = 36.f;
    constexpr float PITCH = 23.f;
    constexpr float X0 = SIDE_W + 20.f;
    constexpr float X1 = W - 22.f;
    constexpr float CARD0 = SIDE_W + 8.f, CARD1 = W - 10.f;   // (every group of controls lies on a card of its own)

    ccColor4B const PINK = ccc4(255, 46, 166, 255);
    ccColor4B const MID = ccc4(72, 28, 82, 255);
    ccColor4B const TAB = ccc4(44, 17, 52, 255);
    ccColor4B const DANGER = ccc4(150, 30, 60, 255);
    ccColor3B const GOLD = { 255, 214, 120 };
    ccColor3B const SOFT = { 214, 196, 226 };
    ccColor3B const TEXT = { 236, 238, 246 };

    char const* const TAB_NAMES[] = { "MACRO", "LIBRARY", "TOOLS", "GUIDE", "RENDER", "SETTINGS" };
    constexpr int TAB_COUNT = 6;
    constexpr int TAB_ICONS[TAB_COUNT] = { uiart::IC_MACRO, uiart::IC_CONFIG, uiart::IC_TUNING, uiart::IC_RESCUE, uiart::IC_PLAY, uiart::IC_SETTINGS };
    char const* const MODE_NAMES[SM_COUNT] = { "Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing" };

    int savedInt(char const* key, int def) {
        return static_cast<int>(Mod::get()->getSavedValue<int64_t>(key, def));
    }

    void setInt(char const* key, int value) {
        Mod::get()->setSavedValue<int64_t>(key, value);
    }

    bool savedBool(char const* key, bool def) {
        return Mod::get()->getSavedValue<bool>(key, def);
    }

    bool shiftHeld() {
        auto* kb = CCKeyboardDispatcher::get();
        return kb && kb->getShiftKeyPressed();
    }

    // after a change: every module that reads these values reads them again, and the buffer / CBF follow
    void reloadAll() {
        late::load();
        mc::guide::load();
        render::load();
        mc::updateEnvironment();
    }

    class BotWindow;
    BotWindow* s_window = nullptr;
    int s_lastTab = 0;
    int s_renderPage = 0;   // RENDER: START / VIDEO / SOUND & FILE / STATS

    // the FPS values the render steps through (the common ones)
    constexpr int RENDER_FPS[] = { 24, 25, 30, 48, 50, 60, 90, 100, 120, 144, 165, 180, 240 };

    int stepFps(int now, int dir) {
        int n = static_cast<int>(std::size(RENDER_FPS));
        if (dir > 0) {
            for (int i = 0; i < n; ++i) {
                if (RENDER_FPS[i] > now) return RENDER_FPS[i];
            }
            return RENDER_FPS[n - 1];
        }
        for (int i = n - 1; i >= 0; --i) {
            if (RENDER_FPS[i] < now) return RENDER_FPS[i];
        }
        return RENDER_FPS[0];
    }

    std::string clock(double seconds) {
        int s = std::max(0, static_cast<int>(seconds));
        return fmt::format("{}:{:02}", s / 60, s % 60);
    }

    // THE TAPE: the whole macro at one look, a bar for every bit of it (the more clicks, the higher) and a light where the run is now
    class Tape : public CCNode {
        energy::Mesh m_mesh;
        std::vector<float> m_bars;
        float m_w = 100.f, m_h = 20.f, m_time = 0.f;
        size_t m_events = static_cast<size_t>(-1);
        std::string m_name;
        int m_last = 1;

        void read(mc::Macro const& m) {
            m_events = m.events.size();
            m_name = m.name;
            m_last = std::max(1, mc::lastFrame(m));
            m_bars.assign(static_cast<size_t>(m_w / 3.2f), 0.f);
            float top = 1.f;
            for (auto const& e : m.events) {
                if (!e.down) continue;
                auto i = std::min(m_bars.size() - 1, static_cast<size_t>(static_cast<double>(std::max(0, e.frame)) / m_last * static_cast<double>(m_bars.size())));
                top = std::max(top, m_bars[i] += 1.f);
            }
            for (auto& b : m_bars) b = std::sqrt(b / top);   // (one busy place does not make the rest disappear)
        }

    public:
        static Tape* create(float w, float h) {
            auto* t = new Tape();
            if (!t->init()) {
                delete t;
                return nullptr;
            }
            t->autorelease();
            t->m_w = w;
            t->m_h = h;
            t->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
            t->scheduleUpdate();
            return t;
        }
        void update(float dt) override {
            if (!geode::cocos::nodeIsVisible(this)) return;
            m_time += std::min(dt, 0.05f);
            auto const& m = mc::macro();
            if (m.events.size() != m_events || m.name != m_name) read(m);
            auto s = mc::state();
            auto* layer = GameManager::get()->m_playLayer;
            bool runs = layer && (s == mc::State::Playing || s == mc::State::Recording);
            float head = !runs ? -1.f : s == mc::State::Recording ? 1.f : std::clamp(static_cast<float>(macro::frameNow(layer)) / static_cast<float>(m_last), 0.f, 1.f);
            m_mesh.v.clear();
            auto a = themeColor({ 255, 74, 178 }), b = themeColor({ 150, 74, 255 }), hot = themeColor({ 255, 222, 246 });
            std::vector<float> ts { 0.f, 1.f };
            m_mesh.band(ts, [&](float t, float off) { return CCPoint(m_w * t, 0.5f + off); }, [](float) { return 0.35f; }, [](float) { return energy::col({ 255, 255, 255 }, 0.22f); });
            for (size_t i = 0; i < m_bars.size(); ++i) {
                float x = (static_cast<float>(i) + 0.5f) / static_cast<float>(m_bars.size()), up = m_bars[i] * m_h;
                if (up <= 0.f) continue;
                float wave = energy::on() ? 0.5f + 0.5f * std::sin(x * 18.f - m_time * 2.2f) : 0.5f;
                bool done = head < 0.f || x <= head;
                auto c = energy::mix(energy::mix(a, b, x), hot, 0.35f * wave + std::max(0.f, 1.f - std::abs(x - head) * 26.f));
                m_mesh.band(ts, [&](float t, float off) { return CCPoint(m_w * x + off, 1.f + up * t); }, [](float) { return 0.75f; },
                    [&](float t) { return energy::col(c, (done ? 0.95f : 0.38f) * (0.45f + 0.55f * t)); }, 0.7f);
            }
            if (head >= 0.f) {
                m_mesh.band(ts, [&](float t, float off) { return CCPoint(m_w * head + off, -2.f + (m_h + 4.f) * t); }, [](float) { return 0.5f; }, [&](float) { return energy::col({ 255, 255, 255 }, 0.95f); });
                m_mesh.light(CCPoint(m_w * head, m_h * 0.5f), 12.f, energy::col(a, 0.55f, 1.f));
            }
        }
        void draw() override { m_mesh.draw(this); }
    };

    // the sign in a big button: a dot (record), a triangle (play), a square (stop)
    class Sign : public CCNode {
        energy::Mesh m_mesh;
        int m_kind = -1;

    public:
        enum { DOT, TRIANGLE, SQUARE };
        static Sign* create() {
            auto* s = new Sign();
            if (!s->init()) {
                delete s;
                return nullptr;
            }
            s->autorelease();
            s->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
            return s;
        }
        void set(int kind) {
            if (kind == m_kind) return;
            m_kind = kind;
            m_mesh.v.clear();
            auto white = energy::col({ 255, 255, 255 }, 1.f), glow = energy::col({ 255, 255, 255 }, 0.35f, 1.f);
            m_mesh.light({ 0.f, 0.f }, 20.f, glow, 20);
            if (kind == DOT) m_mesh.disc({ 0.f, 0.f }, 8.f, white, 28);
            else if (kind == SQUARE) m_mesh.band({ -7.f, 7.f }, [](float t, float off) { return CCPoint(t, off); }, [](float) { return 7.f; }, [&](float) { return white; });
            else m_mesh.band({ -6.5f, 10.5f }, [](float t, float off) { return CCPoint(t, off); }, [](float t) { return 9.5f * (10.5f - t) / 17.f; }, [&](float) { return white; });
        }
        void draw() override { m_mesh.draw(this); }
    };

    class BotWindow : public CCLayer {
    public:
        static BotWindow* create(int tab, CCPoint from, bool hasFrom) {
            auto* w = new BotWindow();
            if (w && w->init(tab, from, hasFrom)) {
                w->autorelease();
                return w;
            }
            delete w;
            return nullptr;
        }

        bool init(int tab, CCPoint from, bool hasFrom) {
            if (!CCLayer::init()) return false;
            auto win = CCDirector::get()->getWinSize();
            m_center = CCPoint(win.width / 2.f, win.height / 2.f);
            m_from = hasFrom ? from : m_center;
            m_panel = synca::live::Tilt::create(W, H, 2.6f);
            m_panel->setPosition({ win.width / 2.f, win.height / 2.f });
            this->addChild(m_panel);

            if (auto* bg = gelPanel(W, H, ccc4(22, 8, 28, 250), 16.f)) {
                bg->setPosition({ W / 2.f, H / 2.f });
                m_panel->addChild(bg, -2);
            }
            if (auto* head = gelPanel(W - 10.f, HEAD_H - 6.f, ccc4(70, 22, 80, 255), 11.f)) {
                head->setPosition({ W / 2.f, H - HEAD_H / 2.f });
                m_panel->addChild(head, -1);
            }
            if (auto* side = gelPanel(SIDE_W - 8.f, H - HEAD_H - 12.f, ccc4(34, 13, 42, 240), 11.f)) {
                side->setPosition({ SIDE_W / 2.f + 2.f, (H - HEAD_H) / 2.f + 2.f });
                m_panel->addChild(side, -1);
            }
            // v1.66.0: the header in the menu's language: its icon, the title font, a live dot, and the playback's progress under it
            auto* headIcon = synca::kit::icon(synca::uiart::IC_MACRO, 18.f, { 255, 220, 250 });
            headIcon->setPosition({ 20.f, H - HEAD_H / 2.f });
            m_panel->addChild(headIcon, 2);
            auto* title = CCLabelBMFont::create("MACRO BOT", fontTitle());
            title->limitLabelWidth(150.f, 0.56f, 0.2f);
            title->setAnchorPoint({ 0.f, 0.5f });
            title->setPosition({ 36.f, H - HEAD_H / 2.f });
            m_panel->addChild(title, 2);
            auto* live = synca::motion::StatusDot::create([](ccColor3B& c, bool& pulse) {
                auto s = mc::state();
                if (s == mc::State::Recording) { c = { 255, 70, 90 }; pulse = true; return true; }
                if (s == mc::State::Playing) { c = { 90, 255, 140 }; pulse = true; return true; }
                return false;
            }, 3.5f);
            live->setPosition({ 196.f, H - HEAD_H / 2.f });
            m_panel->addChild(live, 3);
            m_progressTrack = CCLayerColor::create(ccc4(255, 255, 255, 30), W - 24.f, 3.f);
            m_progressTrack->setPosition({ 12.f, H - HEAD_H - 1.f });
            m_panel->addChild(m_progressTrack, 3);
            m_progressFill = CCLayerColor::create(ccc4(255, 120, 230, 230), 1.f, 3.f);
            m_progressFill->setPosition({ 12.f, H - HEAD_H - 1.f });
            m_panel->addChild(m_progressFill, 4);
            synca::kit::outlineLight(m_panel, W, H, 16.f, themeColor({ 255, 150, 240 }), 12.f);
            m_statePill = CCLabelBMFont::create("", fontDisplay());
            m_statePill->setScale(0.36f);
            m_statePill->setAnchorPoint({ 1.f, 0.5f });
            m_statePill->setPosition({ W - 44.f, H - HEAD_H / 2.f });
            m_panel->addChild(m_statePill, 2);

            m_menu = CCMenu::create();
            m_menu->setPosition({ 0.f, 0.f });
            m_panel->addChild(m_menu, 5);

            // close
            makeButton("X", 24.f, 20.f, { W - 22.f, H - HEAD_H / 2.f }, DANGER, [this] { closeWindow(); }, false);
            // the tabs
            for (int i = 0; i < TAB_COUNT; ++i) {
                float y = H - HEAD_H - 26.f - static_cast<float>(i) * 36.f;
                m_tabItems.push_back(makeButton(TAB_NAMES[i], SIDE_W - 18.f, 26.f, { SIDE_W / 2.f + 2.f, y }, TAB, [this, i] { selectTab(i); }, false, TAB_ICONS[i]));
            }
            selectTab(std::clamp(tab, 0, TAB_COUNT - 1));
            this->schedule(schedule_selector(BotWindow::refreshTick), 0.2f);
            // it flies out of the button that opened it (or out of the middle)
            CCPoint at = m_from;
            if (synca::theme::pressedAt(at)) m_from = at;
            bool move = synca::motion::on(synca::motion::settings.transitions);
            m_panel->flyIn(m_from, 0.f, move ? synca::motion::dur(0.5f) : 0.01f);
            return true;
        }

        void registerWithTouchDispatcher() override {
            CCTouchDispatcher::get()->addTargetedDelegate(this, -515, true);   // above the level's own touch handling, under the path editor (-540)
        }

        void onEnter() override {
            CCLayer::onEnter();
            this->setTouchEnabled(true);
            this->setMouseEnabled(true);
            geode::queueInMainThread([self = Ref(this)] {
                if (self->getParent()) geode::cocos::handleTouchPriority(self);
            });
        }

        void onExit() override {
            if (s_window == this) s_window = nullptr;
            CCLayer::onExit();
        }

        CCNode* m_holderRoot = nullptr;
        float m_scroll = 0.f, m_overflow = 0.f;

        // the mouse wheel scrolls a tab longer than the window
        SYNCA_SCROLL_RET scrollWheel(float y, float x) override { wheelBody(y, x); SYNCA_SCROLL_DONE; }
        void wheelBody(float y, float) {
            if (m_overflow <= 0.f || !m_holder) return;
            m_scroll = std::clamp(m_scroll + y * 1.5f, 0.f, m_overflow);
            m_holder->setPositionY(m_scroll);
        }

        CCLayerColor* m_progressTrack = nullptr;
        CCLayerColor* m_progressFill = nullptr;

        void selectTab(int tab) {
            m_tab = tab;
            s_lastTab = tab;
            for (int i = 0; i < static_cast<int>(m_tabItems.size()); ++i) {
                // v1.64.0: the tabs ease to their size and brightness instead of jumping
                auto* item = m_tabItems[static_cast<size_t>(i)];
                item->stopActionByTag(77);
                auto* ease = CCSpawn::create(CCEaseBackOut::create(CCScaleTo::create(synca::motion::dur(0.25f), i == tab ? 1.05f : 0.94f)),
                    CCFadeTo::create(synca::motion::dur(0.2f), i == tab ? 255 : 170), nullptr);
                ease->setTag(77);
                item->runAction(ease);
                // the page you are on: its button is lit
                if (auto* body = item->getNormalImage()) {
                    auto* lit = body->getChildByID("sora-lit");
                    if (!lit && i == tab) {
                        lit = synca::live::hexBar(SIDE_W - 18.f, 26.f, synca::live::PILL);
                        lit->setID("sora-lit");
                        lit->setPosition(body->getContentSize() / 2.f);
                        body->addChild(lit, 1);
                    }
                    if (lit) lit->setVisible(i == tab);
                }
            }
            m_rowItems.clear();
            m_refresh.clear();

            if (m_holderRoot) {
                // the old tab slides out and goes
                auto* old = m_holderRoot;
                if (m_rowMenu) m_rowMenu->setEnabled(false);
                old->runAction(CCSequence::create(CCSpawn::create(CCEaseBackIn::create(CCMoveBy::create(0.16f, { -24.f, 0.f })),
                    CCScaleTo::create(0.16f, 0.96f), nullptr), CCRemoveSelf::create(), nullptr));
                old->setZOrder(2);
            }
            // v1.70.3: the tab's rows sit in a clipped box that the mouse wheel scrolls (a long tab no longer runs out of the window)
            m_holderRoot = CCNode::create();
            m_panel->addChild(m_holderRoot, 3);
            {
                auto* stencil = CCLayerColor::create(ccc4(255, 255, 255, 255), W - SIDE_W, H - HEAD_H - 6.f);
                stencil->setPosition({ SIDE_W, 4.f });
                auto* clip = CCClippingNode::create(stencil);
                m_holderRoot->addChild(clip);
                m_view = stencil;
                m_holder = CCNode::create();
                clip->addChild(m_holder);
            }
            m_scroll = 0.f;
            m_rowMenu = CCMenu::create();
            m_rowMenu->setPosition({ 0.f, 0.f });
            m_holder->addChild(m_rowMenu, 5);
            m_y = H - HEAD_H - 20.f;
            m_cardTop = -1.f;
            m_rec = m_play = nullptr;
            switch (tab) {
                case 0: buildMacro(); break;
                case 1: buildLibrary(); break;
                case 2: buildTools(); break;
                case 3: buildGuide(); break;
                case 4: buildRender(); break;
                default: buildSettings(); break;
            }
            endCard();
            m_overflow = std::max(0.f, 4.f - m_y);
            refreshTick(0.f);
            // the new tab slides in from the right with a little overshoot
            m_holderRoot->setPosition({ 26.f, 0.f });
            m_holderRoot->setScale(0.97f);
            m_holderRoot->runAction(CCSpawn::create(CCEaseBackOut::create(CCMoveTo::create(0.3f, { 0.f, 0.f })),
                CCEaseBackOut::create(CCScaleTo::create(0.3f, 1.f)), nullptr));
            // and its rows arrive one after another from the top
            m_holder->setContentSize({ W, H - HEAD_H });
            synca::theme::cascadeIn(m_holder, H - HEAD_H, 0.24f);
            geode::queueInMainThread([self = Ref(this)] {
                if (self->getParent()) geode::cocos::handleTouchPriority(self);
            });
        }

        // never removed inside a button's own click (the button would be freed while its click still runs): on the next frame
        void closeWindow() {
            if (m_closing) return;
            m_closing = true;
            if (s_window == this) s_window = nullptr;
            this->unschedule(schedule_selector(BotWindow::refreshTick));
            this->setTouchEnabled(false);
            if (m_menu) m_menu->setEnabled(false);
            if (m_rowMenu) m_rowMenu->setEnabled(false);
            // back into the button it came from; removed on the next frame, never inside the click that closed it
            Ref<CCNode> self = this;
            synca::live::windowOut(m_panel, [self] { geode::queueInMainThread([self] { self->removeFromParentAndCleanup(true); }); });
        }

        // ---------------------------------------------------------------- pieces

        CCMenuItemSpriteExtra* makeButton(std::string const& text, float w, float h, CCPoint at, ccColor4B color, std::function<void()> action,
            bool rowItem = true, int icon = -1) {
            auto* body = CCNode::create();
            body->setContentSize({ w, h });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            bool main = color.r == PINK.r && color.g == PINK.g, danger = color.r == DANGER.r && color.g == DANGER.g;
            if (auto* panel = live::hexBar(w, h, main ? live::PILL : live::GLASS)) {
                panel->setPosition({ w / 2.f, h / 2.f });
                body->addChild(panel);
            }
            auto* label = trLabel(text, fontDisplay());
            if (danger) label->setColor({ 255, 150, 170 });
            bool tall = icon >= 0 && h > 32.f;   // (a tile: its icon above its name; a flat one: beside it)
            auto* pic = icon >= 0 ? synca::kit::icon(icon, tall ? 15.f : 12.f, { 255, 236, 252 }) : nullptr;
            float from = pic && !tall ? 27.f : 0.f;
            label->limitLabelWidth(w - (from > 0.f ? from + 8.f : std::min(14.f, h * 0.6f)), tall ? 0.34f : std::min(0.4f, h / 44.f), 0.12f);
            label->setPosition({ from > 0.f ? from : w / 2.f, tall ? h * 0.27f : h / 2.f + 0.5f });
            if (from > 0.f) label->setAnchorPoint({ 0.f, 0.5f });
            body->addChild(label, 2);
            if (pic) {
                pic->setPosition({ tall ? w / 2.f : 17.f, tall ? h * 0.64f : h / 2.f });
                body->addChild(pic, 2);
            }
            auto* item = CCMenuItemExt::createSpriteExtra(body, [action, rowItem](CCMenuItemSpriteExtra* self) {
                synca::kit::pressFx(self);
                if (rowItem) synca::theme::notePress(self);   // what it opens (the editor) can grow out of it; tabs have no morph
                action();
            });
            item->setPosition(at);
            if (rowItem) synca::motion::Hover::attach(item, 1.04f);
            if (rowItem && m_rowMenu) {
                m_rowMenu->addChild(item);
                m_rowItems.push_back(item);
            }
            else {
                m_menu->addChild(item);
            }
            return item;
        }

        static constexpr float BODY = 2.0f;   // (Sora's own font: this much bigger than the game's chat font to be as tall)
        CCLabelBMFont* text(std::string const& value, float x, float y, CCPoint anchor, ccColor3B color, float scale = 0.5f) {
            auto* label = CCLabelBMFont::create(value.c_str(), fontBody());
            label->setAnchorPoint(anchor);
            label->setScale(scale * BODY);
            label->setColor(color);
            label->setPosition({ x, y });
            m_holder->addChild(label);
            return label;
        }

        // the controls from here on lie on a card, until the next one (or the page) ends it
        void beginCard() {
            endCard();
            m_cardTop = m_y + 14.f;
        }
        void endCard() {
            if (m_cardTop < 0.f) return;
            float bottom = m_y + PITCH * 0.5f - 3.f, h = m_cardTop - bottom;
            if (auto* card = gelPanel(CARD1 - CARD0, h, ccc4(34, 13, 42, 200), 11.f, false)) {
                card->setPosition({ (CARD0 + CARD1) / 2.f, bottom + h / 2.f });
                m_holder->addChild(card, -3);
            }
            m_cardTop = -1.f;
            m_y = bottom - 20.f;
        }

        void title(std::string const& value) {
            beginCard();
            auto* label = trLabel(value, fontDisplay());
            label->setAnchorPoint({ 0.f, 0.5f });
            label->limitLabelWidth(X1 - X0, 0.44f, 0.2f);
            label->setColor(themeColor({ 255, 186, 232 }));
            label->setPosition({ X0, m_y });
            m_holder->addChild(label);
            float from = X0 + label->getScaledContentSize().width + 8.f;
            if (auto* line = CCLayerGradient::create(ccc4(255, 255, 255, 90), ccc4(255, 255, 255, 0), { 1.f, 0.f })) {
                auto c = themeColor({ 255, 140, 230 });
                line->setStartColor(c);
                line->setEndColor(c);
                line->setContentSize({ std::max(1.f, X1 - from), 0.8f });
                line->setPosition({ from, m_y - 0.4f });
                m_holder->addChild(line);
            }
            m_y -= PITCH;
        }

        void status(std::function<std::string()> get, ccColor3B color = TEXT) {
            auto* label = text("", X0, m_y, { 0.f, 0.5f }, color);
            m_refresh.push_back([label, get] {
                std::string v = get();
                if (v != label->getString()) {
                    label->setString(v.c_str());
                    label->limitLabelWidth(X1 - X0, 0.5f * BODY, 0.22f * BODY);
                }
            });
            m_y -= PITCH * 0.85f;
        }

        void note(std::string const& value) {
            auto* label = text(value, X0, m_y, { 0.f, 0.5f }, SOFT, 0.42f);
            label->limitLabelWidth(X1 - X0, 0.42f * BODY, 0.2f * BODY);
            m_y -= PITCH * 0.8f;
        }

        // a live text over up to `rows` wrapped lines (long lines stay readable instead of shrinking to nothing); smaller only if it
        // still does not fit
        void lines(std::function<std::string()> get, ccColor3B color, int rows = 2, float scale = 0.5f) {
            float width = X1 - X0;
            scale *= BODY;
            auto* one = CCLabelBMFont::create("A", fontBody());
            float lineH = (one ? one->getContentSize().height : 13.f) * scale;
            float room = std::max(lineH, 9.f * scale / BODY * 2.f) * static_cast<float>(rows);
            auto* label = CCLabelBMFont::create("", fontBody(), width / scale, kCCTextAlignmentLeft);
            label->setAnchorPoint({ 0.f, 1.f });
            label->setScale(scale);
            label->setColor(color);
            label->setPosition({ X0, m_y + lineH * 0.5f + 2.f });
            m_holder->addChild(label);
            m_refresh.push_back([label, get, width, scale, room] {
                std::string v = get();
                if (v == label->getString()) return;
                label->setScale(scale);
                label->setWidth(width / scale);
                label->setString(v.c_str());
                for (float s = scale; s > 0.3f * BODY && label->getContentSize().height * s > room + 0.5f;) {
                    s -= 0.04f;
                    label->setScale(s);
                    label->setWidth(width / s);
                    label->setString(v.c_str());
                }
            });
            m_y -= room + 5.f;
        }

        void buttons(std::vector<std::pair<std::string, std::function<void()>>> list, ccColor4B color = MID) {
            float gap = 6.f;
            float w = ((X1 - X0) - gap * static_cast<float>(list.size() - 1)) / static_cast<float>(list.size());
            for (size_t i = 0; i < list.size(); ++i) {
                float x = X0 + w / 2.f + static_cast<float>(i) * (w + gap);
                makeButton(list[i].first, w, 21.f, { x, m_y }, i ? MID : color, list[i].second);   // (only the main one is lit)
            }
            m_y -= PITCH + 2.f;
        }

        // a switch in a cell [x, x + w]
        void toggleCell(float x, float w, std::string const& label, std::function<bool()> get, std::function<void(bool)> set) {
            auto* name = trLabel(label, fontDisplay());
            name->setAnchorPoint({ 0.f, 0.5f });
            name->limitLabelWidth(w - 54.f, 0.4f, 0.16f);
            name->setColor({ 215, 234, 243 });
            name->setPosition({ x + 2.f, m_y });
            m_holder->addChild(name);
            auto* knob = synca::live::Switch::create(44.f, 21.f, get());
            auto* item = CCMenuItemExt::createSpriteExtra(knob, [this, get, set](CCMenuItemSpriteExtra*) {
                set(!get());
                refreshTick(0.f);
            });
            item->m_animationEnabled = false;
            item->setPosition({ x + w - 23.f, m_y });
            m_rowMenu->addChild(item);
            m_rowItems.push_back(item);
            m_refresh.push_back([knob, get, was = std::make_shared<int>(get() ? 1 : 0)] {
                int now = get() ? 1 : 0;
                if (*was == now) return;
                *was = now;
                knob->set(now == 1);
            });
        }
        void toggleRow(std::string const& label, std::function<bool()> get, std::function<void(bool)> set) {
            toggleCell(X0, X1 - X0, label, std::move(get), std::move(set));
            m_y -= PITCH;
        }

        // a few choices side by side, the one that counts is lit
        void choiceRow(std::string const& label, std::vector<std::string> const& names, std::function<int()> get, std::function<void(int)> set, float labelW = 90.f) {
            if (!label.empty()) {
                auto* name = trLabel(label, fontDisplay());
                name->setAnchorPoint({ 0.f, 0.5f });
                name->limitLabelWidth(labelW - 8.f, 0.4f, 0.16f);
                name->setColor({ 215, 234, 243 });
                name->setPosition({ X0 + 2.f, m_y });
                m_holder->addChild(name);
            }
            else labelW = 0.f;
            float gap = 5.f, n = static_cast<float>(names.size()), w = (X1 - X0 - labelW - gap * (n - 1.f)) / n;
            for (int i = 0; i < static_cast<int>(names.size()); ++i) {
                auto* item = makeButton(names[static_cast<size_t>(i)], w, 19.f, { X0 + labelW + w / 2.f + static_cast<float>(i) * (w + gap), m_y }, TAB, [this, set, i] {
                    set(i);
                    refreshTick(0.f);
                });
                auto* lit = live::hexBar(w, 19.f, live::PILL);
                if (!lit) continue;
                lit->setPosition({ w / 2.f, 9.5f });
                item->getNormalImage()->addChild(lit, 1);
                lit->setVisible(get() == i);
                m_refresh.push_back([lit, get, i] { lit->setVisible(get() == i); });
            }
            m_y -= PITCH;
        }

        // - value + in a cell [x, x + w]; Shift = bigger steps
        void stepperCell(float x, float w, std::string const& label, std::function<std::string()> value, std::function<void(int)> step) {
            auto* name = trLabel(label, fontDisplay());
            name->setAnchorPoint({ 0.f, 0.5f });
            name->limitLabelWidth(w - 100.f, 0.4f, 0.16f);
            name->setColor({ 215, 234, 243 });
            name->setPosition({ x + 2.f, m_y });
            m_holder->addChild(name);
            float right = x + w;
            makeButton("-", 20.f, 18.f, { right - 86.f, m_y }, MID, [this, step] {
                step(-1);
                refreshTick(0.f);
            });
            makeButton("+", 20.f, 18.f, { right - 10.f, m_y }, MID, [this, step] {
                step(1);
                refreshTick(0.f);
            });
            auto* shown = text("", right - 48.f, m_y, { 0.5f, 0.5f }, GOLD, 0.5f);
            m_refresh.push_back([shown, value] {
                std::string v = value();
                if (v != shown->getString()) {
                    shown->setString(v.c_str());
                    shown->limitLabelWidth(50.f, 0.5f * BODY, 0.25f * BODY);
                }
            });
        }

        void stepperRow(std::string const& label, std::function<std::string()> value, std::function<void(int)> step) {
            stepperCell(X0, X1 - X0, label, std::move(value), std::move(step));
            m_y -= PITCH;
        }

        // v1.63.0: - [number] + where the number is a field: click it to type a value, drag it left / right (Shift: big steps, Ctrl: fine,
        // Escape: back). `step` (optional) replaces what - / + do (the FPS list).
        void numberCell(float x, float w, std::string const& label, synca::ui::NumberSpec spec, std::function<double()> get,
            std::function<void(double)> set, std::function<void(int)> step = nullptr) {
            auto* name = trLabel(label, fontDisplay());
            name->setAnchorPoint({ 0.f, 0.5f });
            synca::fitLabel(name, w - 102.f, 18.f, 0.4f, 0.24f, false);
            name->setColor({ 215, 234, 243 });
            name->setPosition({ x + 2.f, m_y });
            m_holder->addChild(name);
            float right = x + w;
            auto doStep = [spec, get, set, step](int dir) {
                if (step) {
                    step(dir);
                    return;
                }
                double size = shiftHeld() ? spec.big : spec.step;
                set(synca::ui::clampNumber(spec, get() + static_cast<double>(dir) * size));
            };
            makeButton("-", 20.f, 18.f, { right - 86.f, m_y }, MID, [this, doStep] {
                doStep(-1);
                refreshTick(0.f);
            });
            makeButton("+", 20.f, 18.f, { right - 10.f, m_y }, MID, [this, doStep] {
                doStep(1);
                refreshTick(0.f);
            });
            auto* field = synca::ui::NumberField::create(spec, std::move(get), std::move(set), 52.f, 18.f, -520, synca::kit::numberColor());
            field->setFont(fontDisplay(), 0.42f);
            field->setClip(m_view);
            field->setPosition({ right - 48.f, m_y });
            m_holder->addChild(field, 6);
        }

        void numberRow(std::string const& label, synca::ui::NumberSpec spec, std::function<double()> get, std::function<void(double)> set,
            std::function<void(int)> step = nullptr) {
            numberCell(X0, X1 - X0, label, std::move(spec), std::move(get), std::move(set), std::move(step));
            m_y -= PITCH;
        }

        static synca::ui::NumberSpec spec(double lo, double hi, double step, double big, std::string unit = {}, int decimals = 0,
            std::function<std::string(double)> text = nullptr) {
            synca::ui::NumberSpec s;
            s.min = lo;
            s.max = hi;
            s.step = step;
            s.big = big;
            s.unit = std::move(unit);
            s.decimals = decimals;
            s.text = std::move(text);
            return s;
        }

        static CCNode* findLabel(CCMenuItemSpriteExtra* item) {
            auto* body = item ? item->getNormalImage() : nullptr;
            if (!body || !body->getChildren()) return nullptr;
            for (auto* child : CCArrayExt<CCNode*>(body->getChildren())) {
                if (typeinfo_cast<CCLabelBMFont*>(child)) return child;
            }
            return nullptr;
        }

        float half() const { return (X1 - X0 - 10.f) / 2.f; }

        // ---------------------------------------------------------------- the tabs

        // one of the two big buttons: a painted hexagon with light round it and its sign in it
        Sign* bigButton(float x, float y, bool red, std::string const& name, std::function<void()> action) {
            constexpr float S = 62.f;
            auto* body = CCNode::create();
            body->setContentSize({ S, S });
            auto* gem = red ? live::hexGem(S, { 255, 92, 124 }, { 176, 26, 78 }) : live::hexGem(S);
            if (gem) {
                gem->setPosition({ S / 2.f, S / 2.f });
                body->addChild(gem, 0);
                if (auto* flow = live::hexFlow(S / 2.f, live::FLOW_GEM, gem)) {
                    flow->setPosition({ S / 2.f, S / 2.f });
                    body->addChild(flow, 1);
                }
            }
            auto* sign = Sign::create();
            sign->setPosition({ S / 2.f, S / 2.f });
            body->addChild(sign, 2);
            auto* item = CCMenuItemExt::createSpriteExtra(body, [this, action](CCMenuItemSpriteExtra*) {
                action();
                refreshTick(0.f);
            });
            synca::motion::Hover::attach(item, 1.06f);
            item->setPosition({ x, y });
            m_rowMenu->addChild(item);
            m_rowItems.push_back(item);
            auto* label = trLabel(name, fontDisplay());
            label->limitLabelWidth(S + 6.f, 0.4f, 0.2f);
            label->setPosition({ x, y - S / 2.f - 7.f });
            m_holder->addChild(label);
            return sign;
        }

        void buildMacro() {
            // what is loaded, and the two buttons that matter
            m_cardTop = m_y + 14.f;
            float top = m_y;
            m_rec = bigButton(X0 + 33.f, top - 25.f, true, "RECORD", [] { mc::toggleRecord(); });
            m_play = bigButton(X0 + 107.f, top - 25.f, false, "PLAY", [] { mc::togglePlay(); });
            float x = X0 + 152.f, w = X1 - x;
            auto line = [&](float y, char const* font, float scale, ccColor3B color, std::function<std::string()> get) {
                auto* label = CCLabelBMFont::create("", font);
                label->setAnchorPoint({ 0.f, 0.5f });
                label->setColor(color);
                label->setPosition({ x, y });
                m_holder->addChild(label);
                m_refresh.push_back([label, get, scale, w] {
                    auto v = get();
                    if (v == label->getString()) return;
                    label->setString(v.c_str());
                    label->limitLabelWidth(w, scale, 0.2f);
                });
            };
            line(top - 1.f, fontDisplay(), 0.62f, { 255, 250, 255 }, [] {
                auto const& m = mc::macro();
                return m.events.empty() && m.name.empty() ? std::string("No macro yet") : m.name;
            });
            line(top - 20.f, fontBody(), 0.5f * BODY, GOLD, [] { return mc::stateLine(); });
            line(top - 34.f, fontBody(), 0.5f * BODY, TEXT, [] {
                auto const& m = mc::macro();
                if (m.events.empty()) return std::string("RECORD plays the level with you. The PATH EDITOR makes one without playing.");
                double perSecond = std::max(1, m.tps) * std::max(1, mc::stepUnit(m));
                return fmt::format("{} clicks in {}  |  at most {} a second", mc::count(m.events).presses, clock(mc::lastFrame(m) / perSecond), mc::rates(m.events, static_cast<int>(perSecond)).peakClicks);
            });
            line(top - 48.f, fontBody(), 0.44f * BODY, SOFT, [] { return mc::messageLine(); });
            if (auto* tape = Tape::create(X1 - X0, 20.f)) {
                tape->setPosition({ X0, top - 93.f });
                m_holder->addChild(tape, 1);
            }
            m_y = top - 107.f;

            // what to do with it
            beginCard();
            struct Tile {
                char const* name;
                int icon;
                std::function<void()> action;
            };
            std::vector<Tile> tiles { { "PATH EDITOR", uiart::IC_EDITOR, [this] {
                                           closeWindow();
                                           mc::openEditor();
                                       } },
                { "GHOST TEST", uiart::IC_SPARK, [] { mc::ghostTest(); } }, { "SAVE", uiart::IC_PRESETS, [] { mc::save(); } }, { "LOAD NEXT", uiart::IC_CHEVRON, [] { mc::loadNext(); } },
                { "FOLDER", uiart::IC_CONFIG, [] { mc::openFolder(); } }, { "CLEAR", uiart::IC_CLOSE, [] { mc::clear(); } } };
            float gap = 5.f, tw = (X1 - X0 - gap * 5.f) / 6.f;
            for (size_t i = 0; i < tiles.size(); ++i) {
                makeButton(tiles[i].name, tw, 36.f, { X0 + tw / 2.f + static_cast<float>(i) * (tw + gap), m_y - 8.f }, i == 0 ? PINK : MID, tiles[i].action, true, tiles[i].icon);
            }
            m_y -= 40.f;
            status([] {
                auto v = mc::ghostLine();
                return v.empty() ? std::string("GHOST TEST plays the macro through the level in a moment and says if it lives.") : v;
            }, SOFT);

            beginCard();
            choiceRow("What is kept", { "THE GAME'S INPUTS", "YOUR FINGERS", "BOTH" }, [] { return std::clamp(savedInt("mc-source", 0), 0, 2); }, [](int v) { setInt("mc-source", v); });
        }
        // v1.70.7 LIBRARY: every saved macro in one list (this level's first, newest first): LOAD, PLAY, DELETE (press twice)
        void buildLibrary() {
            title("LIBRARY");
            status([] { return mc::macroLine(); });
            status([] { return mc::messageLine(); }, SOFT);
            buttons({ { "SAVE CURRENT", [this] {
                         mc::save();
                         selectTab(1);
                     } },
                { "FOLDER", [] { mc::openFolder(); } } }, PINK);
            static std::filesystem::path s_armed;
            auto files = mc::library();
            if (files.empty()) note("No saved macros yet: record one, then SAVE CURRENT.");
            float delW = 70.f, playW = 56.f, gap = 6.f;
            float nameW = (X1 - X0) - delW - playW - gap * 2.f;
            for (auto const& path : files) {
                std::string name = path.stem().string();
                if (path.parent_path().filename() == "autosave") name = "(autosave) " + name;
                if (name.size() > 46) name = name.substr(0, 44) + "..";
                makeButton(name.c_str(), nameW, 21.f, { X0 + nameW / 2.f, m_y }, MID, [this, path] {
                    mc::loadPath(path);
                    selectTab(1);
                });
                makeButton("PLAY", playW, 21.f, { X0 + nameW + gap + playW / 2.f, m_y }, PINK, [path] {
                    if (mc::loadPath(path)) mc::togglePlay();
                });
                bool armed = s_armed == path;
                makeButton(armed ? "SURE?" : "DELETE", delW, 21.f, { X1 - delW / 2.f, m_y }, DANGER, [this, path] {
                    if (s_armed != path) {
                        s_armed = path;
                        selectTab(1);
                        return;
                    }
                    s_armed.clear();
                    mc::deletePath(path);
                    selectTab(1);
                });
                m_y -= PITCH;
            }
            note("Click a name to load it. DELETE asks once more (SURE?). The mouse wheel scrolls a long list.");
        }

        void buildTools() {
            title("SPEEDHACK");
            numberRow("Game speed", spec(0.1, 4.0, 0.05, 0.25, "x", 2), [] { return static_cast<double>(mc::tools::speed()); },
                [](double v) { mc::tools::setSpeed(static_cast<float>(v)); });
            {
                static constexpr double PICKS[] = { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };
                choiceRow("", { "0.25x", "0.5x", "0.75x", "1x", "1.5x", "2x" }, [] {
                    for (int i = 0; i < 6; ++i) if (std::abs(PICKS[i] - mc::tools::speed()) < 0.005) return i;
                    return -1;
                }, [](int i) { mc::tools::setSpeed(static_cast<float>(PICKS[i])); });
            }
            toggleRow("Music follows", [] { return mc::tools::musicFollows(); }, [](bool on) { mc::tools::setMusicFollows(on); });
            title("PHYSICS");
            numberRow("TPS", spec(240, 1000, 10, 60), [] { return static_cast<double>(buf.tps); }, [](double v) {
                Mod::get()->setSettingValue<int64_t>("tps", static_cast<int64_t>(std::lround(v)));
                readSettings();
                refreshWatermark();
            });
            title("FRAME STEPPER");
            toggleCell(X0, half(), "Frame stepper (C)", [] { return macro::stepper; }, [](bool) {
                if (auto* layer = GameManager::get()->m_playLayer) stepper::toggle(layer);
            });
            toggleCell(X0 + half() + 10.f, half(), "Key line", [] { return savedBool("stepper-hud", true); }, [](bool on) {
                Mod::get()->setSavedValue("stepper-hud", on);
                if (auto* layer = GameManager::get()->m_playLayer) macro::refreshStepperHud(layer);
            });
            m_y -= PITCH;
            buttons({ { "STEP (V)", [] {
                         if (macro::stepper) macro::stepRequests = std::min(macro::stepRequests + 1, 20);
                     } },
                { "STEP x5", [] {
                     if (macro::stepper) macro::stepRequests = std::min(macro::stepRequests + 5, 20);
                 } },
                { "STEP BACK (B)", [] {
                     if (auto* layer = GameManager::get()->m_playLayer) stepper::stepBack(layer, 1);
                 } } });
            status([] {
                if (!GameManager::get()->m_playLayer) return std::string("Open a level to use the frame stepper.");
                return macro::stepper ? fmt::format("Stepping: {} kept states to go back to.", stepper::historyCheckpoints())
                                      : std::string("Off: the level runs normally.");
            }, SOFT);
        }

        void buildGuide() {
            title("CLICK GUIDE");
            toggleRow("Click guide", [] { return savedBool("guide-on", false); }, [](bool on) {
                Mod::get()->setSavedValue("guide-on", on);
                reloadAll();
            });
            toggleCell(X0, half(), "Approach circles", [] { return savedBool("guide-circles", true); }, [](bool on) {
                Mod::get()->setSavedValue("guide-circles", on);
                reloadAll();
            });
            toggleCell(X0 + half() + 10.f, half(), "Vertical line", [] { return savedBool("guide-line", true); }, [](bool on) {
                Mod::get()->setSavedValue("guide-line", on);
                reloadAll();
            });
            m_y -= PITCH;
            toggleCell(X0, half(), "Rhythm lane", [] { return savedBool("guide-lane", true); }, [](bool on) {
                Mod::get()->setSavedValue("guide-lane", on);
                reloadAll();
            });
            toggleCell(X0 + half() + 10.f, half(), "Let go", [] { return savedBool("guide-letgo", false); }, [](bool on) {
                Mod::get()->setSavedValue("guide-letgo", on);
                reloadAll();
            });
            m_y -= PITCH;
            numberRow("Snap: an early press waits (ticks)", spec(0, 12, 1, 3, {}, 0, [](double v) { return v <= 0.0 ? std::string("off") : fmt::format("{:.0f}", v); }),
                [] { return static_cast<double>(std::clamp(savedInt("guide-snap", 0), 0, 12)); }, [](double v) {
                    setInt("guide-snap", static_cast<int>(std::lround(v)));
                    reloadAll();
                });
            note("The loaded macro's clicks while you play it yourself. Notes are sized by each click's window (editor: WINDOWS).");
            note("A red ! = a window of 2 ticks or less. Snap only moves an EARLY press onto the macro's step.");
        }

        void buildRender() {
            beginCard();
            lines([] { return render::status(); }, GOLD);
            // the tab's pages
            {
                static char const* const PAGES[] = { "START", "VIDEO", "SOUND & FILE", "STATS" };
                float gap = 5.f;
                float w = ((X1 - X0) - gap * 3.f) / 4.f;
                for (int i = 0; i < 4; ++i) {
                    float x = X0 + w / 2.f + static_cast<float>(i) * (w + gap);
                    makeButton(PAGES[i], w, 18.f, { x, m_y }, i == s_renderPage ? PINK : TAB, [this, i] {
                        if (s_renderPage == i) return;
                        s_renderPage = i;
                        selectTab(4);
                    });
                }
                m_y -= PITCH + 2.f;
            }
            beginCard();
            switch (s_renderPage) {
                case 1: renderVideo(); break;
                case 2: renderSound(); break;
                case 3: renderStats(); break;
                default: renderStart(); break;
            }
        }

        void renderStart() {
            lines([] { return render::support(); }, SOFT);
            lines([] { return render::testLine(); }, SOFT);
            // the presets: the chosen one in gold, the ones this PC cannot encode greyed (the line above says why once chosen)
            struct Preset {
                char const* name;
                int size, fps;   // fps 0 = keep the FPS
            };
            static Preset const PRESETS[8] = { { "1080p60", 1, 60 }, { "1080p120", 1, 120 }, { "1440p60", 2, 60 }, { "1440p120", 2, 120 },
                { "4K60", 3, 60 }, { "4K120", 3, 120 }, { "8K60", 4, 60 }, { "WINDOW", 0, 0 } };
            float gap = 6.f;
            float w = ((X1 - X0) - gap * 3.f) / 4.f;
            for (int row = 0; row < 2; ++row) {
                for (int c = 0; c < 4; ++c) {
                    Preset p = PRESETS[row * 4 + c];
                    float x = X0 + w / 2.f + static_cast<float>(c) * (w + gap);
                    auto* item = makeButton(p.name, w, 19.f, { x, m_y }, MID, [this, p] {
                        render::applyPreset(p.size, p.fps > 0 ? p.fps : render::settings.fps);
                        refreshTick(0.f);
                    });
                    auto* label = typeinfo_cast<CCLabelBMFont*>(findLabel(item));
                    m_refresh.push_back([label, p] {
                        if (!label) return;
                        bool chosen = render::settings.preset == p.size && (p.fps == 0 || render::settings.fps == p.fps);
                        bool works = render::presetWorks(p.size, p.fps > 0 ? p.fps : render::settings.fps);
                        label->setColor(chosen ? GOLD : works ? TEXT : ccColor3B { 120, 100, 125 });
                    });
                }
                m_y -= PITCH + 2.f;
            }
            toggleCell(X0, half(), "Play the macro", [] { return savedBool("render-play-macro", true); }, [](bool on) {
                Mod::get()->setSavedValue("render-play-macro", on);
                reloadAll();
            });
            toggleCell(X0 + half() + 10.f, half(), "Fast (not real time)", [] { return savedBool("render-fast", true); }, [](bool on) {
                Mod::get()->setSavedValue("render-fast", on);
                reloadAll();
            });
            m_y -= PITCH;
            buttons({ { "RENDER FROM 0% / STOP", [] { render::startNow(); } }, { "CANCEL", [] { render::cancel(); } }, { "TEST", [] { render::probe(); } } },
                PINK);
        }

        void renderVideo() {
            lines([] { return render::support(); }, SOFT);
            stepperCell(X0, half(), "Size", [] {
                static constexpr char const* NAMES[5] = { "window", "1080p", "1440p", "4K", "8K" };
                return std::string(NAMES[std::clamp(savedInt("render-preset", 1), 0, 4)]);
            }, [](int dir) {
                setInt("render-preset", std::clamp(savedInt("render-preset", 1) + dir, 0, 4));
                reloadAll();
            });
            numberCell(X0 + half() + 10.f, half(), "FPS", spec(24, 240, 1, 10), [] { return static_cast<double>(std::clamp(savedInt("render-fps", 60), 24, 240)); },
                [](double v) {
                    setInt("render-fps", static_cast<int>(std::lround(v)));
                    reloadAll();
                },
                [](int dir) {   // - / + step through the usual FPS values
                    setInt("render-fps", stepFps(std::clamp(savedInt("render-fps", 60), 24, 240), dir));
                    reloadAll();
                });
            m_y -= PITCH;
            numberCell(X0, half(), "Bitrate", spec(1, 400, 5, 50, "Mb"), [] { return static_cast<double>(std::clamp(savedInt("render-bitrate", 40), 1, 400)); },
                [](double v) {
                    setInt("render-bitrate", static_cast<int>(std::lround(v)));
                    reloadAll();
                });
            numberCell(X0 + half() + 10.f, half(), "Quality",
                spec(0, 100, 5, 20, {}, 0, [](double v) { return v <= 0.0 ? std::string("bitrate") : fmt::format("{:.0f}", v); }),
                [] { return static_cast<double>(std::clamp(savedInt("render-quality", 0), 0, 100)); }, [](double v) {
                    setInt("render-quality", static_cast<int>(std::lround(v)));
                    reloadAll();
                });
            m_y -= PITCH;
            stepperCell(X0, half(), "Codec", [] {
                int v = std::clamp(savedInt("render-codec", 0), 0, 2);
                return std::string(v == 0 ? "auto" : v == 1 ? "H.264" : "HEVC");
            }, [](int dir) {
                setInt("render-codec", std::clamp(savedInt("render-codec", 0) + dir, 0, 2));
                reloadAll();
            });
            toggleCell(X0 + half() + 10.f, half(), "GPU encoder", [] { return savedBool("render-hw", true); }, [](bool on) {
                Mod::get()->setSavedValue("render-hw", on);
                reloadAll();
            });
            m_y -= PITCH;
            numberCell(X0, half(), "After end", spec(0, 30, 1, 5, "s"), [] { return static_cast<double>(std::clamp(savedInt("render-after-end", 3), 0, 30)); },
                [](double v) {
                    setInt("render-after-end", static_cast<int>(std::lround(v)));
                    reloadAll();
                });
            toggleCell(X0 + half() + 10.f, half(), "Leave when done", [] { return savedBool("render-leave", false); }, [](bool on) {
                Mod::get()->setSavedValue("render-leave", on);
                reloadAll();
            });
            m_y -= PITCH;
            note("Quality: bitrate = the bitrate decides; 1-100 = the encoder's quality mode (TEST says if it takes it).");
            note("Codec auto: H.264, or HEVC past H.264's limits (4K above 64 FPS, 8K). Sizes above the game window are scaled up.");
            buttons({ { "TEST THESE SETTINGS", [] { render::probe(); } } }, PINK);
        }

        void renderSound() {
            stepperRow("Sound", [] {
                int v = std::clamp(savedInt("render-audio-mode", savedBool("render-audio", true) ? 1 : 0), 0, 2);
                return std::string(v == 0 ? "none" : v == 1 ? "song" : "live");
            }, [](int dir) {
                int now = std::clamp(savedInt("render-audio-mode", savedBool("render-audio", true) ? 1 : 0), 0, 2);
                setInt("render-audio-mode", std::clamp(now + dir, 0, 2));
                reloadAll();
            });
            note("SONG: the level's own song file, exactly in time with every frame, at any render speed.");
            note("It has no sound effects and no song changes by triggers. LIVE has them, but only stays in time");
            note("at real-time speed (Fast is off then). NONE: a silent video.");
            m_y -= 4.f;
            lines([] {
                auto path = render::folder().u8string();
                return "Renders go to: " + std::string(path.begin(), path.end());
            }, SOFT);
            buttons({ { "OPEN FOLDER", [] { render::openFolder(); } }, { "CHANGE FOLDER", [] { render::pickFolder(); } },
                { "DEFAULT FOLDER", [] { render::resetFolder(); } } });
        }

        void renderStats() {
            lines([] { return render::statsLine(); }, TEXT, 3);
            lines([] { return render::loadLine(); }, SOFT, 3);
            note("capture = GPU to memory, wait = the game waiting for the encoder (it never drops a frame),");
            note("convert = to the encoder's format, encode = Windows' encoder. p50/p95/p99 of the last 600 frames.");
            buttons({ { "RENDER FROM 0% / STOP", [] { render::startNow(); } }, { "CANCEL", [] { render::cancel(); } } }, PINK);
        }

        void buildSettings() {
            title("BOT MODE");
            toggleRow("Input buffer off for the bot", [] { return savedBool("mc-buffer-off", true); }, [](bool on) {
                Mod::get()->setSavedValue("mc-buffer-off", on);
                reloadAll();
            });
            toggleRow("Click Between Frames off for the bot", [] { return savedBool("mc-disable-cbf", true); }, [](bool on) {
                Mod::get()->setSavedValue("mc-disable-cbf", on);
                reloadAll();
            });
            toggleRow("Position fix (replay follows the recorded path)", [] { return savedBool("mc-fix-position", true); }, [](bool on) {
                Mod::get()->setSavedValue("mc-fix-position", on);
            });
            status([] { return mc::environmentLine(); }, SOFT);
            title("SHOWN");
            toggleCell(X0, half(), "Pause buttons", [] { return mc::window::pauseButtonsShown(); }, [](bool on) { mc::window::setPauseButtonsShown(on); });
            toggleCell(X0 + half() + 10.f, half(), "REC / PLAY tag", [] { return savedBool("mc-show-tag", false); }, [](bool on) {
                Mod::get()->setSavedValue("mc-show-tag", on);
            });
            m_y -= PITCH;
            title("AUTOFIX (PATH EDITOR)");
            numberCell(X0, half(), "Range", spec(1, 2000, 10, 100), [] { return static_cast<double>(std::clamp(savedInt("mc-fix-range", 300), 1, 2000)); },
                [](double v) { setInt("mc-fix-range", static_cast<int>(std::lround(v))); });
            stepperCell(X0 + half() + 10.f, half(), "Direction", [] {
                int v = std::clamp(savedInt("mc-fix-dir", 0), 0, 2);
                return std::string(v == 0 ? "both" : v == 1 ? "earlier" : "later");
            }, [](int dir) { setInt("mc-fix-dir", std::clamp(savedInt("mc-fix-dir", 0) + dir, 0, 2)); });
            m_y -= PITCH;
            numberRow("Numbers: mouse pixels per step when dragged", spec(2, 40, 1, 4, "px"),
                [] { return static_cast<double>(std::clamp(savedInt("num-drag-px", 6), 2, 40)); }, [](double v) { setInt("num-drag-px", static_cast<int>(std::lround(v))); });
            // v1.65.0 CRASH GUARD: the stepper's history by memory, the warning level, the reports
            title("CRASH GUARD");
            toggleRow("Frame stepper history (lets you step back)", [] { return savedBool("stepper-history", true); }, [](bool on) {
                Mod::get()->setSavedValue("stepper-history", on);
            });
            numberRow("History memory budget", spec(32, 4096, 32, 256, "MB"), [] { return static_cast<double>(synca::cg::historyBudgetMB()); },
                [](double v) { setInt("stepper-history-mb", static_cast<int>(std::lround(v))); });
            numberRow("Memory warning (0 = 70% of the PC's)", spec(0, 32768, 256, 1024, "MB"), [] { return static_cast<double>(std::max(0, savedInt("cg-warn-mb", 0))); },
                [](double v) { setInt("cg-warn-mb", static_cast<int>(std::lround(v))); });
            status([] {
                return fmt::format("Memory {} MB | history {} states, {} MB{}", synca::cg::privateMB(), synca::stepper::historyCheckpoints(),
                    synca::stepper::historyBytes() / (1024 * 1024), synca::cg::memoryHigh() ? " | HIGH: history cut" : "");
            }, SOFT);
            makeButton("OPEN CRASH REPORTS", 170.f, 24.f, { X0 + 85.f, m_y }, ccc4(86, 32, 80, 255), [] { synca::compat::openFolder(synca::cg::reportsFolder()); });
            m_y -= PITCH;
            note("Keys: F3 this window, C / V / B frame stepper. Keys for record, play and the editor: the mod menu > Keybinds > More keys.");
        }

        // ---------------------------------------------------------------- live

        void refreshTick(float) {
            for (auto const& f : m_refresh) f();
            if (m_progressFill && m_progressTrack) {
                bool playing = mc::state() == mc::State::Playing;
                m_progressTrack->setVisible(playing);
                m_progressFill->setVisible(playing);
                float w = (W - 24.f) * mc::playFraction();
                m_progressFill->setContentSize({ std::max(1.f, w), 3.f });
            }
            if (m_statePill) {
                auto s = mc::state();
                char const* name = s == mc::State::Recording ? "REC" : s == mc::State::Playing ? "PLAY" : (s == mc::State::Idle ? "IDLE" : "ARMED");
                std::string text = name;
                if (render::active()) text += "  RENDER";
                if (mc::tools::speed() != 1.f) text += fmt::format("  {:.2f}x", mc::tools::speed());
                if (m_rec) m_rec->set(s == mc::State::Recording || s == mc::State::ArmedRecord ? Sign::SQUARE : Sign::DOT);
                if (m_play) m_play->set(s == mc::State::Playing || s == mc::State::ArmedPlay ? Sign::SQUARE : Sign::TRIANGLE);
                m_statePill->setString(text.c_str());
                m_statePill->setColor(s == mc::State::Recording ? ccColor3B { 255, 90, 120 } : s == mc::State::Playing ? ccColor3B { 110, 255, 150 } : GOLD);
            }
        }

        // ---------------------------------------------------------------- touches: only on the window; the title bar drags it

        bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
            auto at = touch->getLocation();
            auto box = m_panel->boundingBox();
            if (!box.containsPoint(at)) return false;   // the game (or what is under it) takes it
            m_dragging = at.y > box.getMaxY() - HEAD_H;
            m_dragFrom = at;
            return true;
        }

        void ccTouchMoved(CCTouch* touch, CCEvent*) override {
            if (!m_dragging) return;
            auto at = touch->getLocation();
            auto win = CCDirector::get()->getWinSize();
            CCPoint p = m_panel->getPosition() + (at - m_dragFrom);
            p.x = std::clamp(p.x, W / 2.f - W + 60.f, win.width - W / 2.f + W - 60.f);
            p.y = std::clamp(p.y, H / 2.f - H + 40.f, win.height - H / 2.f + 20.f);
            m_panel->setPosition(p);
            m_dragFrom = at;
        }

        void ccTouchEnded(CCTouch*, CCEvent*) override {
            m_dragging = false;
        }

        void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
            ccTouchEnded(touch, event);
        }

    private:
        synca::live::Tilt* m_panel = nullptr;
        CCMenu* m_menu = nullptr;
        CCNode* m_view = nullptr;      // the box the rows are seen in
        Sign* m_rec = nullptr;
        Sign* m_play = nullptr;
        float m_cardTop = -1.f;
        CCNode* m_holder = nullptr;    // the open tab's rows (slides in and out)
        CCMenu* m_rowMenu = nullptr;   // the open tab's controls
        CCPoint m_center, m_from;
        bool m_closing = false;
        CCLabelBMFont* m_statePill = nullptr;
        std::vector<CCMenuItemSpriteExtra*> m_rowItems;
        std::vector<CCMenuItemSpriteExtra*> m_tabItems;
        std::vector<std::function<void()>> m_refresh;
        int m_tab = 0;
        float m_y = 0.f;
        bool m_dragging = false;
        CCPoint m_dragFrom;
    };
}

namespace synca::mc::window {
    bool isOpen() {
        return s_window != nullptr;
    }

    void close() {
        if (s_window) s_window->closeWindow();
    }

    namespace {
        void openAt(int tab, CCPoint from, bool hasFrom, int retries) {
            if (s_window) {
                if (tab >= 0) s_window->selectTab(tab);
                return;
            }
            auto* scene = CCDirector::get()->getRunningScene();
            if (!scene) return;
            if (typeinfo_cast<CCTransitionScene*>(scene)) {
                if (retries < 60) geode::queueInMainThread([tab, from, hasFrom, retries] { openAt(tab, from, hasFrom, retries + 1); });
                return;
            }
            if (editorOpen()) return;   // the path editor is on top: it has its own controls
            auto* w = BotWindow::create(tab >= 0 ? tab : s_lastTab, from, hasFrom);
            if (!w) return;
            w->setID("synca-bot-window");
            scene->addChild(w, 10550);
            s_window = w;
        }
    }

    void open(int tab) {
        openAt(tab, CCPoint(), false, 0);
    }

    void open(int tab, CCPoint const& from) {
        openAt(tab, from, true, 0);
    }

    bool pauseButtonsShown() {
        return Mod::get()->getSavedValue<bool>("pause-buttons", true);
    }

    void setPauseButtonsShown(bool shown) {
        Mod::get()->setSavedValue("pause-buttons", shown);
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene) return;
        if (auto* pause = scene->getChildByType<PauseLayer>(0)) {
            if (auto* menu = pause->getChildByID("synca-macro-pause")) menu->setVisible(shown);
        }
    }

    void toggle() {
        if (s_window) close();
        else open(-1);
    }
}
