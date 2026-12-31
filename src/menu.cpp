#include "practice_fix.hpp"
#include "macro_guide.hpp"
#include "click_stats.hpp"
#include "macro_window.hpp"
#include "ui_motion.hpp"
#include "ui_number.hpp"
#include "ui_scroll.hpp"
#include "render.hpp"
#include "macro_session.hpp"
#include <Geode/ui/GeodeUI.hpp>
#include "features.hpp"
#include "clicksync.hpp"
#include "clip_recorder.hpp"
#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#endif
#include "synca.hpp"
#include "spam.hpp"
#include "straight.hpp"
#include "theme_view.hpp"
#include "ui_kit.hpp"
#include "brand.hpp"
#include "ui_art.hpp"
#include <set>
#include "help_text.hpp"
#include "site_fx.hpp"
#include "sora_scene.hpp"
#include "energy.hpp"
#include "theme_ring.hpp"
#include "sora_guide.hpp"
#include "terminal.hpp"
#include "death_log.hpp"

#if __has_include(<Geode/ui/Scrollbar.hpp>)
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/utils/file.hpp>
#define SYNCA_HAS_SCROLLBAR 1
#else
#define SYNCA_HAS_SCROLLBAR 0
#endif

namespace synca {

constexpr char const* JUMP_LABELS[] = {
    "Cube delay",
    "Ship delay",
    "Ball delay",
    "UFO delay",
    "Wave delay",
    "Robot delay",
    "Spider delay",
    "Swing delay",
    "Safe / balanced / aggressive presets",
    "Yellow orb ticks",
    "Pink orb ticks",
    "Blue orb ticks",
    "Red orb ticks",
    "Black orb ticks",
    "Green orb ticks",
    "Spider orb ticks",
    "Dash orb ticks",
    "Link orb values",
    "Wave release window",
    "Robot release window",
    "Dash release window",
    "Keybind: buffer on / off",
    "Keybind: panic",
    "Keybind: change stage",
    "Keybind: open menu",
    "Keybind: console",
    "Keybind: copy log",
    "Keybind: forget level",
    "Keybind: wave direct input",
    "Spam assist: safe, aggressive, full",
    "Spam assist: starts at (clicks a second)",
    "Spam assist: orb spam",
    "Gap centering (straight fly, tight gaps)",
    "Progress stage bands",
    "Auto switch by level percent",
    "Colour theme",
    "HUD position / layout",
    "Presets (save / load)",
    "Click bias early late",
    "Orb margin",
    "Orb confidence dot",
    "Swing look-ahead",
    "Adaptive buffer",
    "Performance guard",
    "Panels: normal, liquid glass, frosted",
    "Layouts: classic, tower, orbit, cockpit",
    "Theme music",
    "Theme sounds"
};
constexpr int JUMP_TABS[] = { 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 5, 5, 5, 5, 5, 5, 5, 5, 9, 9, 9, 10, 21, 21, 8, 8, 8, 8, 8, 8, 8, 8, 8, 19, 19, 19, 19 };
static_assert(std::size(JUMP_TABS) == std::size(JUMP_LABELS));
constexpr int JUMP_COUNT = static_cast<int>(sizeof(JUMP_TABS) / sizeof(JUMP_TABS[0]));

// v1.66.1: a menu inside a scrolling list takes a click only where the list shows it (an item scrolled out of view, under the logo or the
// title, took clicks before: clicking the logo opened a tab)
struct ClipMenu : public CCMenu {
    CCNode* m_clip = nullptr;
    static ClipMenu* make(CCNode* clip) {
        auto* m = new ClipMenu();
        if (!m->init()) {
            delete m;
            return nullptr;
        }
        m->autorelease();
        m->m_clip = clip;
        return m;
    }
    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        if (m_clip && m_clip->getParent()) {
            auto rect = synca::theme::screenRect(m_clip);
            if (!rect.containsPoint(touch->getLocation())) return false;
        }
        return CCMenu::ccTouchBegan(touch, event);
    }
};
#include "energy_view.inc"
#include "shell_parts.inc"
#include "calib_field.inc"
#include "click_view.inc"
#include "term_view.inc"
#include "clip_view.inc"
#include "straight_view.inc"
// THE TUTORIAL (the owner's drawing): live::Guide draws it (sora_guide.cpp); this layer keeps the steps and holds every press back while it
// shows. A step says which element it is about (its real bounds are asked for every frame, so the hexagon follows it) and which tab to open.
bool inkTheme() {
    auto c = themeColor({ 235, 245, 250 });
    return 0.30f * c.r + 0.59f * c.g + 0.11f * c.b < 128.f;
}

class SyncaTutorial : public CCLayer {
public:
    struct Step {
        std::function<void()> prepare;            // e.g. open the tab first
        std::function<bool(CCRect&)> target;      // the element's world rect; false = no target (the text itself is framed)
        std::string title, text;
    };

private:
    std::vector<Step> m_steps;
    int m_index = 0;
    live::Guide* m_guide = nullptr;
    std::function<void(bool)> m_done;

public:
    std::function<bool()> m_alive;   // false = the menu it explains is gone: the tutorial closes (and shows again next time)
    static SyncaTutorial* create(std::vector<Step> steps, std::function<void(bool)> done) {
        auto* t = new SyncaTutorial();
        if (!t->init()) {
            delete t;
            return nullptr;
        }
        t->autorelease();
        t->m_steps = std::move(steps);
        t->m_done = std::move(done);
        t->setID("synca-tutorial");
        t->setTouchEnabled(true);
        t->setKeypadEnabled(true);
        t->scheduleUpdate();
        return t;
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, -100000, true);   // above everything of the menu (its menus sit far below -600)
    }
    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!m_guide || m_guide->leaving()) return false;   // closing: clicks go through at once
        m_guide->press(touch->getLocation());
        return true;   // the rest is blocked while the tutorial shows
    }
    void keyBackClicked() override { finish(false); }

    void onEnter() override {
        CCLayer::onEnter();
        if (m_guide) return;
        m_guide = live::Guide::create([this](int what) {
            if (what == live::Guide::BACK) show(m_index - 1);
            else if (what == live::Guide::SKIP) finish(false);
            else if (m_index + 1 >= static_cast<int>(m_steps.size())) finish(true);
            else show(m_index + 1);
        });
        if (!m_guide) return;
        this->addChild(m_guide);
        show(0);
    }

    void show(int index) {
        if (!m_guide || m_steps.empty()) return;
        m_index = std::clamp(index, 0, static_cast<int>(m_steps.size()) - 1);
        auto& s = m_steps[static_cast<size_t>(m_index)];
        if (s.prepare) s.prepare();
        m_guide->page(s.title, s.text, m_index, static_cast<int>(m_steps.size()));
        point();
    }

    void point() {
        auto& s = m_steps[static_cast<size_t>(m_index)];
        CCRect r;
        bool has = s.target && s.target(r);
        m_guide->aim(has, r);
    }

    void update(float) override {
        if (!m_guide || m_guide->leaving()) return;
        if (m_alive && !m_alive()) {
            this->unscheduleUpdate();
            this->removeFromParentAndCleanup(true);
            return;
        }
        point();
    }

    void finish(bool completed) {
        if (m_guide && m_guide->leaving()) return;
        Mod::get()->setSavedValue("tutorial-done", true);
        if (m_done) m_done(completed);
        this->setKeypadEnabled(false);
        Ref<SyncaTutorial> self = this;
        auto go = [self] { geode::queueInMainThread([self] { self->removeFromParentAndCleanup(true); }); };
        if (m_guide) m_guide->leave(go);
        else go();
    }
};
class BufferMenu : public CCLayer {
    inline static BufferMenu* s_instance = nullptr;
    inline static bool s_quietOpen = false;   // v1.63.0: the next open is a theme change's rebuild (no animation, no intro)
    struct Option {
        char const* key;
        char const* label;
        int tab;
    };
    static constexpr Option OPTIONS[] = {
        { "low-latency", "Low latency", 0 },
        { "robust-saves", "Robust saves", 0 },
        { "practice-fix", "Practice fix", 0 },
        { "pattern-lock", "Pattern lock", 0 },
        { "wave-fast-help", "Help fast wave clicks", 0 },
        { "ship-buffer", "Ship buffering", 0 },
        { "cbf-sync", "CBF sync", 0 },
        { "show-pause-button", "Pause menu button", 0 },
        { "smart-prediction", "Orb / portal prediction", 0 },
        { "orb-align", "Orb alignment", 1 },
        { "orb-timing", "Orb timing", 1 },
        { "orb-safety", "Orb target lock", 1 },
        { "orb-safety-touching", "Never move an orb click", 1 },
        { "level-memory", "Level memory", 1 },
        { "more-time-death-spots", "More time at deaths", 1 },
        { "ufo-smart", "Smart UFO", 1 },
        { "ball-smart", "Smart ball", 1 },
        { "swing-smart", "Smart swing", 1 },
        { "avoid-moving-objects", "Avoid moving hazards", 1 },
        { "predict-moving-objects", "Predict moving hazards", 1 },
        { "learn-moving-objects", "Learn moving hazards", 1 },
        { "training-mode", "Training hints", 1 },
        { "wave-safety-margin", "Wave safety margin", 1 },
        { "robot-smart", "Smart robot jumps", 1 },
        { "spider-smart", "Smart spider flips", 1 },
        { "cube-spam", "Cube spam method", 1 },
        { "auto-release-normal-runs", "Assists in normal runs", 1 },
        { "death-heatmap", "Death heatmap", 2 },
        { "save-ding", "Ding on save", 2 },
        { "hide-watermark", "Hide watermark", 2 },
        { "performance-mode", "Performance mode", 2 },
        { "explain-inputs", "Explain inputs (debug)", 2 },
    };

    struct Theme {
        ccColor3B main, soft, accent, bg;
    };

public:
    static Theme currentTheme() {
        return { themeColor({ 176, 78, 244 }), themeColor({ 244, 224, 255 }), themeColor({ 255, 157, 220 }), themeColor({ 14, 6, 21 }) };
    }

private:
    Theme m_t = currentTheme();

    CCNode* m_mainLayer = nullptr;
    // v1.72.2 the tutorial's targets
    CCNode* m_tutConfigs = nullptr;
    CCNode* m_tutMacro = nullptr;
    CCNode* m_tutStagePrev = nullptr;
    CCNode* m_tutStageNext = nullptr;
    // v1.82.2: the eye hides the whole UI (the background stays)
    CCMenu* m_eyeMenu = nullptr;
    CCSprite* m_eyeIcon = nullptr;
    bool m_uiHidden = false;
    std::vector<std::pair<Ref<CCNode>, GLubyte>> m_uiFades;
    std::vector<Ref<CCNode>> m_uiHiddenNodes;
    CCMenu* m_buttonMenu = nullptr;
    CCMenu* m_configButtonMenu = nullptr;
    CCLabelBMFont* m_stage = nullptr;
    CCLabelBMFont* m_status = nullptr;
    CCLabelBMFont* m_cfgStage = nullptr;
    CCLabelBMFont* m_cfgTiming = nullptr;
    CCLabelBMFont* m_cfgTps = nullptr;
    CCLabelBMFont* m_cfgTelemetry = nullptr;
    CCLabelBMFont* m_cfgPractice = nullptr;
    CCLabelBMFont* m_tpsLabel = nullptr;
    CCNode* m_tpsCard = nullptr;

    static constexpr int TPS_MIN = 240;
    static constexpr int TPS_MAX = 1000;
    std::vector<CCLabelBMFont*> m_labels;
    std::vector<CCMenuItemSpriteExtra*> m_toggles;
    std::vector<int> m_rowOptionIndices;
    std::vector<CCNode*> m_tabs;   // by page number: its place on the strip at the top (the tutorial points there)
    ScrollLayer* m_scroll = nullptr;
    ScrollLayer* m_customScroll = nullptr;
    geode::TextInput* m_allSearchInput = nullptr;
    std::string m_allSearchQuery;
    CCNode* m_customPage = nullptr;
    CCMenu* m_customMenu = nullptr;
    std::vector<geode::SliderNode*> m_customSliders;
    std::vector<geode::TextInput*> m_customInputs;
    std::vector<CCMenuItemSpriteExtra*> m_specialToggles;
    // the stage bands (bands_ui.inc)
    view::BandLine* m_bandLine = nullptr;
    std::array<std::array<CCNode*, STAGE_COUNT>, PROGRESS_BANDS + 1> m_bandLit {};
    std::array<int, PROGRESS_BANDS + 1> m_bandShown {};
    std::array<live::Tilt*, PROGRESS_BANDS> m_bandCards {};
    bool m_bandGoing = false;
    int m_bandNew = -1;             // the band just added: its card swings in
    std::string m_statKey;          // the level the click graph shows ("" = the open one, or the last one played)
    std::vector<CCLabelBMFont*> m_bandLabels;
    std::vector<geode::TextInput*> m_bandInputs;
    bool m_syncingInputs = false;
    std::string m_keyWarning;
    std::vector<CCLabelBMFont*> m_studioLabels;
    std::vector<std::pair<CCLabelBMFont*, int>> m_timingLines;   // the timing engine: what each switch is doing now
    std::vector<std::pair<CCLabelBMFont*, int>> m_statusLines;   // the Macro tab's live lines (kept current by onFastRefresh)
    std::vector<CCLabelBMFont*> m_specialValues;
    std::vector<int> m_specialValueTags;
    CCLabelBMFont* m_configTitle = nullptr;
    CCLabelBMFont* m_helpBody = nullptr;
    CCLabelBMFont* m_helpTitle = nullptr;
    ScrollLayer* m_helpScroll = nullptr;
    CCLayerColor* m_helpOverlay = nullptr;
    live::Tilt* m_helpPanel = nullptr;
    CCMenu* m_helpMenu = nullptr;
    CCLabelBMFont* m_captureHint = nullptr;
    std::vector<CCLabelBMFont*> m_keyLabels;
    CCMenuItemSpriteExtra* m_tpsMinus = nullptr;
    CCMenuItemSpriteExtra* m_tpsPlus = nullptr;
    geode::SliderNode* m_tpsSlider = nullptr;
    geode::TextInput* m_tpsInput = nullptr;
    float m_scaleX = 1.f;
    float m_scaleY = 1.f;
    CCPoint m_openPosition = CCPointZero;
    CCDrawNode* m_graphNode = nullptr;
    CCLabelBMFont* m_graphInfo = nullptr;
    CCLabelBMFont* m_graphForecast = nullptr;
    HexField* m_calib = nullptr;     // the calibration's playfield while its page is open
    double m_calibMs = 0.0;
    bool m_calibDone = false;
    bool m_closing = false;
    bool m_helpOpen = false;
    // FULL effects on a PC: a soft glow that follows the mouse and a trail of sparkles (a small pool that is reused)
    CCSprite* m_cursorGlow = nullptr;
    std::vector<CCSprite*> m_trail;
    size_t m_trailNext = 0;
    CCPoint m_lastMouse = CCPointZero;
    float m_trailClock = 0.f;
    bool m_mouseSeen = false;
    bool m_syncingSlider = false;
    int m_tab = 0;
    int m_prevTab = -1;
    CCNode* m_themeBackdrop = nullptr;   // v1.64.0 (a child of m_mainLayer)
    int m_captureKeyIndex = -1;

    static void disableMenuItemAnimation(CCMenuItemSpriteExtra* item) {
        if (!item) return;
        item->m_animationEnabled = false;
        item->m_scaleMultiplier = 1.f;
        item->setScale(1.f);
    }

