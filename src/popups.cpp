#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#endif
#include "ui_kit.hpp"
#include "brand.hpp"
#include "synca.hpp"
#include "site_fx.hpp"
#include "theme_fx.hpp"
#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>
#include <cmath>
#include <random>
#include <string>

using namespace geode::prelude;

namespace synca {

// The menu key gets you out of the mod's own question window. Returns true when one was removed.
bool dismissSyncaOverlays() {
    auto* scene = CCScene::get();
    if (!scene) return false;
    bool any = false;
    if (auto* ask = scene->getChildByID("synca-ask")) {
        ask->removeFromParentAndCleanup(true);
        any = true;
    }
    return any;
}

}

namespace synca {

// fontDisplay / fontBody / fontTitle: ui_fonts.cpp (v1.66.0: your own fonts)


CCNode* makeSpaceBackdrop(float w, float h) {
    auto* root = CCNode::create();
    root->setContentSize({ w, h });
    root->ignoreAnchorPointForPosition(false);
    root->setAnchorPoint({ 0.5f, 0.5f });
    int level = std::clamp(studio.fxLevel, 0, 2);
    if (level == 0) {
        return root;
    }
    auto rnd = [](float lo, float hi) { return lo + (hi - lo) * (static_cast<float>(std::rand() % 1000) / 999.f); };
    ccBlendFunc additive = { GL_SRC_ALPHA, GL_ONE };

    for (int i = 0; i < 3; ++i) {
        if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
            glow->setBlendFunc(additive);
            glow->setColor(themeColor(i == 1 ? ccColor3B { 255, 120, 220 } : ccColor3B { 226, 60, 190 }));
            glow->setScale(std::max(w, h) * (0.55f + 0.18f * i) / std::max(1.f, glow->getContentSize().width));
            glow->setPosition({ w * (0.16f + 0.34f * i), h * (i == 1 ? 0.72f : 0.30f) });
            glow->setOpacity(static_cast<GLubyte>(54 - i * 8));
            float period = 5.f + 1.7f * i;
            glow->runAction(CCRepeatForever::create(CCSequence::create(
                CCFadeTo::create(period, static_cast<GLubyte>(22)), CCFadeTo::create(period, static_cast<GLubyte>(70)), nullptr)));
            glow->runAction(CCRepeatForever::create(CCSequence::create(
                CCMoveBy::create(period * 1.6f, { w * 0.05f, h * 0.04f }), CCMoveBy::create(period * 1.6f, { -w * 0.05f, -h * 0.04f }), nullptr)));
            root->addChild(glow, 0);
        }
    }


    int count = level == 1 ? 22 : 46;
    for (int i = 0; i < count; ++i) {
        if (auto* star = CCSprite::create("sparkle.png"_spr)) {
            star->setBlendFunc(additive);
            star->setColor(i % 4 == 0 ? ccColor3B { 255, 238, 250 } : themeColor({ 255, 130, 225 }));
            star->setScale(rnd(0.06f, 0.20f));
            star->setPosition({ rnd(0.f, w), rnd(0.f, h) });
            star->setOpacity(static_cast<GLubyte>(rnd(50.f, 200.f)));
            float twinkle = rnd(0.8f, 2.6f);
            star->runAction(CCRepeatForever::create(CCSequence::create(
                CCFadeTo::create(twinkle, static_cast<GLubyte>(30)), CCFadeTo::create(twinkle, static_cast<GLubyte>(230)), nullptr)));
            float dx = rnd(-14.f, 14.f);
            float dy = rnd(-18.f, 18.f);
            float drift = rnd(6.f, 14.f);
            star->runAction(CCRepeatForever::create(CCSequence::create(
                CCMoveBy::create(drift, { dx, dy }), CCMoveBy::create(drift, { -dx, -dy }), nullptr)));
            root->addChild(star, 1);
        }
    }
    return root;
}

namespace {
// (samples; printed by tools/make-theme-sounds.ps1)
struct SongLoop { std::string_view file; unsigned int samples; };
constexpr SongLoop LOOPS[] = { { "synca-song-afterflow.mp3", 2731355u }, { "synca-song-nightstar.mp3", 2822400u } };
struct MenuMusic : CCObject {
    enum class State { Idle, In, Playing, Out, Change } state = State::Idle;
    std::string playing;   // the file the channel plays
    bool own = false;      // it is the theme's song (not one of the two tracks)
    float fade = 1.f;      // the song alone (while one gives way to the next, the game's own music stays down)
    float level = 0.f;
    int channelId = -1;
    float gdVolume = 1.f;
    bool gdSaved = false;
    bool scheduled = false;

    static MenuMusic& get() {
        static MenuMusic* instance = new MenuMusic();
        return *instance;
    }

