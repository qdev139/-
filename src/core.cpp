#include "macro.hpp"
#include "late_save.hpp"
#include "death_log.hpp"
#include "miss_meter.hpp"
#include "stepper.hpp"
#include "features.hpp"
#include "clicksync.hpp"
#include "macro_guide.hpp"
#include "render.hpp"
#include "macro_window.hpp"
#include "macro_session.hpp"
#include "corridor.hpp"

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>

// v1.57.0: what is left of the macro engine after the macro, its editor, its window and render were removed: the physics step hook (input
// trail, frame stepper, the Experimental extras), the step an input belongs to, hidden player copies for the trail's tools, the gamemode
// names, and the frame stepper's keys and HUD. Nothing here records, plays or changes your inputs, and nothing changes the game's speed.

namespace synca::macro {

    namespace {
        CCLayer* seedLayer = nullptr;
        std::unordered_map<PlayerObject*, std::vector<CCNode*>> seedExtras;   // v1.77.3: each copy's trails and particles
        bool inStep = false;
        int stepFrame = 0;

        std::string keyOf(char const* setting) {
            auto binds = Mod::get()->getSettingValue<std::vector<Keybind>>(setting);
            return binds.empty() ? std::string("-") : binds.front().toString();
        }
    }

    PlayerObject* makeSeedPlayer(PlayLayer* layer) {
        if (!seedLayer) {
            seedLayer = CCLayer::create();
            if (!seedLayer) return nullptr;
            seedLayer->retain();
        }
        // v1.77.3: an icon puts its trails and particles into the layer it is given; they are remembered and freed with it (they stayed
        // behind before: every checkpoint copy freed while recording left its streaks in this layer, memory that only grew)
        std::unordered_set<CCNode*> before;
        if (auto* kids = seedLayer->getChildren()) {
            for (auto* n : CCArrayExt<CCNode*>(kids)) before.insert(n);
        }
        auto* p = PlayerObject::create(1, 1, layer, seedLayer, true);
        if (!p) return nullptr;
        p->retain();
        p->setVisible(false);
        auto& extras = seedExtras[p];
        extras.clear();
        if (auto* kids = seedLayer->getChildren()) {
            for (auto* n : CCArrayExt<CCNode*>(kids)) {
                if (n != p && !before.count(n)) {
                    n->retain();
                    extras.push_back(n);
                }
            }
        }
        seedLayer->addChild(p);
        return p;
    }

    void freeSeedPlayer(PlayerObject* p) {
        if (!p) return;
        std::vector<CCNode*> extras;
        if (auto it = seedExtras.find(p); it != seedExtras.end()) {
            extras = std::move(it->second);
            seedExtras.erase(it);
        }
        p->removeFromParentAndCleanup(true);
        bool gone = p->retainCount() == 1;   // only a destroyed icon gives its trails up (a live one may still draw into them)
        p->release();
        for (auto* n : extras) {
            if (gone && n->getParent() == seedLayer) n->removeFromParentAndCleanup(true);
            n->release();
        }
    }

    int frameNow(GJBaseGameLayer* layer) {
        return layer ? static_cast<int>(layer->m_gameState.m_currentProgress) : 0;
    }

    int inputFrame(GJBaseGameLayer* layer) {
        return inStep ? stepFrame : frameNow(layer);
    }

    bool insideStep() {
        return inStep;
    }

    char const* modeName(int sm) {
        static constexpr char const* NAMES[SM_COUNT] = { "CUBE", "SHIP", "BALL", "UFO", "WAVE", "ROBOT", "SPIDER", "SWING" };
        return NAMES[std::clamp(sm, 0, SM_COUNT - 1)];
    }

    void toast(std::string const& text, bool warn) {
        ::synca::notify(text, warn ? NotificationIcon::Warning : NotificationIcon::Success, 2.2f);
    }

    void refreshStepperHud(PlayLayer* layer) {
        if (!layer) return;
        auto* hud = typeinfo_cast<CCLabelBMFont*>(layer->getChildByID("synca-stepper-hud"));
        if (!hud) {
            hud = CCLabelBMFont::create("", "chatFont.fnt");
            hud->setID("synca-stepper-hud");
            hud->setScale(0.5f);
            hud->setAnchorPoint({ 0.5f, 1.f });
            auto win = CCDirector::get()->getWinSize();
            hud->setPosition({ win.width / 2.f, win.height - 6.f });
            hud->setColor({ 255, 210, 240 });
            layer->addChild(hud, 1001);
        }
        bool showLine = Mod::get()->getSavedValue<bool>("stepper-hud", true);   // the macro window (TOOLS) can hide it
        hud->setVisible(stepper && showLine);
        if (!stepper || !showLine || !layer->m_player1) return;
        auto* p = layer->m_player1;
        float pct = layer->m_levelLength > 0.f ? std::clamp(p->getPositionX() / layer->m_levelLength * 100.f, 0.f, 100.f) : 0.f;
        hud->setString(fmt::format("STEPPER  step {}  {:.2f}%  x {:.2f}  y {:.2f}  vy {:.3f}  rot {:.1f}  {}{}  1 step = 1 tick at {} TPS   [{}] forward  [{}] back  [{}] off",
            frameNow(layer), pct, p->getPositionX(), p->getPositionY(), p->m_yVelocity, p->getRotation(), modeName(studioModeOf(p)),
            p->m_vehicleSize < 1.f ? " mini" : "", buf.tps, keyOf("bind-macro-step"), keyOf("bind-macro-step-back"),
            keyOf("bind-macro-stepper")).c_str());
        hud->limitLabelWidth(CCDirector::get()->getWinSize().width - 20.f, 0.5f, 0.25f);
    }
}