    CCPoint layoutPoint(float x, float yFromTop) const {
        return { x, MENU_HEIGHT - yFromTop };
    }

    CCNode* roundedPanel(float width, float height, ccColor4B color, float radius = -1.f) {
        return gelPanel(width, height, color, radius);
    }

    CCMenuItemSpriteExtra* toggleItem(int tag, SEL_MenuHandler handler, bool value,
        float width = 68.f, float height = 34.f) {
        auto* item = CCMenuItemSpriteExtra::create(live::Switch::create(width, height, value), nullptr, this, handler);
        disableMenuItemAnimation(item);
        item->setUserFlag("synca-fx", true);
        item->setUserFlag("synca-switch", true);
        item->setUserFlag("synca-known", true);
        item->setUserFlag("synca-on", value);
        item->setTag(tag);
        item->setContentSize({ width, height });
        return item;
    }
    CCMenuItemSpriteExtra* actionItem(char const* text, SEL_MenuHandler handler, int tag,
        float width, float height, ccColor4B fill = ccc4(70, 31, 61, 255)) {
        auto makeSprite = [&](ccColor4B color) -> CCNode* {
            auto* body = roundedPanel(width, height, color);
            if (!body) return nullptr;
            auto* label = synca::trLabel(text, synca::fontDisplay());
            synca::fitLabel(label, width - 12.f, height - 5.f, 0.58f, 0.40f);   // v1.63.0: two lines before it gets too small (no text out of its button)
            label->setColor({ 255, 249, 255 });
            label->setPosition({ width / 2.f, height / 2.f });
            body->addChild(label);
            return body;
        };
        auto* item = CCMenuItemSpriteExtra::create(makeSprite(fill),
            makeSprite(ccc4(std::min<int>(fill.r + 48, 255), std::min<int>(fill.g + 34, 255),
                std::min<int>(fill.b + 48, 255), 255)), this, handler);
        disableMenuItemAnimation(item);
        item->setUserFlag("synca-fx", true);
        item->setTag(tag);
        item->setContentSize({ width, height });
        return item;
    }

    geode::SliderNode* styledSlider(float width, float min, float max, float value,
        geode::SliderNode::SliderCallback callback = {}) {
        auto* groove = geode::NineSlice::create("synca-slider-groove.png"_spr, {}, { 2.f, 10.f, 2.f, 10.f });
        auto* slider = geode::SliderNode::createCustom(CCSprite::create("synca-slider-thumb.png"_spr), CCSprite::create("synca-slider-thumb-selected.png"_spr), groove,
            "synca-slider-fill.png"_spr, std::move(callback), { 0.f, 4.f });
        slider->setMin(min);
        slider->setMax(max);
        slider->setSnapStep(1.f);
        slider->setContentSize({ width, 24.f });
        // Geode's slider keeps the value and the drag; its own pictures are not seen, SliderLight draws it (v1.0.29: the light of the big hexagon)
        slider->getThumb()->setScaleX(0.95f);
        slider->getThumb()->setScaleY(2.1f);
        slider->getBar()->setVisible(false);
        slider->getGroove()->setOpacity(0);
        slider->getThumb()->setZOrder(20);
        slider->getThumb()->setCascadeOpacityEnabled(true);
        slider->getThumb()->setOpacity(0);
        if (auto* kids = slider->getThumb()->getChildren()) {
            for (auto* k : CCArrayExt<CCNode*>(kids)) {
                if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(k)) rgba->setOpacity(0);
            }
        }
        if (auto* light = SliderLight::create(width)) {
            light->follow(slider);
            slider->addChild(light, 2);
        }
        slider->setClickCallback([](geode::SliderNode* s, float) { Holding::take(s); });
        slider->setReleaseCallback([](geode::SliderNode* s, float) { Holding::drop(s); });
        slider->setTouchPriority(kCCMenuHandlerPriority - 1);
        slider->setValue(std::clamp(value, min, max));
        return slider;
    }

    geode::TextInput* numberInput(float width, char const* placeholder, size_t maxChars = 3) {
        auto* input = geode::TextInput::create(width, placeholder, synca::fontDisplay());
        input->setCommonFilter(geode::CommonFilter::Uint);
        input->setMaxCharCount(maxChars);
        synca::compat::inputAlign(input, true);
        input->setScale(0.96f);

        input->getBGSprite()->setVisible(false);
        auto inputSize = input->getContentSize();
        if (auto* plate = gelPanel(inputSize.width, std::max(25.f, inputSize.height - 4.f), ccc4(24, 14, 36, 255), 8.f, false)) {
            plate->setPosition({ inputSize.width / 2.f, inputSize.height / 2.f });
            input->addChild(plate, -1);
        }
        synca::compat::inputColors(input, synca::kit::numberColor(), { 100, 130, 150 });
        return input;
    }

    // One slider that is either a plain slider (one handle: the window) or an interval slider (two handles: FROM and TO).
    // Same look as styledSlider. Handles are only grabbed on the handle itself, so the page can still be scrolled by dragging
    // anywhere else. Values are whole numbers; the callback is only called for the user's own drags, never for setValues().
    struct RangeSlider : CCNodeRGBA, CCTouchDelegate {
        using Callback = std::function<void(int value, bool isLow)>;

        float m_width = 120.f;
        int m_min = 0;
        int m_max = 120;
        int m_lowMin = 1;
        int m_snap = 1;
        int m_low = 1;
        int m_high = 1;
        bool m_range = false;
        bool m_enabled = true;
        int m_drag = -1;
        float m_dragOffset = 0.f;
        // the scroll view this slider lives in: a handle that is scrolled out of view must not take touches
        CCNode* m_clip = nullptr;
        Callback m_callback;
        SliderLight* m_light = nullptr;

        static RangeSlider* create(float width, int minValue, int maxValue, Callback callback) {
            auto* ret = new RangeSlider();
            if (ret->setup(width, minValue, maxValue, std::move(callback))) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        bool setup(float width, int minValue, int maxValue, Callback callback) {
            if (!CCNodeRGBA::init()) return false;
            m_width = width;
            m_min = minValue;
            m_max = std::max(minValue + 1, maxValue);
            m_callback = std::move(callback);
            setAnchorPoint({ 0.5f, 0.5f });
            setContentSize({ width, 24.f });

            m_light = SliderLight::create(width);
            if (!m_light) return false;
            m_light->setPosition({ 0.f, 12.f });
            addChild(m_light, 1);
            redraw();
            return true;
        }

        float xOf(int value) const {
            return m_width * static_cast<float>(value - m_min) / static_cast<float>(m_max - m_min);
        }

        int valueAt(float x) const {
            float t = std::clamp(x / m_width, 0.f, 1.f);
            int value = m_min + static_cast<int>(std::lround(t * static_cast<float>(m_max - m_min)));
            if (m_snap > 1) value = m_min + ((value - m_min + m_snap / 2) / m_snap) * m_snap;
            return std::clamp(value, m_min, m_max);
        }

        void setSnap(int step) { m_snap = std::max(1, step); }

        // a longer or shorter track (the layout differs with one or two handles)
        void setTrackWidth(float width) {
            if (std::abs(width - m_width) < 0.5f) return;
            m_width = width;
            setContentSize({ width, 24.f });
            m_light->setLength(width);
            redraw();
        }
        void setLowMin(int value) { m_lowMin = value; }
        void setEnabled(bool enabled) { m_enabled = enabled; if (!enabled) endDrag(); }

        // range = two handles (FROM and TO); otherwise only the TO handle is shown and it is the plain value
        void setValues(int low, int high, bool range) {
            m_range = range;
            m_high = std::clamp(high, m_min, m_max);
            m_low = std::clamp(low, std::min(m_lowMin, m_high), m_high);
            redraw();
        }

        void endDrag() {
            m_drag = -1;
            Holding::drop(this);
            redraw();
        }

        void redraw() { m_light->aim(xOf(m_low), xOf(m_high), m_range, m_drag); }

        bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
            if (!m_enabled || !geode::cocos::nodeIsVisible(this)) return false;
            if (m_clip) {
                auto inside = m_clip->convertToNodeSpace(touch->getLocation());
                auto size = m_clip->getContentSize();
                if (inside.x < 0.f || inside.y < 0.f || inside.x > size.width || inside.y > size.height) return false;
            }
            auto point = convertToNodeSpace(touch->getLocation());
            if (point.y < -8.f || point.y > 32.f) return false;
            float lowX = m_range ? xOf(m_low) : -1000.f;
            float highX = xOf(m_high);
            int pick = 1;
            if (m_range) {
                float dLow = std::abs(point.x - lowX);
                float dHigh = std::abs(point.x - highX);
                pick = dLow < dHigh ? 0 : (dLow > dHigh ? 1 : (point.x < highX ? 0 : 1));
            }
            float handleX = pick == 0 ? lowX : highX;
            if (std::abs(point.x - handleX) > 15.f) {
                // v1.81.1: the slider has no knob to aim at: a press anywhere on the bar moves the nearest end there and drags it
                if (point.x < -10.f || point.x > m_width + 10.f) return false;
                m_drag = pick;
                m_dragOffset = 0.f;
                Holding::take(this);
                ccTouchMoved(touch, nullptr);
                redraw();
                return true;
            }
            m_drag = pick;
            m_dragOffset = point.x - handleX;
            Holding::take(this);
            redraw();
            return true;
        }

        void ccTouchMoved(CCTouch* touch, CCEvent*) override {
            if (m_drag < 0) return;
            int value = valueAt(convertToNodeSpace(touch->getLocation()).x - m_dragOffset);
            if (m_drag == 0) value = std::clamp(value, std::min(m_lowMin, m_high), m_high);
            else value = std::clamp(value, m_range ? m_low : m_min, m_max);
            bool isLow = m_drag == 0;
            if ((isLow ? m_low : m_high) == value) return;
            (isLow ? m_low : m_high) = value;
            redraw();
            if (m_callback) m_callback(value, isLow);
        }

        void ccTouchEnded(CCTouch*, CCEvent*) override { endDrag(); }

        void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
            ccTouchEnded(touch, event);
        }

        void onEnter() override {
            CCNodeRGBA::onEnter();
            CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority - 1, true);
        }

        void onExit() override {
            Holding::drop(this);
            CCNodeRGBA::onExit();
            CCTouchDispatcher::get()->removeDelegate(this);
        }
    };

    // the parts of one window row (gamemode, orb or release) on the Gamemodes / Orbs pages
    struct WindowRowUi {
        int group = 0;
        int index = 0;
        RangeSlider* slider = nullptr;
        geode::TextInput* lowBox = nullptr;
        geode::TextInput* highBox = nullptr;
        CCLabelBMFont* readout = nullptr;
        // the slider's track is longer with one handle than with two (the FROM box takes the left end)
        float singleW = 185.f;
        float rangeW = 130.f;
        CCPoint singlePos;
        CCPoint rangePos;
    };
    std::vector<WindowRowUi> m_windowRows;

    void colorLabels() {
        for (size_t i = 0; i < m_labels.size() && i < m_rowOptionIndices.size(); ++i) {
            if (!m_labels[i]) continue;
            int option = m_rowOptionIndices[i];
            if (option < 0 || option >= static_cast<int>(std::size(OPTIONS))) continue;
            m_labels[i]->setColor(optionValue(OPTIONS[option]) ? m_t.soft : ccColor3B { 151, 174, 188 });
        }
    }

    void themeLabels(CCNode* node) {
        if (!node || studio.themeIndex == 0) return;
        if (auto* label = typeinfo_cast<CCLabelBMFont*>(node)) {
            if (!label->getUserData()) {
                label->setColor(themeColor(label->getColor()));
                label->setUserData(reinterpret_cast<void*>(1));
            }
        }
        if (auto* kids = node->getChildren()) {
            for (auto* child : CCArrayExt<CCNode*>(kids)) themeLabels(child);
        }
    }

    static bool isCustomTab(int tab) {
        return tab >= 3 && tab < TAB_COUNT;
    }

    static int tabAtPosition(int position) {
        // v1.54.0: the alpha's tabs, in the photos' order. The big Tuning page is split into Buffer Tuning, Engine, This Level and Interface
        // (studioPartsFor); every setting lives on one tab only. Releases stays out of the list (after SHOWN_TABS): its windows are on Orbs.
        // v1.61.0: the Macro tab (15) is out of the list: the bot has its own window (F3, MACRO in the topbar and the pause menu)
        // v1.0.15: PATH (7) is gone, its number stays empty
        // v1.66.0: the new sidebar's order (HOME first; MACRO and MACRO EDITOR are actions between Keybinds and Themes)
        static constexpr int ORDER[TAB_COUNT] = { 22, 0, 1, 2, 3, 4, 5, 19, 8, 9, 10, 23, 6, 20, 21, 16, 17, 18, 11, 12, 14, 13, 15, 7 };
        return ORDER[std::clamp(position, 0, TAB_COUNT - 1)];
    }

    static int positionOfTab(int tab) {
        for (int position = 0; position < SHOWN_TABS; ++position) {
            if (tabAtPosition(position) == tab) return position;
        }
        return 0;
    }

    static float pageHeightFor(int tab) {
        switch (tab) {
            case 3: return MODE_PAGE_HEIGHT;
            case 4: return ORB_PAGE_HEIGHT;
            case 5: return KEY_PAGE_HEIGHT;
            case 6: return GRAPH_PAGE_HEIGHT;
            case 8: return 160.f + studioPartsHeight(studioPartsFor(8)) + 120.f;
            case 10: return GAP_PAGE_HEIGHT;
            case 11: return FUN_PAGE_HEIGHT;
            case 12: return DISPLAY_PAGE_HEIGHT;
            case 13: return LANG_PAGE_HEIGHT;
            case 16: case 17: case 19: return genericPageHeight(tab) + studioPartsHeight(studioPartsFor(tab)) + 60.f;
            case 21: return 1000.f;
            case 14: case 15: case 18: case 20: case 22: case 23: return genericPageHeight(tab);
            default: return MENU_HEIGHT;
        }
    }

    static bool optionValue(Option const& o) {
        return Mod::get()->getSettingValue<bool>(o.key);
    }

    static constexpr int KEYBIND_COUNT = 17;
    static constexpr char const* KEYBIND_KEYS[KEYBIND_COUNT] = { "bind-toggle", "bind-panic", "bind-stage", "bind-menu",
        "bind-console", "bind-export", "bind-forget", "bind-wave-direct",
        "bind-macro-stepper", "bind-macro-step", "bind-macro-step5", "bind-macro-step-back", "bind-macro-record", "bind-macro-play",
        "bind-macro-window", "bind-macro-editor", "bind-clip-record" };

    void buildModePage();
    void buildOrbPage();
    void buildReleaseView();
    void buildKeybindPage();
    bool m_moreKeys = false;             // the keys that have none until you set one
    void onMoreKeys(CCObject*) {
        m_moreKeys = !m_moreKeys;
        rebuildPageLater();
    }
    void buildLanguagePage();
    void buildGenericPage(int tab);
    void refreshStatusLines();
    void refreshTiming();
    void buildLagCard();
    void buildStraightCard();
    Ref<straightview::Flight> m_flight;   // the preview of the Straight fly page (only while it is open)
    // CLICK SYNC (clip_ui.inc)
    CCLabelBMFont* m_clipKey = nullptr;
    CCLabelBMFont* m_clipHint = nullptr;
    int m_clipSeen = 0;   // 1 = a video is being made (the page is drawn again when it is there)
    std::vector<std::filesystem::path> m_clipFiles;
    void buildClipCards();
    void refreshClip();
    void onClipRecord(CCObject*);
    void onClipFolder(CCObject*);
    void onClipPlay(CCObject* sender);
    void onClipTest(CCObject*);
    void onClipMic(CCObject* sender);
    static float genericPageHeight(int tab);
    void keepScrollRebuild();
    void onGenericToggle(CCObject* sender);
    void onGenericStep(CCObject* sender);
    void onGenericAction(CCObject* sender);
    void onPickLanguage(CCObject* sender);
    void buildStraightPage();
    void refreshSpecialPage();
    void onModeStep(CCObject* sender);
    void onModeSlider(int mode, float value);
    void onModePower(CCObject* sender);
    void onModeP2(CCObject* sender);
    void onRandomToggle(CCObject* sender);
    void onWindowEdit(int group, int index, float value, bool isLow);
    void onWindowText(int group, int index, bool isLow, std::string const& text);
    void addWindowRow(int group, int index, float y, float pageHeight, CCNode* icon, char const* name, float nameX, float nameWidth, float nameScale);
    void syncWindowControls(bool controlsEnabled);
    void onStraightToggle(CCObject* sender);
    void onStraightBest(CCObject*);
    void onTimingToggle(CCObject* sender);
    void rebuildPageLater();
    void onStageBands(CCObject* sender);
    void onModePreset(CCObject* sender);
    void onModeUseCustom(CCObject* sender);
    void onOrbStep(CCObject* sender);
    void onOrbSlider(int orb, float value);
    void onReleaseSlider(int row, float value);
    void onOrbLink(CCObject* sender);
    void onOrbLinkAll(CCObject* sender);
    void onTpsStep(CCObject* sender);
    void onTpsSlider(float value);
    void onBandStep(CCObject* sender);
    void onModeLink(CCObject* sender);
    void onRescan(CCObject* sender);
    void onAssistPreset(CCObject* sender);
    void onBandInput(int band, int field, std::string const& text);
    void onBuiltinPreset(CCObject* sender);
    void buildStudioPage();
    void onUpdate(CCObject* sender) {
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        auto* scene = CCDirector::get()->getRunningScene();
        int before = scene ? static_cast<int>(scene->getChildrenCount()) : 0;
        geode::openInfoPopup(Mod::get());
        // the popup Geode opens: the button grows into it
        if (scene && static_cast<int>(scene->getChildrenCount()) > before) {
            if (auto* alert = typeinfo_cast<FLAlertLayer*>(scene->getChildren()->lastObject()); alert && alert->m_mainLayer) {
                synca::theme::morphInto({ alert->m_mainLayer }, synca::theme::screenRect(alert->m_mainLayer, 1.f));
            }
        }
    }
    void buildCalibration();
    void onCalibStop(CCObject* sender);
    // the studio page's sections (studio_ui.inc) and which tab shows which
    enum StudioPart {
        SP_PRESETS = 1, SP_AUTO = 2, SP_THEME = 4, SP_HUD = 8, SP_SETUP_A = 16, SP_SETUP_B = 32, SP_CLICK = 64, SP_KINDS = 128,
        SP_SPEED = 512, SP_ROUTE = 1024, SP_ADAPT = 2048, SP_P2 = 4096, SP_STAGES = 8192, SP_WHEEL = 16384, SP_SCAN = 32768, SP_NOWHERE = 1 << 20
    };
    static int studioPartsFor(int tab) {
        switch (tab) {
            case 8: return SP_CLICK | SP_ADAPT | SP_AUTO | SP_STAGES;     // BUFFER TUNING
            case 16: return SP_KINDS | SP_SPEED | SP_ROUTE | SP_P2;               // ENGINE
            case 17: return SP_SCAN;                                                  // THIS LEVEL
            case 19: return SP_THEME | SP_HUD | SP_SETUP_A | SP_WHEEL;     // THEMES & INTERFACE (themeParts: which view has which)
            default: return 0;
        }
    }
    // the room each section takes (a little more than it needs; the page is trimmed to what is really there)
    static float studioPartsHeight(int parts) {
        struct H { int part; float h; };
        static constexpr H SIZES[] = { { SP_PRESETS, 110.f }, { SP_AUTO, 290.f }, { SP_THEME, 760.f }, { SP_HUD, 420.f }, { SP_SETUP_A, 150.f },
            { SP_SETUP_B, 80.f }, { SP_CLICK, 280.f }, { SP_KINDS, 210.f }, { SP_SPEED, 420.f }, { SP_ROUTE, 40.f },
            { SP_ADAPT, 210.f }, { SP_P2, 90.f }, { SP_STAGES, 130.f }, { SP_WHEEL, 40.f }, { SP_SCAN, 600.f } };
        float h = 0.f;
        for (auto const& s : SIZES) if (parts & s.part) h += s.h;
        return h;
    }
    float m_studioStartY = 160.f;
    int m_studioParts = ~0;
    float m_genericEndY = 150.f;
    void onTheme(CCObject* sender);
    void onThemes(CCObject* sender);
    void onMotionQuality(CCObject* sender);
    void onFontsFolder(CCObject* sender);
    void onFontsReload(CCObject* sender);
