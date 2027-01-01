#pragma once

#include "local_themes.hpp"
#include <Geode/Geode.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/SliderNode.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace geode::prelude;

namespace synca {
    constexpr float TICK = 0.25f;
    constexpr float PANEL_W = 236.f;   // the terminal (terminal.cpp)
    constexpr float PANEL_H = 136.f;

    struct Stage {
        bool enabled;
        int ticksAll;
        int ticksWave;
        bool custom;
    };

    constexpr Stage STAGES[] = {
        { true, 2, 2, false },
        { true, 4, 4, false },
        { true, 8, 8, false },
        { true, 16, 8, false },
        { true, 24, 12, false },
        { true, 32, 16, false },
        { true, 0, 0, true },
        { false, 0, 0, false },
    };
    constexpr int STAGE_COUNT = sizeof(STAGES) / sizeof(STAGES[0]);

    struct QueuedInput {
        int ticksLeft;
        bool down;
        uint32_t id = 0;   // the input ledger entry of the press / release this queued edge belongs to (0 = none)
        int queuedAt = 0;  // v1.76.3 (M3): the tick it was queued (the safety gate never lets an edge wait without end)
        int planned = 0;   // the wait it was queued with (the gate measures the time past this)
        bool fresh = false;   // a press that came while another one waited: it is judged on its own when its turn comes
    };

    // INPUT LEDGER: one entry for every press and release you make, so a log shows what became of each one.
    // status: 'p' passed to the game at once, 'q' waiting in the queue, 'x' sent to the game, 'n' sent but the game was already in that
    // state (nothing to do), 'd' dropped because the queue was full, 'r' cancelled by a reset (death, pause, restart, stage change),
    // 'h' held back by something other than the queue.
    struct InputEvent {
        uint32_t id = 0;
        int capturedTick = 0;
        int targetTick = 0;
        int doneTick = -1;
        bool down = false;
        bool p2Side = false;
        char status = 'p';
        uint8_t who = 0;      // which part of the input logic decided about it, and why (click.hpp)
        std::string why;
    };
    inline std::deque<InputEvent> inputLedger;
    inline uint32_t nextInputEventId = 0;
    inline uint32_t ledgerCurrent = 0;
    inline bool ledgerCurrentDown = false;

    struct ObjSnapshot {
        GameObject* object;
        bool isActivated;
        EffectGameObject* effect;
        bool activated;
        bool byP1;
        bool byP2;
    };

    struct Buffer {
        PlayerObject* ghost1 = nullptr;
        PlayerObject* ghost2 = nullptr;
        CCLayer* ghostLayer = nullptr;
        unsigned ghostLayerBase = 0;

        CCNode* panel = nullptr;
        bool panelOpen = false;
        bool panelDirty = false;
        bool perfMode = false;
        double userBudget = 6.0;
        bool autoBudget = true;
        std::unordered_set<GameObject*> simDisabled;
        std::deque<std::string> logLines;
        uint64_t logSerial = 0;   // how many lines were ever said (the terminal shows only the new ones)

        bool simulating = false;
        bool injecting = false;
        bool ghostDied = false;
        bool ghostHitPortal = false;
        long ghostTeleports = 0;   // v1.76.3: teleports the ghost went through (portals and triggers)
        GameObject* ghostPortal = nullptr;    // the last dual / solo / teleport portal a ghost touched (the macro ghost acts on it)
        GameObject* throughKiller = nullptr;  // what a ghost that runs through hits touched first (the macro ghost's death detail)
        std::string throughNote;              // v1.63.0: the ghost's state at that hit (what it touched, its height and speed, the corridor)
        bool realInput = false;
        bool appliedInput = false;
        int spamHeldUntil = -1000000;
        bool isPlayer1 = true;
        bool injectFlip = false;
        int verifyAt = -1;
        bool verifyDown = false;
        int verifyTries = 0;

        bool enabled = true;
        bool suspended = false;   // v1.77.0 (M4): a macro session holds the buffer off for this session only (the saved stage is never touched)
        int stage = 0;
        int ticksAll = 2;
        int ticksWave = 2;

        std::deque<QueuedInput> queue;
        int shift = 0;

        float tickLength = TICK;
        int sinceInput = 999;
        int rapid = 0;
        // the rhythm of your clicks (the click graph)
        std::array<int, 7> altDownSamples{};
        std::array<int, 7> altUpSamples{};
        int altDownSampleCount = 0, altUpSampleCount = 0;
        int altDownSampleNext = 0, altUpSampleNext = 0;
        int altDownEvery = 7, altUpEvery = 7;

        bool smart = true;
        bool console = false;
        double budgetMs = 6.0;
        int groundHorizon = 130;
        int releaseShift = 0;
        int waveHorizon = 65;
        bool assumeOrbs = true;
        bool held1 = false, held2 = false;
        bool auto1 = false, auto2 = false;
        bool orbTiming = true;
        int orbClickDelay = 0;
        int autoAt1 = -1, autoAt2 = -1;
        bool orbWasTiming = false;

