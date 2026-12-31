#include "theme_view.hpp"
#include "engine.hpp"
#include "macro.hpp"
#include "macro_session.hpp"
#include "macro_window.hpp"
#include "ui_motion.hpp"

using namespace synca;

class $modify(BufEndLevelLayer, EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();
        mc::onComplete();
        if (!buf.usedThisAttempt) {
            return;
        }

        if (Mod::get()->getSettingValue<bool>("hide-watermark") && buf.tps == 240) {
            benchFinish();
            benchFlush();
            endAttempt();
            return;
        }
        auto win = CCDirector::get()->getWinSize();
        auto* label = CCLabelBMFont::create("The mod was on", "bigFont.fnt");
        label->setScale(0.35f);
        label->setColor({ 150, 205, 255 });
        label->setOpacity(170);
        label->setAnchorPoint({ 1.f, 1.f });
        label->setPosition({ win.width - 6.f, win.height - 4.f });
        this->addChild(label, 100);
        if (attemptStats.saves > 0) {
            auto* stats = CCLabelBMFont::create(attemptSummary().c_str(), "bigFont.fnt");
            stats->setScale(0.28f);
            stats->setColor({ 255, 190, 225 });
            stats->setOpacity(170);
            stats->setAnchorPoint({ 1.f, 1.f });
            stats->setPosition({ win.width - 6.f, win.height - 16.f });
            this->addChild(stats, 100);
        }
        benchFinish();
        benchFlush();
        endAttempt();
    }
};

class $modify(BufPauseLayer, PauseLayer) {
    struct Fields {
        int pillTheme = -1;
    };

    // MACRO and EDITOR (right edge, middle): the macro window and the path editor. v1.63.0: the Synca look (a dark painted plate, the
    // theme's colour as an edge, Synca's font, MACRO's status dot: red recording, green playing / loaded), and they follow a theme change at
    // once (the menu can be opened over the pause menu: they are built again in the new colours)
    void buildMacroPills(bool animate) {
        if (auto* old = this->getChildByID("synca-macro-pause")) old->removeFromParent();
        auto win = CCDirector::get()->getWinSize();
        constexpr float PW = 60.f, PH = 19.f;
        auto pill = [](char const* label, bool macro) {
            auto* body = CCNode::create();
            body->setContentSize({ PW, PH });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            if (auto* plate = paintedPanel(PW, PH, 7.f, GlassKind::Dark, ccc4(40, 14, 46, 248))) {
                plate->setPosition({ PW / 2.f, PH / 2.f });
                body->addChild(plate);
            }
            if (auto* edge = paintedPanel(3.f, PH - 8.f, 1.5f, GlassKind::Button, macro ? ccc4(255, 46, 166, 255) : ccc4(170, 90, 255, 255))) {
                edge->setPosition({ 6.f, PH / 2.f });
                body->addChild(edge, 1);
            }
            auto* text = synca::trLabel(label, synca::fontDisplay());
            synca::fitLabel(text, PW - (macro ? 24.f : 16.f), PH - 6.f, 0.42f, 0.28f);
            text->setPosition({ PW / 2.f + (macro ? 0.f : 3.f), PH / 2.f + 0.5f });
            body->addChild(text, 2);
            if (macro) {
                auto* dot = synca::motion::StatusDot::create([](ccColor3B& c, bool& pulse) {
                    auto s = mc::state();
                    if (s == mc::State::Recording) {
                        c = { 255, 70, 90 };
                        pulse = true;
                        return true;
                    }
                    if (s == mc::State::Playing) {
                        c = { 90, 255, 140 };
                        pulse = true;
                        return true;
                    }
                    if (!mc::macro().events.empty()) {
                        c = { 120, 255, 170 };
                        return true;
                    }
                    return false;
                }, 2.6f);
                if (dot) {
                    dot->setPosition({ PW - 9.f, PH / 2.f });
                    body->addChild(dot, 3);
                }
            }
            return body;
        };
        auto* menu = CCMenu::create();
        menu->setID("synca-macro-pause");
        menu->setPosition({ win.width - 36.f, win.height / 2.f });
        auto* macroItem = CCMenuItemExt::createSpriteExtra(pill("MACRO", true), [menu](CCMenuItemSpriteExtra* item) {
            CCPoint from = menu->convertToWorldSpace(item->getPosition());
            synca::theme::notePress(item);
            geode::queueInMainThread([from] { mc::window::open(-1, from); });
        });
        auto* editorItem = CCMenuItemExt::createSpriteExtra(pill("EDITOR", false), [](CCMenuItemSpriteExtra* item) {
            synca::theme::notePress(item);
            geode::queueInMainThread([] { mc::openEditor(); });
        });
        macroItem->setPosition({ 0.f, 12.5f });
        editorItem->setPosition({ 0.f, -12.5f });
        menu->addChild(macroItem);
        menu->addChild(editorItem);
        menu->setVisible(mc::window::pauseButtonsShown());
        this->addChild(menu, 20);
        synca::motion::Hover::attach(macroItem);
        synca::motion::Hover::attach(editorItem);
        m_fields->pillTheme = studio.themeIndex;
        if (!animate) return;
        // they slide in from the right edge
        int n = 0;
        for (auto* item : { macroItem, editorItem }) {
            CCPoint to = item->getPosition();
            item->setPosition(to + CCPoint(80.f, 0.f));
            item->runAction(CCSequence::create(CCDelayTime::create(0.04f + 0.06f * static_cast<float>(n++)), CCEaseBackOut::create(CCMoveTo::create(0.42f, to)), nullptr));
        }
    }