public:
    static void applyTheme(int next, CCPoint from);
    void onFxLevel(CCObject* sender);
    void onHudStep(CCObject* sender);
    void onHudReset(CCObject* sender);
    void onPresetSave(CCObject* sender);
    void onPresetLoad(CCObject* sender);
    void onSetupCopy(CCObject* sender);
    void onSetupCheck(CCObject* sender);
    void onClickList(CCObject* sender);
    void onLanguage(CCObject* sender);
    inline static bool s_reopenAfterClose = false;
    void onSetupPaste(CCObject* sender);
    void onSetupUndo(CCObject* sender);
    void onTuneStep(CCObject* sender);
    void onStudioSlider(int which, float value);
    void onStudioToggle(CCObject* sender);
    void bandStages(CCMenu* menu, float x0, float y, float pitch, int band);
    void buildBandPage();
    void refreshBands();
    void chooseBand(int band, bool show);
    void onBandPick(CCObject* sender);
    void onBandButton(CCObject* sender);
    void buildClickPage();
    void buildTerminalPage();
    void termHint();
    void onTermButton(CCObject* sender);
    term::LogView* m_log = nullptr;
    void onStatLevel(CCObject* sender);
    void onStatPick(CCObject* sender);
    void onStatReset(CCObject* sender);
    void onSfSlider(int which, float value);
    void onGuardSlider(int which, float value);
    void buildFunPage();
    void buildDisplayPage();
    void onDisplaySlider(int which, float value);
    void onDisplayReset(CCObject*);
    void buildGraphPage();
    void drawRhythmGraph();
    void onCalibStart(CCObject* sender);
    void onCalibApply(CCObject* sender);
    void onCaptureKey(CCObject* sender);
    void acceptCapturedKey(enumKeyCodes key);

    bool m_searchMode = false;
    CCLabelBMFont* m_searchHint = nullptr;
    CCMenuItemLabel* m_searchHintItem = nullptr;
    std::string m_searchSuggestion;

    bool standardNow() const { return m_searchMode || m_tab <= 2; }
    bool customNow() const { return !m_searchMode && isCustomTab(m_tab); }

    static std::string lowerCase(std::string value) {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    // SEARCH EVERYTHING (v1.64.1): every label of every page (the setting rows, the section titles, the buttons' rows), found by building
    // each page once, out of sight, the first time you search (kept while the game runs; built again after a language change)
    struct SearchHit {
        std::string text;
        std::string lower;
        int tab = 0;
        float y = 0.f;   // where it is on its page (page points from the bottom)
        int view = 0;    // which view of the page it is on (the row at its top)
    };
    inline static std::vector<SearchHit> s_index;
    inline static std::string s_indexKey;
    bool m_indexing = false;
    std::string m_jumpText;
    float m_jumpY = -1.f;

    void harvestLabels(CCNode* node, int tab, std::set<std::string>& seen) {
        if (!node || !node->isVisible()) return;
        if (auto* label = typeinfo_cast<CCLabelBMFont*>(node)) {
            std::string text = label->getString();
            int letters = 0;
            for (unsigned char c : text) if (std::isalpha(c) || c >= 0x80) ++letters;
            static const std::set<std::string> SKIP = { "on", "off", "use", "reset", "open", "copy", "paste", "go", "x", "+", "-", "in use" };
            std::string lower = lowerCase(text);
            if (letters >= 3 && text.size() <= 90 && !SKIP.count(lower) && seen.insert(lower).second) {
                CCPoint at = m_customPage->convertToNodeSpace(label->getParent()->convertToWorldSpace(label->getPosition()));
                s_index.push_back({ text, lower, tab, at.y, m_view });
            }
            return;
        }
        if (auto* kids = node->getChildren()) {
            for (auto* child : CCArrayExt<CCNode*>(kids)) harvestLabels(child, tab, seen);
        }
    }

    void ensureSearchIndex() {
        std::string key = synca::trText("SEARCH RESULTS");   // changes with the language
        if (!s_index.empty() && s_indexKey == key) return;
        s_index.clear();
        s_indexKey = key;
        int keepTab = m_tab;
        m_searchMode = false;   // (selectTab would clear the search box otherwise)
        m_indexing = true;
        for (int position = 0; position < SHOWN_TABS; ++position) {
            int tab = tabAtPosition(position);
            if (!isCustomTab(tab)) continue;
            m_prevTab = -1;
            selectTab(tab);
            std::set<std::string> seen;
            harvestLabels(m_customPage, tab, seen);
            for (int view = tab == 17 ? 3 : 1; view < viewsOf(tab); ++view) {   // (the terminal's filters are one page)
                m_view = view;
                buildCustomPage(false);
                harvestLabels(m_customPage, tab, seen);
            }
            m_view = 0;
        }
        m_prevTab = -1;
        selectTab(keepTab);
        m_indexing = false;
        m_prevTab = keepTab;
    }

    // a search result's GO: the page opens, scrolls to the setting and lights it up
    void onSearchGo(CCObject* sender) {
        int i = sender->getTag();
        if (i < 0 || i >= static_cast<int>(s_index.size())) return;
        auto hit = s_index[static_cast<size_t>(i)];
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        if (m_allSearchInput) m_allSearchInput->setString("", false);
        m_allSearchQuery.clear();
        m_searchMode = false;
        updateSearchHint();
        m_viewNext = hit.view;
        selectTab(hit.tab);
        if (!m_customScroll || !m_customPage) return;
        auto* content = m_customScroll->m_contentLayer;
        float viewH = m_customScroll->getContentSize().height, contentH = content->getContentSize().height;
        CCPoint inContent = content->convertToNodeSpace(m_customPage->convertToWorldSpace({ 0.f, hit.y }));
        float y = std::clamp(viewH * 0.62f - inContent.y, std::min(0.f, viewH - contentH), 0.f);
        content->setPositionY(y);
        // the setting lights up: a card flies from GO onto its row, its label pulses
        std::function<CCLabelBMFont*(CCNode*)> find = [&](CCNode* node) -> CCLabelBMFont* {
            if (auto* label = typeinfo_cast<CCLabelBMFont*>(node)) {
                if (label->getString() == hit.text) return label;
                return nullptr;
            }
            if (auto* kids = node->getChildren()) {
                for (auto* child : CCArrayExt<CCNode*>(kids)) if (auto* found = find(child)) return found;
            }
            return nullptr;
        };
        if (auto* label = find(m_customPage)) {
            auto rect = synca::theme::screenRect(label);
            CCRect row(rect.origin.x - 8.f, rect.origin.y - 6.f, std::max(rect.size.width + 16.f, 120.f), rect.size.height + 12.f);
            synca::theme::morphFlash(row, 0.5f);
            float s = label->getScale();
            label->runAction(CCSequence::create(CCDelayTime::create(synca::motion::dur(0.25f)), CCEaseSineOut::create(CCScaleTo::create(0.14f, s * 1.18f)),
                CCEaseBackOut::create(CCScaleTo::create(0.3f, s)), CCEaseSineOut::create(CCScaleTo::create(0.14f, s * 1.12f)),
                CCEaseBackOut::create(CCScaleTo::create(0.3f, s)), nullptr));
            ccColor3B keep = label->getColor();
            label->runAction(CCSequence::create(CCDelayTime::create(synca::motion::dur(0.25f)), CCTintTo::create(0.2f, 255, 230, 120),
                CCDelayTime::create(0.9f), CCTintTo::create(0.5f, keep.r, keep.g, keep.b), nullptr));
        }
    }

    std::string predictSearch(std::string const& typed) {
        std::string q = lowerCase(typed);
        if (q.empty()) return {};
        std::string contains;
        auto consider = [&](char const* name, bool& exact) -> bool {
            std::string n = lowerCase(name);
            if (n.size() > q.size() && n.rfind(q, 0) == 0) { exact = true; return true; }
            if (contains.empty() && n != q && n.find(q) != std::string::npos) contains = name;
            return false;
        };
        for (auto const& option : OPTIONS) {
            bool exact = false;
            if (consider(option.label, exact)) return option.label;
        }
        for (int i = 0; i < JUMP_COUNT; ++i) {
            bool exact = false;
            if (consider(JUMP_LABELS[i], exact)) return JUMP_LABELS[i];
        }
        for (auto const& hit : s_index) {
            bool exact = false;
            if (consider(hit.text.c_str(), exact)) return hit.text;
        }
        return contains;
    }

    void updateSearchHint() {
        m_searchSuggestion = predictSearch(m_allSearchQuery);
        if (!m_searchHintItem) return;
        bool show = !m_searchSuggestion.empty();
        m_searchHintItem->setVisible(show);
        m_searchHintItem->setEnabled(show);
        if (show) {
            m_searchHint->setString(fmt::format("> {}", m_searchSuggestion).c_str());
            m_searchHintItem->setContentSize(m_searchHint->getContentSize());
        }
    }

    live::Tilt* m_infoPanel[2] = { nullptr, nullptr };
    CCMenu* m_infoMenu[2] = { nullptr, nullptr };
    CCMenu* m_socialMenu = nullptr;
    float m_infoHeight[2] = { 128.f, 470.f };
    int m_infoOpen = -1;
    // ---- the topbar and the website's effects: secret button, FULL / CALM star, music and sound buttons, flowing lines, click bursts ----
    CCMenu* m_topbarMenu = nullptr;
    CCDrawNode* m_musicIcon = nullptr;
    CCDrawNode* m_soundIcon = nullptr;
    CCSprite* m_musicArt = nullptr;   // v1.80.0 the painted icons (fxart-icon-*.png)
    CCSprite* m_soundArt = nullptr;
    bool m_mouseWasDown = false;
    bool m_uiMouseDown = false;
    ScrollLayer* m_changeScroll = nullptr;
    static constexpr float INFO_X = 590.f;   // the middle of the menu
    static constexpr float INFO_W = 640.f;

    // v1.66.0: SOCIAL and CHANGELOG open from the bottom bar: they rest just above it and hide below the screen
    float infoRestY(int i) const { return 84.f + m_infoHeight[i] / 2.f; }

    void showInfo(int i, float delay) {
        auto* panel = m_infoPanel[i];
        if (!panel) return;
        live::windowIn(panel, delay);   // out of its button, turning and fading in
        if (i == 1 && m_changeScroll) {
            m_changeScroll->setTouchEnabled(true);
            m_changeScroll->scrollToTop();
        }
    }

    void hideInfo(int i) {
        auto* panel = m_infoPanel[i];
        if (!panel) return;
        live::windowOut(panel, nullptr);
        if (i == 1 && m_changeScroll) m_changeScroll->setTouchEnabled(false);
    }

    void onInfoClose(CCObject*) {
        if (m_infoOpen < 0) return;
        hideInfo(m_infoOpen);
        m_infoOpen = -1;
    }

    void onInfoToggle(CCObject* sender) {
        int i = sender->getTag();
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        if (i < 0 || i > 1) return;
        if (m_infoOpen == i) {
            hideInfo(i);
            m_infoOpen = -1;
            return;
        }
        float delay = 0.f;
        if (m_infoOpen >= 0) {
            hideInfo(m_infoOpen);
            delay = 0.3f;
        }
        showInfo(i, delay);
        m_infoOpen = i;
    }


    // v1.72.2 THE TUTORIAL: its steps point at the menu's real elements (their bounds are read every frame, so it follows them)
    static bool worldRect(CCNode* node, CCRect& out) {
        if (!node || !node->getParent() || !node->isVisible()) return false;
        auto size = node->getContentSize();
        auto a = node->convertToWorldSpace({ 0.f, 0.f });
        auto b = node->convertToWorldSpace({ size.width, size.height });
        out = CCRect(std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y));
        return out.size.width > 1.f && out.size.height > 1.f;
    }

    void startTutorial() {
        if (auto* sc = CCDirector::get()->getRunningScene(); sc && sc->getChildByID("synca-tutorial")) return;
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene || scene->getChildByID("synca-tutorial")) return;
        Ref<BufferMenu> self = this;
        auto tab = [self](int t) {
            return [self, t](CCRect& r) { return static_cast<size_t>(t) < self->m_tabs.size() && worldRect(self->m_tabs[static_cast<size_t>(t)], r); };
        };
        auto go = [self](int t) { return [self, t] { if (self->m_tab != t) self->selectTab(t); }; };
        std::vector<SyncaTutorial::Step> steps;
        steps.push_back({ nullptr, nullptr, "The menu",
            "Press 7 to open or close the menu (Keybinds can change the key). Press Next to go on." });
        steps.push_back({ go(22), tab(22), "Home", "HOME is the start page: the big MACRO button, quick shortcuts and your quick settings. Drag the row of tabs, or use the wheel over it, to see every page." });
        // v1.78.0: the bottom-bar button is ONLINE now; the Configs step points at the Configs card of HOME
        steps.push_back({ go(22), [self](CCRect& r) {
                auto* card = self->m_mainLayer ? self->m_mainLayer->getChildByIDRecursive("synca-home-configs") : nullptr;
                return worldRect(card ? card : self->m_tutConfigs, r);
            }, "Configs",
            "CONFIGS saves, loads and manages your setups. ONLINE in the bottom bar shares configs, macros and profiles." });
        steps.push_back({ nullptr, [self](CCRect& r) {
                CCRect a, b;
                if (!worldRect(self->m_tutStagePrev, a) || !worldRect(self->m_tutStageNext, b)) return false;
                float minX = std::min(a.getMinX(), b.getMinX()), minY = std::min(a.getMinY(), b.getMinY());
                r = CCRect(minX, minY, std::max(a.getMaxX(), b.getMaxX()) - minX, std::max(a.getMaxY(), b.getMaxY()) - minY + (a.size.height) * 0.35f);   // (with the word STAGE over it)
                return true;
            }, "Buffer stage",
            "These arrows switch the buffer stage: how many frames the mod buffers your clicks. PER MODE uses your Gamemodes values." });
        steps.push_back({ go(3), tab(3), "Gamemodes", "GAMEMODES: how many ticks your clicks are buffered in each gamemode." });
        steps.push_back({ go(4), tab(4), "Orbs", "ORBS: orb timing, how long a press waits for an orb." });
        steps.push_back({ go(9), tab(9), "Alt Assist",
            "ALT ASSIST: help while you spam. Safe, Aggressive or Full, for every gamemode, from the clicks a second you set." });
        steps.push_back({ go(22), [self](CCRect& r) { return worldRect(self->m_tutMacro, r); }, "Macro",
            "Click MACRO in the bottom bar, or press F3, to open the Macro panel." });
        steps.push_back({ nullptr, nullptr, "You're all set!",
            "Take your time exploring the mod, be careful when changing advanced settings, and enjoy!" });
        if (auto* t = SyncaTutorial::create(std::move(steps), [](bool) {})) {
            t->m_alive = [self] { return self->getParent() != nullptr && !self->m_closing; };
            t->setID("synca-tutorial");
            scene->addChild(t, 10050);
        }
    }

    void onReplayTutorial(CCObject*) {
        Ref<BufferMenu> self = this;
        geode::queueInMainThread([self] {
            if (self->getParent()) self->startTutorial();
        });
    }

    void onConfigsOpen(CCObject* sender) {
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        if (m_infoOpen >= 0) {
            hideInfo(m_infoOpen);
            m_infoOpen = -1;
        }
        playUiSound("synca-ui-on.wav");
        openConfigsWindow();
    }

    void onOnlineOpen(CCObject* sender) {
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        if (m_infoOpen >= 0) {
            hideInfo(m_infoOpen);
            m_infoOpen = -1;
        }
        playUiSound("synca-ui-on.wav");
        synca::openOnlineWindow();
    }

    void onSocialLink(CCObject* sender) {
        static constexpr char const* KEYS[3] = { "social-tiktok", "social-discord", "social-github" };
        static constexpr char const* NAMES[3] = { "TikTok", "Discord", "GitHub" };
        int index = std::clamp(sender->getTag(), 0, 2);
        std::string url = synca::socialLink(KEYS[index]);
        if (url.empty()) {
            ::synca::notify(fmt::format("The {} link is not set yet (mod settings > Socials).", NAMES[index]), geode::NotificationIcon::Warning, 2.f);
            return;
        }
        geode::utils::web::openLinkInBrowser(url);
    }

    // the plain logo of a link, nothing behind it, `size` points wide (GitHub's cat is black on the bright themes, white on the others)
    static CCSprite* linkLogo(char const* file, float size) {
        std::string path = Mod::get()->expandSpriteName(file).c_str();
        auto* logo = CCSprite::create(path.c_str());
        if (!logo) return nullptr;
        logo->setScale(size / std::max(1.f, logo->getContentSize().width));
        if (inkTheme() && std::string_view(file) == "social-github.png") logo->setColor({ 31, 35, 40 });
        return logo;
    }

    void buildInfoPanels() {
        for (int i = 0; i < 2; ++i) {
            float h = m_infoHeight[i];
            auto* panel = live::Tilt::create(INFO_W, h, 3.f);
            panel->setPosition({ INFO_X, infoRestY(i) });
            panel->setVisible(false);
            for (int layer = 0; layer < 2; ++layer) {   // (two sheets of glass: nothing behind shows through the text)
                auto* back = live::cardPanel(INFO_W, h, layer == 1);
                if (!back) continue;
                back->setPosition({ INFO_W / 2.f, h / 2.f });
                panel->addChild(back, -6 + layer);
            }
            if (auto* band = live::hexBar(INFO_W - 120.f, 26.f, live::PILL)) {
                band->setPosition({ INFO_W / 2.f, h - 22.f });
                panel->addChild(band, 1);
            }
            auto* title = synca::trLabel(i == 0 ? "SOCIALS" : "What's new", synca::fontDisplay());
            title->setScale(0.5f);
            title->setPosition({ INFO_W / 2.f, h - 21.f });
            panel->addChild(title, 2);
            {
                auto* xMenu = CCMenu::create();
                m_infoMenu[i] = xMenu;
                xMenu->setPosition({ 0.f, 0.f });
                panel->addChild(xMenu, 6);
                auto* x = actionItem("X", menu_selector(BufferMenu::onInfoClose), i, 30.f, 24.f, ccc4(150, 30, 60, 255));
                x->setPosition({ INFO_W - 34.f, h - 22.f });
                xMenu->addChild(x);
            }
            m_mainLayer->addChild(panel, 250);
            m_infoPanel[i] = panel;
        }

        {
            static constexpr char const* ICONS[3] = { "social-tiktok.png", "social-discord.png", "social-github.png" };
            static constexpr char const* NAMES[3] = { "TikTok", "Discord", "GitHub" };
            auto* menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_infoPanel[0]->addChild(menu, 3);
            m_socialMenu = menu;

            static constexpr char const* LINK_KEYS[3] = { "social-tiktok", "social-discord", "social-github" };
            std::vector<int> shown;
            for (int k = 0; k < 3; ++k) {
                if (!synca::socialLink(LINK_KEYS[k]).empty()) shown.push_back(k);
            }
            for (int j = 0; j < static_cast<int>(shown.size()); ++j) {
                int i = shown[j];
                auto* body = CCNode::create();
                body->setContentSize({ 66.f, 82.f });
                body->ignoreAnchorPointForPosition(false);
                body->setAnchorPoint({ 0.5f, 0.5f });
                if (auto* icon = linkLogo(ICONS[i], 54.f)) {
                    icon->setPosition({ 33.f, 52.f });
                    body->addChild(icon);
                }
                auto* name = synca::trLabel(NAMES[i], synca::fontDisplay());
                name->limitLabelWidth(64.f, 0.36f, 0.22f);
                name->setPosition({ 33.f, 12.f });
                body->addChild(name);
                auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(BufferMenu::onSocialLink));
                item->setTag(i);
                item->setPosition({ INFO_W / 2.f + (j - (static_cast<int>(shown.size()) - 1) / 2.f) * 82.f, m_infoHeight[0] / 2.f - 18.f });
                menu->addChild(item);
            }
        }

        {
            struct Entry { std::string tag; std::string text; };
            struct Version { std::string name; std::vector<Entry> entries; };
            std::vector<Version> versions;
            auto parsed = Mod::get()->getMetadata().getChangelog();
            if (parsed) {
                std::istringstream lines(*parsed);
                std::string line;
                while (std::getline(lines, line) && versions.size() < 14) {
                    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                    if (line.rfind("# ", 0) == 0 || line.rfind("## ", 0) == 0) {
                        versions.push_back({ line.substr(line.find(' ') + 1), {} });
                    }
                    else if (line.rfind("- ", 0) == 0 && !versions.empty()) {
                        std::string text = line.substr(2);
                        text.erase(std::remove(text.begin(), text.end(), '`'), text.end());
                        std::string tag = "REWORKED";
                        auto strip = [&](char const* prefix, char const* name) {
                            std::string p = prefix;
                            if (text.rfind(p, 0) == 0) { tag = name; text = text.substr(p.size()); return true; }
                            return false;
                        };
                        if (!strip("New: ", "ADDED") && !strip("New ", "ADDED") && !strip("Fixed: ", "FIXED") && !strip("Fixed ", "FIXED") && !strip("Removed ", "REMOVED")) {
                            tag = "REWORKED";
                        }
                        size_t stop = text.find(". ");
                        if (stop != std::string::npos && stop > 60) text = text.substr(0, stop + 1);
                        if (text.size() > 260) text = text.substr(0, 257) + "...";
                        if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
                        versions.back().entries.push_back({ tag, text });
                    }
                }
            }
            if (versions.empty()) versions = {
                { "v1.15.0", { { "ADDED", "The path is long enough for the whole delay window (up to 320 ticks)." },
                               { "REWORKED", "Long cube / ball delays test every single tick, so a frame-perfect jump is never skipped." },
                               { "REWORKED", "The route search covers a 120 tick window every 1-2 ticks." } } },
                { "v1.14", { { "ADDED", "Menu music: the game's menu music fades out, the mod's fades in, and the other way round." },
                             { "ADDED", "Update popup that installs a new release for you; sounds for the lightning intro." },
                             { "FIXED", "Sounds were missing from the package. The package is much smaller." },
                             { "REWORKED", "Sliders: a glowing purple fill and a white line handle." } } },
                { "v1.13", { { "ADDED", "Graph tab with the learned rhythm and an osu-style manual calibration." },
                             { "ADDED", "Search box with a forecast, mouse wheel scrolling and new scrollbars." },
                             { "ADDED", "Welcome slides and the lightning intro; your own game icons and orbs in the menu." },
                             { "FIXED", "The stage snapped back when Auto switch by level % was on." },
                             { "FIXED", "Path and auto wave release lag in wave and ball." } } },
                { "v1.12", { { "ADDED", "Alternate assist forecast error, real-vs-ghost trail, ghost audit and death-log.txt." } } },
                { "v1.11", { { "ADDED", "Long-delay bypass and a resize handle for the F9 terminal." },
                             { "FIXED", "Stage cycle and the pause menu readout." } } },
                { "v1.10", { { "FIXED", "Per-gamemode delays are used on every stage if you switch that on." },
                             { "REWORKED", "The engine was split into modules." } } },
                { "v1.9", { { "FIXED", "Freeze with auto wave release at 10 CPS; lag with predicted moving hazards." },
                            { "ADDED", "CHECK MY SETUP, a watchdog, orb timings up to 120 ticks." } } },
            };
            float scrollW = INFO_W - 24.f;
            float scrollH = m_infoHeight[1] - 52.f;
            m_changeScroll = ScrollLayer::create({ scrollW, scrollH });
            if (m_changeScroll) {
                m_changeScroll->setStealingTouches(false);
                m_changeScroll->ignoreAnchorPointForPosition(false);
                m_changeScroll->setAnchorPoint({ 0.5f, 0.5f });
                m_changeScroll->setMouseEnabled(false);
                m_changeScroll->setTouchEnabled(false);
                m_changeScroll->setPosition({ INFO_W / 2.f, scrollH / 2.f + 8.f });
                m_infoPanel[1]->addChild(m_changeScroll, 3);
                auto* page = CCNode::create();
                m_changeScroll->m_contentLayer->addChild(page);
                struct Placed { CCNode* node; float top; float x; };
                std::vector<Placed> placed;
                float cursor = 6.f;
                for (auto const& version : versions) {
                    auto* head = synca::trLabel(version.name.c_str(), synca::fontDisplay());
                    synca::fitLabel(head, scrollW - 20.f, 40.f, 0.56f, 0.3f, false);
                    head->setAnchorPoint({ 0.f, 1.f });
                    head->setColor({ 255, 238, 249 });
                    placed.push_back({ head, cursor, 8.f });
                    page->addChild(head);
                    cursor += std::max(26.f, head->getScaledContentSize().height) + 8.f;
                    for (auto const& entry : version.entries) {
                        ccColor3B color = entry.tag == "ADDED" ? ccColor3B{ 140, 230, 160 } : entry.tag == "FIXED" ? ccColor3B{ 255, 184, 110 }
                            : entry.tag == "REWORKED" ? ccColor3B{ 240, 170, 255 } : ccColor3B{ 255, 130, 140 };
                        auto* tagLabel = synca::trLabel(entry.tag.c_str(), synca::fontDisplay());
                        synca::fitLabel(tagLabel, 84.f, 20.f, 0.44f, 0.2f, false);
                        tagLabel->setAnchorPoint({ 0.f, 1.f });
                        tagLabel->setColor(color);
                        placed.push_back({ tagLabel, cursor + 2.f, 8.f });
                        float textScale = 1.24f;
                        std::string wrapped = wrapText(synca::fontBody(), entry.text, textScale, scrollW - 118.f);
                        auto* text = synca::trLabel(wrapped.c_str(), synca::fontBody());
                        text->setScale(textScale);
                        text->setAnchorPoint({ 0.f, 1.f });
                        text->setColor({ 222, 210, 238 });
                        placed.push_back({ text, cursor, 100.f });
                        page->addChild(tagLabel);
                        page->addChild(text);
                        cursor += std::max(18.f, text->getScaledContentSize().height) + 10.f;
                    }
                    cursor += 8.f;
                }
                float contentH = std::max(scrollH, cursor + 6.f);
                m_changeScroll->m_contentLayer->setContentSize({ scrollW, contentH });
                page->setContentSize({ scrollW, contentH });
                for (auto const& p : placed) {
                    p.node->setPosition({ p.x, contentH - p.top });
                }
                m_changeScroll->scrollToTop();
                addScrollbar(m_changeScroll, m_infoPanel[1], INFO_W - 8.f, MENU_HEIGHT - (scrollH / 2.f + 8.f), scrollH);
            }
        }
    }

    // ===================== TOPBAR, DOG, WEBSITE EFFECTS =====================
    static bool menuMusicOn() { return Mod::get()->getSavedValue<bool>("studio-menu-music", true); }
    static bool menuSoundOn() { return Mod::get()->getSavedValue<bool>("studio-menu-sfx", true); }

    // concave shapes are drawn as triangles from the centre (a polygon fill assumes a convex shape)
    static void fillFan(CCDrawNode* d, CCPoint centre, std::vector<CCPoint> const& ring, ccColor4F c) {
        for (size_t i = 0; i < ring.size(); ++i) {
            CCPoint tri[3] = { centre, ring[i], ring[(i + 1) % ring.size()] };
            d->drawPolygon(tri, 3, c, 0.f, { 0.f, 0.f, 0.f, 0.f });
        }
    }

    static void drawStarIcon(CCDrawNode* d, float r, ccColor4F c) {
        std::vector<CCPoint> ring;
        for (int i = 0; i < 10; ++i) {
            float a = 1.5707963f + static_cast<float>(i) * 0.6283185f;
            float rr = (i % 2) ? r * 0.44f : r;
            ring.push_back({ std::cos(a) * rr, std::sin(a) * rr });
        }
        fillFan(d, { 0.f, 0.f }, ring, c);
    }

    static void drawNoteIcon(CCDrawNode* d, ccColor4F c) {
        neonDisc(d, { -2.6f, -4.6f }, 3.2f, c, 12);
        d->drawSegment({ 0.2f, -4.2f }, { 0.2f, 7.5f }, 1.1f, c);
        d->drawSegment({ 0.2f, 7.5f }, { 6.2f, 4.2f }, 1.0f, c);
        d->drawSegment({ 6.2f, 4.2f }, { 5.2f, 1.4f }, 1.0f, c);
    }

    static void drawSpeakerIcon(CCDrawNode* d, ccColor4F c, bool on) {
        CCPoint box[4] = { { -8.f, -2.8f }, { -4.2f, -2.8f }, { -4.2f, 2.8f }, { -8.f, 2.8f } };
        d->drawPolygon(box, 4, c, 0.f, { 0.f, 0.f, 0.f, 0.f });
        CCPoint cone[4] = { { -4.2f, -2.8f }, { 0.6f, -6.8f }, { 0.6f, 6.8f }, { -4.2f, 2.8f } };
        d->drawPolygon(cone, 4, c, 0.f, { 0.f, 0.f, 0.f, 0.f });
        if (on) {
            for (int wave = 0; wave < 2; ++wave) {
                float r = 4.2f + static_cast<float>(wave) * 3.6f;
                CCPoint prev { std::cos(-0.7f) * r + 1.2f, std::sin(-0.7f) * r };
                for (int i = 1; i <= 6; ++i) {
                    float a = -0.7f + 1.4f * static_cast<float>(i) / 6.f;
                    CCPoint p { std::cos(a) * r + 1.2f, std::sin(a) * r };
                    d->drawSegment(prev, p, 0.85f, c);
                    prev = p;
                }
            }
        }
        else {
            d->drawSegment({ 3.f, -4.f }, { 8.f, 4.f }, 0.9f, c);
            d->drawSegment({ 3.f, 4.f }, { 8.f, -4.f }, 0.9f, c);
        }
    }

    void paintSiteIcons() {
        ccColor4F on = neonPremul({ 1.f, 0.82f, 0.95f, 1.f });
        ccColor4F off = neonPremul({ 0.8f, 0.52f, 0.7f, 0.7f });
        auto swap = [](CCSprite* s, char const* file, bool lit) {
            if (!s) return;
            if (auto* tex = synca::kit::fxArt(file)) s->setTexture(tex);
            s->setColor(lit ? ccColor3B { 255, 232, 250 } : ccColor3B { 200, 140, 180 });
            s->setOpacity(lit ? 255 : 190);
        };
        swap(m_musicArt, menuMusicOn() ? "fxart-icon-music.png" : "fxart-icon-music-off.png", menuMusicOn());
        swap(m_soundArt, menuSoundOn() ? "fxart-icon-sound.png" : "fxart-icon-sound-off.png", menuSoundOn());
        if (m_musicIcon) {
            m_musicIcon->clear();
            drawNoteIcon(m_musicIcon, menuMusicOn() ? on : off);
            if (!menuMusicOn()) m_musicIcon->drawSegment({ -7.5f, 7.5f }, { 7.5f, -7.5f }, 1.1f, neonPremul({ 1.f, 0.4f, 0.55f, 1.f }));
        }
        if (m_soundIcon) {
            m_soundIcon->clear();
            drawSpeakerIcon(m_soundIcon, menuSoundOn() ? on : off, menuSoundOn());
        }
    }

    CCNode* m_tutButton = nullptr;
    CCLabelBMFont* m_fpsLabel = nullptr;
    float m_footEnd = 0.f;   // where the bottom bar's links end

    static char const* tabBlurb(int tab) {
        switch (tab) {
            case 0: return "The input buffer: when a click would kill you, the ghost finds the nearby tick that saves it.";
            case 1: return "Orbs, pads, portals, moving hazards: how much the ghost understands of the level.";
            case 2: return "What the mod draws: the heatmap, the HUD, and the physics rate.";
            case 3: return "A delay window for every gamemode, and the wave, robot and dash releases.";
            case 4: return "Each orb's own timing window.";
            case 5: return "Every key of the mod: click one, then press its new key.";
            case 6: return "How early your clicks are, level by level and all together.";
            case 8: return "Click bias, orb margin, the adaptive buffer and the stage bands.";
            case 9: return "Help while you spam: how much of it, and from how many clicks a second on.";
            case 10: return "Straight fly and the ship guard for tight corridors.";
            case 11: return "On-screen info, sounds and flashes. Everything optional.";
            case 12: return "The colours of the whole game.";
            case 13: return "The menu in 18 languages.";
            case 14: return "Whole setups in one press, and your saved configs.";
            case 16: return "How deep the ghost looks, and what it assumes.";
            case 17: return "What the buffer does with every click, line by line.";
            case 18: return "New things, still being tested.";
            case 19: return "Themes, your own picture and character, fonts, the HUD and how the menu moves.";
            case 20: return "One key records your level and makes the video, with every click where the game took it.";
            case 21: return "Stages that change with your progress in the level.";
            case 23: return "A press that came a moment too late is played a few ticks earlier.";
            case 22: return "Your quick settings, the macro panel and every window of the mod.";
            default: return "";
        }
    }

    // UI off: everything fades out except the background and the eye; UI on: it all comes back as it was (collapsed panels stay collapsed)
    void toggleUi() {
        m_uiHidden = !m_uiHidden;
        float d = motion::on(motion::settings.transitions) ? 0.18f : 0.f;
        if (m_eyeIcon) {
            if (auto* f = synca::kit::artSprite(m_uiHidden ? "fxart-icon-eye-off.png" : "fxart-icon-eye.png", 18.f)) m_eyeIcon->setDisplayFrame(f->displayFrame());
        }
        if (m_uiHidden) {
            m_uiFades.clear();
            m_uiHiddenNodes.clear();
            std::function<void(CCNode*)> collect = [&](CCNode* n) {
                if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(n)) m_uiFades.push_back({ n, rgba->getOpacity() });
                if (auto* kids = n->getChildren()) for (auto* c : CCArrayExt<CCNode*>(kids)) collect(c);
            };
            for (auto* c : CCArrayExt<CCNode*>(m_mainLayer->getChildren())) {
                if (c->getZOrder() <= -11 || c == m_eyeMenu || !c->isVisible()) continue;   // the scene behind and the eye stay
                m_uiHiddenNodes.push_back(c);
                collect(c);
            }
            for (auto& [n, o] : m_uiFades) {
                n->stopActionByTag(0x5EE);
                if (d > 0.f) {
                    auto* a = CCFadeTo::create(d, 0);
                    a->setTag(0x5EE);
                    n->runAction(a);
                }
                else if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(n.data())) rgba->setOpacity(0);
            }
            for (auto& n : m_uiHiddenNodes) {
                auto* a = CCSequence::create(CCDelayTime::create(d), CCHide::create(), nullptr);
                a->setTag(0x5EF);
                n->runAction(a);
            }
        }
        else {
            for (auto& n : m_uiHiddenNodes) {
                n->stopActionByTag(0x5EF);
                n->setVisible(true);
            }
            for (auto& [n, o] : m_uiFades) {
                n->stopActionByTag(0x5EE);
                if (d > 0.f) {
                    auto* a = CCFadeTo::create(d, o);
                    a->setTag(0x5EE);
                    n->runAction(a);
                }
                else if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(n.data())) rgba->setOpacity(o);
            }
            m_uiFades.clear();
            m_uiHiddenNodes.clear();
        }
    }

    void onHeroCard(CCObject* sender) {
        switch (sender->getTag()) {
            case 0: onTopbarMacro(sender); break;
            case 1: {
                synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
                if (!GameManager::get()->m_playLayer) {
                    ::synca::notify("Open a level first: the macro editor works on the level you are in.", geode::NotificationIcon::Info, 2.f);
                    break;
                }
                onClose(nullptr);
                geode::queueInMainThread([] { synca::mc::openEditor(); });
                break;
            }
            case 2: goTab(8); break;
            case 4: onConfigsOpen(sender); break;
            case 5: onOnlineOpen(sender); break;
            default:
                synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
                synca::theme::openGallery();
                break;
        }
    }

    void onTopbarMacro(CCObject* sender) {
        auto* node = typeinfo_cast<CCNode*>(sender);
        synca::theme::notePress(node);
        auto win = CCDirector::get()->getWinSize();
        CCPoint from = node && node->getParent() ? node->getParent()->convertToWorldSpace(node->getPosition()) : CCPoint(win.width / 2.f, win.height / 2.f);
        onClose(nullptr);
        geode::queueInMainThread([from] { synca::mc::window::open(-1, from); });
    }

    void onSiteStar(CCObject*) {
        int level = studio.fxLevel >= 2 ? 1 : 2;
        int tab = m_tab;
        studio.fxLevel = level;
        Mod::get()->setSavedValue("studio-fx-level", static_cast<int64_t>(level));
        queueInMainThread([tab] {
            if (s_instance) s_instance->finishClose();
            BufferMenu::open();
            if (s_instance) s_instance->selectTab(tab);
        });
    }

    void onUiPoll(float) {
#ifdef GEODE_IS_WINDOWS
        if (m_closing) return;
        bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        if (down && !m_uiMouseDown) playUiSound("synca-ui-click.wav");
        m_uiMouseDown = down;
#endif
    }

    void onSiteMusic(CCObject*) {
        bool on = !menuMusicOn();
        playUiSound(on ? "synca-ui-on.wav" : "synca-ui-off.wav");
        Mod::get()->setSavedValue("studio-menu-music", on);
        if (on) playMenuIntro(); else stopMenuIntro();
        paintSiteIcons();
    }

    void onSiteSound(CCObject*) {
        bool on = !menuSoundOn();
        if (!on) playUiSound("synca-ui-off.wav");
        Mod::get()->setSavedValue("studio-menu-sfx", on);
        if (on) playUiSound("synca-ui-on.wav");
        paintSiteIcons();
    }

    void onSecret(CCObject*) {
        playSecretVideo();
    }

    // the website's click burst: pink, white, yellow and violet sparks fly out and fade
    void clickBurst(CCPoint at, int count = 16) {
        if (studio.fxLevel < 2 || !m_mainLayer) return;
        static constexpr ccColor3B COLORS[6] = { { 255, 46, 166 }, { 255, 92, 200 }, { 255, 196, 238 }, { 255, 255, 255 }, { 255, 233, 122 }, { 182, 107, 255 } };
        auto unit = [] { return static_cast<float>(std::rand() % 1000) / 999.f; };
        for (int i = 0; i < count; ++i) {
            CCSprite* spark = nullptr;
            if (i % 3 == 0) spark = CCSprite::create("sparkle.png"_spr);
            else spark = CCSprite::create("synca-dot-glow.png"_spr);
            if (!spark) continue;
            spark->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            spark->setColor(COLORS[std::rand() % 6]);
            float size = 5.f + 9.f * unit();
            float scale = size / std::max(1.f, spark->getContentSize().width);
            spark->setScale(scale);
            spark->setPosition(at);
            float angle = 6.2831853f * unit();
            float speed = 36.f + 80.f * unit();
            float seconds = 0.5f + 0.4f * unit();
            spark->runAction(CCSequence::create(
                CCSpawn::create(CCEaseOut::create(CCMoveBy::create(seconds, { std::cos(angle) * speed, std::sin(angle) * speed - 14.f }), 2.f),
                    CCFadeTo::create(seconds, 0), CCScaleTo::create(seconds, scale * 0.2f), nullptr),
                CCRemoveSelf::create(), nullptr));
            m_mainLayer->addChild(spark, 152);
        }
    }

    void onSearchHint(CCObject*) {
        if (m_searchSuggestion.empty()) return;
        std::string chosen = m_searchSuggestion;
        if (m_allSearchInput) m_allSearchInput->setString(chosen, false);
        applySearch(chosen);
    }

    void applySearch(std::string const& query) {
        m_allSearchQuery = query;
        if (query.empty()) {
            bool wasSearching = m_searchMode;
            m_searchMode = false;
            updateSearchHint();
            if (wasSearching) selectTab(m_tab);
            return;
        }
        ensureSearchIndex();
        m_allSearchQuery = query;
        m_searchMode = true;
        if (m_configTitle) {
            m_configTitle->stopAllActions();
            m_configTitle->setOpacity(255);
            m_configTitle->setPosition(layoutPoint(TITLE_X, TITLE_Y));
            m_configTitle->setString(synca::trText("SEARCH RESULTS").c_str());
            synca::fitLabel(m_configTitle, 600.f, 46.f, 1.18f, 0.4f, false);
            m_configTitle->setAnchorPoint({ 0.f, 0.5f });
        }
        if (m_subtitle) {
            m_subtitle->setString(synca::trText("Every setting with that name, on every page.").c_str());
            synca::fitLabel(m_subtitle, 660.f, 18.f, 1.02f, 0.3f, false);
            m_subtitle->setAnchorPoint({ 0.f, 0.5f });
        }
        updateResetChip();
        if (m_customScroll) {
            m_customScroll->setVisible(false);
            m_customScroll->setTouchEnabled(false);
        }
        setPageInput(1, false);
        for (auto* slider : m_customSliders) slider->setEnabled(false);
        for (auto* input : m_customInputs) input->setEnabled(false);
        syncWindowControls(false);
        if (m_scroll) {
            m_scroll->setVisible(!m_helpOpen);
            m_scroll->setTouchEnabled(!m_helpOpen);
            buildOptionRows(0);
            setPageInput(0, !m_helpOpen);
        }
        updateSearchHint();
    }

    // THE SCROLL BAR: a slim dark hexagon rail, a bright handle with a white hexagon in its middle; it grows under the mouse and lights up in the hand
    struct ScrollBar {
        ScrollLayer* target;
        CCNode* draw;          // the bar's place (the touches are measured in it)
        float height;
        CCNode* track = nullptr;
        CCNode* thumb = nullptr;
        CCNode* gem = nullptr;
        CCSprite* glow = nullptr;
        float thumbH = -1.f, at = 0.f, swell = 0.f;
        int theme = -1;
    };
    std::vector<ScrollBar> m_bars;
    int m_barDrag = -1;
    float m_barGrab = 0.f;

    void addScrollbar(ScrollLayer* target, CCNode* parent, float x, float y, float height) {
        auto* holder = CCNode::create();
        holder->setPosition(layoutPoint(x, y));
        parent->addChild(holder, 7);
        m_bars.push_back({ target, holder, height });
    }

    bool barGeometry(ScrollBar const& bar, float& thumbH, float& thumbCenter, float& progress) const {
        if (!bar.target) return false;
        for (CCNode* n = bar.target; n && n != this; n = n->getParent()) if (!n->isVisible()) return false;
        float viewH = bar.target->getContentHeight();
        float contentH = bar.target->m_contentLayer->getContentHeight();
        if (contentH <= viewH + 1.f) return false;
        float trackH = bar.height - 8.f;
        thumbH = std::max(30.f, trackH * viewH / contentH);
        float minY = viewH - contentH;
        progress = std::clamp((bar.target->m_contentLayer->getPositionY() - minY) / -minY, 0.f, 1.f);
        thumbCenter = trackH / 2.f - thumbH / 2.f - progress * (trackH - thumbH);
        return true;
    }

    // the wheel moves a list smoothly: where it is going, and where this put it last (moved by something else: the wheel lets go)
    ScrollLayer* m_wheelList = nullptr;
    float m_wheelTo = 0.f, m_wheelAt = 0.f;

    void wheelTo(ScrollLayer* list, float step) {
        float viewH = list->getContentHeight(), contentH = list->m_contentLayer->getContentHeight();
        if (contentH <= viewH) return;
        float now = list->m_contentLayer->getPositionY();
        float from = m_wheelList == list ? m_wheelTo : now;
        m_wheelTo = std::clamp(from + step, viewH - contentH, 0.f);
        m_wheelList = list;
        m_wheelAt = now;
    }

    void onScrollbarUpdate(float dt) {
        if (m_wheelList) {
            auto* content = m_wheelList->m_contentLayer;
            float now = content->getPositionY();
            if (!m_wheelList->isVisible() || std::abs(now - m_wheelAt) > 0.6f) m_wheelList = nullptr;
            else {
                float next = now + (m_wheelTo - now) * (1.f - std::exp(-std::min(dt, 0.05f) * 16.f));
                if (std::abs(m_wheelTo - next) < 0.25f) next = m_wheelTo;
                content->setPositionY(next);
                m_wheelAt = next;
                if (next == m_wheelTo) m_wheelList = nullptr;
            }
        }
        // the arrows beside the tabs are only bright while there is more that way
        for (int side = 0; side < 2; ++side) {
            if (!m_strip || !m_stripArrow[side]) continue;
            float room = m_strip->room(side ? 1 : -1);
            if (auto* image = m_stripArrow[side]->getNormalImage(); image && image->getChildrenCount()) {
                if (auto* s = typeinfo_cast<CCSprite*>(image->getChildren()->objectAtIndex(0))) s->setOpacity(static_cast<GLubyte>(60.f + 195.f * room));
            }
        }
        for (size_t i = 0; i < m_bars.size(); ++i) {
            auto& bar = m_bars[i];
            float thumbH, thumbCenter, progress;
            bool show = barGeometry(bar, thumbH, thumbCenter, progress);
            bar.draw->setVisible(show);
            if (!show) continue;
            float trackH = bar.height - 8.f;
            bool themeChanged = bar.theme != studio.themeIndex;
            if (!bar.track || themeChanged) {
                if (bar.track) bar.track->removeFromParent();
                bar.track = live::hexBar(trackH + 8.f, 6.f);
                bar.track->setRotation(90.f);
                bar.draw->addChild(bar.track, 0);
            }
            float roundedH = std::max(32.f, std::round(thumbH / 8.f) * 8.f);
            if (!bar.thumb || themeChanged || std::abs(roundedH - bar.thumbH) > 0.5f) {
                if (bar.thumb) bar.thumb->removeFromParent();
                bar.thumb = CCNode::create();
                if (auto* body = live::hexBar(roundedH, 9.f, live::PILL)) {
                    body->setRotation(90.f);
                    bar.thumb->addChild(body, 1);
                }
                bar.glow = CCSprite::create("synca-dot-glow.png"_spr);
                if (bar.glow) {
                    bar.glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                    bar.glow->setColor(themeColor({ 255, 90, 206 }));
                    bar.glow->setScaleX(46.f / std::max(1.f, bar.glow->getContentSize().width));
                    bar.glow->setScaleY(roundedH * 1.3f / std::max(1.f, bar.glow->getContentSize().height));
                    bar.thumb->addChild(bar.glow, 0);
                }
                bar.gem = live::hexGem(15.f, { 255, 255, 255 }, { 255, 214, 242 });
                if (bar.gem) bar.thumb->addChild(bar.gem, 2);
                bar.draw->addChild(bar.thumb, 1);
                bar.thumbH = roundedH;
            }
            bar.theme = studio.themeIndex;
            // the white hexagon rolls while the list moves; the handle swells under the mouse and in the hand
            float moved = thumbCenter - bar.at;
            bar.at = thumbCenter;
            if (bar.gem) bar.gem->setRotation(bar.gem->getRotation() - moved * 4.f);
            bool held = m_barDrag == static_cast<int>(i), over = false;
#ifdef GEODE_IS_WINDOWS
            auto mouse = bar.draw->convertToNodeSpace(geode::cocos::getMousePos());
            over = std::abs(mouse.x) < 13.f && std::abs(mouse.y - thumbCenter) < thumbH / 2.f + 4.f;
#endif
            float want = held ? 1.f : (over ? 0.6f : 0.f);
            bar.swell += (want - bar.swell) * (1.f - std::exp(-std::min(dt, 0.05f) * 14.f));
            bar.thumb->setPosition({ 0.f, thumbCenter });
            bar.thumb->setScaleX(1.f + 0.42f * bar.swell);
            if (bar.glow) bar.glow->setOpacity(static_cast<GLubyte>(40.f + 150.f * bar.swell));
        }
    }

    void setBarProgress(ScrollBar const& bar, float progress) {
        float viewH = bar.target->getContentHeight();
        float contentH = bar.target->m_contentLayer->getContentHeight();
        float minY = viewH - contentH;
        bar.target->m_contentLayer->setPositionY(minY + std::clamp(progress, 0.f, 1.f) * -minY);
    }

    SYNCA_SCROLL_RET scrollWheel(float y, float x) override { wheelBody(y, x); SYNCA_SCROLL_DONE; }
    void wheelBody(float y, float x) {
        if (m_closing) return;
        bool invert = Mod::get()->getSavedValue<bool>("studio-wheel-invert", false);
        float turn = std::abs(y) >= std::abs(x) ? y : x;
        if (turn == 0.f) return;
        float dir = (turn > 0.f ? 1.f : -1.f) * (invert ? -1.f : 1.f);
        if (m_helpOpen) {
            // the mouse wheel scrolls the help list
            if (m_helpScroll) wheelTo(m_helpScroll, dir * 64.f);
            return;
        }
        auto mouse = geode::cocos::getMousePos();
        if (m_infoOpen == 1 && m_changeScroll && m_infoPanel[1] && m_infoPanel[1]->isVisible()
            && synca::theme::screenRect(m_infoPanel[1]).containsPoint(mouse)) {
            wheelTo(m_changeScroll, dir * 54.f);
            return;
        }
        // over the tabs: they move
        if (m_strip && this->overStrip(mouse)) {
            m_strip->scrollBy(dir * (s_layout == L_CLASSIC || s_layout == L_COCKPIT ? 130.f : 76.f));
            return;
        }
        if (m_ring && m_customScroll && m_customScroll->isVisible()) {   // the themes: their ring turns
            m_ring->turn(dir > 0.f ? 1 : -1);
            return;
        }
        ScrollLayer* list = m_scroll && m_scroll->isVisible() ? m_scroll : (m_customScroll && m_customScroll->isVisible() ? m_customScroll : nullptr);
        if (m_log && m_customScroll && m_customScroll->isVisible()) list = m_log->list();
        if (list) wheelTo(list, dir * 72.f);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        m_barDrag = -1;
        if (m_closing || m_captureKeyIndex >= 0) return true;
#ifndef GEODE_IS_WINDOWS
        clickBurst(m_mainLayer->convertToNodeSpace(touch->getLocation()));
#endif
        takeBar(touch);
        return true;
    }

    int overBar(CCTouch* touch) const {
        for (size_t i = 0; i < m_bars.size(); ++i) {
            float thumbH, thumbCenter, progress;
            if (!barGeometry(m_bars[i], thumbH, thumbCenter, progress)) continue;
            auto local = m_bars[i].draw->convertTouchToNodeSpace(touch);
            if (std::abs(local.x) <= 12.f && std::abs(local.y) <= m_bars[i].height / 2.f) return static_cast<int>(i);
        }
        return -1;
    }

    // a press on a scroll bar: it is held until it is let go
    bool takeBar(CCTouch* touch) {
        m_barDrag = -1;
        for (size_t i = 0; i < m_bars.size(); ++i) {
            float thumbH, thumbCenter, progress;
            if (m_helpOpen && m_bars[i].target != m_helpScroll) continue;
            if (!barGeometry(m_bars[i], thumbH, thumbCenter, progress)) continue;
            auto local = m_bars[i].draw->convertTouchToNodeSpace(touch);
            if (std::abs(local.x) > 12.f || std::abs(local.y) > m_bars[i].height / 2.f) continue;
            m_barDrag = static_cast<int>(i);
            m_barGrab = std::abs(local.y - thumbCenter) <= thumbH / 2.f ? local.y - thumbCenter : 0.f;
            ccTouchMoved(touch, nullptr);
            return true;
        }
        return false;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (m_barDrag < 0 || m_barDrag >= static_cast<int>(m_bars.size())) return;
        auto const& bar = m_bars[m_barDrag];
        float thumbH, thumbCenter, progress;
        if (!barGeometry(bar, thumbH, thumbCenter, progress)) return;
        float trackH = bar.height - 8.f;
        float localY = bar.draw->convertTouchToNodeSpace(touch).y - m_barGrab;
        setBarProgress(bar, (trackH / 2.f - thumbH / 2.f - localY) / std::max(1.f, trackH - thumbH));
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override {
        m_barDrag = -1;
    }

    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        m_barDrag = -1;
    }

    void refresh() {
        std::string stageLabel = !buf.enabled ? "OFF"
            : STAGES[buf.stage].custom ? synca::trText("PER MODE")
            : fmt::format("{:g}F", STAGES[buf.stage].ticksAll * TICK);
        m_stage->setString(stageLabel.c_str());
        m_stage->limitLabelWidth(88.f, 0.54f, 0.36f);
        showPower();
        lightStages();
        refreshDial();
        refreshHomeValues();
        float dt = buf.tickLength > 0.001f ? buf.tickLength : TICK;
        m_status->setString(fmt::format("{:.0f} TPS / {}", 60.f / dt, cbfStatusText()).c_str());
        if (m_cfgStage) {
            std::string bufferValue = !buf.enabled ? "OFF" : STAGES[buf.stage].custom
                ? synca::trText("PER MODE")
                : fmt::format("{:g}f / {:g}f", buf.ticksAll * TICK, buf.ticksWave * TICK);
            m_cfgStage->setString(bufferValue.c_str());
            m_cfgStage->limitLabelWidth(92.f, 0.46f, 0.36f);
        }
        if (m_cfgTiming) {
            m_cfgTiming->setString(fmt::format("CUBE {}t   WAVE {}t   SHIP {}t",
                studio.modeTicks[SM_CUBE], studio.modeTicks[SM_WAVE], studio.modeTicks[SM_SHIP]).c_str());
            m_cfgTiming->limitLabelWidth(266.f, 0.46f, 0.34f);
        }
        if (m_cfgTps) {
            m_cfgTps->setString(fmt::format("TPS {}   {}   MEMORY {}   HEAT {}", buf.tps,
                cbfStatusText(), buf.learn ? "ON" : "OFF", buf.heatmap ? "ON" : "OFF").c_str());
            m_cfgTps->limitLabelWidth(266.f, 0.42f, 0.30f);
        }
        if (m_cfgPractice) m_cfgPractice->setString(pfix::percentText().c_str());
        if (m_cfgTelemetry) {
            auto telemetry = sessionTelemetry();
            if (telemetry.spamMoved > 0) {
                m_cfgTelemetry->setString(fmt::format("SPAM {} moved  |  {} saves / {} spots",
                    telemetry.spamMoved, telemetry.saves, telemetry.spots).c_str());
            }
            else {
                m_cfgTelemetry->setString(fmt::format("{} saves / {} spots", telemetry.saves, telemetry.spots).c_str());
            }
            m_cfgTelemetry->limitLabelWidth(266.f, 0.42f, 0.32f);
        }
        if (m_tpsLabel) m_tpsLabel->setString(fmt::format("PHYSICS TPS  {}", buf.tps).c_str());
        if (m_tpsSlider && m_tpsInput && !m_syncingSlider) {
            m_syncingSlider = true;
            m_tpsSlider->setValue(static_cast<float>(buf.tps));
            m_tpsInput->setString(fmt::format("{}", buf.tps));
            m_syncingSlider = false;
        }
        colorLabels();
        for (size_t i = 0; i < m_toggles.size() && i < m_rowOptionIndices.size(); ++i) {
            updateToggleVisual(m_toggles[i], optionValue(OPTIONS[m_rowOptionIndices[i]]));
        }
    }

    void onFastRefresh(float) {
        if (m_closing) return;
        refresh();
        refreshStatusLines();
        refreshTiming();
        refreshClip();
        clip::pickingKey = m_captureKeyIndex >= 0;
        if (m_tab == 6 && m_view == 2 && !m_searchMode) drawRhythmGraph();
        // a tab clicked while the tunnel was still running
        if (m_wantedTab >= 0 && m_wantedTab != m_tab && !live::tunnelRunning()) goTab(m_wantedTab);
    }


    void onPeriodicUpdate(float) {
        if (m_closing) return;

        readSettings();
        studioReadSettings();
        if (studio.orbTicksLinked) {
            int canonical = studio.orbTicks[SO_YELLOW];
            bool changed = false;
            for (int i = 0; i < SO_COUNT; ++i) {
                if (studio.orbTicks[i] == canonical) continue;
                Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[i].key, canonical);
                changed = true;
            }
            if (changed) studioReadSettings();
        }

        refresh();
        refreshSpecialPage();
    }

    CCLabelBMFont* m_subtitle = nullptr;
    CCMenuItemSpriteExtra* m_resetItem = nullptr;
    CCLabelBMFont* m_resetLabel = nullptr;
    float m_resetArmedAt = -100.f;

    // the switches of this page back to the mod's defaults (the toggle pages only; press twice)
    void onResetTab(CCObject*) {
        if (m_tab > 2) return;
        float now = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (now - m_resetArmedAt > 3.f) {
            m_resetArmedAt = now;
            if (m_resetLabel) {
                m_resetLabel->setString(synca::trText("Press again").c_str());
                synca::fitLabel(m_resetLabel, 60.f, 18.f, 0.46f, 0.2f);
            }
            return;
        }
        m_resetArmedAt = -100.f;
        for (auto const& o : OPTIONS) {
            if (o.tab != m_tab || !o.key) continue;
            if (auto setting = Mod::get()->getSetting(o.key)) setting->reset();
        }
        readSettings();
        saveProfile();
        refreshHeatmap();
        refreshWatermark();
        refreshAutoTag();
        playUiSound("synca-ui-on.wav");
        ::synca::notify("Settings Applied! This page is back to its defaults.", geode::NotificationIcon::Success, 2.f);
        say("reset tab {}", m_tab);
        selectTab(m_tab);
        refresh();
    }

    void onNavTab(CCObject* sender) {
        int tag = sender->getTag();
        if (tag == 200) {   // MACRO: its window grows out of the row
            onTopbarMacro(sender);
            return;
        }
        if (tag == 201) {   // MACRO EDITOR
            synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
            if (!GameManager::get()->m_playLayer) {
                ::synca::notify("Open a level first: the macro editor works on the level you are in.", geode::NotificationIcon::Info, 2.f);
                return;
            }
            onClose(nullptr);
            geode::queueInMainThread([] { synca::mc::openEditor(); });
            return;
        }
        goTab(tag);
    }

    void onJump(CCObject* sender) {
        selectTab(sender->getTag());
    }

    // Builds the scrollable list of the HELP screen: "1. NAME" in pink and, under it, a short explanation, for every setting
    // of the tab (the text is in help_text.hpp). Lines are wrapped here by measuring, so every line fits the panel.
    void fillHelp(int tab) {
        if (!m_helpScroll) return;
        constexpr float VIEW_W = 760.f;
        constexpr float TEXT_W = 700.f;
        constexpr float BODY_SCALE = 1.28f;
        constexpr float NAME_SCALE = 0.6f;
        auto* content = m_helpScroll->m_contentLayer;
        content->removeAllChildrenWithCleanup(true);

        auto* measure = synca::trLabel("", synca::fontBody());
        auto wrap = [&](std::string const& text) {
            std::string out;
            std::string line;
            size_t pos = 0;
            while (true) {
                size_t next = text.find(' ', pos);
                std::string word = text.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
                std::string candidate = line.empty() ? word : line + " " + word;
                measure->setString(candidate.c_str());
                if (!line.empty() && measure->getContentSize().width * BODY_SCALE > TEXT_W) {
                    out += line + "\n";
                    line = word;
                }
                else {
                    line = candidate;
                }
                if (next == std::string::npos) break;
                pos = next + 1;
            }
            return out + line;
        };

        struct Built {
            CCLabelBMFont* name;
            CCLabelBMFont* body;
            float nameH;
            float bodyH;
        };
        std::vector<Built> built;
        float total = 16.f;
        int number = 0;
        for (auto const& entry : helpEntries(tab)) {
            ++number;
            auto* name = synca::trLabel(fmt::format("{}. {}", number, entry.name).c_str(), synca::fontDisplay());
            name->setAnchorPoint({ 0.f, 1.f });
            name->setColor({ 255, 157, 220 });
            name->limitLabelWidth(TEXT_W, NAME_SCALE, 0.3f);
            auto* body = synca::trLabel(wrap(entry.text).c_str(), synca::fontBody());
            body->setAnchorPoint({ 0.f, 1.f });
            body->setColor({ 244, 222, 238 });
            body->setScale(BODY_SCALE);
            float nameH = name->getContentSize().height * name->getScale();
            float bodyH = body->getContentSize().height * BODY_SCALE;
            built.push_back({ name, body, nameH, bodyH });
            total += nameH + 6.f + bodyH + 18.f;
        }

        float contentH = std::max(total, m_helpScroll->getContentHeight());
        content->setContentSize({ VIEW_W, contentH });
        auto* page = CCNode::create();   // (Geode hides the scaled children of a list too early: the texts sit on one node instead)
        page->setContentSize({ VIEW_W, contentH });
        content->addChild(page);
        float cursor = contentH - 10.f;
        for (auto& item : built) {
            item.name->setPosition({ 20.f, cursor });
            page->addChild(item.name);
            cursor -= item.nameH + 6.f;
            item.body->setPosition({ 20.f, cursor });
            page->addChild(item.body);
            cursor -= item.bodyH + 18.f;
        }
        themeLabels(content);
        m_helpScroll->scrollToTop();
    }

    void onHelp(CCObject* sender) {
        if (!m_helpOverlay || !m_helpTitle || !m_helpScroll) return;
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        m_helpTitle->setString(fmt::format("{}  //  {}", m_configTitle->getString(), synca::trText("HELP")).c_str());
        synca::fitLabel(m_helpTitle, 620.f, 40.f, 0.72f, 0.36f);
        fillHelp(m_tab);
        m_helpOpen = true;
        if (!m_helpOverlay->isVisible()) m_helpOverlay->setOpacity(0);
        m_helpOverlay->setVisible(true);
        m_helpOverlay->stopAllActions();
        m_helpOverlay->runAction(CCFadeTo::create(synca::motion::dur(0.3f), 205));
        m_helpScroll->setTouchEnabled(true);
        m_helpMenu->setEnabled(true);
        setInputEnabled(false);
        // the card flies out of HELP; the page stays behind it in the dark
        live::windowIn(m_helpPanel);
    }

    void onHelpClose(CCObject*) {
        if (!m_helpOpen) return;
        m_helpOpen = false;
        m_helpOverlay->stopAllActions();
        m_helpOverlay->runAction(CCSequence::create(CCFadeTo::create(synca::motion::dur(0.32f), 0), CCHide::create(), nullptr));
        if (m_helpMenu) m_helpMenu->setEnabled(false);
        if (m_helpScroll) m_helpScroll->setTouchEnabled(false);
        live::windowOut(m_helpPanel, nullptr);   // back into HELP
        setInputEnabled(true);
        if (m_customScroll) {
            bool customPage = customNow();
            m_customScroll->setVisible(customPage);
            m_customScroll->setTouchEnabled(customPage);
        }
        if (m_allSearchInput) m_allSearchInput->setVisible(true);
        if (m_scroll) {
            bool standardPage = standardNow();
            m_scroll->setVisible(standardPage);
            m_scroll->setTouchEnabled(standardPage);
        }
    }

    void onToggle(CCObject* sender) {
        auto const& o = OPTIONS[sender->getTag()];
        bool value = !optionValue(o);
        playUiSound(value ? "synca-ui-on.wav" : "synca-ui-off.wav");
        Mod::get()->setSettingValue<bool>(o.key, value);
        readSettings();
        saveProfile();
        refreshHeatmap();
        refreshWatermark();
        refreshAutoTag();
        updateToggleVisual(static_cast<CCMenuItemSpriteExtra*>(sender), value);
        say("{} {}", o.label, value ? "on" : "off");
        refresh();
    }

    void onStage(CCObject* sender) {
        cycleStage(sender->getTag());
        refresh();
    }

    void onTps(CCObject* sender) {
        float value = static_cast<SliderThumb*>(sender)->getValue();
        int tps = TPS_MIN + static_cast<int>(std::lround(value * (TPS_MAX - TPS_MIN) / 10.f)) * 10;
        Mod::get()->setSettingValue<int64_t>("tps", tps);
        readSettings();
        refreshWatermark();
        if (m_tpsLabel) m_tpsLabel->setString(fmt::format("PHYSICS TPS  {}{}", tps, tps == 240 ? " (normal)" : "").c_str());
    }

    void onCopyLog(CCObject*) {
        exportConsole();
    }

    void onConsole(CCObject*) {
        buf.panelOpen = !buf.panelOpen;
        refreshPanel();
        say("console {}", buf.panelOpen ? "shown" : "hidden");
    }

    void onPreset(CCObject* sender) {
        auto* mod = Mod::get();
        int which = sender->getTag();
        int stage = which == 0 ? 2 : which == 1 ? 3 : 5;
        mod->setSettingValue<bool>("robust-saves", true);
        mod->setSettingValue<bool>("wave-safety-margin", which != 2);
        mod->setSettingValue<bool>("more-time-death-spots", which != 0);
        mod->setSettingValue<bool>("low-latency", false);
        bool off = buf.stage == STUDIO_STAGE_OFF;
        if (off) studioPresetStage(stage);
        else {
            buf.stage = stage;
            mod->setSavedValue("stage", buf.stage);
        }
        if (!off && studio.progressStageBands) {
            studio.progressBaseStage = buf.stage;
            mod->setSavedValue("studio-progress-base-stage", static_cast<int64_t>(buf.stage));
        }
        resetPending();
        applyStage();
        readSettings();
        refreshWatermark();
        refreshPanel();
        say("preset: {} -> {}", which == 0 ? "Safe" : which == 1 ? "Balanced" : "Aggressive", stageText());
        refresh();
    }

    void onRunCheck(CCObject*) {
        requestRunCheck();
        synca::askWindow("Run check",
            "Restart the level from the beginning: your longest recorded run is replayed on the hidden player and the "
            "result shows in the console (F9) and in Stats.",
            "OK");
    }

    void onStats(CCObject*) {
        synca::askWindow("Practice stats", statsText(), "OK");
    }

    void onForget(CCObject*) {
        forgetLevelMemory();
        refresh();
    }

    void updateToggleVisual(CCMenuItemSpriteExtra* item, bool value) {
        if (!item) return;
        // called several times a second for every switch: it is only painted again when it really changes
        bool known = item->getUserFlag("synca-known"), was = item->getUserFlag("synca-on");
        if (known && was == value) return;
        item->setUserFlag("synca-known", true);
        item->setUserFlag("synca-on", value);
        if (auto* s = typeinfo_cast<live::Switch*>(item->getNormalImage())) s->set(value, !known || !motion::on(motion::settings.transitions));
    }
    void finishClose() {
        if (s_instance == this) s_instance = nullptr;
        this->removeFromParentAndCleanup(true);
        if (s_reopenAfterClose) {
            s_reopenAfterClose = false;
            geode::queueInMainThread([] { synca::openMenu(); });
        }
    }

    void onExit() override {
        if (s_instance == this) s_instance = nullptr;
        unscheduleAllSelectors();
        // Write the settings to disk now. They otherwise reach the file only when the game exits normally, so a crash or a killed
        // game gave the OLD values back (the windows jumping back to the BALANCED numbers after you had set 32).
        (void)Mod::get()->saveData();
        CCLayer::onExit();
    }

    void setInputEnabled(bool enabled) {
        bool active = enabled && !m_closing && !m_helpOpen && !s_inputBlocked;
        if (m_buttonMenu) m_buttonMenu->setEnabled(active);
        if (m_strip) m_strip->setEnabled(active);
        if (m_configButtonMenu) m_configButtonMenu->setEnabled(active);
        if (m_topbarMenu) m_topbarMenu->setEnabled(active);
        bool customPage = customNow();
        bool standardPage = standardNow();
        setPageInput(0, active && standardPage);
        setPageInput(1, active && customPage);
        for (auto* slider : m_customSliders) slider->setEnabled(active && customPage);
        for (auto* input : m_customInputs) input->setEnabled(active && customPage);
        syncWindowControls(active && customPage);
        if (m_scroll) m_scroll->setTouchEnabled(active && standardPage);
        if (m_customScroll) m_customScroll->setTouchEnabled(active && customPage);
        if (m_allSearchInput) m_allSearchInput->setEnabled(active);
    }