        bool tryBothOrbs = true;
        bool orbClick = true;
        bool touchedOrb = false;
        bool skipPress = false;
        bool runOn = false;          // a ghost run that does not stop where it stands (the hold search looks for the end of the ground)
        bool avoidMovers = true;
        bool sawMover = false;
        bool trackMovers = false;
        int dashCut = -1;         // the ghost lets go of a dash this many ticks after the press (-1 = it holds until the dash ends)
        bool dashSeen = false;    // the last ghost run dashed
        bool autoReleased = false;
        int spamStreak = 3;
        bool portalPredict = true;
        bool ghostSwitched = false;
        // v1.0.28: the ghost goes through dual portals. ghostDual: two ghosts fly now; ghostDualTo: a portal was just touched (1 = the second one comes,
        // 2 = it goes), by ghostDualBy; ghostDualPortal: the dual portal the floor and the ceiling are around
        bool ghostDualOk = false, ghostDual = false;
        int ghostDualTo = 0;
        PlayerObject* ghostDualBy = nullptr;
        GameObject* ghostDualPortal = nullptr;
        GameObject* ghostLastPortal = nullptr;
        int tps = 240;
        PlayLayer* owner = nullptr;
        bool haveStartRects = false;
        // the fewest ticks the route planners assume between two edges of yours (a human cannot click faster)
        bool learnMovers = true;
        // the last "no save" decision: when it was, and whether the best delay was at the edge of the window (see adaptiveDeath)
        int lastNoSaveTick = -1000000;
        std::string killerNote;
        bool lastNoSaveEdge = false;
        bool waveMargin = true;
        bool waveV46 = false;
        bool orbAlign = true;
        bool orbAlignGround = false;
        bool ignoreTouching = true;
        bool haveRealRect = false;
        CCRect realRect1, realRect2;
        std::unordered_set<GameObject*> harmless;
        // v1.0.28: what each icon of the ghost has used (in a dual both take the same portal, each for itself; with one list the second icon flew past it)
        std::unordered_set<GameObject*> iconUsed[2], portalUsed[2];
        bool ghostNoTape = false;   // it took a portal: the saved steps (wait_tape.cpp) end there
        int baseEscape = -1;
        int baseCrash = -1;
        bool lowLatency = false;
        bool explain = false;
        bool deathLog = false;
        bool captureKiller = false;
        bool baseTouchedDown = false;
        bool killerSeen = false;
        int killerTick = -1;
        int killerId = 0, killerType = -1;
        bool killerNoTouch = false, killerDisabled = false;
        CCRect killerRect, ghostDeathRect;
        bool robustSaves = true;
        bool practiceFix = true;   // practice_fix.cpp
        bool patternLock = true;   // (there too)
        bool fastWaveHelp = true;  // the buffer also helps fast wave clicks while the spam assist is off
        bool bestEffort = true;
        bool light = false;
        bool autoCalibrate = true;
        bool simAborted = false;
        float ghostShiftX = 0.f;
        int lateCrash = 90;
        // cube spam method: when you click a cube fast, the look-ahead is cut to your own click gap (the next click is yours, not the ghost's)
        bool cubeSpam = true;
        int cubeSpamMargin = 8;
        int cubeSpamMaxDelay = 12;
        bool predictMovers = false;
        bool shipBuffer = false;
        bool waveDirectSpam = false;
        int shipMaxDelay = 2;
        bool perfLog = false;
        int simRuns = 0;
        long simTicks = 0;
        double lastPerfMs = 0.0;
        int lastPerfRuns = 0;
        long lastPerfTicks = 0;
        bool cbfSync = true;
        float firstStep = 1.f;
        bool inRealUpdate = false;
        float tickStartX = 0.f;
        float tickDx = 0.f;
        bool autoDash = false;
        std::unordered_set<GameObject*> orbsUsed;
        bool moreTime = true;
        bool ballSmart = true;
        bool swingSmart = true;
        bool train = false;
        bool perLevel = true;
        bool heatmap = true;
        bool saveDing = true;
        CCLabelBMFont* hintLabel = nullptr;
        CCDrawNode* heatNode = nullptr;
        bool ufoSmart = true;
        bool spiderSmart = true;
        int retapAt = -1;
        bool robotSmart = true;
        bool autoNormalRuns = false;
        CCLabelBMFont* autoTag = nullptr;
        CCLabelBMFont* watermark = nullptr;
        CCDrawNode* orbDot = nullptr;
        int orbConf = 0;
        int orbConfAge = 100000;
        int orbConfShown = -1;
        int lastAppliedEdgeTick = -1000000;
        uint32_t cbfHistory = 0;
        int cbfSeen = 0;
        int attemptTick = 0;
        CCLabelBMFont* funHud = nullptr;
        CCLabelBMFont* funFlash = nullptr;
        CCLabelBMFont* nextModeLabel = nullptr;
        int autoTagLast = -1000000;
        bool usedThisAttempt = false;
        bool learn = true;
        bool fullState = true;
        int orbWindow = 16;
        int simTick = 0;
        int firstOrbTick = -1;
        int lastOrbTick = -1;
        GameObject* firstRing = nullptr;   // the orb touched first in a ghost run (never read, only compared), its kind and the last tick inside it
        GameObjectType firstRingType = GameObjectType::Solid;
        int firstRingLeave = -1;
        bool orbAfterFirst = false;
        bool laterOrbTouched = false;
        int orbUsedTick = -1;
        RingObject* firstUsedRing = nullptr;
        bool orbSafety = true;
        bool orbSafetyTouching = false;
        bool driftCheck = false;
        std::vector<CCPoint>* recordPath = nullptr;
        std::vector<CCPoint>* recordPath2 = nullptr;   // Player 2's ghost, x = -1 while there is none
        std::vector<char>* recordGround = nullptr;   // Player 1's on-ground flag per tick (the ledge probe)
        int* recordPathCollision = nullptr;
        bool recordThroughHits = false;
        std::vector<int> const* routeEdges = nullptr;
        // the time budget of a route that is planned beside your clicks (PathTimeScope, engine.hpp)
        bool pathTimed = false;
        bool pathAborted = false;
        double pathBudgetMs = 0.0;
        std::chrono::steady_clock::time_point pathStart{};

        std::unordered_set<GameObject*> simUsed;
        std::vector<ObjSnapshot> snapshots;
    };

    inline Buffer buf;

#include "synca_state.hpp"

    struct P2State {
        bool active = false;
        bool needsReset = true;
    };

    inline P2State g_p2;

    constexpr int STUDIO_STAGE_OFF = STAGE_COUNT - 1;
    constexpr int STUDIO_STAGE_CUSTOM = 6;

    inline std::string cbfStatusText() {
        if (buf.cbfSeen < 3) {
            return "CBF ?";
        }
        uint32_t mask = buf.cbfSeen >= 16 ? 0xFFFFu : ((1u << buf.cbfSeen) - 1u);
        int mid = static_cast<int>(std::bitset<32>(buf.cbfHistory & mask).count());
        return mid > 0 ? fmt::format("CBF ON ({}/{})", mid, buf.cbfSeen) : std::string("CBF OFF");
    }

    struct LevelSection {
        float startX = 0.f;
        float endX = 0.f;
        int mode = 0;
        float speed = 0.9f;
        bool mini = false;
        bool dual = false;
        int hazards = 0;
        int solids = 0;
        bool busy = false;
    };

    struct LevelScan {
        bool done = false;
        int tries = 0;
        unsigned pos = 0;
        unsigned total = 0;
        int objects = 0;
        int hazards = 0;
        int moving = 0;
        int toggled = 0;
        std::string summary;

        float lastX = 0.f;
        bool startKnown = false;
        int startMode = 0;
        float startSpeed = 0.9f;
        bool startMini = false;
        bool startDual = false;
        std::vector<std::pair<float, int>> portals;
        std::vector<uint16_t> hazardBuckets;
        std::vector<uint16_t> solidBuckets;
        std::vector<LevelSection> sections;
    };
    inline LevelScan levelScan;

    inline char const* scanModeName(int mode) {
        static constexpr char const* NAMES[SM_COUNT] = { "CUBE", "SHIP", "BALL", "UFO", "WAVE", "ROBOT", "SPIDER", "SWING" };
        return NAMES[std::clamp(mode, 0, SM_COUNT - 1)];
    }

    inline char const* scanSpeedName(float speed) {
        if (speed < 0.8f) return "0.5x";
        if (speed < 1.f) return "1x";
        if (speed < 1.2f) return "2x";
        if (speed < 1.45f) return "3x";
        return "4x";
    }

    inline std::string sectionName(LevelSection const& section) {
        return fmt::format("{} {}{}{}", scanModeName(section.mode), scanSpeedName(section.speed), section.mini ? " mini" : "",
            section.dual ? " dual" : "");
    }