    FMOD::Channel* channel() {
        return channelId >= 0 ? FMODAudioEngine::sharedEngine()->channelForChannelID(channelId) : nullptr;
    }

    void apply() {
        if (auto* c = channel()) c->setVolume(level * fade * static_cast<float>(Mod::get()->getSettingValue<int64_t>("menu-music-volume")) / 100.f);
        auto* group = FMODAudioEngine::sharedEngine()->m_backgroundMusicChannel;
        if (group && gdSaved) group->setVolume(gdVolume * (1.f - level));
    }

    void update(float dt) override {
        if (state == State::In) {
            level = std::min(1.f, level + dt / 0.8f);
            fade = std::min(1.f, fade + dt / 0.8f);
            if (level >= 1.f && fade >= 1.f) state = State::Playing;
        }
        else if (state == State::Change) {
            fade = std::max(0.f, fade - dt / 0.5f);
            if (fade <= 0.f) {
                stopSong();
                start();
                state = State::In;
            }
        }
        else if (state == State::Out) {
            level = std::max(0.f, level - dt / 0.8f);
            if (level <= 0.f) {
                if (auto* c = channel()) c->setPaused(true);
                state = State::Idle;
                level = 0.f;
                auto* group = FMODAudioEngine::sharedEngine()->m_backgroundMusicChannel;
                if (group && gdSaved) group->setVolume(gdVolume);
                gdSaved = false;
                CCDirector::get()->getScheduler()->unscheduleUpdateForTarget(this);
                scheduled = false;
                return;
            }
        }
        apply();
    }

    void open() {
        if (!Mod::get()->getSettingValue<bool>("menu-intro-sound") || GameManager::get()->m_playLayer) return;
        auto* engine = FMODAudioEngine::sharedEngine();
        if (!gdSaved) {
            if (auto* group = engine->m_backgroundMusicChannel) group->getVolume(&gdVolume);
            gdSaved = true;
        }
        if (channel() && playing != wanted()) stopSong();
        if (auto* paused = channel()) paused->setPaused(false);
        else fade = 1.f;
        start();
        state = State::In;
        if (!scheduled) {
            scheduled = true;
            CCDirector::get()->getScheduler()->scheduleUpdateForTarget(this, 0, false);
        }
    }

    // THE SONG OF THE THEME (v1.0.9); the switch THEME MUSIC off, or a theme without one: the menu's own two tracks
    static std::string wanted() {
        auto const* song = STUDIO_THEMES[std::clamp(studio.themeIndex, 0, THEME_COUNT - 1)].song;
        return song && Mod::get()->getSavedValue<bool>("studio-theme-music", true) ? song : "";
    }

    void stopSong() {
        if (auto* c = channel()) c->stop();
        channelId = -1;
    }

    // another theme was chosen while the menu is open
    void follow() {
        if ((state == State::In || state == State::Playing) && playing != wanted()) state = State::Change;
        else if (state == State::Change && playing == wanted()) state = State::In;
    }

    void start() {
        if (channel()) return;
        auto* engine = FMODAudioEngine::sharedEngine();
        playing = wanted();
        own = false;
        if (!playing.empty()) {
            channelId = engine->playEffect(Mod::get()->expandSpriteName(playing.c_str()).c_str(), 1.f, 0.f, 0.01f);
            if (auto* c = channel()) {
                c->setMode(FMOD_LOOP_NORMAL);
                c->setLoopCount(-1);
                // these are loops with a second round them; the others play whole and start again
                unsigned int loop = 0u;
                for (auto const& l : LOOPS) if (playing == l.file) loop = l.samples;
                if (float clip = STUDIO_THEMES[std::clamp(studio.themeIndex, 0, THEME_COUNT - 1)].clip; clip > 0.f) {
                    c->setLoopPoints(0u, FMOD_TIMEUNIT_MS, static_cast<unsigned int>(clip * 1000.f) - 1u, FMOD_TIMEUNIT_MS);
                }
                if (loop) {
                    c->setLoopPoints(44100u, FMOD_TIMEUNIT_PCM, 44100u + loop - 1u, FMOD_TIMEUNIT_PCM);
                    c->setPosition(44100u, FMOD_TIMEUNIT_PCM);
                }
                own = true;
                log::debug("menu music: {}", playing);
                return;
            }
            log::debug("menu music: {} did not start", playing);
        }
        {
            // two tracks (tools/make-menu-music.ps1), the other one at every start of the game. A second of the loop is repeated round it
            // in the file, so the loop is cut out inside: an MP3 may start a little late without a gap
            struct Track { char const* file; unsigned int samples; };
            static constexpr Track MENU_TRACKS[] = { { "synca-menu-hexnights.mp3", 3136000u }, { "synca-menu-drift.mp3", 2940000u } };
            static int const turn = [] {
                int now = static_cast<int>(Mod::get()->getSavedValue<int64_t>("menu-track-turn", 0)) & 1;
                Mod::get()->setSavedValue<int64_t>("menu-track-turn", 1 - now);
                return now;
            }();
            auto const& track = MENU_TRACKS[turn];
            channelId = engine->playEffect(Mod::get()->expandSpriteName(track.file).c_str(), 1.f, 0.f, 0.01f);
            if (auto* c = channel()) {
                c->setMode(FMOD_LOOP_NORMAL);
                c->setLoopCount(-1);
                auto points = c->setLoopPoints(44100u, FMOD_TIMEUNIT_PCM, 44100u + track.samples - 1u, FMOD_TIMEUNIT_PCM);
                c->setPosition(44100u, FMOD_TIMEUNIT_PCM);
                log::debug("menu music: {} (loop points: {})", track.file, static_cast<int>(points));
            }
            else log::debug("menu music: {} did not start", track.file);
        }
    }