#include "shell_ui.inc"
#include "spam_ui.inc"

protected:
    bool init() {
        constexpr float WIDTH = MENU_WIDTH;
        constexpr float HEIGHT = MENU_HEIGHT;
        if (!CCLayer::init()) {
            return false;
        }
        loadLayout();
        live::loadPanels();
        live::prepare();
        auto win = CCDirector::get()->getWinSize();
        this->setContentSize(win);
        this->setPosition({ 0.f, 0.f });
        this->setTouchEnabled(true);
        this->setKeyboardEnabled(true);
        this->setKeypadEnabled(true);
        this->setTouchPriority(kCCMenuHandlerPriority + 1);

        m_mainLayer = CCNode::create();
        m_mainLayer->setContentSize({ WIDTH, HEIGHT });
        m_mainLayer->setAnchorPoint({ 0.f, 0.f });
        m_mainLayer->setPosition({ 0.f, 0.f });
        this->addChild(m_mainLayer);
        // v1.64.0: a ring of light from each click (over everything, never taking the click)
        if (auto* ripple = synca::theme::makeRippleLayer()) this->addChild(ripple, 500);

        // everything behind the menu reaches the edges of the screen, whatever its shape
        float fit = std::max(0.01f, std::min(win.width / WIDTH, win.height / HEIGHT));
        CCSize bleed { win.width / fit, win.height / fit };
        CCPoint corner { (WIDTH - bleed.width) / 2.f, (HEIGHT - bleed.height) / 2.f };
        auto* dimmer = CCDrawNode::create();
        dimmer->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        synca::drawSiteGradient(dimmer, bleed.width, bleed.height, 0.64f);
        dimmer->setPosition(corner);
        m_mainLayer->addChild(dimmer, -12);
        // the theme's moving scene (or its picture, or yours)
        if (auto* backdrop = synca::theme::makeBackdrop(bleed.width, bleed.height, studio.themeIndex, s_quietOpen)) {
            m_themeBackdrop = backdrop;
            backdrop->setPosition({ WIDTH / 2.f, HEIGHT / 2.f });
            m_mainLayer->addChild(backdrop, -11);
        }

        // the head and the foot stand on a soft shadow, light above bright themes too
        for (int side = 0; side < 2; ++side) {
            float tall = (side ? 150.f : 190.f) - corner.y;
            auto* shade = CCLayerGradient::create(ccc4(5, 2, 10, side ? 0 : 205), ccc4(5, 2, 10, side ? 205 : 0));
            shade->setContentSize({ bleed.width, tall });
            shade->setPosition({ corner.x, side ? corner.y : corner.y + bleed.height - tall });
            m_mainLayer->addChild(shade, -9);
        }
        if (auto* glass = live::glassSource()) m_mainLayer->addChild(glass, -10);
        buildHead();
        buildTitleRow();
        if (!m_strip) return false;

        // the two lists: the switch pages (and the search results), and every other page
        m_pageLayer = CCNode::create();
        m_pageLayer->setScale(m_pageScale);
        m_pageLayer->setPosition(m_pageAt);
        m_mainLayer->addChild(m_pageLayer, 5);
        for (int i = 0; i < 2; ++i) {
            auto* list = PageList::create({ PAGE_W, m_listH });
            list->m_contentLayer->setContentSize({ PAGE_W, m_listH });
            list->setPosition(layoutPoint(CENTER_X, m_listCY));
            list->m_edge = 16.f;
            if (i == 1) list->m_leave = [this](CCTouch* touch) { return m_log && overBar(touch) >= 0; };
            m_pageLayer->addChild(list, 5);
            addScrollbar(list, m_pageLayer, 1166.f, m_listCY, m_listH);
            if (auto* glow = TopGlow::create(list, 1120.f)) {
                glow->setPosition(layoutPoint(CENTER_X, m_listCY - m_listH / 2.f));
                m_pageLayer->addChild(glow, 6);
            }
            (i ? m_customScroll : m_scroll) = list;
        }
        m_customPage = CCNode::create();
        m_customPage->setContentSize({ SETTINGS_W, MENU_HEIGHT });
        m_customPage->setAnchorPoint({ 0.f, 0.f });
        m_customPage->setPosition({ 0.f, 0.f });
        m_customScroll->m_contentLayer->addChild(m_customPage);
        setMouseEnabled(true);
        synca::ui::claimWheel(this);   // v1.63.0: the wheel over the menu scrolls it alone (a zoom mod never zooms the game under it)
        for (auto* list : { m_scroll, m_customScroll }) {
            if (list) list->setMouseEnabled(false);
        }
        schedule(schedule_selector(BufferMenu::onScrollbarUpdate));

        m_helpOverlay = CCLayerColor::create(ccc4(8, 3, 14, 0), bleed.width, bleed.height);
        m_helpOverlay->ignoreAnchorPointForPosition(false);
        m_helpOverlay->setAnchorPoint({ 0.f, 0.f });
        m_helpOverlay->setPosition(corner);
        m_mainLayer->addChild(m_helpOverlay, 200);
        auto* helpLayer = live::Tilt::create(WIDTH, HEIGHT, 3.f);   // (in the menu's own coordinates; it turns round the middle of the card)
        m_helpPanel = helpLayer;
        helpLayer->setPosition({ -corner.x + WIDTH / 2.f, -corner.y + HEIGHT / 2.f });
        helpLayer->setVisible(false);
        m_helpOverlay->addChild(helpLayer);
        for (int layer = 0; layer < 2; ++layer) {
            auto* back = live::cardPanel(840.f, 520.f, layer == 1);
            if (!back) continue;
            back->setPosition(layoutPoint(WIDTH / 2.f, HEIGHT / 2.f));
            helpLayer->addChild(back, -6 + layer);
        }
        if (auto* line = live::hexBar(700.f, 44.f, live::FADED)) {
            line->setPosition(layoutPoint(WIDTH / 2.f, 128.f));
            helpLayer->addChild(line, 0);
        }

        m_helpTitle = synca::trLabel("TAB HELP", synca::fontDisplay());
        m_helpTitle->setColor({ 255, 238, 249 });
        m_helpTitle->setScale(0.90f);
        m_helpTitle->setPosition(layoutPoint(WIDTH / 2.f, 127.f));
        helpLayer->addChild(m_helpTitle, 1);

        // the help list: one short entry per setting, scrollable (filled by fillHelp when HELP is pressed)
        m_helpScroll = ScrollLayer::create({ 760.f, 392.f });
        if (m_helpScroll) {
            m_helpScroll->setStealingTouches(false);
            m_helpScroll->ignoreAnchorPointForPosition(false);
            m_helpScroll->setAnchorPoint({ 0.5f, 0.5f });
            m_helpScroll->setPosition(layoutPoint(WIDTH / 2.f, 190.f + 196.f));
            m_helpScroll->setMouseEnabled(false);
            m_helpScroll->setTouchEnabled(false);
            helpLayer->addChild(m_helpScroll, 1);
            addScrollbar(m_helpScroll, helpLayer, WIDTH / 2.f + 394.f, 190.f + 196.f, 392.f);
        }

        m_helpMenu = CCMenu::create();
        m_helpMenu->setContentSize({ WIDTH, HEIGHT });
        m_helpMenu->ignoreAnchorPointForPosition(false);
        m_helpMenu->setAnchorPoint({ 0.f, 0.f });
        m_helpMenu->setPosition({ 0.f, 0.f });
        helpLayer->addChild(m_helpMenu, 1);
        auto* helpX = actionItem("X", menu_selector(BufferMenu::onHelpClose), 0, 42.f, 42.f, ccc4(71, 33, 57, 255));
        helpX->setPosition(layoutPoint(950.f, 112.f));
        m_helpMenu->addChild(helpX);
        m_helpOverlay->setVisible(false);
        if (auto* shield = Shield::create()) {
            shield->m_over = [this](CCPoint at) {
                if (m_closing) return false;
                if (m_helpOpen) return true;
                return m_infoOpen >= 0 && m_infoPanel[m_infoOpen] && synca::theme::screenRect(m_infoPanel[m_infoOpen]).containsPoint(at);
            };
            shield->m_first = [this](CCTouch* touch) { return takeBar(touch) ? static_cast<CCTouchDelegate*>(this) : nullptr; };
            shield->m_parts = [this] {
                std::vector<CCTouchDelegate*> parts;
                if (m_helpOpen) parts = { m_helpMenu, m_helpScroll };
                else if (m_infoOpen == 1) parts = { m_infoMenu[1], m_changeScroll };
                else if (m_infoOpen == 0) parts = { m_infoMenu[0], m_socialMenu };
                return parts;
            };
            m_mainLayer->addChild(shield, 900);   // (Geode 6 asks what is drawn on top first, older ones go by the priority number)
        }

        selectTab(static_cast<int>(Mod::get()->getSavedValue<int64_t>("studio-last-tab", 22)));
        buildFoot();
        buildInfoPanels();
        themeLabels(m_mainLayer);
        refresh();
        schedule(schedule_selector(BufferMenu::onPeriodicUpdate), 1.f);
        schedule(schedule_selector(BufferMenu::onFastRefresh), 0.15f);
        playUiSound("synca-ui-open.wav");
#ifdef GEODE_IS_WINDOWS
        schedule(schedule_selector(BufferMenu::onUiPoll), 0.f);
#endif
#ifndef GEODE_IS_MOBILE
        if (studio.fxLevel >= 2) {
            // FULL effects on a PC: a glow follows the mouse and sparkles trail behind it
            m_cursorGlow = CCSprite::create("sparkle.png"_spr);
            if (m_cursorGlow) {
                m_cursorGlow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                m_cursorGlow->setColor(themeColor({ 255, 110, 210 }));
                m_cursorGlow->setOpacity(60);
                m_cursorGlow->setScale(2.8f);
                m_cursorGlow->setPosition({ -400.f, -400.f });
                m_mainLayer->addChild(m_cursorGlow, 150);
                for (int i = 0; i < 36; ++i) {
                    auto* spark = CCSprite::create("sparkle.png"_spr);
                    if (!spark) break;
                    spark->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                    spark->setOpacity(0);
                    m_mainLayer->addChild(spark, 151);
                    m_trail.push_back(spark);
                }
                schedule(schedule_selector(BufferMenu::onCursorFx), 0.f);
            }
        }
#endif
        // v1.72.2 the first time the menu opens: the tutorial
        if (!Mod::get()->getSavedValue<bool>("tutorial-done", false)) {
            Ref<BufferMenu> self = this;
            geode::queueInMainThread([self] {
                if (self->getParent()) self->startTutorial();
            });
        }
        return true;
    }

    void onCursorFx(float dt) {
        if (!m_cursorGlow || m_closing || !m_mainLayer) return;
        CCPoint mouse = m_mainLayer->convertToNodeSpace(geode::cocos::getMousePos());
#ifdef GEODE_IS_WINDOWS
        {
            // the website bursts sparks at every click; the buttons swallow the touch, so the mouse button is read here instead
            bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
            if (down && !m_mouseWasDown) clickBurst(mouse);
            m_mouseWasDown = down;
        }
#endif
        if (!m_mouseSeen) {
            m_mouseSeen = true;
            m_lastMouse = mouse;
            m_cursorGlow->setPosition(mouse);
        }
        CCPoint at = m_cursorGlow->getPosition();
        float ease = std::min(1.f, dt * 9.f);
        m_cursorGlow->setPosition({ at.x + (mouse.x - at.x) * ease, at.y + (mouse.y - at.y) * ease });
        m_trailClock += dt;
        float moved = std::hypot(mouse.x - m_lastMouse.x, mouse.y - m_lastMouse.y);
        if (moved > 4.f && m_trailClock >= 0.03f && !m_trail.empty()) {
            m_trailClock = 0.f;
            m_lastMouse = mouse;
            auto* spark = m_trail[m_trailNext];
            m_trailNext = (m_trailNext + 1) % m_trail.size();
            auto unit = [] { return static_cast<float>(std::rand() % 1000) / 1000.f; };
            float size = 0.10f + 0.09f * unit();
            spark->stopAllActions();
            spark->setPosition(mouse);
            spark->setScale(size);
            spark->setOpacity(215);
            spark->setColor(unit() < 0.5f ? ccColor3B { 255, 112, 204 } : ccColor3B { 255, 214, 244 });
            spark->runAction(CCSpawn::create(CCFadeTo::create(0.55f, 0), CCScaleTo::create(0.55f, size * 0.2f),
                CCMoveBy::create(0.55f, { (unit() - 0.5f) * 14.f, -6.f - unit() * 10.f }), nullptr));
        }
    }

    void keyDown(enumKeyCodes key, double p1) override {
        if (m_captureKeyIndex >= 0) {
            acceptCapturedKey(key);
            return;
        }
        if (key == KEY_Tab && !m_searchSuggestion.empty() && m_searchMode) {
            onSearchHint(nullptr);   // v1.64.1: Tab takes the grey suggestion
            return;
        }
        if (m_calib && m_calib->running() && !m_helpOpen && HexField::isJump(key)) {   // (the calibration: your jump key)
            m_calib->key(true);
            return;
        }
        if (key == KEY_F1) {   // v1.82.2: the eye button's key
            toggleUi();
            return;
        }
        if (key == KEY_Escape) {
            if (m_helpOpen) onHelpClose(nullptr);
            else if (m_infoOpen >= 0) {   // the changelog first, the menu after it
                hideInfo(m_infoOpen);
                m_infoOpen = -1;
            }
            else onClose(nullptr);
            return;
        }
        CCLayer::keyDown(key, p1);
    }

    void keyUp(enumKeyCodes key, double p1) override {
        if (m_calib && m_calib->running() && HexField::isJump(key)) {
            m_calib->key(false);
            return;
        }
        CCLayer::keyUp(key, p1);
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 1, true);
    }