    inline std::string sectionText(LevelSection const& section, float levelEnd) {
        int percent = levelEnd > 0.f ? std::clamp(static_cast<int>(section.startX / levelEnd * 100.f), 0, 100) : 0;
        return fmt::format("{}%  {}{}", percent, sectionName(section), section.busy ? "  (busy)" : "");
    }

    struct MenuTelemetry {
        int spamMoved;
        int saves;
        size_t spots;
    };

    struct MenuTheme {
        ccColor3B main, soft, accent, bg;
    };

    struct FunState {
        std::deque<int> pressTicks;
        std::deque<int> edgeTicks;
        double peakCps = 0.0;
        std::chrono::steady_clock::time_point levelStart = std::chrono::steady_clock::now();
        int attempts = 0;
        float best = 0.f;
        float bestAtAttempt = 0.f;
        bool flashedBest = false;
        bool flashedSpot = false;
        float hardestX = -1.f;
        std::vector<float> deaths;
        float lastDeath = -1.f;
        int streak = 0;
        int lastDelay = 0;
        int lastDelayTick = -1000000;
        int flashUntil = 0;
        int hudCounter = 0;
        int pressCount = 0;
        int saveCount = 0;
        int attemptSaves = 0;
        int earlySum = 0;
        double lastMs = 0.0;
        std::string lastWhy;
        int lastWhyTick = -1000000;
        std::string verdict;
        int verdictTick = -1000000;
        std::deque<int> savePcts;
    };
    inline FunState fun;

    void sayLine(std::string const& message);
    template <class... Args>
    void say(fmt::format_string<Args...> f, Args&&... args) {
        sayLine(fmt::format(f, std::forward<Args>(args)...));
    }
    // EVERY POP-UP OF SYNCA (v1.54.0) goes through here: with "Hide all messages" on (the default) nothing pops up, the text goes to the log
    inline bool messagesHidden() {
        return geode::Mod::get()->getSavedValue<bool>("hide-messages", true);
    }
    inline void notify(std::string const& text, geode::NotificationIcon icon = geode::NotificationIcon::None, float time = 2.f) {
        if (messagesHidden()) {
            sayLine(text);
            return;
        }
        geode::Notification::create(text, icon, time)->show();
    }
    int st(int ticks240);
    float stepScale();
    std::string rhythmText();
    inline int tickCount = 0;
    std::string studioAdvice();
    std::string clickListMarkdown(); // the CLICK LIST popup (engine_clicks.cpp)
    // languages (lang.cpp)
    // the order of the language list (the LANGUAGE tab shows them in this order); see lang.cpp for the codes and names
    enum UiLanguage { LANG_EN, LANG_RU, LANG_ES, LANG_PL, LANG_DE, LANG_PT, LANG_FR, LANG_ES_LA, LANG_FI, LANG_CS, LANG_UK, LANG_TR,
        LANG_SV, LANG_IT, LANG_NL, LANG_NO, LANG_DA, LANG_RO, LANG_COUNT };
    int uiLanguage();
    void setUiLanguage(int language);
    // -1 = Auto (follow the system language)
    void setUiLanguageAuto();
    bool uiLanguageIsAuto();
    char const* languageCode(int language);      // "pt-BR"
    char const* languageNative(int language);    // "Português (Brasil)"
    char const* languageEnglish(int language);   // "Portuguese (Brazil)"
    int systemLanguage();
    // how many texts of the menu a language has (its file + the built-in table), for the LANGUAGE tab
    int languageCoverage(int language);
    void forgetUiLanguage();
    bool languageNeedsExo();
    std::string trText(std::string_view english);
    // Sora's own message window (sora_popup.cpp): one button, or two with `yes` (done(true) = that one)
    void askWindow(std::string const& title, std::string const& text, std::string const& ok = "OK", std::string const& yes = "", std::function<void(bool)> done = nullptr);
    extern void (*trMissing)(std::string_view);   // (the self-test's: called with each text that has no translation)
    std::string upperText(std::string const& text);   // in capitals, by the rules of the language in use
    CCLabelBMFont* trLabel(char const* text, char const* font);
    CCLabelBMFont* trLabel(std::string const& text, char const* font);

    // TEXT THAT FITS (v1.63.0): a label made smaller to fit `width`, but never smaller than `minScale`: before that it goes on two lines
    // (split at the space nearest the middle) and fits the box `width` x `height`. No more text running out of its button or row.
    inline void fitLabel(CCLabelBMFont* label, float width, float height, float maxScale, float minScale, bool center = true) {
        if (!label) return;
        label->setScale(1.f);
        auto size = label->getContentSize();
        if (size.width <= 0.f || size.height <= 0.f) return;
        // one line: only the width limits it (as before: the buttons' text keeps its size)
        float one = std::min(maxScale, width / size.width);
        if (one >= minScale) {
            label->setScale(one);
            return;
        }
        std::string text = label->getString();
        size_t mid = text.size() / 2, best = std::string::npos;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] != ' ') continue;
            if (best == std::string::npos || (i > mid ? i - mid : mid - i) < (best > mid ? best - mid : mid - best)) best = i;
        }
        if (best == std::string::npos) {
            label->setScale(std::max(one, minScale * 0.75f));
            return;
        }
        text[best] = '\n';
        label->setString(text.c_str());
        label->setAlignment(center ? kCCTextAlignmentCenter : kCCTextAlignmentLeft);
        size = label->getContentSize();
        label->setScale(std::min({ maxScale, width / std::max(1.f, size.width), height / std::max(1.f, size.height) }));
    }

    // a text over as many lines as it needs, at one size (never squeezed until nobody can read it)
    inline void wrapLabel(CCLabelBMFont* label, float width, float scale, bool center = false) {
        if (!label) return;
        std::string text = label->getString(), out, word;
        auto wide = [&](char const* s) {
            label->setString(s);
            return label->getContentSize().width;
        };
        label->setScale(1.f);
        float room = width / std::max(0.05f, scale), space = std::max(1.f, wide("n n") - wide("nn")), line = 0.f;
        auto put = [&] {
            if (word.empty()) return;
            float w = wide(word.c_str());
            if (line > 0.f && line + space + w > room) {
                out += '\n';
                line = w;
            }
            else {
                if (line > 0.f) {
                    out += ' ';
                    line += space;
                }
                line += w;
            }
            out += word;
            word.clear();
        };
        for (char c : text) {
            if (c == ' ' || c == '\n') put();
            else word += c;
        }
        put();
        label->setString(out.c_str());
        label->setAlignment(center ? kCCTextAlignmentCenter : kCCTextAlignmentLeft);
        label->setScale(scale);
    }

    void clickStatsReset();
    std::string ghostSpeedTest();   // engine_session.cpp
    void studioNotify(std::string const& text, bool warn = false);
    void studioRememberStage();
    void studioToggle();
    void studioPanic();
    float memoryHardestX();
    void funFlash(std::string const& text);
    void funReset();
    void funOnClick(bool down);
    void funOnAttempt();
    void funOnDeath(float percent);
    void funTick(PlayLayer* layer);
    float speedPortalValue(int id);
    void applyStage();
    void readSettings();
    void resetPending();
    void resetRhythm();
    void refreshPanel();
    void refreshWatermark();
    void refreshAutoTag();
    void refreshHeatmap();
    void applyHudLayout();
    void refreshOrbDot();
    void sendButton(PlayLayer* layer, bool down);
    void saveMemory();
    void saveProfile();
    void exportConsole();
    void updateProgressStageBand(PlayLayer* layer);
    void cycleStage(int dir = 1);
    void studioSetStage(int stage);
    void studioPresetStage(int stage);   // a preset was picked: OFF stays OFF, the stage is the one that comes back with ON
    void forgetLevelMemory();
    std::string levelHardestText();
    void scanLevel(PlayLayer* layer);
    void ensureLevelScan(PlayLayer* layer);
    void requestRunCheck();
    MenuTelemetry sessionTelemetry();
    std::string stageText();
    std::string stageShortText();
    std::string statsText();

    void openMenu();
    // the Synca menu on one tab (MACRO_TAB = the Macro tab)
    void openMenuTab(int tab);
    constexpr int MACRO_TAB = 15;
    // the CONFIGS window (src/configs_ui.cpp): saved setups on this PC and the online list
    void openConfigsWindow();
    void openOnlineConfigs();   // v1.78.0: opens Sora Online (kept for the HOME card)
    void openOnlineWindow();    // Sora Online: configs, macros, buffer profiles (milestone 10)
    namespace late { void load(); std::string statusLine(); }
    // after a setup was applied from outside the menu: the open menu re-reads its sliders and switches
    void refreshMenuPages();
    // while a window sits on top of the menu, the menu's own buttons must not react to clicks that are meant for the window
    void menuBlockInput(bool blocked);
    // true while the PC menu is open (the number keys 5, 6 and 7 are also typed into its number boxes)
    bool menuIsOpen();