    void checkPillTheme(float) {
        if (m_fields->pillTheme != studio.themeIndex) buildMacroPills(false);
    }

    void customSetup() {
        PauseLayer::customSetup();
        buildMacroPills(true);
        this->schedule(schedule_selector(BufPauseLayer::checkPillTheme), 0.2f);

        if (Mod::get()->getSettingValue<bool>("show-pause-button")) {
            auto win = CCDirector::get()->getWinSize();
            auto* stageMenu = CCMenu::create();
            stageMenu->setPosition({ 0.f, 0.f });
            auto* label = CCLabelBMFont::create(stageShortText().c_str(), "chatFont.fnt");
            label->setScale(0.7f);
            label->setAnchorPoint({ 1.f, 0.5f });
            label->setPosition({ win.width - 130.f, 22.f });
            label->setTag(8801);
            this->addChild(label, 10);
            for (int dir : { -1, 1 }) {
                auto* arrow = CCLabelBMFont::create(dir < 0 ? "<" : ">", "bigFont.fnt");
                arrow->setScale(0.6f);
                auto* item = CCMenuItemSpriteExtra::create(arrow, this, menu_selector(BufPauseLayer::onStageStep));
                item->setTag(dir < 0 ? 1 : 2);
                item->setPosition({ win.width - (dir < 0 ? 100.f : 70.f), 22.f });
                stageMenu->addChild(item);
            }
            this->addChild(stageMenu, 10);
            this->schedule(schedule_selector(BufPauseLayer::updateStageLabel), 0.1f);
        }
        if (!Mod::get()->getSettingValue<bool>("show-pause-button")) {
            return;
        }
#ifdef GEODE_IS_MOBILE
        return;
#endif
        constexpr float BUTTON_W = 42.f;
        constexpr float BUTTON_H = 42.f;
        auto makeButton = [](bool pressed) -> CCNode* {
            auto* body = CCNode::create();
            if (!body) return nullptr;
            body->setContentSize({ BUTTON_W, BUTTON_H });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            if (pressed) {
                if (auto* glow = gelPanel(BUTTON_W, BUTTON_H, ccc4(150, 56, 128, 150), 12.f)) {
                    glow->setPosition({ BUTTON_W / 2.f, BUTTON_H / 2.f });
                    body->addChild(glow);
                }
            }
            if (auto* mark = CCSprite::create("synca-mark.png"_spr)) {
                auto iconSize = mark->getContentSize();
                float fitScale = std::min((BUTTON_W - 4.f) / iconSize.width,
                    (BUTTON_H - 4.f) / iconSize.height);
                mark->setScale(fitScale);
                mark->setPosition({ BUTTON_W / 2.f, BUTTON_H / 2.f });
                body->addChild(mark);
            }
            return body;
        };
        auto* button = CCMenuItemSpriteExtra::create(makeButton(false),
            makeButton(true), this, menu_selector(BufPauseLayer::onBufferMenu));
        button->m_animationEnabled = false;
        button->m_scaleMultiplier = 1.f;
        button->setScale(1.f);
        button->setContentSize({ BUTTON_W, BUTTON_H });
        auto* menu = CCMenu::create();
        menu->addChild(button);
        auto win = CCDirector::get()->getWinSize();
        menu->setPosition({ win.width - BUTTON_W / 2.f - 18.f, BUTTON_H / 2.f + 10.f });
        this->addChild(menu, 10);
    }