    void close() {
        if (state == State::In || state == State::Playing || state == State::Change) state = State::Out;
    }};
}

void playMenuIntro() {
    if (!Mod::get()->getSavedValue<bool>("studio-menu-music", true)) return;
#ifdef GEODE_IS_MOBILE
    return;
#endif
    MenuMusic::get().open();
}

void stopMenuIntro() {
#ifdef GEODE_IS_MOBILE
    return;
#endif
    MenuMusic::get().close();
}

// v1.80.0 the bottom bar's volume slider: the mod setting changes and the music playing now follows at once
void setMenuMusicVolume(int percent) {
    Mod::get()->setSettingValue<int64_t>("menu-music-volume", std::clamp(percent, 0, 100));
    MenuMusic::get().apply();
}

}

namespace synca {

static void startFabFade(CCNode* sprite) {
    if (!sprite) return;
    sprite->stopAllActions();
    if (auto* rgba = typeinfo_cast<CCNodeRGBA*>(sprite)) rgba->setOpacity(255);
    sprite->runAction(CCSequence::create(CCDelayTime::create(3.f), CCFadeTo::create(0.5f, 0), nullptr));
}

CCMenu* makeSyncaFab(CCObject* target, SEL_MenuHandler selector) {
    auto* mark = CCSprite::create("synca-mark.png"_spr);
    if (!mark) return nullptr;
    mark->setScale(46.f / std::max(1.f, mark->getContentSize().height));
    auto* item = CCMenuItemSpriteExtra::create(mark, target, selector);
    auto* menu = CCMenu::create();
    menu->addChild(item);
    menu->setID("synca-fab");
    startFabFade(mark);
    return menu;
}

void wakeSyncaButton() {
    auto* scene = CCDirector::get()->getRunningScene();
    if (!scene) return;
    if (auto* fab = scene->getChildByIDRecursive("synca-fab")) {
        if (auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(fab->getChildren() ? fab->getChildren()->objectAtIndex(0) : nullptr)) {
            startFabFade(item->getNormalImage());
        }
    }
}

}

namespace synca {

void playUiSound(char const* file) {
#ifdef GEODE_IS_MOBILE
    (void)file;
    return;
#endif
    if (!file || !Mod::get()->getSavedValue<bool>("studio-menu-sfx", true)) return;
    FMODAudioEngine::sharedEngine()->playEffect(Mod::get()->expandSpriteName(file).c_str());
}

void playThemeSound(char const* kind, int theme) {
#ifdef GEODE_IS_MOBILE
    (void)kind;
    (void)theme;
    return;
#endif
    if (!Mod::get()->getSavedValue<bool>("studio-theme-sfx", true)) {
        playUiSound(std::string_view(kind) == "pick" ? "synca-ui-good.wav" : "synca-ui-tunnel.wav");
        return;
    }
    playUiSound(fmt::format("synca-{}-{}.mp3", kind, fx::of(theme).sound).c_str());
}

double menuSongAt(char const* file) {
#ifndef GEODE_IS_MOBILE
    auto& music = MenuMusic::get();
    auto* c = file && music.own && music.playing == file ? music.channel() : nullptr;
    bool paused = true;
    unsigned int ms = 0;
    if (c && c->getPaused(&paused) == FMOD_OK && !paused && c->getPosition(&ms, FMOD_TIMEUNIT_MS) == FMOD_OK) return ms / 1000.0;
#endif
    return -1.0;
}

void menuMusicTheme() {
#ifndef GEODE_IS_MOBILE
    MenuMusic::get().follow();
#endif
}
}