void closeMenu();
    void openMobileMenu();
    bool mobileMenuBlockedByGameplay();
    CCMenu* makeSyncaFab(CCObject* target, SEL_MenuHandler selector);
    void wakeSyncaButton();
    void wakeFloatButton();
    char const* fontDisplay();
    // the icon you play with for a gamemode (SM_* index), also custom ones from More Icons / a texture pack; null on a bad index
    cocos2d::CCNode* modeIconNode(int mode);
    cocos2d::CCNode* shipIconNode();   // your ship with your cube in it, seated like in the game (about 40 points wide)
    char const* fontBody();
    char const* fontTitle();
    inline std::string lowerAscii(std::string s) {
        for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }                 // v1.66.0: the logo, tab titles, section names
    void fontsRefresh();                     // make the fonts of fonts/ again (a new file chosen)
    std::string fontsStatus();
    std::filesystem::path fontsFolder();
    CCNode* makeSpaceBackdrop(float w, float h);
    // removes Synca's own full-screen screens (welcome slides, startup intro) so none of them can trap the game; true when one was removed
    bool dismissSyncaOverlays();
    // the secret button: plays the video of resources/synca-secret.bin with its sound over the whole screen (see src/secret_video.cpp)
    void playSecretVideo();
    void playMenuIntro();
    // a short interface sound from the resources (the sound button of the topbar mutes them)
    void playUiSound(char const* file);
// v1.0.9 a theme's own sound: kind "pick" (it was chosen) or "move" (the page changes); follows the switch THEME SOUNDS
void playThemeSound(char const* kind, int theme);
// the menu music follows the theme (its own song, or the two menu tracks)
void menuMusicTheme(); double menuSongAt(char const* file);   // where the menu plays this song now, in seconds (-1: it does not)
    void stopMenuIntro();
    // the menu music's volume (0..100, the mod setting menu-music-volume), applied to the music playing now
    void setMenuMusicVolume(int percent);
    MenuTheme currentMenuTheme();

inline std::vector<CCPoint> gelShape(float x, float y, float w, float h, float rTop, float rBottom) {
    rTop = std::clamp(rTop, 0.f, std::min(w, h) * 0.5f);
    rBottom = std::clamp(rBottom, 0.f, std::min(w, h) * 0.5f);
    constexpr int STEPS = 7;
    constexpr float HALF_PI = 1.5707963f;
    std::vector<CCPoint> pts;
    pts.reserve(4 * (STEPS + 1));
    auto arc = [&](float cx, float cy, float r, float start) {
        if (r < 0.5f) {
            pts.push_back({ cx, cy });
            return;
        }
        for (int i = 0; i <= STEPS; ++i) {
            float angle = start + HALF_PI * static_cast<float>(i) / STEPS;
            pts.push_back({ cx + r * std::cos(angle), cy + r * std::sin(angle) });
        }
    };

    arc(x + w - rBottom, y + rBottom, rBottom, -HALF_PI);
    arc(x + w - rTop, y + h - rTop, rTop, 0.f);
    arc(x + rTop, y + h - rTop, rTop, HALF_PI);
    arc(x + rBottom, y + rBottom, rBottom, 2.f * HALF_PI);
    return pts;
}

inline void gelPoly(CCDrawNode* draw, std::vector<CCPoint>& pts, ccColor4F color) {
    if (draw && pts.size() >= 3) {
        draw->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()), color, 0.f, { 0.f, 0.f, 0.f, 0.f });
    }
}

inline ccColor4F gelTint(ccColor4B c, float lift) {
    auto mix = [&](int v) {
        float f = v / 255.f;
        f = lift >= 0.f ? f + (1.f - f) * lift : f * (1.f + lift);
        return std::clamp(f, 0.f, 1.f);
    };
    return { mix(c.r), mix(c.g), mix(c.b), c.a / 255.f };
}

inline ccColor3B neonMix(ccColor3B a, ccColor3B b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return { static_cast<GLubyte>(a.r + (b.r - a.r) * t + 0.5f), static_cast<GLubyte>(a.g + (b.g - a.g) * t + 0.5f),
        static_cast<GLubyte>(a.b + (b.b - a.b) * t + 0.5f) };
}

inline ccColor4F neonF(ccColor3B c, float alpha = 1.f) {
    return { c.r / 255.f, c.g / 255.f, c.b / 255.f, alpha };
}

inline ccColor4F neonP(ccColor3B c, float alpha) {
    return { c.r / 255.f * alpha, c.g / 255.f * alpha, c.b / 255.f * alpha, alpha };
}

inline ccColor4F neonPremul(ccColor4F c) {
    return { c.r * c.a, c.g * c.a, c.b * c.a, c.a };
}

inline void neonDisc(CCDrawNode* draw, CCPoint centre, float radius, ccColor4F color, int segments = 14) {
    if (!draw || radius <= 0.f) return;
    std::vector<CCPoint> pts;
    pts.reserve(static_cast<size_t>(segments));
    for (int i = 0; i < segments; ++i) {
        float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
        pts.push_back({ centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle) });
    }
    draw->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()), color, 0.f, { 0.f, 0.f, 0.f, 0.f });
}