public:
    void show() {
        auto win = CCDirector::get()->getWinSize();
        float scale = std::min(win.width / MENU_WIDTH, win.height / MENU_HEIGHT);
        m_scaleX = scale;
        m_scaleY = scale;
        m_mainLayer->stopAllActions();
        m_mainLayer->setScaleX(m_scaleX);
        m_mainLayer->setScaleY(m_scaleY);
        m_openPosition = CCPoint{ (win.width - MENU_WIDTH * scale) / 2.f,
            (win.height - MENU_HEIGHT * scale) / 2.f };
        m_mainLayer->setPosition(m_openPosition);
    }

    static constexpr float MENU_WIDTH = 1180.f;
    static constexpr float MENU_HEIGHT = 680.f;
    static constexpr float STUDIO_PAGE_HEIGHT = 3458.f;
    static constexpr float MODE_PAGE_HEIGHT = 1610.f;   // v1.63.0: + the release ticks (moved here from the orb page)
    static constexpr float KEY_PAGE_HEIGHT = 1492.f;
    static constexpr float LANG_PAGE_HEIGHT = 1100.f;
    static constexpr float ORB_PAGE_HEIGHT = 1290.f;
    static constexpr float GAP_PAGE_HEIGHT = 744.f;
    static constexpr float FUN_PAGE_HEIGHT = 1500.f;
    static constexpr float DISPLAY_PAGE_HEIGHT = 860.f;
    static constexpr float GRAPH_PAGE_HEIGHT = 760.f;
    static constexpr int TAB_COUNT = 24;   // v1.66.0: + HOME (22), v1.0.19: + LATE CLICK (23)
    static constexpr int SHOWN_TABS = 22;
    static constexpr float CONFIG_PANEL_X = 1020.f;   // the page builders' own middle: rows are placed 146 points left and right of it
    static constexpr float SETTINGS_W = 292.f;        // the width of that long column (flowCards cuts it into cards)
    static constexpr float PAGE_W = 1156.f;           // the list: three columns of cards
    static constexpr float CENTER_X = 590.f;

    static BufferMenu* create() {
        auto* ret = new BufferMenu();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    static bool isOpen() {
        return s_instance && !s_instance->m_closing;
    }

    // while the CONFIGS window is on top, nothing of the menu may react to a click (the scrolling lists would take them before the window)
    inline static bool s_inputBlocked = false;

    // a setup was applied from the CONFIGS window: show the new values
    static void refreshNow() {
        if (!s_instance || s_instance->m_closing) return;
        int tab = s_instance->m_tab;
        s_instance->selectTab(tab);
        s_instance->setInputEnabled(true);   // selectTab switches the lists on again; the block, if any, switches them off
    }

    static void blockInput(bool blocked) {
        s_inputBlocked = blocked;
        if (!s_instance || s_instance->m_closing) return;
        s_instance->setInputEnabled(true);
    }

    static void open(int retries = 0) {
        if (s_instance) {
            if (s_instance->m_closing) s_instance->reopen();
            else s_instance->onClose(nullptr);
            return;
        }
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene) return;
        // During a scene change the running scene is the transition: a menu added there is thrown away with it (the key then seemed to do
        // nothing). Try again on the next frames, for up to about a second.
        if (typeinfo_cast<CCTransitionScene*>(scene) && retries < 60) {
            queueInMainThread([retries] { open(retries + 1); });
            return;
        }
        if (auto* menu = create()) {
            s_instance = menu;
            scene->addChild(menu, 9999);
            if (s_quietOpen) {
                // built again for a theme change: in place at once (the reveal over it is the animation), no intro music
                menu->show();
                menu->placeShell();
            }
            else {
                playMenuIntro();
                menu->show();
                menu->playOpen();
            }
            s_quietOpen = false;
        }
    }

    // opened on a given tab, or switched to it when the menu is already open (the Macro tab's F3 key and pause-menu button)
    static void closeNow() {
        if (s_instance && !s_instance->m_closing) s_instance->onClose(nullptr);
    }

    static void openAt(int tab) {
        if (s_instance && !s_instance->m_closing) {
            s_instance->selectTab(tab);
            return;
        }
        open();
        if (s_instance) s_instance->selectTab(tab);
    }
};