    void updateStageLabel(float) {
        if (auto* label = typeinfo_cast<CCLabelBMFont*>(this->getChildByTag(8801))) {
            auto text = stageShortText();
            if (text != label->getString()) {
                label->setString(text.c_str());
            }
        }
    }

    void onStageStep(CCObject* sender) {
        cycleStage(sender->getTag() == 1 ? -1 : 1);
        updateStageLabel(0.f);
    }

    void onBufferMenu(CCObject*) {
        openMenu();
    }
};

$on_mod(Loaded) {
    buf.console = Mod::get()->getSettingValue<bool>("debug-console");
    recoverGlobals();

    buf.stage = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("stage", STUDIO_STAGE_CUSTOM)), 0, STAGE_COUNT - 1);
    studio.resumeStage = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("resume-stage", STUDIO_STAGE_CUSTOM)), 0, STAGE_COUNT - 2);
    if (buf.stage != STUDIO_STAGE_OFF) {
        studio.resumeStage = buf.stage;
    }
    // v1.0.26: OFF stays OFF after a restart (it used to come back on by itself; in a level the text on the screen says so, also when it is hidden and in practice mode)

    if (!Mod::get()->getSavedValue<bool>("per-level-v262", false)) {
        Mod::get()->setSettingValue<bool>("per-level-settings", false);
        Mod::get()->setSavedValue("per-level-v262", true);
    }

    if (!Mod::get()->getSavedValue<bool>("low-latency-v260", false)) {
        Mod::get()->setSettingValue<bool>("low-latency", false);
        Mod::get()->setSavedValue("low-latency-v260", true);
    }

    if (!Mod::get()->getSavedValue<bool>("stage-bypass-reset-v1", false)) {
        Mod::get()->setSavedValue("studio-stage-bypass", false);
        Mod::get()->setSavedValue("stage-bypass-reset-v1", true);
    }
    readSettings();
    applyStage();
    log::info("buffer at the start: {}", buf.enabled ? "on" : "OFF");
#ifdef GEODE_IS_WINDOWS
    if (buf.console) {
        AllocConsole();
        FILE* out = nullptr;
        freopen_s(&out, "CONOUT$", "w", stdout);
        SetConsoleTitleW(L"\u3067\u3044\u3073\u3063\u3069 - Live Console");
    }
#endif
    if (Loader::get()->isModLoaded("syzzi.click_between_frames")) {
        say("Click Between Frames detected: mid-tick sync {}", buf.cbfSync ? "on" : "off");
    }
    if (Loader::get()->isModLoaded("square3ang.cbfextrapolate")) {
        say("CBF Extrapolate detected: visual only, predictions unaffected");
    }
    say("でいびっど {} loaded (engine v2.88). The stage key cycles: 0.5f -> 1f -> 2f -> 4f -> 6f -> 8f -> custom (per gamemode) -> off",
        Mod::get()->getVersion().toVString());
}