class $modify(SyncaStepLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("GJBaseGameLayer::processCommands", synca::HOOK_PRIORITY);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto* play = synca::buf.simulating ? nullptr : typeinfo_cast<PlayLayer*>(this);
        if (play) {
            synca::stepper::beforeStep(play);
            synca::mc::beforeStep(play);
            synca::late::beforeStep(play);
            synca::miss::beforeStep(play);
            synca::deaths::beforeStep(play);
            synca::mc::guide::beforeStep(play);
        }
        synca::macro::inStep = play != nullptr;
        synca::macro::stepFrame = synca::macro::frameNow(this);
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        synca::macro::inStep = false;
        if (play) {
            synca::mc::afterStep(play);
            synca::late::afterStep(play);
            synca::stepper::afterStep(play);
            synca::features::afterStep(play);
            synca::corridor::record(play);   // the flying parts' floor / ceiling where you are (the ghosts use it at their place)
        }
    }
};

// Click Sync's mic and outputs are kept going every frame (it was in render.cpp's hook before)
class $modify(SyncaScheduler, CCScheduler) {
    void update(float dt) {
        // the recorder: the game moves on by exactly one video frame per frame (render.cpp)
        if (synca::render::active()) dt = synca::render::frameDt();
        else dt = synca::mc::tools::scaledDt(dt);   // the speedhack (macro window, Tools)
        CCScheduler::update(dt);
        synca::clicksync::tick();
        synca::miss::frame(dt);
        synca::late::frame(dt);   // after everything moved this frame, before it is drawn
    }
};

$on_mod(Loaded) {
    using namespace synca;
    late::load();
    mc::guide::load();
    render::load();
    // v1.0.19, once: the keys that have none any more are taken off where they still stood on the old one (a key you chose yourself stays)
    if (!Mod::get()->setSavedValue("keys-v1019", true)) {
        struct Old { char const* name; enumKeyCodes key; bool shift; };
        for (auto const& o : { Old { "bind-stage", KEY_Six, false }, { "bind-panic", KEY_F7, false }, { "bind-console", KEY_F9, false },
            { "bind-forget", KEY_F11, false }, { "bind-wave-direct", KEY_Five, false }, { "bind-macro-record", KEY_F4, false },
            { "bind-macro-play", KEY_F5, false }, { "bind-macro-editor", KEY_F2, false }, { "bind-macro-step5", KEY_V, true } }) {
            auto setting = std::dynamic_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(o.name));
            if (!setting || setting->getValue().size() != 1) continue;
            auto old = o.shift ? Keybind(o.key, KeyboardModifier::Shift) : Keybind(o.key, KeyboardModifier::None);
            if (setting->getValue().front().toString() == old.toString()) setting->setValue({});
        }
    }
    // MACRO 2.0: F3 opens the macro window
    listenForKeybindSettingPresses("bind-macro-window", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && !mc::editorOpen()) mc::window::toggle();
        return false;
    });
    listenForKeybindSettingPresses("bind-macro-editor", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && !mc::editorOpen()) mc::openEditor();
        return false;
    });
    listenForKeybindSettingPresses("bind-macro-record", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && !mc::editorOpen()) mc::toggleRecord();
        return false;
    });
    listenForKeybindSettingPresses("bind-macro-play", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && !mc::editorOpen()) mc::togglePlay();
        return false;
    });
    // the frame stepper's keys: C on / off, V one step (hold to keep going), B back, Shift+V five steps
    listenForKeybindSettingPresses("bind-macro-stepper", [](Keybind const&, bool down, bool repeat, double) {
        if (!down || repeat || menuIsOpen() || mc::editorOpen()) return false;
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer) return false;
        stepper::toggle(layer);
        return false;
    });
    listenForKeybindSettingPresses("bind-macro-step", [](Keybind const&, bool down, bool repeat, double) {
        if (repeat || (down && mc::editorOpen())) return false;
        // Shift+V is the five-step key: V must not also step on it
        if (down && CCKeyboardDispatcher::get() && CCKeyboardDispatcher::get()->getShiftKeyPressed()) return false;
        stepper::holdForward(down);
        return false;
    });
    listenForKeybindSettingPresses("bind-macro-step-back", [](Keybind const&, bool down, bool repeat, double) {
        if (repeat || (down && mc::editorOpen())) return false;
        stepper::holdBack(down);
        return false;
    });
    listenForKeybindSettingPresses("bind-macro-step5", [](Keybind const&, bool down, bool, double) {
        if (down && macro::stepper && !mc::editorOpen()) macro::stepRequests = std::min(macro::stepRequests + 5, 20);
        return false;
    });
}