#include "studio_ui.inc"
#include "graph_ui.inc"
#include "bands_ui.inc"
#include "term_ui.inc"
#include "clip_ui.inc"
#include "pages_ui.inc"

void openMenu() {
#ifdef GEODE_IS_MOBILE
    openMobileMenu();
    return;
#endif
    BufferMenu::open();
}

void openMenuTab(int tab) {
#ifdef GEODE_IS_MOBILE
    (void)tab;
    openMobileMenu();
    return;
#else
    BufferMenu::openAt(tab);
#endif
}

void closeMenu() {
#ifndef GEODE_IS_MOBILE
    BufferMenu::closeNow();
#endif
}

bool menuIsOpen() {
#ifdef GEODE_IS_MOBILE
    return false;
#else
    return BufferMenu::isOpen();
#endif
}

void refreshMenuPages() {
#ifndef GEODE_IS_MOBILE
    BufferMenu::refreshNow();
#endif
}

void menuApplyTheme(int index, CCPoint from) {
#ifndef GEODE_IS_MOBILE
    BufferMenu::applyTheme(std::clamp(index, 0, THEME_COUNT - 1), from);
#else
    studio.themeIndex = std::clamp(index, 0, THEME_COUNT - 1);
    Mod::get()->setSavedValue("studio-theme-id", std::string(STUDIO_THEMES[studio.themeIndex].id));
#endif
}

void menuBlockInput(bool blocked) {
#ifndef GEODE_IS_MOBILE
    BufferMenu::blockInput(blocked);
#else
    (void)blocked;
#endif
}

MenuTheme currentMenuTheme() {
    auto theme = BufferMenu::currentTheme();
    return { theme.main, theme.soft, theme.accent, theme.bg };
}

}