inline ccColor3B neonBody(float t) {
    struct Stop {
        float at;
        ccColor3B color;
    };
    static constexpr Stop STOPS[6] = { { 0.00f, { 12, 5, 15 } }, { 0.22f, { 30, 12, 42 } }, { 0.45f, { 62, 26, 82 } },
        { 0.70f, { 101, 28, 150 } }, { 0.88f, { 125, 14, 196 } }, { 1.00f, { 146, 2, 234 } } };
    t = std::clamp(t, 0.f, 1.f);
    for (int i = 0; i < 5; ++i) {
        if (t <= STOPS[i + 1].at) {
            float u = (t - STOPS[i].at) / (STOPS[i + 1].at - STOPS[i].at);
            return themeColor(neonMix(STOPS[i].color, STOPS[i + 1].color, u));
        }
    }
    return themeColor(STOPS[5].color);
}

inline std::vector<CCPoint> neonClipBelow(std::vector<CCPoint> const& poly, float limit) {
    std::vector<CCPoint> out;
    size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        CCPoint a = poly[i];
        CCPoint b = poly[(i + 1) % n];
        bool aIn = a.y <= limit;
        bool bIn = b.y <= limit;
        if (aIn) out.push_back(a);
        if (aIn != bIn) {
            float t = (limit - a.y) / (b.y - a.y);
            out.push_back({ a.x + (b.x - a.x) * t, limit });
        }
    }
    return out;
}

inline std::vector<CCPoint> neonClip(std::vector<CCPoint> subject, std::vector<CCPoint> const& clip) {
    for (size_t i = 0; i < clip.size() && !subject.empty(); ++i) {
        CCPoint a = clip[i];
        CCPoint b = clip[(i + 1) % clip.size()];
        auto side = [&](CCPoint p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); };
        std::vector<CCPoint> out;
        for (size_t j = 0; j < subject.size(); ++j) {
            CCPoint p = subject[j];
            CCPoint q = subject[(j + 1) % subject.size()];
            float dp = side(p);
            float dq = side(q);
            bool pIn = dp >= 0.f;
            bool qIn = dq >= 0.f;
            if (pIn) out.push_back(p);
            if (pIn != qIn) {
                float t = dp / (dp - dq);
                out.push_back({ p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t });
            }
        }
        subject = std::move(out);
    }
    return subject;
}

inline void neonFill(CCDrawNode* draw, std::vector<CCPoint> pts, ccColor4F color) {
    if (draw && pts.size() >= 3) {
        draw->drawPolygon(pts.data(), static_cast<unsigned int>(pts.size()), color, 0.f, { 0.f, 0.f, 0.f, 0.f });
    }
}

inline void neonGradient(CCDrawNode* draw, std::vector<CCPoint> const& shape, float yBottom, float yTop,
                         std::function<ccColor3B(float)> colorAt, int steps) {
    steps = std::max(1, steps);
    for (int k = 0; k < steps; ++k) {
        float t = (static_cast<float>(k) + 0.5f) / static_cast<float>(steps);
        float limit = yTop - (yTop - yBottom) * static_cast<float>(k) / static_cast<float>(steps);
        neonFill(draw, k == 0 ? shape : neonClipBelow(shape, limit), neonF(colorAt(t)));
    }
}

    inline std::string socialLink(std::string const& key) {
        std::string v = Mod::get()->getSettingValue<std::string>(key);
        if (!v.empty() && v != "https://github.com/qdev139/Synca-Input-Buffer") return v;   // (the default up to v1.0.33, now a dead page: it may be saved in the settings)
        if (key == "social-github") return "https://github.com/qdev139/-";
        if (key == "social-discord") return "https://discord.gg/GnCNT2uCZZ";
        if (key == "social-tiktok") return "https://www.tiktok.com/@synca08";
        return v;
    }
    inline std::string wrapText(char const* font, std::string const& text, float scale, float maxWidth) {
        std::string out, line;
        size_t pos = 0;
        auto widthOf = [&](std::string const& s) {
            auto* probe = CCLabelBMFont::create(s.c_str(), font);
            return probe ? probe->getContentSize().width * scale : 0.f;
        };
        while (pos <= text.size()) {
            size_t end = text.find(' ', pos);
            if (end == std::string::npos) end = text.size();
            std::string word = text.substr(pos, end - pos);
            std::string candidate = line.empty() ? word : line + " " + word;
            if (!line.empty() && widthOf(candidate) > maxWidth) {
                out += line + "\n";
                line = word;
            }
            else {
                line = candidate;
            }
            pos = end + 1;
        }
        return out + line;
    }

// ===================== THE WEBSITE'S GLASS =====================
// Copied from the website's style.css: a card is a see-through white gradient (8.5% at the top, 2.5% at the bottom) with a pink hairline
// border (rgba(255,120,200,.28)) and a light edge along the top; the big panels are the dark glass of the hero card
// (rgba(20,2,15,.78) to .55); a button is the pink gradient #ff7fd2 -> #ff2ea6 -> #c4147f on a dark lip (#7d0b50).
enum class GlassKind { Dark, Pink, Button };

// a colour with the theme applied and the alpha already multiplied in (the draw nodes blend with premultiplied colours)
inline ccColor4F glassColor(int r, int g, int b, float a) {
    auto c = themeColor({ static_cast<GLubyte>(r), static_cast<GLubyte>(g), static_cast<GLubyte>(b) });
    a = std::clamp(a, 0.f, 1.f);
    return { c.r / 255.f * a, c.g / 255.f * a, c.b / 255.f * a, a };
}

inline ccColor4F glassMix(ccColor4F a, ccColor4F b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t };
}

// fills a shape with a vertical gradient made of bands that do not overlap (a see-through colour must not be laid over itself)
inline void glassBands(CCDrawNode* d, std::vector<CCPoint> const& shape, float yBottom, float yTop, int steps, std::function<ccColor4F(float)> colorAt) {
    steps = std::max(1, steps);
    for (int k = 0; k < steps; ++k) {
        float t0 = static_cast<float>(k) / steps, t1 = static_cast<float>(k + 1) / steps;
        float top = yTop - (yTop - yBottom) * t0, bottom = yTop - (yTop - yBottom) * t1;
        std::vector<CCPoint> rect { { -10000.f, bottom }, { 10000.f, bottom }, { 10000.f, top }, { -10000.f, top } };
        neonFill(d, neonClip(shape, rect), colorAt((t0 + t1) * 0.5f));
    }
}

inline void drawGlass(CCDrawNode* d, float w, float h, float r, GlassKind kind, float alphaMul = 1.f) {
    if (!d || w < 2.f || h < 2.f) return;
    r = std::min(r, std::min(w, h) * 0.5f);
    if (kind == GlassKind::Button) {
        float lip = std::clamp(h * 0.11f, 2.f, 4.f);
        auto under = gelShape(0.f, 0.f, w, h - lip, r, r);   // the dark lip under the button (0 5px 0 #7d0b50)
        gelPoly(d, under, glassColor(125, 11, 80, 1.f));
        float fh = h - lip;
        auto face = gelShape(0.f, lip, w, fh, r, r);
        glassBands(d, face, lip, lip + fh, std::clamp(static_cast<int>(fh / 5.f), 3, 14), [&](float t) {
            // #ff7fd2 at the top, #ff2ea6 at 46%, #c4147f at the bottom
            return t < 0.46f ? glassMix(glassColor(255, 127, 210, 1.f), glassColor(255, 46, 166, 1.f), t / 0.46f)
                             : glassMix(glassColor(255, 46, 166, 1.f), glassColor(196, 20, 127, 1.f), (t - 0.46f) / 0.54f);
        });
        if (h >= 14.f) {
            d->drawSegment({ r * 0.8f, lip + fh - 1.6f }, { w - r * 0.8f, lip + fh - 1.6f }, 0.9f, glassColor(255, 255, 255, 0.55f));
            auto gloss = gelShape(2.f, lip + fh * 0.56f, w - 4.f, fh * 0.38f, std::max(1.f, r - 2.f), 2.f);
            gelPoly(d, gloss, glassColor(255, 255, 255, 0.10f));
        }
        return;
    }
    bool pink = kind == GlassKind::Pink;
    auto face = gelShape(0.f, 0.f, w, h, r, r);
    int steps = std::clamp(static_cast<int>(h / 9.f), 3, 30);
    glassBands(d, face, 0.f, h, steps, [&](float t) {
        ccColor4F top = pink ? glassColor(176, 28, 124, 0.74f * alphaMul) : glassColor(24, 3, 20, 0.80f * alphaMul);
        ccColor4F bottom = pink ? glassColor(120, 14, 86, 0.66f * alphaMul) : glassColor(18, 2, 14, 0.58f * alphaMul);
        return glassMix(top, bottom, t);
    });
    // the white veil of the card: 8.5% at the top down to 2.5%
    glassBands(d, face, 0.f, h, steps, [&](float t) {
        return glassColor(255, 255, 255, (0.085f + (0.025f - 0.085f) * t) * (pink ? 1.6f : 1.f) * alphaMul);
    });
    // the pink hairline, brighter toward the top like light on the edge of glass
    float rr = std::max(0.f, r - 0.7f);
    auto outline = gelShape(0.7f, 0.7f, w - 1.4f, h - 1.4f, rr, rr);
    for (size_t i = 0; i < outline.size(); ++i) {
        CCPoint a = outline[i], b = outline[(i + 1) % outline.size()];
        float up = std::clamp(((a.y + b.y) * 0.5f) / std::max(1.f, h), 0.f, 1.f);
        float alpha = (pink ? 0.50f : 0.30f) + 0.30f * up * up;
        d->drawSegment(a, b, 0.7f, glassColor(255, 130, 205, alpha * alphaMul));
    }
    // inset 0 1px 0 rgba(255,255,255,.1): a line of light just under the top edge
    if (w > 2.f * r + 4.f && h >= 10.f) {
        d->drawSegment({ r, h - 1.9f }, { w - r, h - 1.9f }, 0.6f, glassColor(255, 255, 255, 0.17f * alphaMul));
    }
}

// THE CANVAS (canvas.cpp): a panel painted pixel by pixel into one sprite (smooth corners, gradients, shadow, glow), cached
CCNode* paintedPanel(float w, float h, float r, GlassKind kind, ccColor4B base, float alphaMul = 1.f, bool themed = true);
// v1.81.1 the kit's stepped edges: a stretch of the left (side -1) or right (side 1) edge, y0..y1 points from the bottom, out by dx (> 0) or in (< 0)
struct EdgeStep {
    int side;
    float y0, y1, dx;
};
CCNode* paintedPanelSteps(float w, float h, float r, GlassKind kind, ccColor4B base, std::vector<EdgeStep> const& steps);
void clearPaintCache();
CCNode* themeSwatch(int index, float size, bool selected);
// 0 record, 1 assists, 2 visuals, 3 library, 4 render, 5 settings
CCNode* paintedIcon(int which, float size, ccColor3B color);
// a rounded bar with a gradient and a real soft glow (canvas.cpp; the menus' scroll bars)
CCNode* paintedCapsule(float w, float h, ccColor3B top, ccColor3B bottom, float alpha, float glow);
// the theme change (canvas.cpp): a picture of the screen now, then the new colours spreading out of `from` over it
CCNode* screenSnapshot();
void themeReveal(CCNode* snapshot, CCPoint from, int themeIndex);
void themeBurst(CCPoint at, int themeIndex);

// the panel behind a button, a row, a label: its colour says what it is (a bright one is a button, a mid one a pink glass, a dark one glass).
// Painted on the canvas (v1.48.0); the node is w x h with its anchor in the middle, children go in its own w x h space.
// v1.72.2 THE OWNER'S UI KIT: pieces cut from the owner's kit picture (panel border, menu rows, the big button, switches, slider)
inline CCTexture2D* kitArt(char const* name) {
    static std::unordered_map<std::string, CCTexture2D*> cache;
    if (auto it = cache.find(name); it != cache.end()) return it->second;
    auto path = synca::compat::resourcesDir() / name;
    std::error_code ec;
    CCTexture2D* t = nullptr;
    if (std::filesystem::exists(path, ec)) {
        t = CCTextureCache::get()->addImage(path.generic_string().c_str(), false);
        if (t) t->retain();
    }
    cache[name] = t;
    return t;
}
// v1.81.2 A NINE-SLICE OF A PAINTED PICTURE, in the picture's PIXELS: GD measures a texture in points (pixels / its texture quality), so
// caps written in pixels broke the slices on high textures (the sliders and the row boxes vanished). The caps are given in pixels here,
// `k` returns the texture's points per pixel: set the content size as (size in pixels) * k; it shows at ptPerPx points per picture pixel
inline cocos2d::extension::CCScale9Sprite* artNine(CCTexture2D* tex, float capL, float capT, float capR, float capB, float ptPerPx, float& k) {
    k = 1.f;
    if (!tex) return nullptr;
    auto size = tex->getContentSize();
    k = size.width / std::max(1.f, static_cast<float>(tex->getPixelsWide()));
    auto* nine = cocos2d::extension::CCScale9Sprite::createWithSpriteFrame(CCSpriteFrame::createWithTexture(tex, { 0.f, 0.f, size.width, size.height }),
        { capL * k, capT * k, std::max(k, size.width - (capL + capR) * k), std::max(k, size.height - (capT + capB) * k) });
    if (nine) nine->setScale(ptPerPx / k);
    return nine;
}
inline bool kitOn() { return false; }   // v1.73.1: the cut kit pieces looked broken: off (the painted UI is back)

// a kit piece stretched to w x h: `capL/capR/capT/capB` are the parts of the picture that keep their shape; `fitHeight` = the picture is
// scaled to the height (rows, buttons: only stretched sideways), otherwise the corners are scaled to the radius
inline CCNode* kitPiece(char const* name, float w, float h, float capL, float capR, float capT, float capB, bool fitHeight, float radius, GLubyte alpha) {
    auto* tex = kitArt(name);
    if (!tex || w < 2.f || h < 2.f) return nullptr;
    auto size = tex->getContentSize();
    auto* frame = CCSpriteFrame::createWithTexture(tex, { 0.f, 0.f, size.width, size.height });
    auto* nine = cocos2d::extension::CCScale9Sprite::createWithSpriteFrame(frame,
        { capL, capT, std::max(1.f, size.width - capL - capR), std::max(1.f, size.height - capT - capB) });
    if (!nine) return nullptr;
    float s;
    if (fitHeight) s = h / std::max(1.f, size.height);
    else s = std::clamp(std::max(radius, 4.f) / std::max(1.f, capL), 0.15f, 1.5f);
    s = std::min(s, std::min(w / std::max(1.f, capL + capR + 1.f), fitHeight ? s : h / std::max(1.f, capT + capB + 1.f)));
    nine->setContentSize({ w / s, h / s });
    nine->setScale(s);
    nine->setAnchorPoint({ 0.5f, 0.5f });
    nine->setOpacity(alpha);
    auto* holder = CCNode::create();
    holder->setContentSize({ w, h });
    holder->setAnchorPoint({ 0.5f, 0.5f });
    holder->ignoreAnchorPointForPosition(false);
    nine->setPosition({ w / 2.f, h / 2.f });
    holder->addChild(nine);
    return holder;
}

inline CCNode* kitPanel(float w, float h, float r, int kind, ccColor4B base) {
    // kind: 0 dark panel, 1 pink panel, 2 button
    if (kind == 2) {
        if (h <= 52.f) return kitPiece("fxart-kit-row-on.png", w, h, 12.f, 14.f, 0.f, 0.f, true, r, base.a);
        return kitPiece("fxart-kit-button.png", w, h, 14.f, 14.f, 0.f, 0.f, true, r, base.a);
    }
    if (h <= 44.f) return kitPiece("fxart-kit-row-off.png", w, h, 12.f, 14.f, 0.f, 0.f, true, r, base.a);
    return kitPiece(kind == 1 ? "fxart-kit-panel.png" : "fxart-kit-panel-dark.png", w, h, 20.f, 20.f, 20.f, 20.f, false, r, base.a);
}

inline CCNode* gelPanelGlass(float w, float h, ccColor4B base, float radius) {
    float r = radius >= 0.f ? radius : std::clamp(std::min(w, h) * 0.28f, 4.f, 13.f);
    r = std::min(r, std::min(w, h) * 0.5f);
    float v = std::max({ base.r, base.g, base.b }) / 255.f;
    GlassKind kind = v >= 0.62f ? GlassKind::Button : (v >= 0.34f ? GlassKind::Pink : GlassKind::Dark);
    if (kitOn()) {
        if (auto* k = kitPanel(w, h, r, kind == GlassKind::Button ? 2 : kind == GlassKind::Pink ? 1 : 0, base)) return k;
    }
    return paintedPanel(w, h, r, kind, base);
}

inline CCNode* gelPanelFlat(float w, float h, ccColor4B base, float radius = -1.f, bool shine = true) {
    (void)shine;
    return gelPanelGlass(w, h, base, radius);
}

// a dark plate with Sora's cut corners: it stands under the glass of a WINDOW, so the page behind does not show through its text
inline CCNode* windowPlate(float w, float h, float alpha = 0.94f) {
    float cut = 15.f, pad = 1.5f;
    CCPoint shape[6] = { { cut, h - pad }, { w - pad, h - pad }, { w - pad, cut }, { w - cut, pad }, { pad, pad }, { pad, h - cut } };
    auto ink = themeColor({ 17, 7, 27 });
    auto* dark = CCDrawNode::create();
    dark->drawPolygon(shape, 6, ccColor4F { ink.r / 255.f * alpha, ink.g / 255.f * alpha, ink.b / 255.f * alpha, alpha }, 0.f, { 0.f, 0.f, 0.f, 0.f });
    return dark;
}

inline CCNode* gelPanel(float w, float h, ccColor4B base, float radius = -1.f, bool shine = true) {
    auto* glass = gelPanelGlass(w, h, base, radius);
    // (dark and nearly solid, and as big as a window)
    if (glass && shine && base.a >= 245 && std::max({ base.r, base.g, base.b }) < 100 && w >= 300.f && h >= 180.f) glass->addChild(windowPlate(w, h), -1);
    return glass;
}

// Settings rows use translucent ink glass so the selected theme artwork remains visible behind controls.
// Very light themes switch to a soft light surface so the same dark labels stay readable.
bool inkTheme();
inline CCNode* rowDivider(float w, float h) {
    auto* node = CCNode::create();
    node->setContentSize({ w, h });
    node->ignoreAnchorPointForPosition(false);
    node->setAnchorPoint({ 0.5f, 0.5f });
    if (inkTheme()) {
        if (auto* light = gelPanel(w, h, ccc4(255, 250, 255, 255), std::min(11.f, h / 2.f), false)) {
            light->setPosition({ w / 2.f, h / 2.f });
            if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(light)) rgba->setOpacity(170);
            node->addChild(light);
            return node;
        }
    }
    float k = 1.f;
    if (auto* nine = artNine(kitArt("fxart-row-back.png"), 28.f, 28.f, 28.f, 28.f, 0.5f, k); nine && w > 30.f && h > 30.f) {
        nine->setContentSize({ w / 0.5f * k, h / 0.5f * k });
        nine->setPosition({ w / 2.f, h / 2.f });
        nine->setOpacity(80);
        node->addChild(nine);
        return node;
    }
    auto accent = themeColor({ 255, 140, 225 });
    for (int half = 0; half < 2; ++half) {
        auto* line = CCLayerGradient::create(ccc4(accent.r, accent.g, accent.b, half ? 90 : 0),
            ccc4(accent.r, accent.g, accent.b, half ? 0 : 90), { 1.f, 0.f });
        line->setContentSize({ w / 2.f - 6.f, 1.f });
        line->setPosition({ half ? w / 2.f : 6.f, -2.f });
        node->addChild(line);
    }
    return node;
}

class NeonPanel : public CCNode {
    struct Mote {
        float x, y, speed, phase, size;
    };
    float m_w = 0.f;
    float m_h = 0.f;
    int m_side = 1;
    int m_level = 1;
    std::vector<CCPoint> m_shape;
    CCDrawNode* m_fx = nullptr;
    std::vector<Mote> m_motes;
    std::vector<std::vector<CCPoint>> m_paths;
    std::vector<float> m_lengths;
    float m_time = 0.f;
    float m_accum = 0.f;

    static std::vector<CCPoint> fillet(std::vector<CCPoint> const& pts, float radius) {
        if (pts.size() < 3) return pts;
        std::vector<CCPoint> out;
        out.push_back(pts.front());
        for (size_t i = 1; i + 1 < pts.size(); ++i) {
            CCPoint p = pts[i];
            CCPoint prev = pts[i - 1];
            CCPoint next = pts[i + 1];
            float r = std::min({ radius, ccpDistance(prev, p) * 0.5f, ccpDistance(next, p) * 0.5f });
            CCPoint dirPrev = ccpNormalize(prev - p);
            CCPoint dirNext = ccpNormalize(next - p);
            CCPoint a = p + dirPrev * r;
            CCPoint b = p + dirNext * r;
            for (int k = 0; k <= 8; ++k) {
                float u = static_cast<float>(k) / 8.f;
                float inv = 1.f - u;
                out.push_back({ inv * inv * a.x + 2.f * inv * u * p.x + u * u * b.x, inv * inv * a.y + 2.f * inv * u * p.y + u * u * b.y });
            }
        }
        out.push_back(pts.back());
        return out;
    }

    CCPoint pointAt(std::vector<CCPoint> const& path, float distance) const {
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            float len = ccpDistance(path[i], path[i + 1]);
            if (distance <= len || i + 2 == path.size()) {
                float u = len > 0.001f ? std::clamp(distance / len, 0.f, 1.f) : 0.f;
                return { path[i].x + (path[i + 1].x - path[i].x) * u, path[i].y + (path[i + 1].y - path[i].y) * u };
            }
            distance -= len;
        }
        return path.empty() ? CCPoint { 0.f, 0.f } : path.back();
    }

public:
    static NeonPanel* create(float w, float h, int side, std::vector<EdgeStep> const& steps = {}) {
        auto* ret = new NeonPanel();
        if (ret->init(w, h, side, steps)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init(float w, float h, int side, std::vector<EdgeStep> const& steps) {
        if (!CCNode::init()) return false;
        m_w = w;
        m_h = h;
        m_side = side >= 0 ? 1 : -1;
        m_level = std::clamp(studio.fxLevel, 0, 2);
        this->setContentSize({ w, h });
        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({ 0.5f, 0.5f });
        float r = 20.f;
        m_shape = gelShape(0.f, 0.f, w, h, r, r);

        // Sora's popup surfaces: deep ink cards with a bright magenta hairline.
        if (auto* body = paintedPanelSteps(w, h, r, GlassKind::Dark, ccc4(18, 8, 28, 248), steps)) {
            body->setPosition({ w / 2.f, h / 2.f });
            this->addChild(body, 0);
        }
        // v1.66.0: no more vector redraw every 33 ms (the travelling outline light of the menu kit replaces the moving band and motes)
        m_level = 0;

        if (m_level >= 2) {
            uint32_t seed = static_cast<uint32_t>(w * 31.f + h * 17.f);
            auto random = [&]() {
                seed = seed * 1664525u + 1013904223u;
                return static_cast<float>(seed >> 8) / 16777216.f;
            };
            for (int i = 0; i < 9; ++i) {
                m_motes.push_back({ 14.f + random() * (w - 28.f), 10.f + random() * (h - 20.f), 4.f + random() * 7.f, random() * 6.28f, 0.8f + random() * 1.2f });
            }
        }

        redraw();
        if (m_level >= 1) {
            this->schedule(schedule_selector(NeonPanel::tick));
        }
        return true;
    }

    void tick(float dt) {
        m_time += dt;
        m_accum += dt;
        float interval = m_level >= 2 ? 0.033f : 0.05f;
        if (m_accum < interval) return;
        float step = m_accum;
        m_accum = 0.f;
        for (auto& mote : m_motes) {
            mote.y += mote.speed * step;
            if (mote.y > m_h - 8.f) mote.y = 8.f;
        }
        redraw();
    }

    void redraw() {
        // only the little motes (FULL effects): the rays, the rings and the neon traces that left the panel are gone
        if (!m_fx) return;
        m_fx->clear();
        if (m_level < 2) return;
        float t = m_time;
        // LIQUID GLASS: a soft band of light slides across the panel now and then, like a reflection on moving glass
        float cycle = std::fmod(t, 9.f);
        if (cycle < 1.7f) {
            float p = cycle / 1.7f;
            float cx = -0.3f * m_w + p * 1.6f * m_w;
            std::vector<CCPoint> band = { { cx - 30.f, 0.f }, { cx + 10.f, 0.f }, { cx + 84.f, m_h }, { cx + 44.f, m_h } };
            neonFill(m_fx, neonClip(band, m_shape), neonF(themeColor({ 255, 214, 244 }), 0.075f * std::sin(p * 3.14159f)));
        }
        ccColor3B sparkle = themeColor({ 255, 232, 255 });
        for (auto const& mote : m_motes) {
            float twinkle = 0.5f + 0.5f * std::sin(t * 1.6f + mote.phase);
            neonDisc(m_fx, { mote.x + 4.f * std::sin(t * 0.7f + mote.phase), mote.y }, mote.size * 0.6f, neonF(sparkle, 0.05f + 0.16f * twinkle), 8);
        }
    }
};

class NeonPill : public CCNode {
    float m_w = 0.f;
    float m_h = 0.f;
    int m_level = 1;
    std::vector<CCPoint> m_shape;
    CCDrawNode* m_fx = nullptr;
    float m_time = 0.f;
    float m_accum = 0.f;

public:
    static NeonPill* create(float w, float h) {
        auto* ret = new NeonPill();
        if (ret->init(w, h)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init(float w, float h) {
        if (!CCNode::init()) return false;
        m_w = w;
        m_h = h;
        m_level = std::clamp(studio.fxLevel, 0, 2);
        float r = std::min(13.f, h * 0.3f);
        m_shape = gelShape(0.f, 0.f, w, h, r, r);
        this->setContentSize({ w, h });
        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({ 0.5f, 0.5f });
        // the website's pink button: #ff7fd2 -> #ff2ea6 -> #c4147f on a dark lip, its glow and gloss painted in (canvas)
        if (auto* body = paintedPanel(w, h, r, GlassKind::Button, ccc4(255, 46, 166, 255))) {
            body->setPosition({ w / 2.f, h / 2.f });
            this->addChild(body, 0);
        }
        if (m_level >= 1) {
            m_fx = CCDrawNode::create();
            m_fx->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            this->addChild(m_fx, 1);
            this->schedule(schedule_selector(NeonPill::tick));
        }
        return true;
    }

    void tick(float dt) {
        if (!this->isVisible() || !m_fx) return;
        m_time += dt;
        m_accum += dt;
        if (m_accum < 0.033f) return;
        m_accum = 0.f;
        m_fx->clear();
        float cycle = std::fmod(m_time, m_level >= 2 ? 3.4f : 6.5f);
        if (cycle < 0.95f) {
            float progress = cycle / 0.95f;
            float cx = -0.25f * m_w + progress * 1.5f * m_w;
            std::vector<CCPoint> band = { { cx - 12.f, 0.f }, { cx + 10.f, 0.f }, { cx + 36.f, m_h }, { cx + 14.f, m_h } };
            neonFill(m_fx, neonClip(band, m_shape), neonF(themeColor({ 255, 240, 255 }), 0.24f * std::sin(progress * 3.14159f)));
        }
    }
};

}
