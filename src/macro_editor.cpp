#include "theme_view.hpp"
#include "macro.hpp"
#include "macro_autofix.hpp"
#include "macro_edit.hpp"
#include "macro_ghost.hpp"
#include "macro_session.hpp"
#include "macro_window.hpp"
#include "editor_canvas.hpp"
#include "sora_guide.hpp"
#include "ui_kit.hpp"
#include "ui_number.hpp"
#include "ui_motion.hpp"
#include "ui_art.hpp"
#include "sora_scene.hpp"
#include "ui_scroll.hpp"
#include "trigger_plan.hpp"

#include <Geode/utils/cocos.hpp>
#include <chrono>
#include <ctime>
#include <fstream>
#include <set>
#include <unordered_map>

// THE PATH EDITOR (F2, EDITOR in the pause menu or the macro window). v1.63.0: rebuilt.
//
// THE PICTURE is painted on a canvas (editor_canvas.hpp: one picture, smooth edges, a line's own overlaps never add up), and the level's
// orbs, pads and portals are the game's own: GD builds each one (GameObject::createWithKey) exactly as its editor does. The ghost's path is
// white (thick while the button is held), a press is a violet dot, a release a sky blue ring, the playhead a big ring on the path with a
// line you can drag, the ghost's death a red X. Over each measured click: its window (how many steps earlier / later still live).
//
// FREE EDITING (macro_edit.hpp): a press and a release are two edges you move on their own, anywhere; the ghost plays the order you make
// (a longer cube hold = the cube jumps again and again on its own). Click a dot: that edge; double-click: the press and its release; click
// the same spot again: the next dot under it; drag on empty space: a box. Nothing is refused but "before the start".
//
// THE GHOST runs again by itself after every edit, from its saved state before the change (macro_ghost.cpp), a few ms per frame. The right
// panel says what it is doing, where and of what it died, where it first left your recording, what you just did. Every result is written
// to editor-log.txt in Synca's save folder (so a test can be read back).
//
// MAKE PATH (v1.0.33): a path without playing the level first. The ghost flies on from the playhead as slowly as you want and takes your button
// (Space, the mouse on the picture, Up for Player 2); every press and release is written into the macro on the step it came. When it dies it
// goes back half a second (more when it dies there again) and you try from there. The whole of it is one undo.
//
// AUTOFIX (macro_autofix.hpp): from the ghost's death the last clicks before it are tried moved earlier / later, the nearest first; the
// first that lives 2 seconds past the death is offered: ACCEPT (undo works) or REJECT (looks further).

using namespace synca;
using namespace synca::mc;
namespace ec = synca::edcanvas;

namespace {

    using synca::mc::Event;   // not geode::Event
    using synca::mc::Window;

    constexpr float GROUND_Y = 90.f;
    constexpr int CONTINUE_STEPS = 480;   // AutoFix: how far past the death a fix must live (2 s at 240 TPS)
    constexpr int WINDOW_MAX = 12;        // windows: a click is tried up to this many steps earlier and later
    constexpr int WINDOW_LIVE = 240;      // ... and must live 1 s past its press
    constexpr float RIGHT_W = 152.f;
    constexpr float TOP_H = 38.f;
    constexpr float TIME_H = 34.f;        // the timeline, along the bottom
    constexpr float DOCK_H = 46.f;        // the tools, right above it

    // the look: a white path, violet presses, sky blue releases (the clicks the way the good editors draw them)
    ec::Color const C_PATH = ec::rgb(244, 242, 252);
    ec::Color const C_PATH_DEAD = ec::rgb(244, 242, 252, 0.30f);
    ec::Color const C_P2 = ec::rgb(150, 245, 235);
    ec::Color const C_OLD = ec::rgb(205, 195, 235, 0.22f);
    ec::Color const C_REC = ec::rgb(150, 150, 178, 0.40f);
    ec::Color const C_PRESS = ec::rgb(178, 124, 255);
    ec::Color const C_PRESS_P2 = ec::rgb(70, 222, 200);
    ec::Color const C_RELEASE = ec::rgb(96, 202, 255);
    ec::Color const C_RELEASE_P2 = ec::rgb(140, 240, 225);
    ec::Color const C_SEL = ec::rgb(255, 214, 92);
    ec::Color const C_DEATH = ec::rgb(255, 64, 72);
    ec::Color const C_FIX = ec::rgb(110, 255, 150);
    ec::Color const C_WINDOW = ec::rgb(110, 225, 255, 0.30f);
    ec::Color const C_TIGHT = ec::rgb(255, 80, 80, 0.45f);
    ec::Color const C_FLOOR = ec::rgb(214, 200, 255, 0.85f);
    ec::Color const C_WHITE = ec::rgb(255, 255, 255);

    ec::Color modeTint(int sm, float a = 1.f) {
        static constexpr int C[SM_COUNT][3] = { { 90, 230, 120 }, { 255, 110, 200 }, { 255, 90, 80 }, { 255, 170, 60 }, { 80, 220, 255 },
            { 240, 240, 240 }, { 190, 120, 255 }, { 255, 230, 80 } };
        sm = std::clamp(sm, 0, SM_COUNT - 1);
        return ec::rgb(C[sm][0], C[sm][1], C[sm][2], a);
    }

    int modeOfPortal(GameObjectType t) {
        using T = GameObjectType;
        switch (t) {
            case T::CubePortal: return SM_CUBE;
            case T::ShipPortal: return SM_SHIP;
            case T::BallPortal: return SM_BALL;
            case T::UfoPortal: return SM_UFO;
            case T::WavePortal: return SM_WAVE;
            case T::RobotPortal: return SM_ROBOT;
            case T::SpiderPortal: return SM_SPIDER;
            case T::SwingPortal: return SM_SWING;
            default: return -1;
        }
    }

    bool isRing(GameObjectType t) {
        using T = GameObjectType;
        return t == T::YellowJumpRing || t == T::PinkJumpRing || t == T::RedJumpRing || t == T::GravityRing || t == T::GreenRing ||
            t == T::DropRing || t == T::CustomRing || t == T::DashRing || t == T::GravityDashRing || t == T::SpiderOrb || t == T::TeleportOrb;
    }

    bool isPad(GameObjectType t) {
        using T = GameObjectType;
        return t == T::YellowJumpPad || t == T::PinkJumpPad || t == T::RedJumpPad || t == T::GravityPad || t == T::SpiderPad;
    }

    // a level object the editor shows (the game builds its picture: GameObject::createWithKey)
    struct Mark {
        float x = 0.f, y = 0.f;
        float rot = 0.f, sx = 1.f, sy = 1.f;
        bool flipX = false, flipY = false;
        int objectId = 0;
        int mode = -1;          // a gamemode portal: its gamemode
        bool orb = false;
        bool teleport = false;
        bool hasTarget = false;
        float tx = 0.f, ty = 0.f;
        bool block = false;     // v1.77.0 (M5): a collision object (block, slope, hazard, D / H / J / S block): drawn when BLOCKS is on
        bool special = false;   // a D / H / J / S block
        // v1.77.1: its shape at a far zoom (the canvas draws it where the game's picture is not shown): 0 block, 1 slope, 2 hazard
        int shape = 0;
        float bx0 = 0.f, by0 = 0.f, bx1 = 0.f, by1 = 0.f;   // its collision box (world)
        int corner = 3;         // a slope: the corner that is empty (0 bottom left, 1 bottom right, 2 top right, 3 top left)
        int tip = 0;            // a hazard: where it points (0 up, 1 right, 2 down, 3 left)
        ec::Color tint;         // the timeline's tick
    };

    // v1.77.0 (M5): the letter blocks (the same ids the ghost passes through, hooks_basegame.cpp)
    bool isLetterBlock(int id) {
        return id == 1755 || id == 1813 || id == 1829 || id == 1859;
    }

    char const* letterOf(int id) {
        switch (id) {
            case 1755: return "D block: the wave slides on blocks it touches";
            case 1813: return "J block: no auto jump on its blocks";
            case 1829: return "S block: stops dash orbs";
            case 1859: return "H block: no death on a block's underside";
            default: return "";
        }
    }

    // the editor's own log: <save>/editor-log.txt (every ghost result, so a test can be read back)
    void editorLog(std::string const& text) {
        // v1.65.0: the same line again (the panel refreshing) is not written again
        static std::string last;
        if (text == last) return;
        last = text;
        std::error_code ec;
        auto path = synca::compat::saveDir() / "editor-log.txt";
        if (std::filesystem::exists(path, ec) && std::filesystem::file_size(path, ec) > 2'000'000) std::filesystem::remove(path, ec);
        std::ofstream out(path, std::ios::app);
        if (!out) return;
        auto now = std::time(nullptr);
        std::tm local {};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        out << fmt::format("[{:02}:{:02}:{:02}] {}\n", local.tm_hour, local.tm_min, local.tm_sec, text);
    }

    // the first index whose x is at least x in a list that is mostly in x order (a plain binary search)
    template <class T, class GetX>
    size_t firstAtX(std::vector<T> const& list, float x, GetX getX) {
        size_t lo = 0, hi = list.size();
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (getX(list[mid]) < x) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }

    // a picture painted by the canvas, shown as one sprite over a rectangle of the screen (points)
    struct Surface {
        ec::Raster raster;
        CCTexture2D* tex = nullptr;
        CCSprite* sprite = nullptr;
        CCRect rect;
        float k = 2.f;   // pixels per point

        void setup(CCNode* parent, CCRect area, float pixelsPerPoint, int z) {
            rect = area;
            k = pixelsPerPoint;
            raster.resize(static_cast<int>(std::ceil(area.size.width * k)), static_cast<int>(std::ceil(area.size.height * k)));
            if (sprite) sprite->removeFromParent();
            sprite = nullptr;
            if (tex) tex->release();
            tex = new CCTexture2D();
            auto const& px = raster.bytes();
            if (!tex->initWithData(px.data(), kCCTexture2DPixelFormat_RGBA8888, static_cast<unsigned>(raster.width()), static_cast<unsigned>(raster.height()),
                    CCSize(static_cast<float>(raster.width()), static_cast<float>(raster.height())))) {
                tex->release();
                tex = nullptr;
                return;
            }
            tex->setAntiAliasTexParameters();
            sprite = CCSprite::createWithTexture(tex);
            sprite->setAnchorPoint({ 0.f, 0.f });
            sprite->setPosition(area.origin);
            sprite->setScale(CCDirector::get()->getContentScaleFactor() / k);
            sprite->setBlendFunc({ GL_ONE, GL_ONE_MINUS_SRC_ALPHA });   // the canvas is premultiplied
            parent->addChild(sprite, z);
        }

        void upload() {
            if (!tex) return;
            auto const& px = raster.bytes();
            ccGLBindTexture2D(tex->getName());
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, raster.width(), raster.height(), GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        }

        // screen points to the canvas's pixels (row 0 at the top)
        ec::Vec2 px(CCPoint screen) const {
            return { (screen.x - rect.getMinX()) * k, (rect.getMaxY() - screen.y) * k };
        }

        void release() {
            if (tex) tex->release();
            tex = nullptr;
        }
    };

    class PathEditor : public CCLayer {
    public:
        static PathEditor* s_open;

    private:
        PlayLayer* m_layer = nullptr;
        Macro m_work;
        edit::History m_history { 200 };
        edit::Clip m_clip;
        std::set<int> m_sel;
        bool m_dirty = false;
        float m_exitArmed = 0.f;
        bool m_fromMenu = false;
        bool m_fromWindow = false;
        std::string m_note;
        float m_noteTime = 0.f;

        // the ghost
        GhostRun m_ghost;
        bool m_ghostOk = false;
        std::vector<GhostSample> m_old;   // the run before the last edit, drawn faint until the new one gets there
        int m_unit = 1;
        size_t m_drawnSamples = 0;
        bool m_wasDone = false;
        bool m_logged = false;
        int m_firstEdit = 1 << 30;        // the earliest step edited since the editor opened (the ghost is compared with your recording before it)
        int m_divergeStamp = -1;
        float m_divergeDy = 0.f, m_divergeDx = 0.f;

        // the level's orbs, pads and portals (sorted by x) and their pictures in view
        std::vector<Mark> m_marks;
        std::unordered_map<size_t, CCNode*> m_live;
        float m_levelLength = 1000.f;
        size_t m_blockCount = 0;
        size_t m_liveBlocks = 0;
        bool m_showBlocks = true;
        bool m_showMovers = true;
        struct TeleLink {
            float x, y, tx, ty;
        };
        std::vector<TeleLink> m_teleTriggers;
        // v1.77.0 (M5): path pins
        int m_pinDrag = -1;
        int m_pinSel = -1;

        // the view
        CCSize m_win;
        CCRect m_canvas;
        CCPoint m_cam { 0.f, 200.f };
        float m_zoom = 0.7f;
        CCNode* m_world = nullptr;       // world space (the camera): the level's object pictures
        CCNode* m_objLayer = nullptr;
        Surface m_view, m_time;
        bool m_viewDirty = true;
        bool m_timeDirty = true;
        float m_drawWait = 0.f;
        bool m_showRecorded = true;
        bool m_showHelp = false;
        std::vector<CCLabelBMFont*> m_winLabels;
        CCLabelBMFont* m_deathLabel = nullptr;
        std::vector<std::pair<CCLabelBMFont*, int>> m_pctLabels;

        // the playhead and TEST (an icon plays the ghost's path from the playhead)
        int m_playhead = 0;
        bool m_testing = false;
        float m_testStamp = 0.f;

        // touches
        bool m_space = false, m_dragging = false, m_boxing = false, m_panning = false, m_timelineDrag = false, m_headDrag = false;
        bool m_middle = false, m_right = false;
        bool m_dragMoved = false;
        CCPoint m_touchStart, m_touchNow, m_lastMouse;
        std::vector<Event> m_dragBase;
        std::vector<int> m_dragIds;
        float m_dragStartX = 0.f;
        float m_dragPerStep = 1.3f;
        int m_dragDelta = 0;
        int m_lastPick = -1;
        float m_lastPickTime = -10.f;
        CCPoint m_lastEmpty;

        // AUTOFIX
        enum class FixState { Off, Searching, Found };
        FixState m_fix = FixState::Off;
        fix::Search m_search;
        fix::Candidate m_cand;
        std::vector<Event> m_candEvents;
        int m_candFrom = 0;
        GhostRun m_fixRun;
        bool m_fixRunning = false;
        float m_fixDeathPct = 0.f;
        int m_fixStopAt = -1;
        int m_fixRange = 300;
        int m_fixDir = 0;
        // v1.77.0 (M5 E): the candidates that lived, scored; the best is shown first (REJECT: the next best)
        struct Survivor {
            fix::Candidate cand;
            std::vector<Event> events;
            int from = 0;
            std::vector<GhostSample> samples;
            float score = 0.f;
            float shift = 0.f, part = 0.f, route = 0.f, margin = 0.f;
        };
        std::vector<Survivor> m_survivors;
        size_t m_survivorShown = 0;
        static constexpr size_t SURVIVORS_WANTED = 4;

        // WINDOWS: a click moved 1, 2, 3 ... steps earlier and later until it dies; by itself for the clicks in view when nothing else runs
        struct WinJob {
            bool active = false;
            bool automatic = false;
            std::vector<int> presses;
            size_t index = 0;
            int dir = -1;
            int k = 1;
            int early = 0, late = 0;
            bool running = false;
            int measured = 0;
        } m_winJob;
        GhostRun m_winRun;
        std::set<int> m_winTried;   // automatic measuring: the presses already measured (or tried) since the last edit

        // MAKE PATH
        bool m_making = false;
        bool m_makeKey[2] = {}, m_makeMouse = false;   // your button now
        bool m_makeTap[2] = {};                        // pressed since the last step, even when it is let go already
        bool m_makeHeld[2] = {};                       // what the macro has
        int m_makeLast[2] = { -1, -1 };                // the step of the last input: a press and its release never share one
        int m_makeStart = 0, m_makeTo = 0;             // steps
        float m_makeWait = 0.f, m_makePart = 0.f;
        float m_makeSpeed = 0.5f;
        int m_makeDied = -1, m_makeAgain = 0;          // where it died last, how often in a row there

        // the UI
        CCMenu* m_menu = nullptr;
        CCLabelBMFont* m_title = nullptr;
        CCLabelBMFont* m_status = nullptr;
        CCLabelBMFont* m_ghostText = nullptr;
        CCLabelBMFont* m_info = nullptr;
        CCLabelBMFont* m_hint = nullptr;             // what to do now, over the picture
        CCLabelBMFont* m_makeLabel = nullptr;        // MAKE PATH / STOP
        CCNode* m_icons[2][SM_COUNT] = {};           // your own icons at the playhead (the second one in a dual)
        CCLayerColor* m_barBack = nullptr;
        CCLayerColor* m_bar = nullptr;
        CCLabelBMFont* m_help = nullptr;
        CCNode* m_helpPanel = nullptr;
        CCLabelBMFont* m_fixLabel = nullptr;
        CCMenuItemSpriteExtra* m_acceptItem = nullptr;
        CCMenuItemSpriteExtra* m_deathButton = nullptr;
        CCMenuItemSpriteExtra* m_rerunButton = nullptr;
        CCMenuItemSpriteExtra* m_rejectItem = nullptr;
        PauseLayer* m_pause = nullptr;
        float m_age = 0.f;
        // v1.77.0 (M5 F / G)
        std::unordered_map<int, CCNode*> m_lit;   // the lit plate of a button that can be on
        CCNode* m_tip = nullptr;
        CCLabelBMFont* m_tipLabel = nullptr;
        CCLayerColor* m_tipBack = nullptr;
        int m_tipTag = -1;
        float m_tipHover = 0.f;
        std::vector<CCLabelBMFont*> m_pinLabels;
        synca::live::Guide* m_guide = nullptr;   // the tour on screen
        int m_tutIndex = -1;

    public:
        static void show(int retries = 0) {
            auto* layer = GameManager::get()->m_playLayer;
            auto* scene = CCDirector::get()->getRunningScene();
            if (!layer || !scene) {
                postMessage("Editor: open the level first (the ghost plays through the real level).");
                return;
            }
            if (typeinfo_cast<CCTransitionScene*>(scene)) {
                if (retries < 60) geode::queueInMainThread([retries] { show(retries + 1); });
                return;
            }
            if (s_open || scene->getChildByID("synca-path-editor")) return;
            if (state() == State::Recording || state() == State::Playing) {
                postMessage("Editor: stop the recording / playback first.");
                return;
            }
            // a macro of another level or another TPS would make the ghost play nonsense here
            auto const& loaded = mc::macro();
            if (!loaded.events.empty() && layer->m_level) {
                int id = layer->m_level->m_levelID.value();
                bool same = loaded.levelId != 0 ? loaded.levelId == id : loaded.levelName == std::string(layer->m_level->m_levelName);
                if (!same) {
                    postMessage(fmt::format("Editor: the loaded macro is for {} (id {}), not this level. Load this level's macro, or CLEAR to build a new one here.",
                        loaded.levelName, loaded.levelId));
                    return;
                }
                if (loaded.tps != buf.tps) {
                    postMessage(fmt::format("Editor: the macro was recorded at {} TPS and the game runs {} TPS: set the same TPS first.", loaded.tps, buf.tps));
                    return;
                }
            }
            bool fromMenu = menuIsOpen();
            if (fromMenu) closeMenu();
            bool fromWindow = window::isOpen();
            if (fromWindow) window::close();
            if (!layer->m_isPaused) layer->pauseGame(true);
            auto* editor = new PathEditor();
            if (editor->init(layer)) {
                editor->autorelease();
                editor->setID("synca-path-editor");
                editor->m_fromMenu = fromMenu;
                editor->m_fromWindow = fromWindow;
                scene->addChild(editor, 10600);
                s_open = editor;
                editor->start();
            }
            else {
                delete editor;
            }
        }

        ~PathEditor() override {
            m_view.release();
            m_time.release();
        }

        bool init(PlayLayer* layer) {
            if (!CCLayer::init()) return false;
            m_layer = layer;
            m_win = CCDirector::get()->getWinSize();
            m_canvas = CCRect(3.f, TIME_H + DOCK_H + 1.f, m_win.width - RIGHT_W - 7.f, m_win.height - TIME_H - DOCK_H - TOP_H - 2.f);
            m_work = mc::macro();
            if (m_work.events.empty() && m_work.name.empty()) {
                // no macro: a new one for this level, built here click by click
                m_work.levelId = layer->m_level ? layer->m_level->m_levelID.value() : 0;
                m_work.levelName = layer->m_level ? std::string(layer->m_level->m_levelName) : std::string();
                m_work.twoPlayer = layer->m_level && layer->m_level->m_twoPlayerMode;
                m_work.tps = buf.tps;
                m_work.name = (m_work.levelName.empty() ? std::string("Level") : m_work.levelName) + " (editor)";
                m_work.created = static_cast<long long>(std::time(nullptr));
            }
            m_unit = std::max(1, stepUnit(m_work));
            m_levelLength = std::max(300.f, layer->m_levelLength);
            m_fixRange = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("mc-fix-range", 300)), 1, 2000);
            m_showBlocks = Mod::get()->getSavedValue<bool>("mc-editor-blocks", true);
            m_showMovers = Mod::get()->getSavedValue<bool>("mc-editor-movers", true);
            m_fixDir = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("mc-fix-dir", 0)), 0, 2);
            m_makeSpeed = std::clamp(static_cast<float>(Mod::get()->getSavedValue<double>("mc-make-speed", 0.5)), 0.05f, 2.f);
            return true;
        }

        void registerWithTouchDispatcher() override {
            CCTouchDispatcher::get()->addTargetedDelegate(this, -540, true);
        }

        void onEnter() override {
            CCLayer::onEnter();
            geode::queueInMainThread([self = Ref(this)] {
                if (self->getParent()) geode::cocos::handleTouchPriority(self);
            });
        }

        void onExit() override {
            if (s_open == this) s_open = nullptr;
            if (m_pause) {
                m_pause->setKeyboardEnabled(true);
                m_pause->setKeypadEnabled(true);
            }
            CCLayer::onExit();
        }

        // ---------------------------------------------------------------- building

        void start() {
            this->setTouchEnabled(true);
            this->setKeypadEnabled(true);
            this->setKeyboardEnabled(true);
            this->setMouseEnabled(true);
            synca::ui::claimWheel(this);   // the wheel zooms the editor only (never a zoom mod's game zoom under it)
            if (auto* scene = CCDirector::get()->getRunningScene()) {
                m_pause = scene->getChildByType<PauseLayer>(0);
                if (m_pause) {
                    m_pause->setKeyboardEnabled(false);
                    m_pause->setKeypadEnabled(false);
                }
            }
            auto dawn = themeColor({ 74, 34, 100 }), dusk = themeColor({ 26, 12, 42 });
            auto* bg = CCLayerGradient::create(ccc4(dawn.r, dawn.g, dawn.b, 255), ccc4(dusk.r, dusk.g, dusk.b, 255));
            this->addChild(bg, -10);
            bg->setOpacity(0);
            bg->runAction(CCFadeTo::create(0.2f, 255));

            m_world = CCNode::create();
            auto* window = CCLayerColor::create(ccc4(255, 255, 255, 255), m_canvas.size.width, m_canvas.size.height);
            window->setPosition(m_canvas.origin);
            auto* clip = CCClippingNode::create(window);   // (nothing of the level shows through the panels)
            clip->addChild(m_world);
            this->addChild(clip, 0);
            m_objLayer = CCNode::create();
            m_world->addChild(m_objLayer, 1);

            // the canvases: as many pixels per point as the screen has (at most 3), so lines are as sharp as the game
            auto frame = CCEGLView::get()->getFrameSize();
            float k = std::clamp(frame.width / std::max(1.f, m_win.width), 1.f, 3.f);
            m_view.setup(this, m_canvas, k, 5);
            m_time.setup(this, CCRect(4.f, 4.f, m_win.width - 8.f, TIME_H - 8.f), k, 32);

            scanLevel();
            buildUi();
            m_ghostOk = m_ghost.begin(m_layer, m_work);
            if (!m_ghostOk) note(m_ghost.result().text());
            m_unit = std::max(1, m_ghost.unit());
            // the view starts where the first click is (or at the start)
            m_cam = CCPoint(150.f, GROUND_Y + 120.f);
            if (!m_work.events.empty()) {
                CCPoint p;
                if (posOf(m_work.events.front(), p)) m_cam = p;
                m_playhead = m_work.events.front().frame;
            }
            else if (auto* s1 = startCopy(1)) {
                m_cam = CCPoint(s1->getPositionX() + 150.f, s1->getPositionY() + 40.f);
            }
            applyCamera();
            act(m_work.events.empty() ? "A new macro for this level." : fmt::format("opened {}", m_work.name), { 200, 200, 220 });
            // v1.77.0 (M5 G): the tour, the first time the editor opens (HELP shows it again)
            if (!Mod::get()->getSavedValue<bool>("mc-editor-tour-done", false)) showTutorial(0);
            editorLog(fmt::format("OPEN {} | level {} ({}) | {} events | {} TPS | ghost: {}", m_work.name, m_work.levelName, m_work.levelId, m_work.events.size(),
                m_work.tps, m_ghostOk ? std::string("started") : m_ghost.result().text()));
            this->scheduleUpdate();
        }

        void scanLevel() {
            m_marks.clear();
            auto* objects = m_layer->m_objects;
            if (!objects) return;
            using T = GameObjectType;
            for (auto* obj : CCArrayExt<GameObject*>(objects)) {
                if (!obj) continue;
                auto t = obj->m_objectType;
                Mark k;
                k.x = obj->getPositionX();
                k.y = obj->getPositionY();
                k.rot = obj->getRotation();
                k.sx = std::abs(obj->getScaleX());
                k.sy = std::abs(obj->getScaleY());
                k.flipX = obj->isFlipX();
                k.flipY = obj->isFlipY();
                k.objectId = obj->m_objectID;
                int mode = modeOfPortal(t);
                if (isRing(t)) {
                    k.orb = true;
                    k.tint = ec::rgb(255, 220, 60);
                }
                else if (isPad(t)) {
                    k.tint = ec::rgb(255, 200, 80);
                }
                else if (mode >= 0) {
                    k.mode = mode;
                    k.tint = modeTint(mode);
                }
                else if (t == T::InverseGravityPortal || t == T::NormalGravityPortal || t == T::GravityTogglePortal || t == T::MiniSizePortal ||
                    t == T::RegularSizePortal || t == T::DualPortal || t == T::SoloPortal || t == T::InverseMirrorPortal || t == T::NormalMirrorPortal) {
                    k.tint = ec::rgb(200, 200, 230);
                }
                else if (t == T::TeleportPortal) {
                    k.teleport = true;
                    k.tint = ec::rgb(200, 120, 255);
                    if (auto* tp = typeinfo_cast<TeleportPortalObject*>(obj); tp && tp->m_orangePortal) {
                        k.hasTarget = true;
                        k.tx = tp->m_orangePortal->getPositionX();
                        k.ty = tp->m_orangePortal->getPositionY();
                    }
                }
                else if (speedPortalValue(obj->m_objectID) > 0.f) {
                    k.tint = ec::rgb(120, 255, 140);
                }
                else if (isLetterBlock(obj->m_objectID)) {
                    k.block = k.special = true;
                    k.tint = ec::rgb(255, 255, 255);
                }
                else if ((t == T::Solid || t == T::Slope || t == T::Hazard || t == T::AnimatedHazard) && !obj->m_isNoTouch) {
                    // v1.77.0 (M5): the level's collision (the game's own pictures, only near the view and only with BLOCKS on)
                    k.block = true;
                    k.tint = t == T::Hazard || t == T::AnimatedHazard ? ec::rgb(255, 90, 90) : ec::rgb(200, 200, 220);
                }
                else {
                    continue;
                }
                if (k.block) {
                    auto box = obj->getObjectRect();
                    k.bx0 = box.getMinX();
                    k.by0 = box.getMinY();
                    k.bx1 = box.getMaxX();
                    k.by1 = box.getMaxY();
                    if (k.bx1 - k.bx0 < 1.f || k.by1 - k.by0 < 1.f) {   // no box: the picture's own size
                        k.bx0 = k.x - 15.f * k.sx;
                        k.bx1 = k.x + 15.f * k.sx;
                        k.by0 = k.y - 15.f * k.sy;
                        k.by1 = k.y + 15.f * k.sy;
                    }
                    int quarter = static_cast<int>(std::lround(k.rot / 90.f));
                    if (t == T::Slope) {
                        k.shape = 1;
                        int c = k.flipX ? (k.flipY ? 1 : 2) : (k.flipY ? 0 : 3);
                        k.corner = ((c - quarter) % 4 + 4) % 4;
                    }
                    else if (t == T::Hazard || t == T::AnimatedHazard) {
                        k.shape = 2;
                        k.tip = (((k.flipY ? 2 : 0) + quarter) % 4 + 4) % 4;
                    }
                }
                m_marks.push_back(k);
                if (k.block) ++m_blockCount;
            }
            std::sort(m_marks.begin(), m_marks.end(), [](Mark const& a, Mark const& b) { return a.x < b.x; });
            // v1.77.0 (M5): teleport TRIGGERS (portals are objects above): the same list the ghost uses (trigger_plan.cpp)
            m_teleTriggers.clear();
            for (auto const& tpt : tp::teleports()) {
                if (tpt.trigger && tpt.from) m_teleTriggers.push_back({ tpt.from->getPositionX(), tpt.from->getPositionY(), static_cast<float>(tpt.x), static_cast<float>(tpt.y) });
            }
        }

        // v1.77.0 (M5): objects the level's triggers will move near the view: their path (the trigger plan the assists use)
        // v1.77.1: the WHOLE level, built once: the objects that move together (the same trigger list) are one path, drawn from their
        // centre, starting where they were when the level loaded; a trigger fires when the ghost's path reaches its x (the timing the
        // ghost really has, speed portals included)
        struct MoverPath {
            std::vector<CCPoint> pts;
            float minX = 0.f, maxX = 0.f;
            int objects = 1;
            bool vanishes = false;
        };
        std::vector<MoverPath> m_movers;
        bool m_moversBuilt = false;
        int m_moverObjects = 0;

        void buildMovers() {
            m_movers.clear();
            m_moverObjects = 0;
            m_moversBuilt = true;
            if (!tp::ready()) return;
            auto plans = tp::wholeLevel([this](double x) { return static_cast<double>(stampAtX(static_cast<float>(x))) / static_cast<double>(std::max(1, m_unit)); },
                static_cast<double>(std::max(1, m_work.tps)));
            struct Cluster {
                tp::Plan plan;
                double sx = 0.0, sy = 0.0;
                int n = 0;
            };
            std::unordered_map<uint64_t, size_t> byKey;
            std::vector<Cluster> clusters;
            for (auto& plan : plans) {
                if (plan.segs.empty()) continue;
                uint64_t h = 1469598103934665603ull;
                auto mix = [&h](int64_t v) { h = (h ^ static_cast<uint64_t>(v)) * 1099511628211ull; };
                for (auto const& s : plan.segs) {
                    mix(s.kind);
                    mix(s.start);
                    mix(s.len);
                    mix(std::llround(s.dx * 10.0));
                    mix(std::llround(s.dy * 10.0));
                    mix(std::llround(s.degrees * 10.0));
                    mix(s.hasCenter ? std::llround(s.cx) * 7 + std::llround(s.cy) : -1);
                }
                auto [it, fresh] = byKey.try_emplace(h, clusters.size());
                if (fresh) clusters.push_back({ plan, 0.0, 0.0, 0 });
                auto& c = clusters[it->second];
                c.sx += plan.x0;
                c.sy += plan.y0;
                ++c.n;
            }
            for (auto& c : clusters) {
                c.plan.x0 = c.sx / c.n;
                c.plan.y0 = c.sy / c.n;
                int first = c.plan.segs.front().start, last = first;
                for (auto const& s : c.plan.segs) last = std::max(last, std::min(s.start + s.len, s.cut));
                if (last <= first) continue;
                int stride = std::max(2, (last - first) / 120);
                MoverPath mp;
                mp.objects = c.n;
                for (int t = first - 1; t <= last + stride; t += stride) {
                    double x, y, rot, sx, sy;
                    bool off = false;
                    tp::evaluateFull(c.plan, t, x, y, rot, sx, sy, off);
                    if (off) {
                        mp.vanishes = true;
                        break;
                    }
                    CCPoint q { static_cast<float>(x), static_cast<float>(y) };
                    if (mp.pts.empty() || ccpDistance(q, mp.pts.back()) > 1.5f) mp.pts.push_back(q);
                }
                if (mp.pts.size() < 2) continue;
                mp.minX = mp.maxX = mp.pts.front().x;
                for (auto const& q : mp.pts) {
                    mp.minX = std::min(mp.minX, q.x);
                    mp.maxX = std::max(mp.maxX, q.x);
                }
                m_moverObjects += c.n;
                m_movers.push_back(std::move(mp));
                if (m_movers.size() >= 3000) break;
            }
            editorLog(fmt::format("MOVERS {} paths for {} objects (whole level, from {} plans)", m_movers.size(), m_moverObjects, plans.size()));
            m_viewDirty = true;
        }

        CCMenuItemSpriteExtra* button(char const* label, float w, float h, int tag, CCPoint at, ccColor4B color, int icon = -1) {
            auto* body = CCNode::create();
            body->setContentSize({ w, h });
            bool main = color.r == HOT.r && color.g == HOT.g, danger = color.r == DANGER.r && color.g == DANGER.g;
            if (auto* panel = synca::live::hexBar(w, h, main ? synca::live::PILL : synca::live::GLASS)) {
                panel->setPosition({ w / 2.f, h / 2.f });
                body->addChild(panel);
            }
            if (tag == TAG_BLOCKS || tag == TAG_MOVERS || tag == TAG_RECORDED) {
                if (auto* lit = synca::live::hexBar(w, h, synca::live::PILL)) {
                    lit->setPosition({ w / 2.f, h / 2.f });
                    body->addChild(lit, 1);
                    m_lit[tag] = lit;
                }
            }
            bool tall = icon >= 0 && h > 30.f;
            auto* title = trLabel(label, fontDisplay());
            title->limitLabelWidth(w - (tall ? 22.f : std::min(12.f, h * 0.55f)), tall ? 0.4f : std::min(0.36f, h / 42.f), 0.12f);
            title->setPosition({ w / 2.f, tall ? h * 0.28f : h / 2.f + 0.5f });
            if (danger) title->setColor({ 255, 150, 170 });
            body->addChild(title, 2);
            if (tall) {
                auto* pic = synca::kit::icon(icon, 16.f, { 255, 240, 252 });
                pic->setPosition({ w / 2.f, h * 0.66f });
                body->addChild(pic, 2);
                m_makeLabel = title;
            }
            auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(PathEditor::onButton));
            synca::motion::Hover::attach(item, 1.05f);
            item->setTag(tag);
            item->setPosition(at);
            m_menu->addChild(item);
            enter(item, 0.04f + 0.012f * static_cast<float>(m_menu->getChildrenCount()));
            return item;
        }
        // in from the edge it belongs to (right panel, top bar, tools and timeline), easing back out past its place
        void enter(CCNode* node, float delay) {
            if (!node) return;
            CCPoint to = node->getPosition();
            CCPoint off;
            if (to.x > m_win.width - RIGHT_W - 8.f) off = CCPoint(190.f, 0.f);
            else if (to.y > m_win.height - TOP_H - 6.f) off = CCPoint(0.f, 60.f);
            else if (to.y < TIME_H + DOCK_H) off = CCPoint(0.f, -90.f);
            else return;
            node->setPosition(to + off);
            node->runAction(CCSequence::create(CCDelayTime::create(delay), CCEaseBackOut::create(CCMoveTo::create(0.42f, to)), nullptr));
        }

        enum Tag {
            TAG_MINUS = 1, TAG_PLUS, TAG_ADD, TAG_DELETE, TAG_UNDO, TAG_REDO, TAG_TEST, TAG_FIX, TAG_SAVE, TAG_EXIT,
            TAG_HOLD_MINUS, TAG_HOLD_PLUS, TAG_COPY, TAG_PASTE, TAG_RERUN, TAG_KEYS, TAG_RECORDED, TAG_ACCEPT, TAG_REJECT,
            TAG_DIR, TAG_FIT, TAG_WINDOW, TAG_WINDOWS, TAG_DEATH, TAG_PAIR,
            // v1.77.0 (M5)
            TAG_ZOOM_IN, TAG_ZOOM_OUT, TAG_START, TAG_END, TAG_BLOCKS, TAG_MOVERS, TAG_PIN, TAG_TUTORIAL,
            // v1.77.1
            TAG_ROUTE, TAG_ROUTE_CLEAR,
            TAG_MAKE
        };
        static constexpr ccColor4B HOT { 204, 56, 172, 255 }, TOOL { 86, 32, 80, 255 }, DANGER { 150, 30, 60, 255 };

        // v1.77.0 (M5 F): what every button does, shown when the mouse rests on it
        static char const* tooltipOf(int tag) {
            switch (tag) {
                case TAG_MAKE: return "Fly on from the playhead, slowly, with your own button (M): a path without playing the level first";
                case TAG_MINUS: return "Move the selected edges 1 step earlier (Left arrow)";
                case TAG_PLUS: return "Move the selected edges 1 step later (Right arrow)";
                case TAG_ADD: return "Add a click at the playhead (A; Shift+A: Player 2)";
                case TAG_DELETE: return "Delete the selection (a press takes its release)";
                case TAG_UNDO: return "Undo (Ctrl+Z)";
                case TAG_REDO: return "Redo (Ctrl+Y)";
                case TAG_HOLD_MINUS: return "Shorter hold: the release 1 step earlier (Down)";
                case TAG_HOLD_PLUS: return "Longer hold: the release 1 step later (Up)";
                case TAG_PAIR: return "Select the other half of every selected edge (P)";
                case TAG_COPY: return "Copy the selected clicks (Ctrl+C)";
                case TAG_PASTE: return "Paste at the playhead (Ctrl+V)";
                case TAG_WINDOW: return "Measure the selected click's timing window with the ghost";
                case TAG_WINDOWS: return "Measure every click's window";
                case TAG_KEYS: return "Every shortcut (F1)";
                case TAG_TEST: return "Play the ghost's path from the playhead (T / Space)";
                case TAG_FIX: return "AutoFix: find, score and preview a fix for the ghost's death (G)";
                case TAG_RECORDED: return "Show or hide your recording (grey)";
                case TAG_SAVE: return "Save the macro (Ctrl+S)";
                case TAG_EXIT: return "Leave the editor (Esc)";
                case TAG_RERUN: return "Run the ghost again from 0% (R)";
                case TAG_DEATH: return "Go to where the ghost dies (X)";
                case TAG_DIR: return "AutoFix tries: earlier + later, earlier only, later only";
                case TAG_ACCEPT: return "Apply this fix (Enter; Ctrl+Z undoes it)";
                case TAG_REJECT: return "Show the next best fix (Backspace)";
                case TAG_FIT: return "The whole level in view (F)";
                case TAG_ZOOM_IN: return "Zoom in (wheel up)";
                case TAG_ZOOM_OUT: return "Zoom out (wheel down)";
                case TAG_START: return "To the level's start (Home)";
                case TAG_END: return "To the level's end (End)";
                case TAG_BLOCKS: return "Show or hide the level's blocks, slopes, hazards and D / H / J / S blocks";
                case TAG_MOVERS: return "Show or hide where the level's triggers move objects (orange)";
                case TAG_PIN: return "Put a path pin at the playhead (I: at the mouse); drag it, Delete removes it";
                case TAG_TUTORIAL: return "The editor's tour again";
                case TAG_ROUTE: return "Fit the clicks to your route: the pins in order, the ghost tries clicks until its path passes them (K)";
                case TAG_ROUTE_CLEAR: return "Remove every pin of the route";
                default: return nullptr;
            }
        }

        static constexpr float GHOST_TEXT = 0.86f, INFO_TEXT = 0.80f, FIX_TEXT = 0.78f;
        CCLabelBMFont* panelText(float x, float y, float scale, ccColor3B color) {
            auto* label = CCLabelBMFont::create("", fontBody());   // v1.66.0: the menu's font
            label->setAlignment(kCCTextAlignmentLeft);
            label->setAnchorPoint({ 0.f, 1.f });
            label->setScale(scale);
            label->setColor(color);
            label->setPosition({ x, y });
            this->addChild(label, 31);
            enter(label, 0.06f);
            return label;
        }

        // a panel text: its lines broken to the panel's width by us (the label's own breaking spreads the lines after an empty one)
        static void setLines(CCLabelBMFont* label, std::string text, float scale) {
            while (!text.empty() && text.back() == '\n') text.pop_back();
            std::string out;
            for (size_t at = 0; at <= text.size();) {
                size_t end = std::min(text.find('\n', at), text.size());
                out += (at ? "\n" : "") + wrapText(fontBody(), text.substr(at, end - at), scale, RIGHT_W - 20.f);
                at = end + 1;
            }
            if (out != label->getString()) label->setString(out.c_str());
        }

        void buildUi() {
            m_menu = CCMenu::create();
            m_menu->setPosition({ 0.f, 0.f });
            this->addChild(m_menu, 30);
            float W = m_win.width, H = m_win.height;
            auto panel = [&](float x, float y, float w, float h) {
                if (auto* p = gelPanel(w, h, ccc4(28, 12, 32, 238), 8.f)) {
                    p->setPosition({ x + w / 2.f, y + h / 2.f });
                    this->addChild(p, 25);
                    enter(p, 0.f);
                }
            };
            panel(2.f, H - TOP_H + 2.f, W - 4.f, TOP_H - 4.f);                                 // the macro, what happens now, SAVE and EXIT
            panel(W - RIGHT_W, TIME_H + 1.f, RIGHT_W - 2.f, H - TIME_H - TOP_H - 1.f);         // the ghost, the selection, AutoFix
            panel(2.f, TIME_H + 1.f, W - RIGHT_W - 5.f, DOCK_H - 3.f);                         // the tools
            panel(2.f, 2.f, W - 4.f, TIME_H - 4.f);                                            // the timeline

            m_title = CCLabelBMFont::create("", fontDisplay());
            m_title->setAnchorPoint({ 0.f, 0.5f });
            m_title->setPosition({ 14.f, H - 12.5f });
            this->addChild(m_title, 31);
            enter(m_title, 0.05f);
            m_status = CCLabelBMFont::create("", fontBody());
            m_status->setAnchorPoint({ 0.f, 0.5f });
            m_status->setPosition({ 14.f, H - 27.f });
            this->addChild(m_status, 31);
            enter(m_status, 0.07f);

            // the right panel: the ghost (with its progress), the playhead and the selection, AutoFix
            float px = W - RIGHT_W + 10.f;
            auto* head = trLabel("GHOST", fontDisplay());
            head->setAnchorPoint({ 0.f, 0.5f });
            head->limitLabelWidth(60.f, 0.42f, 0.2f);
            head->setColor(themeColor({ 255, 186, 232 }));
            head->setPosition({ px, H - TOP_H - 12.f });
            this->addChild(head, 31);
            enter(head, 0.05f);
            m_barBack = CCLayerColor::create(ccc4(255, 255, 255, 28), RIGHT_W - 70.f, 3.f);
            m_barBack->setPosition({ px + 48.f, H - TOP_H - 13.5f });
            this->addChild(m_barBack, 31);
            m_bar = CCLayerColor::create(ccc4(255, 110, 210, 230), 1.f, 3.f);
            m_bar->setPosition({ px + 48.f, H - TOP_H - 13.5f });
            this->addChild(m_bar, 32);
            m_ghostText = panelText(px, H - TOP_H - 22.f, GHOST_TEXT, { 235, 235, 245 });
            m_deathButton = button("GO TO DEATH", 63.f, 16.f, TAG_DEATH, { px + 32.f, H - TOP_H - 82.f }, DANGER);
            m_rerunButton = button("RUN AGAIN", 63.f, 16.f, TAG_RERUN, { px + 99.f, H - TOP_H - 82.f }, TOOL);
            m_info = panelText(px, H - TOP_H - 94.f, INFO_TEXT, { 220, 220, 235 });

            struct B {
                char const* name;
                int tag;
                ccColor4B color;
            };
            // THE TOOLS: the way to a path first, then one row for the click and one for the rest
            float dock = W - RIGHT_W - 5.f, up = TIME_H + DOCK_H - 13.5f, low = TIME_H + 11.5f, mid = (up + low) / 2.f;
            button("MAKE PATH", 82.f, 38.f, TAG_MAKE, { 49.f, mid }, HOT, uiart::IC_EDITOR);
            button("TEST", 54.f, 17.f, TAG_TEST, { 121.f, up }, HOT);
            {
                synca::ui::NumberSpec spec;
                spec.min = 0.05;
                spec.max = 2.0;
                spec.step = 0.05;
                spec.big = 0.25;
                spec.decimals = 2;
                spec.unit = "x";
                auto* speed = synca::ui::NumberField::create(spec, [this] { return static_cast<double>(m_makeSpeed); }, [this](double v) {
                    m_makeSpeed = static_cast<float>(v);
                    Mod::get()->setSavedValue<double>("mc-make-speed", v);
                }, 54.f, 17.f, -545, synca::kit::numberColor());
                speed->setFont(fontDisplay(), 0.36f);
                speed->setPosition({ 121.f, low });
                this->addChild(speed, 33);
                enter(speed, 0.08f);
            }
            B tools[2][7] = { { { "ADD CLICK", TAG_ADD, HOT }, { "DELETE", TAG_DELETE, DANGER }, { "-1 TICK", TAG_MINUS, TOOL }, { "+1 TICK", TAG_PLUS, TOOL },
                                  { "HOLD -", TAG_HOLD_MINUS, TOOL }, { "HOLD +", TAG_HOLD_PLUS, TOOL }, { "PAIR", TAG_PAIR, TOOL } },
                { { "UNDO", TAG_UNDO, TOOL }, { "REDO", TAG_REDO, TOOL }, { "COPY", TAG_COPY, TOOL }, { "PASTE", TAG_PASTE, TOOL }, { "WINDOW", TAG_WINDOW, TOOL },
                    { "WINDOWS", TAG_WINDOWS, TOOL }, { "AUTOFIX", TAG_FIX, HOT } } };
            float step = (dock - 158.f) / 7.f;
            for (int row = 0; row < 2; ++row) {
                for (int i = 0; i < 7; ++i) button(tools[row][i].name, step - 3.f, 17.f, tools[row][i].tag, { 156.f + step * (static_cast<float>(i) + 0.5f), row ? low : up }, tools[row][i].color);
            }
            // the view row (over the canvas's top edge); what is shown is lit
            B view[] = { { "-", TAG_ZOOM_OUT, TOOL }, { "+", TAG_ZOOM_IN, TOOL }, { "FIT", TAG_FIT, TOOL }, { "START", TAG_START, TOOL }, { "END", TAG_END, TOOL },
                { "BLOCKS", TAG_BLOCKS, TOOL }, { "MOVERS", TAG_MOVERS, TOOL }, { "RECORDED", TAG_RECORDED, TOOL }, { "PIN", TAG_PIN, TOOL }, { "ROUTE", TAG_ROUTE, TOOL },
                { "NO PINS", TAG_ROUTE_CLEAR, TOOL } };
            float vw = std::min(40.f, (m_canvas.size.width - 8.f) / static_cast<float>(std::size(view)) - 2.f);
            float vx = m_canvas.getMinX() + 4.f + vw / 2.f;
            for (auto const& b : view) {
                button(b.name, vw, 15.f, b.tag, { vx, m_canvas.getMaxY() - 10.f }, b.color);
                vx += vw + 2.f;
            }
            // the top bar's right side
            B top[] = { { "TOUR", TAG_TUTORIAL, TOOL }, { "KEYS", TAG_KEYS, TOOL }, { "SAVE", TAG_SAVE, HOT }, { "EXIT", TAG_EXIT, DANGER } };
            float x = W - 34.f - 52.f * (static_cast<float>(std::size(top)) - 1.f);
            for (auto const& b : top) {
                button(b.name, 48.f, 20.f, b.tag, { x, H - TOP_H / 2.f }, b.color);
                x += 52.f;
            }
            // AutoFix's own controls (the right panel's bottom): its range is a number you can type or drag
            m_fixLabel = panelText(px, 110.f, FIX_TEXT, { 255, 214, 140 });
            synca::ui::NumberSpec spec;
            spec.min = 1;
            spec.max = 2000;
            spec.step = 10;
            spec.big = 100;
            spec.unit = "steps";
            auto* range = synca::ui::NumberField::create(spec, [this] { return static_cast<double>(m_fixRange); }, [this](double v) {
                m_fixRange = static_cast<int>(v);
                Mod::get()->setSavedValue<int64_t>("mc-fix-range", m_fixRange);
            }, 63.f, 16.f, -545, synca::kit::numberColor());
            range->setFont(fontDisplay(), 0.34f);
            range->setPosition({ px + 32.f, 67.f });
            this->addChild(range, 33);
            enter(range, 0.08f);
            button("DIRECTION", 63.f, 16.f, TAG_DIR, { px + 99.f, 67.f }, TOOL);
            m_acceptItem = button("ACCEPT", 63.f, 16.f, TAG_ACCEPT, { px + 32.f, 47.f }, HOT);
            m_rejectItem = button("REJECT", 63.f, 16.f, TAG_REJECT, { px + 99.f, 47.f }, DANGER);
            m_acceptItem->setVisible(false);
            m_rejectItem->setVisible(false);

            m_hint = CCLabelBMFont::create("", fontDisplay());
            m_hint->setPosition({ m_canvas.getMidX(), m_canvas.getMaxY() - 32.f });
            this->addChild(m_hint, 23);
            // % marks at the canvas's bottom (follow the view)
            for (int pct = 0; pct <= 100; pct += 10) {
                auto* label = CCLabelBMFont::create(fmt::format("{}%", pct).c_str(), fontBody());
                label->setScale(0.72f);
                label->setOpacity(170);
                this->addChild(label, 21);
                m_pctLabels.push_back({ label, pct });
            }
            m_deathLabel = CCLabelBMFont::create("", fontBody());
            m_deathLabel->setScale(0.95f);
            m_deathLabel->setColor({ 255, 110, 120 });
            m_deathLabel->setVisible(false);
            this->addChild(m_deathLabel, 22);

            // the shortcuts table (KEYS or F1)
            m_helpPanel = CCNode::create();
            m_helpPanel->setVisible(false);
            this->addChild(m_helpPanel, 40);
            if (auto* p = gelPanel(500.f, 262.f, ccc4(20, 8, 26, 248), 10.f)) {
                p->setPosition({ W / 2.f, H / 2.f });
                m_helpPanel->addChild(p);
            }
            m_help = CCLabelBMFont::create(helpText().c_str(), fontBody());
            m_help->setAlignment(kCCTextAlignmentLeft);
            m_help->setAnchorPoint({ 0.5f, 0.5f });
            m_help->setScale(std::min({ 0.85f, 474.f / std::max(1.f, m_help->getContentSize().width), 240.f / std::max(1.f, m_help->getContentSize().height) }));
            m_help->setPosition({ W / 2.f, H / 2.f });
            m_helpPanel->addChild(m_help);

            // v1.77.0 (M5 F): the tooltip (one, reused)
            m_tip = CCNode::create();
            m_tip->setVisible(false);
            this->addChild(m_tip, 70);
            m_tipBack = CCLayerColor::create(ccc4(20, 8, 26, 235), 10.f, 10.f);
            m_tip->addChild(m_tipBack);
            m_tipLabel = CCLabelBMFont::create("", fontBody());
            m_tipLabel->setAnchorPoint({ 0.f, 0.f });
            m_tipLabel->setScale(0.85f);
            m_tipLabel->setColor({ 255, 235, 250 });
            m_tip->addChild(m_tipLabel, 1);
        }

        // ---------------------------------------------------------------- v1.77.0 (M5 F): tooltips

        void updateTooltip(float dt) {
#ifdef GEODE_IS_WINDOWS
            if (!m_menu || !m_tip) return;
            CCPoint mouse = geode::cocos::getMousePos();
            int tag = -1;
            for (auto* node : CCArrayExt<CCNode*>(m_menu->getChildren())) {
                auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(node);
                if (!item || !item->isVisible()) continue;
                if (item->boundingBox().containsPoint(mouse)) {
                    tag = item->getTag();
                    break;
                }
            }
            if (tag != m_tipTag) {
                m_tipTag = tag;
                m_tipHover = 0.f;
                m_tip->setVisible(false);
                return;
            }
            char const* text = tag >= 0 ? tooltipOf(tag) : nullptr;
            if (!text) return;
            m_tipHover += dt;
            if (m_tipHover < 0.45f || m_tip->isVisible()) return;
            m_tipLabel->setString(text);
            // it must fit: narrower than the screen (scaled down if needed)
            m_tipLabel->setScale(0.85f);
            float maxW = m_win.width - 16.f;
            if (m_tipLabel->getScaledContentSize().width > maxW) m_tipLabel->setScale(0.85f * maxW / m_tipLabel->getScaledContentSize().width);
            auto size = m_tipLabel->getScaledContentSize();
            m_tipBack->setContentSize({ size.width + 8.f, size.height + 4.f });
            m_tipLabel->setPosition({ 4.f, 2.f });
            float x = std::clamp(mouse.x + 10.f, 4.f, m_win.width - size.width - 12.f);
            float y = mouse.y + 12.f;
            if (y + size.height + 6.f > m_win.height) y = mouse.y - size.height - 14.f;
            m_tip->setPosition({ x, y });
            m_tip->setVisible(true);
#else
            (void)dt;
#endif
        }

        // ---------------------------------------------------------------- v1.77.0 (M5 G): the first-time tour

        // v1.77.1: an INTERACTIVE tour: a step with a task waits for you to do it in the editor (the editor works under it), says DONE!
        // and goes on by itself; NEXT skips a task
        enum TutTask { TASK_NONE = 0, TASK_SELECT, TASK_EDIT, TASK_ZOOM, TASK_PIN, TASK_TEST };
        struct TutStep {
            char const* title;
            char const* text;
            int area;   // 0 canvas, 1 tools, 2 timeline, 3 view row, 4 AutoFix, 5 top bar
            int task = TASK_NONE;
        };

        static std::vector<TutStep> const& tutSteps() {
            static std::vector<TutStep> steps = {
                { "THE PATH EDITOR", "The ghost plays your macro through the real level. White: its path (thick while held). Violet dot: a press. Blue ring: a release. Red X: where it dies. It runs again by itself after every edit.", 0 },
                { "MAKE PATH", "No macro yet? The ghost flies on from the playhead, slowly, and takes your button: hold Space or the mouse. It dies: it goes back a little and you try again. The box beside it is the speed.", 1 },
                { "TRY IT: SELECT", "Click a violet dot to select it. No clicks yet? Press A (or ADD CLICK) and the new click is selected for you.", 0, TASK_SELECT },
                { "TRY IT: MOVE", "Drag the dot along the path, or press Left / Right. A press dragged past its own release takes the release along. Watch the ghost run again.", 0, TASK_EDIT },
                { "TRY IT: ZOOM", "Turn the mouse wheel over the canvas, or press - / + in the view row. FIT shows the whole level, START / END jump there.", 3, TASK_ZOOM },
                { "THE TIMELINE", "The whole level in one bar. In a 2-player level Player 1 and Player 2 have their own tracks. Click or drag it to jump. Violet / yellow ticks: teleports and orbs of your recording.", 2 },
                { "TRY IT: A ROUTE", "Press I over the canvas (or PIN) to put a route pin where the icon should pass. Pins join into a route; ROUTE (K) fits the clicks to it with the ghost.", 3, TASK_PIN },
                { "TRY IT: TEST", "Press T or Space (or TEST): an icon plays the ghost's path from the playhead.", 1, TASK_TEST },
                { "AUTOFIX", "AUTOFIX tries moving the clicks before the death, runs each with the ghost and scores the ones that live. The best is drawn in green first: ACCEPT applies it (undo works), REJECT shows the next.", 4 },
                { "THE VIEW ROW", "BLOCKS: the level's blocks, slopes, hazards and D / H / J / S blocks. MOVERS: where triggers move objects, the whole level. Rest the mouse on any button for what it does.", 3 },
                { "SAVE AND LEAVE", "SAVE (Ctrl+S) keeps the macro; EXIT asks before dropping changes. TOUR shows this again, KEYS every shortcut.", 5 },
            };
            return steps;
        }

        size_t m_tutBaseSel = 0, m_tutBaseUndo = 0, m_tutBasePins = 0;
        float m_tutBaseZoom = 0.f;
        float m_tutDone = -1.f;

        bool tutTask() const {
            return tutorialOpen() && tutSteps()[static_cast<size_t>(m_tutIndex)].task != TASK_NONE;
        }

        // the task of the step on screen: done yet?
        void tickTutorial(float dt) {
            if (tutorialOpen() && m_guide) m_guide->aim(m_tutIndex > 0, tutArea(tutSteps()[static_cast<size_t>(m_tutIndex)].area));
            if (!tutTask()) return;
            if (m_tutDone >= 0.f) {
                m_tutDone -= dt;
                if (m_tutDone < 0.f) showTutorial(m_tutIndex + 1);
                return;
            }
            bool done = false;
            switch (tutSteps()[static_cast<size_t>(m_tutIndex)].task) {
                case TASK_SELECT: done = !m_sel.empty() && m_sel.size() != m_tutBaseSel; break;
                case TASK_EDIT: done = m_history.undoCount() != m_tutBaseUndo; break;
                case TASK_ZOOM: done = std::abs(m_zoom - m_tutBaseZoom) > 0.001f; break;
                case TASK_PIN: done = m_work.pins.size() > m_tutBasePins; break;
                case TASK_TEST: done = m_testing; break;
                default: break;
            }
            if (!done) return;
            m_tutDone = 0.8f;
            if (m_guide) m_guide->status(trText("DONE!"), { 120, 255, 160 });
        }

        CCRect tutArea(int area) const {
            float W = m_win.width, H = m_win.height;
            switch (area) {
                case 1: return CCRect(2.f, TIME_H + 1.f, W - RIGHT_W - 5.f, DOCK_H - 3.f);
                case 2: return CCRect(2.f, 2.f, W - 4.f, TIME_H - 4.f);
                case 3: return CCRect(m_canvas.getMinX(), m_canvas.getMaxY() - 17.f, m_canvas.size.width, 17.f);
                case 4: return CCRect(W - RIGHT_W, TIME_H, RIGHT_W - 2.f, 90.f);
                case 5: return CCRect(W - 10.f - 52.f * 4.f, H - TOP_H + 2.f, 52.f * 4.f + 6.f, TOP_H - 4.f);
                default: return m_canvas;
            }
        }

        // the tour is drawn by live::Guide (the owner's drawing): a dotted hexagon round the part, a curly arrow, the title and the text
        void buildTutorial() {
            if (m_guide) return;
            m_guide = synca::live::Guide::create([this](int what) {
                if (what == synca::live::Guide::NEXT) showTutorial(m_tutIndex + 1);
                else if (what == synca::live::Guide::BACK) showTutorial(std::max(0, m_tutIndex - 1));
                else closeTutorial(false);
            });
            if (!m_guide) return;
            this->addChild(m_guide, 60);
            geode::queueInMainThread([self = Ref(this)] {
                if (self->getParent()) geode::cocos::handleTouchPriority(self);
            });
        }

        void showTutorial(int index) {
            auto const& steps = tutSteps();
            if (index < 0 || index >= static_cast<int>(steps.size())) {
                closeTutorial(true);
                return;
            }
            buildTutorial();
            if (!m_guide) return;
            m_tutIndex = index;
            auto const& s = steps[static_cast<size_t>(index)];
            m_guide->page(s.title, s.text, index, static_cast<int>(steps.size()));
            if (s.task != TASK_NONE) m_guide->status(trText("Your turn (NEXT skips it)"), { 255, 210, 120 });
            // a task: the editor works under the tour (hardly dimmed), and what counts as done is measured from now
            m_guide->shade(s.task != TASK_NONE ? 0.12f : 0.8f);
            m_guide->aim(index > 0, tutArea(s.area));
            m_tutDone = -1.f;
            m_tutBaseSel = m_sel.size();
            m_tutBaseUndo = m_history.undoCount();
            m_tutBaseZoom = m_zoom;
            m_tutBasePins = m_work.pins.size();
            if (s.task == TASK_SELECT) {
                m_sel.clear();
                m_tutBaseSel = 0;
                m_viewDirty = true;
            }
        }

        void closeTutorial(bool finished) {
            if (m_guide) {   // (clicks go through at once: m_tutIndex is -1 now)
                auto* guide = m_guide;
                m_guide = nullptr;
                guide->leave([guide = Ref(guide)] { geode::queueInMainThread([guide] { guide->removeFromParent(); }); });
            }
            m_tutIndex = -1;
            Mod::get()->setSavedValue("mc-editor-tour-done", true);   // finished or skipped: it does not come back by itself
            if (finished) act("tour finished (TOUR shows it again)", { 200, 200, 255 });
        }
        bool tutorialOpen() const {
            return m_tutIndex >= 0;
        }

        // ---------------------------------------------------------------- v1.77.0 (M5 A): path pins

        // how far the ghost's path passes from a pin (units), -1 = it does not get there
        float pinMiss(Pin const& pin) const {
            auto const& s = m_ghost.samples();
            if (s.empty()) return -1.f;
            int dead = m_ghost.result().hitStamp;   // the path after a death is not a pass
            size_t i = firstAtX(s, pin.x - 60.f, [](GhostSample const& g) { return g.x; });
            float best = -1.f;
            for (; i < s.size() && s[i].x <= pin.x + 60.f && (dead < 0 || s[i].stamp <= dead); ++i) {
                float d = std::hypot(s[i].x - pin.x, s[i].y - pin.y);
                if (best < 0.f || d < best) best = d;
            }
            return best;
        }

        int pinUnder(CCPoint screen) const {
            for (size_t i = 0; i < m_work.pins.size(); ++i) {
                if (ccpDistance(toScreen({ m_work.pins[i].x, m_work.pins[i].y }), screen) <= 9.f) return static_cast<int>(i);
            }
            return -1;
        }

        void addPin(CCPoint world) {
            if (m_route.active) stopRoute("ROUTE stopped: the pins changed.");
            m_work.pins.push_back({ world.x, world.y });
            m_pinSel = static_cast<int>(m_work.pins.size()) - 1;
            sortPins();
            m_dirty = true;
            m_viewDirty = true;
            act(fmt::format("pin {} at {:.0f}%", m_pinSel + 1, pctOf(world.x)), { 120, 255, 220 });
        }

        // the route is the pins from left to right (the selected one stays selected)
        void sortPins() {
            Pin chosen {};
            bool has = m_pinSel >= 0 && m_pinSel < static_cast<int>(m_work.pins.size());
            if (has) chosen = m_work.pins[static_cast<size_t>(m_pinSel)];
            std::stable_sort(m_work.pins.begin(), m_work.pins.end(), [](Pin const& a, Pin const& b) { return a.x < b.x; });
            if (!has) return;
            for (size_t i = 0; i < m_work.pins.size(); ++i) {
                if (m_work.pins[i].x == chosen.x && m_work.pins[i].y == chosen.y) m_pinSel = static_cast<int>(i);
            }
        }

        // ---------------------------------------------------------------- v1.77.1 (M5 A): THE ROUTE (a trajectory you draw, clicks fitted to it)
        //
        // The pins, left to right, are the route you want. ROUTE (K) goes through them in order: a pin the ghost already passes within
        // ROUTE_OK units is kept; for the others the ghost tries, from the previous pin on (an earlier pin is never changed): a new click at
        // each step up to the pin with a few hold lengths, every nearby click (whole, its release, its press) moved 1 to 20 steps, and each
        // nearby click taken away. Every try is a real ghost run (a fork) that must live past the pin; the one whose path passes nearest
        // (plus a small cost for the size of the change) is applied, and the pin is tried again (at most 4 rounds) before going on. All of
        // it is ONE undo. Nothing is invented: a pin no try gets near is reported as missed.
        static constexpr float ROUTE_OK = 12.f;

        struct RouteTry {
            int kind = 0;          // 0 add a click, 1 move (cand), 2 take a click away
            int frame = 0;
            int hold = 1;          // steps
            fix::Candidate cand;
            int pressId = -1;
        };
        struct RouteJob {
            bool active = false;
            bool prepared = false;
            bool waitGhost = false;
            bool running = false;
            size_t pin = 0;
            int rounds = 0;
            std::vector<RouteTry> tries;
            size_t next = 0;
            int lo = 0;
            int pinStamp = 0;
            int stopStep = 0;
            float baseMiss = -1.f;
            float bestScore = 1e9f;
            float bestMiss = -1.f;
            std::vector<Event> bestEvents;
            int bestFrom = 0;
            std::string bestWhat;
            std::vector<Event> candEvents;
            int candFrom = 0;
            std::string candWhat;
            float candCost = 0.f;
            int fitted = 0, missed = 0, edits = 0;
        } m_route;
        GhostRun m_routeRun;
        bool m_routeApplying = false;

        void startRoute() {
            if (m_route.active) {
                stopRoute("ROUTE stopped (Ctrl+Z undoes what it changed).");
                return;
            }
            if (m_work.pins.empty()) {
                note("ROUTE: put pins where the icon should pass first (PIN, or I at the mouse). The route is the pins from left to right.");
                return;
            }
            if (!m_ghostOk) {
                note("ROUTE needs the ghost: " + m_ghost.result().text());
                return;
            }
            if (m_fix != FixState::Off) stopFix("");
            if (m_winJob.active) {
                m_winJob = {};
                m_winRun.cancel();
            }
            stopTest();
            sortPins();
            m_history.push(m_work.events);   // the whole fit is one undo
            m_route = {};
            m_route.active = true;
            m_route.waitGhost = true;
            note(fmt::format("ROUTE: fitting the clicks to {} pin{} (ROUTE again stops).", m_work.pins.size(), m_work.pins.size() == 1 ? "" : "s"));
            act("route fit started", { 120, 255, 220 });
        }

        void stopRoute(std::string const& why) {
            m_route.active = false;
            m_route.running = false;
            m_routeRun.cancel();
            if (!why.empty()) note(why);
            m_viewDirty = true;
        }

        void finishRoute() {
            int n = static_cast<int>(m_work.pins.size());
            stopRoute("");
            note(fmt::format("ROUTE done: {} of {} pin{} passed within {:.0f} units, {} missed, {} change{} (Ctrl+Z undoes the whole fit).", m_route.fitted, n,
                n == 1 ? "" : "s", ROUTE_OK, m_route.missed, m_route.edits, m_route.edits == 1 ? "" : "s"));
            act(fmt::format("route: {}/{} pins, {} changes", m_route.fitted, n, m_route.edits), { 120, 255, 220 });
            editorLog(fmt::format("ROUTE {} / {} pins fitted, {} missed, {} edits", m_route.fitted, n, m_route.missed, m_route.edits));
        }

        // the ghost's nearest pass by a pin in a list of samples (stamps from `from` on), -1 = it does not get there
        static float missIn(std::vector<GhostSample> const& s, Pin const& pin) {
            float best = -1.f;
            size_t i = firstAtX(s, pin.x - 60.f, [](GhostSample const& g) { return g.x; });
            for (; i < s.size() && s[i].x <= pin.x + 60.f; ++i) {
                float d = std::hypot(s[i].x - pin.x, s[i].y - pin.y);
                if (best < 0.f || d < best) best = d;
            }
            return best;
        }

        // the next pin that needs work: its tries; false = the route is finished
        bool prepareRoutePin() {
            auto& R = m_route;
            auto const& res = m_ghost.result();
            while (R.pin < m_work.pins.size()) {
                auto const& pin = m_work.pins[R.pin];
                float miss = pinMiss(pin);
                if (miss >= 0.f && miss <= ROUTE_OK) {
                    ++R.fitted;
                    ++R.pin;
                    R.rounds = 0;
                    continue;
                }
                if (R.rounds >= 4) {
                    ++R.missed;
                    ++R.pin;
                    R.rounds = 0;
                    continue;
                }
                int u = m_unit;
                R.pinStamp = stampAtX(pin.x);
                int prev = R.pin > 0 ? stampAtX(m_work.pins[R.pin - 1].x) : m_work.startFrame;
                R.lo = std::max({ m_work.startFrame, prev, R.pinStamp - 150 * u });
                int hi = R.pinStamp - u;
                if (res.hitStamp >= 0 && res.hitStamp < hi) hi = res.hitStamp;   // a death before the pin: the change goes before it
                R.stopStep = R.pinStamp / u + 60;
                R.tries.clear();
                R.next = 0;
                if (hi >= R.lo) {
                    int span = (hi - R.lo) / u;
                    int stride = std::max(1, span / 40);
                    int mode = modeAt(R.pinStamp);
                    std::vector<int> holds = (mode == SM_WAVE || mode == SM_SHIP || mode == SM_SWING) ? std::vector<int> { 2, 6, 14, 28, 50 }
                                                                                                     : std::vector<int> { 1, 4, 10, 20 };
                    for (int s = R.lo; s <= hi; s += stride * u) {
                        for (int h : holds) {
                            RouteTry t;
                            t.kind = 0;
                            t.frame = s;
                            t.hold = h;
                            R.tries.push_back(t);
                        }
                    }
                    // the clicks near the pin (player 1, never a sync edge): moved, and taken away
                    std::vector<Event const*> closeBy;
                    for (auto const& e : m_work.events) {
                        if (e.down && !(e.flags & FLAG_SYNC) && e.player == 1 && e.frame >= R.lo && e.frame <= hi) closeBy.push_back(&e);
                    }
                    std::sort(closeBy.begin(), closeBy.end(), [&](Event const* a, Event const* b) { return std::abs(a->frame - R.pinStamp) < std::abs(b->frame - R.pinStamp); });
                    if (closeBy.size() > 4) closeBy.resize(4);
                    for (auto const* e : closeBy) {
                        for (fix::Part part : { fix::Part::Whole, fix::Part::Release, fix::Part::Press }) {
                            if (part != fix::Part::Whole && e->pair < 0) continue;
                            for (int d : { 1, 2, 3, 5, 8, 12, 20 }) {
                                for (int sign : { -1, 1 }) {
                                    RouteTry t;
                                    t.kind = 1;
                                    t.cand.pressId = e->id;
                                    t.cand.releaseId = e->pair;
                                    t.cand.part = part;
                                    t.cand.delta = sign * d * u;
                                    t.cand.clickFrame = e->frame;
                                    R.tries.push_back(t);
                                }
                            }
                        }
                        RouteTry t;
                        t.kind = 2;
                        t.pressId = e->id;
                        t.frame = e->frame;
                        R.tries.push_back(t);
                    }
                }
                if (R.tries.empty()) {
                    ++R.missed;
                    ++R.pin;
                    R.rounds = 0;
                    continue;
                }
                R.baseMiss = miss;
                R.bestScore = miss >= 0.f ? miss : 1e9f;
                R.bestMiss = miss;
                R.bestEvents.clear();
                R.prepared = true;
                return true;
            }
            return false;
        }

        // one try's events; false = not possible
        bool buildRouteTry(RouteTry const& t, std::vector<Event>& out, int& from, std::string& what, float& cost) {
            auto& R = m_route;
            if (t.kind == 0) {
                out = m_work.events;
                int mode = modeAt(t.frame);
                uint8_t flags = !m_work.twoPlayer && dualAt(t.frame) ? FLAG_SHARED : 0;
                if (!edit::addClick(m_work, out, 1, t.frame, t.hold, flags, static_cast<uint8_t>(mode), m_work.startFrame, m_unit).ok) return false;
                from = t.frame;
                what = fmt::format("a click at step {} held {}", t.frame / m_unit, t.hold);
                cost = 3.f;
                return true;
            }
            if (t.kind == 1) {
                if (!fix::apply(m_work.events, t.cand, out, from, m_work.startFrame)) return false;
                if (from < R.lo) return false;   // it would change the route before the previous pin
                what = fmt::format("{} of the click at step {} {} {}", fix::partName(t.cand.part), t.cand.clickFrame / m_unit, t.cand.delta < 0 ? "earlier by" : "later by",
                    std::abs(t.cand.delta) / m_unit);
                cost = 0.4f * static_cast<float>(std::abs(t.cand.delta) / m_unit) + (t.cand.part == fix::Part::Whole ? 0.f : 1.f);
                return true;
            }
            out = m_work.events;
            if (!edit::remove(out, { t.pressId }).ok) return false;
            from = t.frame;
            what = fmt::format("the click at step {} taken away", t.frame / m_unit);
            cost = 2.f;
            return true;
        }

        void tickRoute(double budgetMs) {
            auto& R = m_route;
            if (!R.active) return;
            if (R.waitGhost) {
                if (!m_ghost.done()) return;
                R.waitGhost = false;
                R.prepared = false;
            }
            if (!R.prepared && !prepareRoutePin()) {
                finishRoute();
                return;
            }
            auto began = std::chrono::steady_clock::now();
            while (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() < budgetMs) {
                if (!R.running) {
                    if (R.next >= R.tries.size()) {
                        // every try run: the best one, if it is better than what there is
                        bool better = !R.bestEvents.empty() && R.bestMiss >= 0.f && (R.baseMiss < 0.f || R.bestMiss < R.baseMiss - 1.5f);
                        if (better) {
                            m_routeApplying = true;
                            m_work.events = R.bestEvents;
                            m_dirty = true;
                            afterEdit(R.bestFrom);
                            m_routeApplying = false;
                            ++R.edits;
                            ++R.rounds;
                            act(fmt::format("route pin {}: {}", R.pin + 1, R.bestWhat), { 120, 255, 220 });
                            editorLog(fmt::format("ROUTE pin {}: {} (miss {:.1f} -> {:.1f})", R.pin + 1, R.bestWhat, R.baseMiss, R.bestMiss));
                            R.waitGhost = true;
                        }
                        else {
                            if (R.baseMiss >= 0.f && R.baseMiss <= ROUTE_OK) ++R.fitted;
                            else ++R.missed;
                            ++R.pin;
                            R.rounds = 0;
                        }
                        R.prepared = false;
                        return;
                    }
                    auto const& t = R.tries[R.next++];
                    if (!buildRouteTry(t, R.candEvents, R.candFrom, R.candWhat, R.candCost)) continue;
                    if (!m_routeRun.forkFrom(m_layer, m_ghost, R.candEvents, R.candFrom, R.stopStep, true)) continue;
                    R.running = true;
                }
                double left = budgetMs - std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
                m_routeRun.step(m_layer, std::max(0.5, left));
                if (!m_routeRun.done()) return;
                R.running = false;
                auto const& rr = m_routeRun.result();
                if (rr.kind != GhostResult::Kind::Completed || rr.hitStep >= 0) continue;   // it dies before the pin is behind it
                float miss = missIn(m_routeRun.samples(), m_work.pins[R.pin]);
                if (miss < 0.f) continue;
                float score = miss + R.candCost;
                if (score < R.bestScore) {
                    R.bestScore = score;
                    R.bestMiss = miss;
                    R.bestEvents = R.candEvents;
                    R.bestFrom = R.candFrom;
                    R.bestWhat = R.candWhat;
                }
            }
        }

        static std::string helpText() {
            return "SHORTCUTS\n"
                "Click a dot: that press or release alone (they move on their own)   Double-click: the press with its release\n"
                "Click the same spot again: the next dot under it   Ctrl+click: add / take away   Drag on empty space: box select\n"
                "Drag a dot: it alone moves along the path, anywhere (a release follows the jump's arc)   Shift+drag: the whole selection   P: the other half\n"
                "Left / Right: -1 / +1 tick (Shift x5)   Up / Down: hold +1 / -1 (Shift x5)   Tab: the next click\n"
                "A: add a click at the playhead (inside a hold: a re-click; Shift+A: Player 2)   Delete: delete (a press takes its release)\n"
                "Ctrl+Z / Ctrl+Y: undo / redo   Ctrl+C / Ctrl+V / Ctrl+D: copy / paste at the playhead / duplicate   Ctrl+A: every dot in view\n"
                "Drag the playhead's ring or line   Click empty space: the playhead   T or Space: TEST   Right or middle drag: move the view\n"
                "Wheel: zoom (to the cursor)   Shift+wheel: scroll   W / S: up / down   Home / End   F: fit the level\n"
                "X: go to the death   R: run the ghost again from 0%   G: AutoFix   Enter / Backspace: accept / reject\n"
                "Ctrl+S: save   Esc: clear the selection, then exit   F1 or KEYS: this table\n"
                "I: a route pin at the mouse (drag it; Delete removes it; it shows how far the ghost passes)   K: fit the clicks to the route   TOUR: the tour again\n"
                "M: MAKE PATH, the ghost flies on slowly and takes your button (Space or the mouse, Up for Player 2; Enter stops)   Double-click on empty space: a click there\n\n"
                "LEGEND  white: the ghost's path (thick while held)   grey: your recording   faint: before the last edit\n"
                "violet dot: press   blue ring: release   gold: selected   red X: the ghost dies   -3 / +5 over a dot: its window in steps";
        }

        // ---------------------------------------------------------------- the camera

        void applyCamera() {
            m_zoom = std::clamp(m_zoom, 0.03f, 8.f);
            CCPoint centre { m_canvas.getMidX(), m_canvas.getMidY() };
            m_world->setScale(m_zoom);
            m_world->setPosition({ centre.x - m_cam.x * m_zoom, centre.y - m_cam.y * m_zoom });
            m_viewDirty = true;
            m_timeDirty = true;
        }

        CCPoint toWorld(CCPoint screen) const {
            return { (screen.x - m_world->getPositionX()) / m_zoom, (screen.y - m_world->getPositionY()) / m_zoom };
        }

        CCPoint toScreen(CCPoint world) const {
            return { world.x * m_zoom + m_world->getPositionX(), world.y * m_zoom + m_world->getPositionY() };
        }

        float viewLeft() const { return toWorld({ m_canvas.getMinX(), 0.f }).x; }
        float viewRight() const { return toWorld({ m_canvas.getMaxX(), 0.f }).x; }

        void zoomAt(CCPoint screen, float factor) {
            CCPoint before = toWorld(screen);
            m_zoom = std::clamp(m_zoom * factor, 0.03f, 8.f);
            CCPoint centre { m_canvas.getMidX(), m_canvas.getMidY() };
            m_cam = CCPoint(before.x - (screen.x - centre.x) / m_zoom, before.y - (screen.y - centre.y) / m_zoom);
            applyCamera();
        }

        void fitLevel() {
            m_zoom = std::clamp(m_canvas.size.width / std::max(300.f, m_levelLength + 200.f), 0.03f, 2.f);
            m_cam = CCPoint(m_levelLength / 2.f, GROUND_Y + 200.f);
            applyCamera();
        }

        void focus(CCPoint world) {
            m_cam = world;
            applyCamera();
        }

        // ---------------------------------------------------------------- where things are

        GhostSample const* sampleAt(std::vector<GhostSample> const& list, int stamp) const {
            if (list.empty()) return nullptr;
            auto it = std::upper_bound(list.begin(), list.end(), stamp, [](int f, GhostSample const& s) { return f < s.stamp; });
            if (it == list.begin()) return nullptr;
            auto const* s = &*(it - 1);
            if (stamp - s->stamp > 4 * m_unit) return nullptr;   // past the end of that run
            return s;
        }

        // where an icon is at a stamp: the ghost, then the run before the last edit, then your recording
        bool posAt(int stamp, CCPoint& out, int player = 1) const {
            for (auto const* list : { &m_ghost.samples(), &m_old }) {
                if (auto const* s = sampleAt(*list, stamp)) {
                    if (player == 2) {
                        if (!s->second) continue;
                        out = CCPoint(s->x2, s->y2);
                    }
                    else {
                        out = CCPoint(s->x, s->y);
                    }
                    return true;
                }
            }
            if (auto const* p = pathAt(m_work, stamp); p && stamp - p->frame <= 4 * m_unit) {
                if (player == 2) {
                    if (!p->second) return false;
                    out = CCPoint(p->x2, p->y2);
                }
                else {
                    out = CCPoint(p->x, p->y);
                }
                return true;
            }
            return false;
        }

        bool posOf(Event const& e, CCPoint& out) const {
            int player = m_work.twoPlayer && e.player == 2 ? 2 : 1;
            if (posAt(e.frame, out, player)) return true;
            if (e.x != 0.f || e.y != 0.f) {
                out = CCPoint(e.x, e.y);
                return true;
            }
            return false;
        }

        // the stamp whose position is nearest to x (the ghost's path first; it is what the clicks really do)
        int stampAtX(float x) const {
            for (auto const* list : { &m_ghost.samples(), &m_old }) {
                if (list->empty() || x < list->front().x - 30.f) continue;
                size_t i = firstAtX(*list, x, [](GhostSample const& s) { return s.x; });
                if (i < list->size()) return (*list)[i].stamp;
            }
            if (!m_work.path.empty() && x >= m_work.path.front().x - 30.f) {
                size_t i = firstAtX(m_work.path, x, [](PathPoint const& p) { return p.x; });
                if (i < m_work.path.size()) return m_work.path[i].frame;
            }
            // past every path: straight on at the last speed
            auto const& s = m_ghost.samples();
            if (s.size() > 20) {
                float dx = (s.back().x - s[s.size() - 21].x) / 20.f;
                if (dx > 0.2f) return s.back().stamp + static_cast<int>((x - s.back().x) / dx) * m_unit;
            }
            if (x <= 0.f) return 0;
            return static_cast<int>(x / 1.3f) * m_unit;   // nothing run yet: the cube's normal speed
        }

        float worldPerStep(int stamp) const {
            CCPoint a, b;
            if (posAt(stamp - 10 * m_unit, a) && posAt(stamp + 10 * m_unit, b)) {
                float d = (b.x - a.x) / 20.f;
                if (d > 0.2f && d < 30.f) return d;
            }
            return 1.3f;
        }

        int modeAt(int stamp) const {
            if (auto const* s = sampleAt(m_ghost.samples(), stamp)) return s->mode;
            if (auto const* p = pathAt(m_work, stamp)) return p->mode;
            return SM_CUBE;
        }

        bool dualAt(int stamp) const {
            if (auto const* s = sampleAt(m_ghost.samples(), stamp)) return s->second;
            return false;
        }

        Event const* byId(int id) const {
            int i = edit::indexOf(m_work.events, id);
            return i >= 0 ? &m_work.events[static_cast<size_t>(i)] : nullptr;
        }

        std::vector<int> selection() const {
            return { m_sel.begin(), m_sel.end() };
        }

        float pctOf(float x) const {
            return std::clamp(x / std::max(1.f, m_layer->m_levelLength) * 100.f, 0.f, 100.f);
        }

        int numberOf(int id) const {
            int n = 0;
            for (auto const& e : m_work.events) {
                if (e.down && !(e.flags & FLAG_SYNC)) ++n;
                if (e.id == id) return n;
            }
            return n;
        }

        void note(std::string const& text) {
            m_note = text;
            m_noteTime = 6.f;
        }

        // what you did, in the line at the top (unless it says something more important)
        void act(std::string const& text, ccColor3B = {}) {
            if (m_noteTime <= 0.f) note(text);
        }
        // ---------------------------------------------------------------- edits

        void afterEdit(int fromStamp, bool keepOld = true) {
            if (keepOld) m_old = m_ghost.samples();
            std::erase_if(m_sel, [&](int id) { return edit::indexOf(m_work.events, id) < 0; });
            m_firstEdit = std::min(m_firstEdit, std::max(0, fromStamp));
            if (m_ghostOk) m_ghost.edit(m_work.events, std::max(0, fromStamp));
            else {
                m_ghostOk = m_ghost.begin(m_layer, m_work);
                if (!m_ghostOk) note(m_ghost.result().text());
            }
            m_logged = false;
            if (m_route.active && !m_routeApplying) stopRoute("ROUTE stopped: the macro changed (Ctrl+Z undoes what it did).");
            if (m_fix != FixState::Off) stopFix("AutoFix stopped: the macro changed");
            if (m_winJob.active) {
                m_winJob = {};
                m_winRun.cancel();
            }
            m_winTried.clear();
            // windows of clicks that are gone go too; every other one is measured again (a later click changes what lives)
            std::erase_if(m_work.windows, [&](Window const& w) { return edit::indexOf(m_work.events, w.id) < 0; });
            for (auto& w : m_work.windows) {
                if (auto const* e = byId(w.id); e && e->frame >= fromStamp - WINDOW_LIVE * m_unit) m_winTried.erase(w.id);
            }
            m_dirty = true;
            m_viewDirty = true;
            m_timeDirty = true;
            m_wasDone = false;
            stopTest();
        }

        bool applyResult(edit::Result const& r, std::vector<Event> const& before, std::string const& what) {
            if (!r.ok) {
                note("Not done: " + r.why);
                act("refused: " + r.why, { 255, 140, 140 });
                return false;
            }
            m_history.push(before);
            if (!r.select.empty()) m_sel = std::set<int>(r.select.begin(), r.select.end());
            afterEdit(r.from);
            if (!what.empty()) act(what);
            return true;
        }

        std::string selectionWord() const {
            int presses = 0, releases = 0;
            for (int id : m_sel) {
                if (auto const* e = byId(id)) (e->down ? presses : releases)++;
            }
            if (presses + releases == 1) return presses ? "press" : "release";
            return fmt::format("{} press{} + {} release{}", presses, presses == 1 ? "" : "es", releases, releases == 1 ? "" : "s");
        }

        void nudge(int steps) {
            if (m_sel.empty()) {
                m_playhead = std::max(0, m_playhead + steps * m_unit);
                m_viewDirty = true;
                return;
            }
            auto before = m_work.events;
            applyResult(edit::move(m_work.events, selection(), steps * m_unit, false, 0, m_unit), before,
                fmt::format("moved {} {:+} tick{}", selectionWord(), steps, std::abs(steps) == 1 ? "" : "s"));
        }

        void changeHold(int steps) {
            auto before = m_work.events;
            applyResult(edit::changeHold(m_work.events, selection(), steps * m_unit), before, fmt::format("hold {:+} tick{}", steps, std::abs(steps) == 1 ? "" : "s"));
        }

        int defaultHold(int mode) const {
            static constexpr int HOLD[SM_COUNT] = { 6, 30, 6, 6, 30, 18, 6, 12 };
            return HOLD[std::clamp(mode, 0, SM_COUNT - 1)] * m_unit;
        }

        void addClick(int player) {
            if (player == 2 && !m_work.twoPlayer) player = 1;
            int at = m_playhead;
            int mode = modeAt(at);
            uint8_t flags = !m_work.twoPlayer && dualAt(at) ? FLAG_SHARED : 0;
            auto before = m_work.events;
            bool inside = heldAt(m_work.events, player, at);
            if (applyResult(edit::addClick(m_work, m_work.events, player, at, defaultHold(mode), flags, static_cast<uint8_t>(mode), m_work.startFrame, m_unit),
                    before, inside ? fmt::format("re-click inside a hold at step {}", at) : fmt::format("+ click at step {} ({})", at, macro::modeName(mode)))) {
                note(inside ? fmt::format("A re-click at step {}: the hold lets go there and presses again the next step.", at)
                            : fmt::format("Added a click at step {} ({}).", at, macro::modeName(mode)));
            }
        }

        void deleteSelection() {
            if (m_sel.empty()) return;
            auto what = fmt::format("deleted {}", selectionWord());
            auto before = m_work.events;
            applyResult(edit::remove(m_work.events, selection()), before, what);
        }

        void undo() {
            auto before = m_work.events;
            if (!m_history.undo(m_work.events)) {
                note("Nothing to undo.");
                return;
            }
            int from = edit::firstDifference(before, m_work.events);
            afterEdit(from < 0 ? 0 : from);
            act("undo", { 200, 200, 255 });
        }

        void redo() {
            auto before = m_work.events;
            if (!m_history.redo(m_work.events)) {
                note("Nothing to redo.");
                return;
            }
            int from = edit::firstDifference(before, m_work.events);
            afterEdit(from < 0 ? 0 : from);
            act("redo", { 200, 200, 255 });
        }

        void copySel() {
            m_clip = edit::copy(m_work.events, selection());
            note(m_clip.events.empty() ? std::string("Nothing selected to copy.") : fmt::format("Copied {} inputs.", m_clip.events.size()));
            if (!m_clip.events.empty()) act(fmt::format("copied {}", m_clip.events.size()), { 200, 220, 255 });
        }

        void pasteAt(int at) {
            auto before = m_work.events;
            applyResult(edit::paste(m_work, m_work.events, m_clip, at, m_work.startFrame), before, fmt::format("pasted {} at step {}", m_clip.events.size(), at));
        }

        void duplicate() {
            if (m_sel.empty()) return;
            copySel();
            int last = 0;
            for (int id : edit::withPairs(m_work.events, selection())) {
                if (auto const* e = byId(id)) last = std::max(last, e->frame);
            }
            pasteAt(last + m_unit);
        }

        // the other half of every selected edge (a press brings its release and the other way round)
        void selectPairs() {
            for (int id : edit::withPairs(m_work.events, selection())) m_sel.insert(id);
            m_viewDirty = true;
        }

        void selectEdge(int id, bool add) {
            if (!add) m_sel.clear();
            if (!byId(id)) return;
            if (add && m_sel.count(id)) m_sel.erase(id);
            else m_sel.insert(id);
            m_viewDirty = true;
        }

        void selectNext(int dir) {
            int current = -1;
            for (auto const& e : m_work.events) {
                if (m_sel.count(e.id) && e.down) {
                    current = e.frame;
                    if (dir < 0) break;
                }
            }
            Event const* best = nullptr;
            for (auto const& e : m_work.events) {
                if (!e.down) continue;
                if (dir > 0 && e.frame > current) {
                    best = &e;
                    break;
                }
                if (dir < 0 && (current < 0 || e.frame < current)) best = &e;
            }
            if (!best) return;
            selectEdge(best->id, false);
            m_playhead = best->frame;
            CCPoint p;
            if (posOf(*best, p) && (p.x < viewLeft() || p.x > viewRight())) focus(p);
        }

        void save() {
            stopMake("");
            // v1.82.0 THE EDITED PATH IS THE ONE PLAYED: the ghost's run is finished first (it was only saved when it had finished by
            // itself, so a quick SAVE kept the old recorded path and playback pulled the icon back onto it). The path you recorded is kept
            // up to the first edit (its exact states); from there the ghost's path, with its full state, so playback follows it.
            if (m_ghostOk && !m_ghost.done() && m_history.undoCount() > 0) {
                auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
                while (!m_ghost.done() && std::chrono::steady_clock::now() < until) m_ghost.step(m_layer, 50.0);
            }
            auto const& s = m_ghost.samples();
            if (m_work.path.empty()) m_firstEdit = std::min(m_firstEdit, 0);   // (nothing was recorded: the ghost's path is all there is)
            if (m_history.undoCount() > 0 && m_firstEdit != (1 << 30)) {
                if (m_ghost.done() && !s.empty() && m_ghost.sampleBase() == 0) {
                    auto const& r = m_ghost.result();
                    bool trusted = !r.movers;   // the ghost does not run the level's move triggers: its state is only a guide there
                    truncatePath(m_work.path, m_firstEdit);
                    size_t added = 0, input = 0;
                    for (auto const& g : s) {
                        // a recorded point is the icon as it stands when that step's inputs go in; the ghost's is the icon after the step: the
                        // same place one step later (saved a step early, playback pushed the icon ahead of its clicks). On a step with an input
                        // the game may have acted on it already: no point there
                        int frame = g.stamp + m_unit;
                        if (frame < m_firstEdit) continue;
                        if (r.hitStamp >= 0 && g.stamp >= r.hitStamp) break;
                        while (input < m_work.events.size() && m_work.events[input].frame < frame) ++input;
                        if (input < m_work.events.size() && m_work.events[input].frame == frame) continue;
                        PathPoint p;
                        p.frame = frame;
                        p.x = g.x;
                        p.y = g.y;
                        p.mode = g.mode;
                        p.second = g.second;
                        p.x2 = g.x2;
                        p.y2 = g.y2;
                        p.exact = trusted;
                        p.held = g.held;
                        p.held2 = g.held2;
                        p.mx = g.mx;
                        p.my = g.my;
                        p.rot = g.rot;
                        p.vy = g.vy;
                        p.mx2 = g.mx2;
                        p.my2 = g.my2;
                        p.rot2 = g.rot2;
                        p.vy2 = g.vy2;
                        m_work.path.push_back(p);
                        ++added;
                    }
                    std::erase_if(m_work.markers, [&](Marker const& k) { return k.frame >= m_firstEdit; });
                    for (size_t i = 1; i < m_work.path.size(); ++i) {
                        auto const& a = m_work.path[i - 1];
                        auto const& b = m_work.path[i];
                        if (b.frame < m_firstEdit) continue;
                        if (std::abs(b.x - a.x) > 60.f || std::abs(b.y - a.y) > 60.f) {
                            Marker k;
                            k.frame = b.frame;
                            k.kind = MarkerKind::Teleport;
                            k.x = b.x;
                            k.y = b.y;
                            m_work.markers.push_back(k);
                        }
                    }
                    std::stable_sort(m_work.markers.begin(), m_work.markers.end(), [](Marker const& a, Marker const& b) { return a.frame < b.frame; });
                    editorLog(fmt::format("SAVE path: recorded up to step {}, the ghost's {} steps after it{}", m_firstEdit, added,
                        trusted ? " (followed exactly in playback)" : " (moving objects: playback does not force it)"));
                }
                else {
                    // no finished ghost: the old path after the edit is not this macro's any more (playback must not pull toward it)
                    truncatePath(m_work.path, m_firstEdit);
                    editorLog(fmt::format("SAVE path: the ghost had not finished; the path is cut at step {} (playback plays the inputs from there)", m_firstEdit));
                }
            }
            if (!replaceMacro(m_work)) {
                note("Not saved: " + messageLine());
                return;
            }
            if (mc::save()) {
                m_dirty = false;
                note("Saved: " + messageLine());
                act("saved", { 120, 255, 170 });
            }
            else {
                note("Not saved: " + messageLine());
            }
        }

        void exitEditor() {
            if (m_dirty && m_exitArmed <= 0.f) {
                m_exitArmed = 3.f;
                note("Unsaved changes: EXIT again to leave without saving them (or SAVE).");
                return;
            }
            stopMake("");
            stopFix("");
            if (s_open == this) s_open = nullptr;   // closed from now on (the window may open again before this node is gone)
            this->unscheduleUpdate();
            this->setTouchEnabled(false);
            this->setKeyboardEnabled(false);
            this->setMouseEnabled(false);
            bool reopenMenu = m_fromMenu;
            bool reopenWindow = m_fromWindow && !m_fromMenu;
            if (m_menu) m_menu->setEnabled(false);
            this->runAction(CCSequence::create(CCEaseBackIn::create(CCScaleTo::create(0.2f, 0.9f)), CCRemoveSelf::create(), nullptr));
            if (reopenMenu || reopenWindow) geode::queueInMainThread([] { window::open(); });
        }

        // what the ghost hit, in words
        std::string killerText() const {
            auto const& r = m_ghost.result();
            if (r.killerId <= 0) return "a wall, the floor or the ceiling";
            for (auto it = std::lower_bound(m_marks.begin(), m_marks.end(), r.hitX - 200.f, [](Mark const& m, float v) { return m.x < v; }); it != m_marks.end() && it->x < r.hitX + 200.f; ++it) {
                if (it->block && it->objectId == r.killerId) return it->shape == 2 ? "a spike or a saw" : it->shape == 1 ? "a slope" : "a block";
            }
            return fmt::format("object {}", r.killerId);
        }

        // ---------------------------------------------------------------- MAKE PATH

        void startMake() {
            if (m_making) {
                stopMake("");
                return;
            }
            auto const& r = m_ghost.result();
            int start = std::max(m_playhead, m_work.startFrame) / m_unit;
            if (r.hitStep >= 0 && start >= r.hitStep) start = std::max(0, r.hitStep - buf.tps / 2);   // (nothing lives past its death)
            auto before = m_work.events;
            truncateFrom(m_work.events, start * m_unit);
            m_history.push(before);
            m_sel.clear();
            afterEdit(start * m_unit, false);
            if (!m_ghostOk) return;   // (it said why)
            m_old.clear();
            m_making = true;
            m_makeStart = start;
            m_makeDied = -1;
            m_makeAgain = 0;
            m_makeKey[0] = m_makeKey[1] = m_makeMouse = false;
            m_zoom = std::clamp(m_zoom, 0.7f, 1.6f);
            makeFrom(start, 1.f);
            editorLog(fmt::format("MAKE from step {} at {:.2f}x", start, m_makeSpeed));
        }

        // the ghost goes to that step and, after a moment to get ready, on with your button
        void makeFrom(int step, float wait) {
            for (int p = 0; p < 2; ++p) {
                m_makeHeld[p] = heldAt(m_work.events, p + 1, step * m_unit);
                m_makeTap[p] = false;
                m_makeLast[p] = -1;
            }
            m_makeTo = step;
            m_makeWait = wait;
            m_makePart = 0.f;
            m_ghost.runTo(step);
        }

        void makeInput(int player, bool down) {
            int step = m_ghost.stepNow();
            Event e;
            e.frame = step * m_unit;
            e.player = static_cast<uint8_t>(player + 1);
            e.down = down;
            if (auto const* s = m_ghost.samples().empty() ? nullptr : &m_ghost.samples().back()) {
                e.mode = s->mode;
                e.x = s->x;
                e.y = s->y;
                if (!m_work.twoPlayer && s->second) e.flags |= FLAG_SHARED;
            }
            m_ghost.live(append(m_work, m_work.events, e));
            m_makeHeld[player] = down;
            m_makeTap[player] = false;
            m_makeLast[player] = step;
        }

        void stopMake(std::string const& why) {
            if (!m_making) return;
            m_making = false;
            for (int p = 0; p < 2; ++p) if (m_makeHeld[p]) makeInput(p, false);
            m_ghost.runTo(-1);
            m_logged = false;
            auto text = why.empty() ? fmt::format("Stopped at {:.2f}%. MAKE PATH goes on from the playhead, SAVE keeps the macro.", m_ghost.progress() * 100.f) : why;
            note(text);
            editorLog(text);
            m_viewDirty = m_timeDirty = true;
        }

        void tickMake(float dt) {
            if (!m_making) return;
            auto const& r = m_ghost.result();
            if (r.hitStep >= 0) {
                // it died: back half a second, twice as far every time it dies at the same place again
                bool same = m_makeDied >= 0 && std::abs(r.hitStep - m_makeDied) < buf.tps;
                m_makeAgain = same ? std::min(m_makeAgain + 1, 4) : 0;
                m_makeDied = r.hitStep;
                int back = std::max(m_makeStart, r.hitStep - (buf.tps / 2 << (m_makeAgain / 2)));
                note(fmt::format("Died at {:.2f}% on {}. Again from a little before it.", r.hitPct, killerText()));
                truncateFrom(m_work.events, back * m_unit);
                m_ghost.edit(m_work.events, back * m_unit);
                makeFrom(back, 0.8f);
                return;
            }
            if (m_ghost.done()) {
                stopMake(r.kind == GhostResult::Kind::Completed ? std::string("MAKE PATH: the whole level is done. SAVE keeps it, the macro window plays it.") : "MAKE PATH: " + r.text());
                return;
            }
            if (!m_ghost.samples().empty()) follow(m_ghost.samples().back(), dt);
            if (m_ghost.stepNow() < m_makeTo) return;   // (still on its way)
            if (m_makeWait > 0.f) {
                m_makeWait -= dt;
                return;
            }
            for (int p = 0; p < (m_work.twoPlayer ? 2 : 1); ++p) {
                bool want = m_makeKey[p] || (p == 0 && m_makeMouse) || m_makeTap[p];
                if (want != m_makeHeld[p] && m_makeLast[p] != m_ghost.stepNow()) makeInput(p, want);
            }
            m_makePart += std::min(dt, 0.05f) * static_cast<float>(std::max(240, buf.tps)) * m_makeSpeed;
            int more = static_cast<int>(m_makePart);
            m_makePart -= static_cast<float>(more);
            m_makeTo += more;
            m_ghost.runTo(m_makeTo);
        }

        // the view follows an icon (a third in from the left, like the game's camera)
        void follow(GhostSample const& s, float dt) {
            m_playhead = s.stamp;
            float span = viewRight() - viewLeft();
            m_cam.x = s.x + span * 0.2f;
            m_cam.y += (s.y - m_cam.y) * std::min(1.f, dt * 4.f);
            applyCamera();
        }

        // your own icon where the playhead is
        void placeIcons() {
            GhostSample const* s = sampleAt(m_ghost.samples(), m_playhead);
            if (!s) s = sampleAt(m_old, m_playhead);
            for (int p = 0; p < 2; ++p) {
                int mode = !s || (p == 1 && !s->second) ? -1 : std::clamp<int>(p ? s->mode2 : s->mode, 0, SM_COUNT - 1);
                if (mode >= 0 && !m_icons[p][mode]) {
                    auto* icon = mode == SM_SHIP ? synca::shipIconNode() : synca::modeIconNode(mode);
                    if (icon) m_world->addChild(m_icons[p][mode] = icon, 3);
                }
                for (int m = 0; m < SM_COUNT; ++m) {
                    auto* icon = m_icons[p][m];
                    if (!icon) continue;
                    icon->setVisible(m == mode);
                    if (m != mode) continue;
                    float size = s->mini ? 0.6f : 1.f;
                    icon->setPosition(p ? CCPoint(s->x2, s->y2) : CCPoint(s->x, s->y));
                    icon->setRotation(p ? s->rot2 : s->rot);
                    icon->setScaleX(size);
                    icon->setScaleY((p ? s->flip2 : s->flip) && mode != SM_CUBE && mode != SM_BALL ? -size : size);
                }
            }
        }

        // ---------------------------------------------------------------- TEST: an icon plays the ghost's path from the playhead

        void startTest() {
            if (m_testing) {
                stopTest();
                return;
            }
            if (m_ghost.samples().empty()) {
                note(m_ghostOk ? std::string("No path yet to test (the ghost has not started).") : m_ghost.result().text());
                return;
            }
            m_testing = true;
            m_testStamp = static_cast<float>(std::max(m_playhead, m_ghost.samples().front().stamp));
            act("TEST from the playhead", { 255, 214, 120 });
        }

        void stopTest() {
            m_testing = false;
            m_viewDirty = true;
        }

        void tickTest(float dt) {
            if (!m_testing) return;
            int stamp = static_cast<int>(m_testStamp);
            auto const* s = sampleAt(m_ghost.samples(), stamp);
            if (!s) {
                if (m_ghost.done()) {
                    note("TEST: the end of the ghost's path.");
                    stopTest();
                }
                return;   // waits for the ghost to get further
            }
            follow(*s, dt);

            auto const& r = m_ghost.result();
            if (r.hitStamp >= 0 && stamp >= r.hitStamp) {
                note(fmt::format("TEST: the ghost dies here, {:.2f}% (step {}).", r.hitPct, r.hitStamp));
                stopTest();
                return;
            }
            m_testStamp += std::min(dt, 0.05f) * static_cast<float>(std::max(240, buf.tps)) * static_cast<float>(m_unit);
        }

        // ---------------------------------------------------------------- AUTOFIX

        void startFix() {
            if (m_fix != FixState::Off) {
                stopFix("AutoFix cancelled.");
                return;
            }
            auto const& r = m_ghost.result();
            if (!m_ghost.done()) {
                note("AutoFix: wait for the ghost to finish (it is at " + fmt::format("{:.1f}%", m_ghost.progress() * 100.f) + ").");
                return;
            }
            if (r.kind != GhostResult::Kind::Failed || r.hitStamp < 0) {
                note("AutoFix: the ghost does not die, there is nothing to fix.");
                return;
            }
            m_fixDeathPct = r.hitPct;
            m_fixStopAt = r.hitStep + CONTINUE_STEPS;
            m_survivors.clear();
            m_survivorShown = 0;
            m_search.start(m_work.events, r.hitStamp, m_fixRange, static_cast<fix::Direction>(m_fixDir), m_unit, 3);
            if (m_search.empty()) {
                note("AutoFix: there is no click before the death to move.");
                return;
            }
            m_fix = FixState::Searching;
            m_fixRunning = false;
            stopTest();
            note(fmt::format("AutoFix: {} tries for the death at {:.2f}% (AUTOFIX again cancels).", m_search.total(), r.hitPct));
            act("AutoFix started", { 255, 214, 120 });
        }

        void stopFix(std::string const& why) {
            m_fix = FixState::Off;
            m_fixRunning = false;
            m_fixRun.cancel();
            if (m_acceptItem) m_acceptItem->setVisible(false);
            if (m_rejectItem) m_rejectItem->setVisible(false);
            if (!why.empty()) note(why);
            m_viewDirty = true;
        }

        // v1.77.0 (M5 E) THE SCORE of a candidate that lives (lower is better), every part measured:
        //   shift  = steps the edges moved x 10 (the smallest change to your macro first)
        //   part   = 0 the whole click, 4 its release alone, 6 its press alone (a click's own rhythm kept first)
        //   route  = how far its path strays from the path you had before the death, mean units over that stretch (your route kept)
        //   margin = 40 / (1 + the units it clears the death spot by, at the death's step) (a fix that barely scrapes past scores worse)
        Survivor scoreSurvivor(fix::Candidate const& c, int from) {
            Survivor s;
            s.cand = c;
            s.events = m_candEvents;
            s.from = from;
            s.samples = m_fixRun.samples();
            s.shift = 10.f * static_cast<float>(std::abs(c.delta) / std::max(1, m_unit));
            s.part = c.part == fix::Part::Whole ? 0.f : c.part == fix::Part::Release ? 4.f : 6.f;
            auto const& before = m_ghost.samples();
            auto const& death = m_ghost.result();
            double sum = 0.0;
            int n = 0;
            for (auto const& g : s.samples) {
                if (g.stamp < from) continue;
                if (g.stamp >= death.hitStamp) {
                    // the first step at or after the old death: how far from the death spot it is
                    s.margin = 40.f / (1.f + std::hypot(g.x - death.hitX, g.y - death.hitY));
                    break;
                }
                if (auto const* b = sampleAt(before, g.stamp)) {
                    sum += std::abs(g.y - b->y);
                    ++n;
                }
            }
            s.route = n > 0 ? static_cast<float>(sum / n) : 0.f;
            s.score = s.shift + s.part + s.route + s.margin;
            return s;
        }

        void showSurvivor(size_t i) {
            if (i >= m_survivors.size()) return;
            m_survivorShown = i;
            auto const& s = m_survivors[i];
            m_cand = s.cand;
            m_candEvents = s.events;
            m_candFrom = s.from;
            m_fix = FixState::Found;
            m_acceptItem->setVisible(true);
            m_rejectItem->setVisible(true);
            auto const* press = byId(s.cand.pressId);
            note(fmt::format("AutoFix {} of {}: {} of the click at step {} moved {} {} step{}, lives past {:.2f}%. Score {:.1f} (shift {:.0f} + part {:.0f} + route {:.1f} + margin {:.1f}). Green = its path. ACCEPT or REJECT.",
                i + 1, m_survivors.size(), fix::partName(s.cand.part), press ? press->frame : s.cand.clickFrame, s.cand.delta < 0 ? "earlier by" : "later by",
                std::abs(s.cand.delta) / m_unit, std::abs(s.cand.delta) / m_unit == 1 ? "" : "s", m_fixDeathPct, s.score, s.shift, s.part, s.route, s.margin));
            editorLog(fmt::format("AUTOFIX candidate {} of {}: score {:.2f} = shift {:.1f} + part {:.1f} + route {:.2f} + margin {:.2f}", i + 1,
                m_survivors.size(), s.score, s.shift, s.part, s.route, s.margin));
            m_viewDirty = true;
        }

        void finishSurvivors() {
            std::sort(m_survivors.begin(), m_survivors.end(), [](Survivor const& a, Survivor const& b) { return a.score < b.score; });
            showSurvivor(0);
        }

        void tickFix(double budgetMs) {
            if (m_fix != FixState::Searching) return;
            auto began = std::chrono::steady_clock::now();
            while (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() < budgetMs) {
                if (!m_fixRunning) {
                    fix::Candidate c;
                    if (!m_search.next(c)) {
                        if (!m_survivors.empty()) {
                            finishSurvivors();   // fewer than wanted, but some lived
                            return;
                        }
                        stopFix(fmt::format("AutoFix: none of the {} tries lives past {:.2f}%. Try a bigger range, or fix an earlier click by hand.",
                            m_search.total(), m_fixDeathPct));
                        return;
                    }
                    int from = 0;
                    if (!fix::apply(m_work.events, c, m_candEvents, from, m_work.startFrame)) continue;   // it would pass another click
                    if (!m_fixRun.forkFrom(m_layer, m_ghost, m_candEvents, from, m_fixStopAt, true)) {
                        stopFix("AutoFix: " + m_fixRun.result().text());
                        return;
                    }
                    m_cand = c;
                    m_candFrom = from;
                    m_fixRunning = true;
                }
                double left = budgetMs - std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
                m_fixRun.step(m_layer, std::max(0.5, left));
                if (!m_fixRun.done()) return;
                m_fixRunning = false;
                if (m_fixRun.result().kind == GhostResult::Kind::Completed && m_fixRun.result().hitStep < 0) {
                    // v1.77.0: it lives: scored and kept; the search goes on until it has a few to compare
                    m_survivors.push_back(scoreSurvivor(m_cand, m_candFrom));
                    if (m_survivors.size() >= SURVIVORS_WANTED) {
                        finishSurvivors();
                        return;
                    }
                }
            }
        }

        void acceptFix() {
            if (m_fix != FixState::Found) return;
            auto before = m_work.events;
            m_history.push(before);
            m_work.events = m_candEvents;
            std::vector<int> ids = { m_cand.pressId };
            if (m_cand.releaseId >= 0) ids.push_back(m_cand.releaseId);
            m_sel = std::set<int>(ids.begin(), ids.end());
            stopFix("");
            afterEdit(m_candFrom);
            note("AutoFix applied (Ctrl+Z undoes it). The ghost runs the whole macro again from there.");
            act("AutoFix applied", { 120, 255, 170 });
        }

        void rejectFix() {
            if (m_fix != FixState::Found) return;
            if (m_survivorShown + 1 < m_survivors.size()) {
                showSurvivor(m_survivorShown + 1);   // the next best
                return;
            }
            // every one shown: look for more
            m_survivors.clear();
            m_survivorShown = 0;
            m_fix = FixState::Searching;
            m_acceptItem->setVisible(false);
            m_rejectItem->setVisible(false);
            note("AutoFix: looking further...");
        }

        // ---------------------------------------------------------------- WINDOWS

        Window const* windowOf(int pressId) const {
            for (auto const& w : m_work.windows) {
                if (w.id == pressId) return &w;
            }
            return nullptr;
        }

        void startWindows(bool all) {
            if (m_winJob.active && !m_winJob.automatic) {
                m_winJob = {};
                m_winRun.cancel();
                note("WINDOWS stopped.");
                return;
            }
            if (!m_ghost.done()) {
                note("WINDOWS: wait for the ghost to finish first.");
                return;
            }
            m_winRun.cancel();
            int death = m_ghost.result().hitStamp;
            WinJob job;
            for (auto const& e : m_work.events) {
                if (!e.down || (e.flags & FLAG_SYNC)) continue;
                if (death >= 0 && e.frame >= death) break;   // after the ghost's death a window means nothing
                if (!all && !m_sel.count(e.id) && !(e.pair >= 0 && m_sel.count(e.pair))) continue;
                job.presses.push_back(e.id);
            }
            if (job.presses.empty()) {
                note(all ? "WINDOWS: no click before the death to measure." : "WINDOW: select a click first.");
                return;
            }
            job.active = true;
            m_winJob = job;
            note(fmt::format("Measuring the window of {} click{} (WINDOWS again stops).", job.presses.size(), job.presses.size() == 1 ? "" : "s"));
        }

        // nothing else runs: the clicks in view get their windows by themselves (the numbers over the dots)
        void autoWindows() {
            if (m_winJob.active || m_fix != FixState::Off || !m_ghost.done() || m_testing || m_dragging) return;
            int death = m_ghost.result().hitStamp;
            float l = viewLeft(), r = viewRight();
            WinJob job;
            job.automatic = true;
            for (auto const& e : m_work.events) {
                if (!e.down || (e.flags & FLAG_SYNC)) continue;
                if (death >= 0 && e.frame >= death) break;
                if (m_winTried.count(e.id)) continue;
                CCPoint p;
                if (!posOf(e, p) || p.x < l || p.x > r) continue;
                job.presses.push_back(e.id);
                if (job.presses.size() >= 6) break;
            }
            if (job.presses.empty()) return;
            for (int id : job.presses) m_winTried.insert(id);
            job.active = true;
            m_winJob = job;
        }

        void finishWindow() {
            int id = m_winJob.presses[m_winJob.index];
            bool found = false;
            for (auto& w : m_work.windows) {
                if (w.id == id) {
                    w.early = m_winJob.early;
                    w.late = m_winJob.late;
                    found = true;
                }
            }
            if (!found) m_work.windows.push_back({ id, m_winJob.early, m_winJob.late });
            ++m_winJob.measured;
            if (!m_winJob.automatic) m_dirty = true;
            m_viewDirty = true;
            ++m_winJob.index;
            m_winJob.dir = -1;
            m_winJob.k = 1;
            m_winJob.early = m_winJob.late = 0;
            if (m_winJob.index >= m_winJob.presses.size()) {
                if (!m_winJob.automatic) {
                    note(fmt::format("Windows measured for {} click{} (saved with the macro).", m_winJob.measured, m_winJob.measured == 1 ? "" : "s"));
                    act(fmt::format("windows of {} click{}", m_winJob.measured, m_winJob.measured == 1 ? "" : "s"), { 140, 230, 255 });
                }
                m_winJob = {};
            }
        }

        void tickWindows(double budgetMs) {
            if (!m_winJob.active) return;
            auto began = std::chrono::steady_clock::now();
            while (m_winJob.active && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() < budgetMs) {
                if (!m_winJob.running) {
                    int id = m_winJob.presses[m_winJob.index];
                    auto const* press = byId(id);
                    if (!press || m_winJob.k > WINDOW_MAX) {
                        if (press && m_winJob.dir < 0) {
                            m_winJob.dir = 1;
                            m_winJob.k = 1;
                            continue;
                        }
                        finishWindow();
                        continue;
                    }
                    fix::Candidate c;
                    c.pressId = id;
                    c.releaseId = press->pair;
                    c.part = fix::Part::Whole;
                    c.delta = m_winJob.dir * m_winJob.k * m_unit;
                    std::vector<Event> events;
                    int from = 0;
                    int stopAt = press->frame / m_unit + WINDOW_LIVE;
                    if (!fix::apply(m_work.events, c, events, from, m_work.startFrame) || !m_winRun.forkFrom(m_layer, m_ghost, events, from, stopAt, true)) {
                        // that way is closed (another click, the start): the window ends there
                        if (m_winJob.dir < 0) {
                            m_winJob.dir = 1;
                            m_winJob.k = 1;
                        }
                        else {
                            finishWindow();
                        }
                        continue;
                    }
                    m_winJob.running = true;
                }
                double left = budgetMs - std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
                m_winRun.step(m_layer, std::max(0.5, left));
                if (!m_winRun.done()) return;
                m_winJob.running = false;
                bool alive = m_winRun.result().kind == GhostResult::Kind::Completed && m_winRun.result().hitStep < 0;
                if (alive) {
                    (m_winJob.dir < 0 ? m_winJob.early : m_winJob.late) = m_winJob.k;
                    ++m_winJob.k;
                }
                else if (m_winJob.dir < 0) {
                    m_winJob.dir = 1;
                    m_winJob.k = 1;
                }
                else {
                    finishWindow();
                }
            }
        }

        // ---------------------------------------------------------------- the ghost's result, compared and logged

        // where the ghost first leaves your recording (before the first edit only: after it, leaving it is the point)
        void compareWithRecording() {
            m_divergeStamp = -1;
            if (m_work.path.size() < 2) return;
            auto const& s = m_ghost.samples();
            if (s.empty() || m_ghost.sampleBase() != 0) return;
            for (auto const& g : s) {
                if (g.stamp >= m_firstEdit) break;
                auto const* p = pathAt(m_work, g.stamp);
                if (!p || g.stamp - p->frame > m_unit) continue;
                float dx = g.x - p->x, dy = g.y - p->y;
                if (std::abs(dx) > 6.f || std::abs(dy) > 6.f) {
                    m_divergeStamp = g.stamp;
                    m_divergeDx = dx;
                    m_divergeDy = dy;
                    return;
                }
            }
        }

        void logResult() {
            auto const& r = m_ghost.result();
            compareWithRecording();
            std::string line = fmt::format("GHOST {} | {} | {} events, first edit at {}", m_work.name, r.text(), m_work.events.size(),
                m_firstEdit == (1 << 30) ? std::string("none") : std::to_string(m_firstEdit));
            if (r.hitStamp >= 0) line += fmt::format(" | hit at ({:.1f}, {:.1f}) | {}", r.hitX, r.hitY, r.killNote.empty() ? std::string("-") : r.killNote);
            if (m_divergeStamp >= 0) line += fmt::format(" | left your recording at step {} by ({:+.1f}, {:+.1f})", m_divergeStamp, m_divergeDx, m_divergeDy);
            editorLog(line);
            say("EDITOR: {}", line);
        }

        // ---------------------------------------------------------------- the level's object pictures (the game's own)

        void syncObjects() {
            bool show = m_zoom >= 0.12f;
            // v1.77.0 (M5): blocks from a closer zoom only (a far view would need thousands of pictures), at most 900 at a time
            bool blocks = m_showBlocks && m_zoom >= 0.28f;
            float l = viewLeft() - 90.f, r = viewRight() + 90.f;
            for (auto it = m_live.begin(); it != m_live.end();) {
                auto const& mk = m_marks[it->first];
                if (!show || mk.x < l || mk.x > r || (mk.block && !blocks)) {
                    if (it->second) it->second->removeFromParent();
                    if (mk.block && m_liveBlocks > 0) --m_liveBlocks;
                    if (mk.block) m_viewDirty = true;   // the canvas draws it now
                    it = m_live.erase(it);
                }
                else {
                    ++it;
                }
            }
            if (!show) return;
            int made = 0;
            auto first = std::lower_bound(m_marks.begin(), m_marks.end(), l, [](Mark const& m, float v) { return m.x < v; });
            for (auto it = first; it != m_marks.end() && it->x <= r && made < 80; ++it) {
                size_t i = static_cast<size_t>(it - m_marks.begin());
                if (m_live.count(i)) continue;
                if (it->block && (!blocks || m_liveBlocks >= 900)) continue;
                if (it->block) ++m_liveBlocks;
                auto* obj = GameObject::createWithKey(it->objectId);
                if (!obj) {
                    m_live[i] = nullptr;
                    continue;
                }
                obj->setPosition({ it->x, it->y });
                obj->setRotation(it->rot);
                obj->setScaleX(it->sx);
                obj->setScaleY(it->sy);
                obj->setFlipX(it->flipX);
                obj->setFlipY(it->flipY);
                // blocks behind the orbs / portals, a little dimmed (the path and the clicks stay the brightest)
                m_objLayer->addChild(obj, it->block && !it->special ? -1 : 0);
                if (it->block && !it->special) obj->setOpacity(225);
                if (it->block) m_viewDirty = true;   // the canvas stops drawing it
                m_live[i] = obj;
                ++made;
            }
        }

        // ---------------------------------------------------------------- drawing (the canvas)

        // the ghost's path in view as polylines (screen pixels), split where it jumps (a teleport) and where `cls` changes
        template <class Cls>
        void pathRuns(std::vector<GhostSample> const& list, bool second, int fromStamp, Cls cls, std::vector<std::pair<int, std::vector<ec::Vec2>>>& out) {
            if (list.size() < 2) return;
            float l = viewLeft() - 30.f, r = viewRight() + 30.f;
            size_t i0 = firstAtX(list, l - 200.f, [](GhostSample const& s) { return s.x; });
            if (i0 > 0) --i0;
            int current = -1;
            ec::Vec2 last { -1e9f, -1e9f };
            for (size_t i = i0; i < list.size(); ++i) {
                auto const& s = list[i];
                if (s.stamp < fromStamp) continue;
                if (second && !s.second) {
                    current = -1;
                    continue;
                }
                float x = second ? s.x2 : s.x, y = second ? s.y2 : s.y;
                if (x > r + 200.f && s.x > r + 200.f) break;
                ec::Vec2 p = m_view.px(toScreen({ x, y }));
                int c = cls(s);
                bool jump = s.jump || (!out.empty() && current >= 0 && std::abs(p.y - last.y) > 260.f * m_view.k);
                if (c != current || jump || out.empty()) {
                    if (!jump && current >= 0 && !out.empty() && !out.back().second.empty()) {
                        ec::Vec2 joint = out.back().second.back();
                        out.push_back({ c, { joint } });
                    }
                    else {
                        out.push_back({ c, {} });
                    }
                    current = c;
                }
                auto& pts = out.back().second;
                // closer than about a pixel to the last point kept: skipped (the line looks the same, far fewer pieces)
                if (pts.empty() || std::hypot(p.x - pts.back().x, p.y - pts.back().y) >= 0.9f) pts.push_back(p);
                last = p;
            }
        }

        void renderView() {
            auto& R = m_view.raster;
            R.clear();
            float k = m_view.k;
            auto P = [&](CCPoint world) { return m_view.px(toScreen(world)); };
            float l = viewLeft() - 40.f, r = viewRight() + 40.f;

            // the floor (y 90) and the % ticks
            {
                ec::Vec2 a = P({ l, GROUND_Y }), b = P({ r, GROUND_Y });
                float bottom = static_cast<float>(R.height());
                if (a.y < bottom) R.fillRect(0.f, std::max(0.f, a.y), static_cast<float>(R.width()), bottom, ec::rgb(8, 4, 18, 0.55f));
                if (a.y > 0.f && a.y < bottom) R.polyline({ a, b }, 1.6f * k, C_FLOOR);
                std::vector<std::pair<ec::Vec2, ec::Vec2>> ticks;
                for (int pct = 0; pct <= 100; pct += 10) {
                    float x = m_layer->m_levelLength * static_cast<float>(pct) / 100.f;
                    if (x < l || x > r) continue;
                    ec::Vec2 t = P({ x, 0.f });
                    float bottom = static_cast<float>(R.height());
                    if (pct == 0 || pct == 100) ticks.push_back({ { t.x, 0.f }, { t.x, bottom } });
                    else ticks.push_back({ { t.x, bottom - 22.f * k }, { t.x, bottom - 12.f * k } });
                }
                R.segments(ticks, 1.f * k, ec::rgb(255, 160, 225, 0.35f));
            }
            // v1.77.1: the blocks the game's pictures do not show (a far zoom, or past the 900 pictures) drawn by the canvas in their own
            // shape: a block a square, a slope its triangle, a hazard a spike pointing its way, D / H / J / S blocks white
            if (m_showBlocks) {
                std::vector<std::pair<ec::Vec2, ec::Vec2>> dots;
                int drawn = 0;
                auto first = std::lower_bound(m_marks.begin(), m_marks.end(), l - 60.f, [](Mark const& m, float v) { return m.x < v; });
                for (auto it = first; it != m_marks.end() && it->x <= r + 60.f && drawn < 30000; ++it) {
                    if (!it->block) continue;
                    size_t i = static_cast<size_t>(it - m_marks.begin());
                    if (auto live = m_live.find(i); live != m_live.end() && live->second) continue;   // the game's picture is there
                    ++drawn;
                    ec::Vec2 a = P({ it->bx0, it->by0 }), b = P({ it->bx1, it->by1 });   // a: bottom left (row y grows down)
                    float x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x), y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
                    if (x1 < 0.f || y1 < 0.f || x0 > static_cast<float>(R.width()) || y0 > static_cast<float>(R.height())) continue;
                    ec::Color col = it->special ? ec::rgb(255, 255, 255, 0.6f) : it->shape == 2 ? ec::rgb(255, 90, 90, 0.6f) : ec::rgb(190, 190, 215, 0.32f);
                    if (x1 - x0 < 1.2f && y1 - y0 < 1.2f) {   // smaller than a pixel: a dot
                        float cx = (x0 + x1) / 2.f, cy = (y0 + y1) / 2.f;
                        dots.push_back({ { cx - 0.6f, cy }, { cx + 0.6f, cy } });
                        continue;
                    }
                    // the four corners in screen rows: 0 bottom left, 1 bottom right, 2 top right, 3 top left
                    ec::Vec2 c[4] = { { x0, y1 }, { x1, y1 }, { x1, y0 }, { x0, y0 } };
                    if (it->shape == 1) {
                        int e = it->corner;
                        R.triangle(c[(e + 1) % 4], c[(e + 2) % 4], c[(e + 3) % 4], col);
                    }
                    else if (it->shape == 2) {
                        ec::Vec2 mid { (x0 + x1) / 2.f, (y0 + y1) / 2.f };
                        switch (it->tip) {
                            case 0: R.triangle(c[0], c[1], { mid.x, y0 }, col); break;
                            case 1: R.triangle(c[3], c[0], { x1, mid.y }, col); break;
                            case 2: R.triangle(c[3], c[2], { mid.x, y1 }, col); break;
                            default: R.triangle(c[2], c[1], { x0, mid.y }, col); break;
                        }
                    }
                    else {
                        R.fillRect(x0, y0, x1, y1, col);
                    }
                }
                if (!dots.empty()) R.segments(dots, 1.2f * k, ec::rgb(190, 190, 215, 0.45f));
            }
            // at a far zoom the objects are ticks on the canvas (their pictures would be too small)
            if (m_zoom < 0.12f) {
                std::vector<std::pair<ec::Vec2, ec::Vec2>> orbs;
                auto first = std::lower_bound(m_marks.begin(), m_marks.end(), l, [](Mark const& m, float v) { return m.x < v; });
                for (auto it = first; it != m_marks.end() && it->x <= r; ++it) {
                    if (it->block) continue;
                    ec::Vec2 p = P({ it->x, it->y });
                    orbs.push_back({ { p.x, p.y - 2.f * k }, { p.x, p.y + 2.f * k } });
                }
                R.segments(orbs, 1.4f * k, ec::rgb(255, 220, 120, 0.7f));
            }
            // teleports: where they lead
            {
                std::vector<std::pair<ec::Vec2, ec::Vec2>> links;
                auto first = std::lower_bound(m_marks.begin(), m_marks.end(), l, [](Mark const& m, float v) { return m.x < v; });
                for (auto it = first; it != m_marks.end() && it->x <= r; ++it) {
                    if (it->teleport && it->hasTarget) links.push_back({ P({ it->x, it->y }), P({ it->tx, it->ty }) });
                }
                R.segments(links, 0.8f * k, ec::rgb(200, 130, 255, 0.45f));
                // v1.77.0 (M5): teleport triggers: a ring where they fire, a line to where they send you
                std::vector<std::pair<ec::Vec2, ec::Vec2>> trig;
                for (auto const& t : m_teleTriggers) {
                    if (std::max(t.x, t.tx) < l || std::min(t.x, t.tx) > r) continue;
                    ec::Vec2 a = P({ t.x, t.y });
                    trig.push_back({ a, P({ t.tx, t.ty }) });
                    R.ring(a, 6.f * k, 1.4f * k, ec::rgb(200, 130, 255, 0.85f));
                }
                R.segments(trig, 0.8f * k, ec::rgb(200, 130, 255, 0.45f));
            }
            // v1.77.0 (M5): where the level's triggers will move objects near the playhead (orange: the same plan the assists use)
            if (m_showMovers) {
                for (auto const& mv : m_movers) {
                    if (mv.maxX < l || mv.minX > r) continue;
                    std::vector<ec::Vec2> pts;
                    for (auto const& q : mv.pts) pts.push_back(P(q));
                    float w = mv.objects > 1 ? 1.6f : 1.1f;
                    R.polyline(pts, w * k, ec::rgb(255, 170, 70, 0.55f));
                    R.ring(pts.front(), 2.6f * k, 1.f * k, ec::rgb(255, 170, 70, 0.8f));   // where it starts
                    if (mv.vanishes) R.segments({ { { pts.back().x - 3.f * k, pts.back().y - 3.f * k }, { pts.back().x + 3.f * k, pts.back().y + 3.f * k } },
                                         { { pts.back().x - 3.f * k, pts.back().y + 3.f * k }, { pts.back().x + 3.f * k, pts.back().y - 3.f * k } } },
                            1.2f * k, ec::rgb(255, 170, 70, 0.9f));
                    else R.disc(pts.back(), 2.6f * k, ec::rgb(255, 170, 70, 0.85f));   // where it ends
                }
            }
            // v1.77.1: the route (the pins from left to right), a dashed line the ghost's path should follow
            if (m_work.pins.size() >= 2) {
                std::vector<std::pair<ec::Vec2, ec::Vec2>> dashes;
                for (size_t i = 0; i + 1 < m_work.pins.size(); ++i) {
                    auto const& a = m_work.pins[i];
                    auto const& b = m_work.pins[i + 1];
                    if (std::max(a.x, b.x) < l || std::min(a.x, b.x) > r) continue;
                    ec::Vec2 pa = P({ a.x, a.y }), pb = P({ b.x, b.y });
                    float len = std::hypot(pb.x - pa.x, pb.y - pa.y);
                    float dash = 6.f * k;
                    int n = std::min(400, static_cast<int>(len / dash));
                    for (int d = 0; d < n; d += 2) {
                        float t0 = static_cast<float>(d) / static_cast<float>(std::max(1, n)), t1 = static_cast<float>(d + 1) / static_cast<float>(std::max(1, n));
                        dashes.push_back({ { pa.x + (pb.x - pa.x) * t0, pa.y + (pb.y - pa.y) * t0 }, { pa.x + (pb.x - pa.x) * t1, pa.y + (pb.y - pa.y) * t1 } });
                    }
                }
                R.segments(dashes, 1.3f * k, ec::rgb(120, 255, 220, 0.55f));
            }
            // v1.77.0 (M5): the path pins and how far the ghost's path passes from each
            for (size_t i = 0; i < m_work.pins.size(); ++i) {
                auto const& pin = m_work.pins[i];
                if (pin.x < l || pin.x > r) continue;
                ec::Vec2 c = P({ pin.x, pin.y });
                float s = 6.f * k;
                ec::Color col = static_cast<int>(i) == m_pinSel ? C_SEL : ec::rgb(120, 255, 220);
                R.triangle({ c.x, c.y - s }, { c.x + s, c.y }, { c.x, c.y + s }, col);
                R.triangle({ c.x, c.y - s }, { c.x, c.y + s }, { c.x - s, c.y }, col);
            }

            // your recording, grey
            if (m_showRecorded && m_work.path.size() > 2) {
                std::vector<ec::Vec2> pts;
                std::vector<std::vector<ec::Vec2>> runs;
                size_t i0 = firstAtX(m_work.path, l - 200.f, [](PathPoint const& p) { return p.x; });
                for (size_t i = i0; i < m_work.path.size(); ++i) {
                    auto const& p = m_work.path[i];
                    if (p.x > r + 200.f) break;
                    ec::Vec2 q = P({ p.x, p.y });
                    if (!pts.empty() && std::abs(q.y - pts.back().y) > 260.f * k) {
                        runs.push_back(std::move(pts));
                        pts.clear();
                    }
                    if (pts.empty() || std::hypot(q.x - pts.back().x, q.y - pts.back().y) >= 0.9f) pts.push_back(q);
                }
                runs.push_back(std::move(pts));
                for (auto const& run : runs) R.polyline(run, 1.f * k, C_REC);
            }

            auto const& now = m_ghost.samples();
            auto const& res = m_ghost.result();
            int hit = res.hitStamp;

            // the measured windows: the stretch of the path a press may move in and still live (red = 2 steps or fewer)
            for (auto const& w : m_work.windows) {
                auto const* press = byId(w.id);
                if (!press) continue;
                int a = press->frame - w.early * m_unit, b = press->frame + w.late * m_unit;
                std::vector<ec::Vec2> pts;
                for (int s = a; s <= b; s += m_unit) {
                    CCPoint q;
                    if (posAt(s, q)) {
                        if (q.x < l || q.x > r) continue;
                        pts.push_back(P(q));
                    }
                }
                if (pts.size() >= 2) R.polyline(pts, 7.f * k, w.early + w.late + 1 <= 2 ? C_TIGHT : C_WINDOW);
            }

            // the run before the last edit, faint, where the new one has not got yet
            if (!m_old.empty() && !m_ghost.done()) {
                std::vector<std::pair<int, std::vector<ec::Vec2>>> runs;
                pathRuns(m_old, false, now.empty() ? 0 : now.back().stamp, [](GhostSample const&) { return 0; }, runs);
                for (auto const& [c, pts] : runs) R.polyline(pts, 1.2f * k, C_OLD);
            }
            // the ghost: white, thick while held, faint after its death; Player 2 in a dual too
            for (int second = 0; second < 2; ++second) {
                std::vector<std::pair<int, std::vector<ec::Vec2>>> runs;
                pathRuns(now, second == 1, 0, [hit](GhostSample const& s) { return (hit >= 0 && s.stamp > hit) ? 2 : (s.held ? 1 : 0); }, runs);
                for (auto const& [c, pts] : runs) {
                    ec::Color col = second ? C_P2 : C_PATH;
                    if (c == 2) col.a = C_PATH_DEAD.a;
                    R.polyline(pts, (c == 1 ? 2.8f : 1.5f) * k, col);
                }
            }
            // where the gamemode changes on the path: a small dot in the new gamemode's colour
            for (size_t i = 1; i < now.size(); ++i) {
                if (now[i].mode == now[i - 1].mode || now[i].x < l || now[i].x > r) continue;
                R.disc(P({ now[i].x, now[i].y }), 3.2f * k, modeTint(now[i].mode));
            }
            // AutoFix: what it found, in green
            if (m_fix == FixState::Found && m_survivorShown < m_survivors.size()) {
                std::vector<std::pair<int, std::vector<ec::Vec2>>> runs;
                pathRuns(m_survivors[m_survivorShown].samples, false, 0, [](GhostSample const&) { return 0; }, runs);
                for (auto const& [c, pts] : runs) R.polyline(pts, 2.f * k, C_FIX);
            }

            // the clicks: releases (rings) first, then presses (dots) over them; the selected ones in gold
            for (int pass = 0; pass < 2; ++pass) {
                for (auto const& e : m_work.events) {
                    if (e.down != (pass == 1)) continue;
                    CCPoint w;
                    if (!posOf(e, w) || w.x < l || w.x > r) continue;
                    ec::Vec2 p = P(w);
                    bool sel = m_sel.count(e.id) > 0;
                    bool p2 = m_work.twoPlayer && e.player == 2;
                    float fade = (e.flags & FLAG_SYNC) ? 0.5f : 1.f;
                    if (sel) R.ring(p, (e.down ? 8.5f : 7.5f) * k, 1.8f * k, C_SEL);
                    if (e.down) {
                        ec::Color c = p2 ? C_PRESS_P2 : C_PRESS;
                        c.a *= fade;
                        R.disc(p, 5.2f * k, c);
                        R.ring(p, 5.2f * k, 1.3f * k, ec::rgb(255, 255, 255, 0.95f * fade));
                    }
                    else {
                        ec::Color c = p2 ? C_RELEASE_P2 : C_RELEASE;
                        c.a *= fade;
                        R.ring(p, 4.4f * k, 1.7f * k, c);
                    }
                }
            }

            // the playhead: a line over the canvas and a big ring on the path (drag either)
            CCPoint head;
            if (posAt(m_playhead, head)) {
                ec::Vec2 p = P(head);
                float bright = m_headDrag ? 0.75f : 0.38f;
                R.polyline({ { p.x, 0.f }, { p.x, static_cast<float>(R.height()) } }, 1.f * k, ec::rgb(255, 255, 255, bright));
                R.ring(p, std::max(11.f, 23.f * m_zoom + 2.f) * k, 1.6f * k, ec::rgb(255, 255, 255, m_headDrag ? 1.f : 0.75f));   // (round your icon)
            }
            else {
                float sx = toScreen({ static_cast<float>(m_playhead / m_unit) * 1.3f, 0.f }).x;
                ec::Vec2 p = m_view.px({ sx, 0.f });
                R.polyline({ { p.x, 0.f }, { p.x, static_cast<float>(R.height()) } }, 1.f * k, ec::rgb(255, 255, 255, 0.3f));
            }

            // the death
            if (hit >= 0) {
                ec::Vec2 p = P({ res.hitX, res.hitY });
                float s = 7.f * k;
                R.segments({ { { p.x - s, p.y - s }, { p.x + s, p.y + s } }, { { p.x - s, p.y + s }, { p.x + s, p.y - s } } }, 2.6f * k, C_DEATH);
                R.ring(p, 12.f * k, 1.2f * k, ec::rgb(255, 64, 72, 0.6f));
            }

            // the box being dragged
            if (m_boxing) {
                ec::Vec2 a = m_view.px(m_touchStart), b = m_view.px(m_touchNow);
                R.fillRect(a.x, a.y, b.x, b.y, ec::rgb(255, 220, 90, 0.10f));
                R.roundBox(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y), 2.f * k, ec::rgb(0, 0, 0, 0.f), 1.f * k,
                    ec::rgb(255, 220, 90, 0.9f));
            }
            m_view.upload();
            placeLabels();
        }

        // the window numbers over the measured presses, the death's label, the % labels (screen labels that follow the view)
        void placeLabels() {
            size_t used = 0;
            float l = viewLeft(), r = viewRight();
            auto const& res = m_ghost.result();
            CCPoint died = res.hitStamp >= 0 ? toScreen({ res.hitX, res.hitY }) : CCPoint(-1e6f, 0.f), taken(-1e6f, 0.f);
            for (auto const& w : m_work.windows) {
                auto const* press = byId(w.id);
                if (!press) continue;
                CCPoint p;
                if (!posOf(*press, p) || p.x < l || p.x > r) continue;
                CCPoint s = toScreen(p);
                if (ccpDistance(s, died) < 46.f || ccpDistance(s, taken) < 34.f) continue;   // (no number on another one: nearer, there is room)
                taken = s;
                if (used >= 48) break;
                if (used >= m_winLabels.size()) {
                    auto* label = CCLabelBMFont::create("", fontBody());
                    label->setScale(0.85f);
                    this->addChild(label, 22);
                    m_winLabels.push_back(label);
                }
                auto* label = m_winLabels[used++];
                bool tight = w.early + w.late + 1 <= 2;
                label->setString(fmt::format("-{} / +{}", w.early, w.late).c_str());
                label->setColor(tight ? ccColor3B { 255, 110, 110 } : ccColor3B { 150, 230, 255 });
                label->setPosition({ s.x, s.y + std::max(16.f, 23.f * m_zoom + 10.f) });   // (clear of your icon)
                label->setVisible(m_canvas.containsPoint(s));
            }
            for (size_t i = used; i < m_winLabels.size(); ++i) m_winLabels[i]->setVisible(false);
            if (res.hitStamp >= 0) {
                CCPoint s = died;
                m_deathLabel->setString(fmt::format("DIES {:.2f}%", res.hitPct).c_str());
                m_deathLabel->setPosition({ s.x, s.y - std::max(22.f, 23.f * m_zoom + 10.f) });
                m_deathLabel->setVisible(m_canvas.containsPoint(s));
            }
            else {
                m_deathLabel->setVisible(false);
            }
            // v1.77.0 (M5 A): each pin says how far the ghost's path passes from it
            for (size_t i = 0; i < m_work.pins.size() && i < 32; ++i) {
                if (i >= m_pinLabels.size()) {
                    auto* label = CCLabelBMFont::create("", fontBody());
                    label->setScale(0.85f);
                    this->addChild(label, 22);
                    m_pinLabels.push_back(label);
                }
                auto const& pin = m_work.pins[i];
                float miss = pinMiss(pin);
                auto* label = m_pinLabels[i];
                label->setString(miss < 0.f ? fmt::format("PIN {}  not reached", i + 1).c_str()
                                            : fmt::format("PIN {}  misses by {:.0f}u", i + 1, miss).c_str());
                label->setColor(miss < 0.f ? ccColor3B { 255, 110, 110 } : miss <= 15.f ? ccColor3B { 120, 255, 160 } : ccColor3B { 255, 210, 120 });
                CCPoint s = toScreen({ pin.x, pin.y });
                label->setPosition({ s.x, s.y + 14.f });
                label->setVisible(m_canvas.containsPoint(s));
            }
            for (size_t i = std::min<size_t>(m_work.pins.size(), 32); i < m_pinLabels.size(); ++i) m_pinLabels[i]->setVisible(false);
            for (auto& [label, pct] : m_pctLabels) {
                float wx = m_layer->m_levelLength * static_cast<float>(pct) / 100.f;
                float sx = toScreen({ wx, 0.f }).x;
                bool in = sx > m_canvas.getMinX() + 8.f && sx < m_canvas.getMaxX() - 8.f;
                label->setVisible(in);
                label->setPosition({ sx, m_canvas.getMinY() + 6.f });
            }
        }

        // THE TIMELINE: the whole level in one bar
        void renderTimeline() {
            auto& R = m_time.raster;
            R.clear();
            float k = m_time.k;
            float w = static_cast<float>(R.width()), h = static_cast<float>(R.height());
            float x0 = 8.f * k, x1 = w - 8.f * k, y = h / 2.f;
            float total = std::max(1.f, m_levelLength);
            auto tx = [&](float worldX) { return x0 + (x1 - x0) * std::clamp(worldX / total, 0.f, 1.f); };
            R.polyline({ { x0, y }, { x1, y } }, 2.f * k, ec::rgb(255, 255, 255, 0.18f));
            if (!m_ghost.samples().empty()) {
                bool ok = m_ghost.done() && m_ghost.result().kind == GhostResult::Kind::Completed;
                R.polyline({ { x0, y }, { tx(m_ghost.samples().back().x), y } }, 2.f * k, ok ? ec::rgb(90, 255, 140, 0.8f) : ec::rgb(255, 110, 210, 0.8f));
            }
            std::vector<std::pair<ec::Vec2, ec::Vec2>> ticks, clicks, chosen, marks;
            for (int pct = 0; pct <= 100; pct += 10) {
                float x = x0 + (x1 - x0) * static_cast<float>(pct) / 100.f;
                ticks.push_back({ { x, y - 5.f * k }, { x, y + 5.f * k } });
            }
            R.segments(ticks, 0.8f * k, ec::rgb(255, 255, 255, 0.3f));
            for (auto const& mk : m_marks) {
                if (mk.mode < 0 || mk.block) continue;
                float x = tx(mk.x);
                marks.push_back({ { x, y + 4.f * k }, { x, y + 8.f * k } });
            }
            R.segments(marks, 1.f * k, ec::rgb(190, 170, 255, 0.6f));
            // v1.77.0 (M5 C) THE TRACKS: a 2-player level has Player 1 above and Player 2 below, each with its own clicks (moving one never
            // moves the other); a dual driven by one input is one track, with the dual parts shaded (both icons follow that one input)
            bool twoTracks = m_work.twoPlayer;
            float y1 = twoTracks ? y + 4.5f * k : y, y2 = y - 4.5f * k, half = twoTracks ? 3.5f * k : 6.f * k;
            if (twoTracks) {
                R.polyline({ { x0, y2 }, { x1, y2 } }, 1.f * k, ec::rgb(150, 245, 235, 0.25f));
            }
            else {
                // the dual parts (from the ghost's run: where it had two icons)
                auto const& s = m_ghost.samples();
                float start = -1.f;
                for (size_t i = 0; i <= s.size(); ++i) {
                    bool dual = i < s.size() && s[i].second;
                    if (dual && start < 0.f) start = s[i].x;
                    if (!dual && start >= 0.f) {
                        float end = i > 0 ? s[i - 1].x : start;
                        R.fillRect(tx(start), y - 8.f * k, std::max(tx(start) + 1.f, tx(end)), y + 8.f * k, ec::rgb(150, 245, 235, 0.12f));
                        start = -1.f;
                    }
                }
            }
            std::vector<std::pair<ec::Vec2, ec::Vec2>> clicks2;
            for (auto const& e : m_work.events) {
                CCPoint p;
                if (!e.down || !posOf(e, p)) continue;
                float x = tx(p.x);
                bool second = twoTracks && e.player == 2;
                float yy = second ? y2 : y1;
                (m_sel.count(e.id) ? chosen : second ? clicks2 : clicks).push_back({ { x, yy - half }, { x, yy + half } });
            }
            R.segments(clicks, 0.8f * k, ec::rgb(178, 124, 255, 0.85f));
            R.segments(clicks2, 0.8f * k, ec::rgb(70, 222, 200, 0.85f));
            R.segments(chosen, 1.2f * k, C_SEL);
            // the recorded markers: teleports violet, orbs yellow (gamemode portals are the ticks under the line)
            std::vector<std::pair<ec::Vec2, ec::Vec2>> tele, orbs;
            for (auto const& mk : m_work.markers) {
                if (mk.kind != MarkerKind::Teleport && mk.kind != MarkerKind::Orb) continue;
                float x = tx(mk.x);
                (mk.kind == MarkerKind::Teleport ? tele : orbs).push_back({ { x, y - 9.f * k }, { x, y - 6.f * k } });
            }
            R.segments(tele, 1.2f * k, ec::rgb(200, 130, 255, 0.9f));
            R.segments(orbs, 1.f * k, ec::rgb(255, 220, 80, 0.8f));
            auto const& res = m_ghost.result();
            if (res.hitStamp >= 0) {
                float x = tx(res.hitX);
                R.polyline({ { x, y - 9.f * k }, { x, y + 9.f * k } }, 1.6f * k, C_DEATH);
            }
            CCPoint head;
            if (posAt(m_playhead, head)) {
                float x = tx(head.x);
                R.polyline({ { x, y - 9.f * k }, { x, y + 9.f * k } }, 1.3f * k, C_WHITE);
            }
            float vl = tx(viewLeft()), vr = tx(viewRight());
            R.roundBox(vl, y - 9.f * k, std::max(vl + 2.f, vr), y + 9.f * k, 3.f * k, ec::rgb(255, 90, 200, 0.14f), 0.8f * k, ec::rgb(255, 140, 220, 0.85f));
            m_time.upload();
        }

        // ---------------------------------------------------------------- the panels' text

        void refreshText() {
            m_title->setString(fmt::format("{}{}", m_work.name, m_dirty ? " *" : "").c_str());
            m_title->limitLabelWidth(m_win.width - 236.f, 0.5f, 0.2f);
            std::string line;
            auto const& r = m_ghost.result();
            if (m_noteTime > 0.f && !m_note.empty()) line = m_note;
            else if (!m_ghostOk) line = r.text();
            else if (!m_ghost.done()) line = fmt::format("Ghost: running... {:.1f}%", m_ghost.progress() * 100.f);
            else line = r.text();
            m_status->setString(line.c_str());
            m_status->limitLabelWidth(m_win.width - 236.f, 0.86f, 0.3f);
            // what to do now, big, over the picture
            std::string hint;
            if (m_making) hint = m_makeWait > 0.f || m_ghost.stepNow() < m_makeTo ? "GET READY" : "HOLD SPACE OR THE MOUSE TO CLICK, ENTER STOPS";
            else if (m_work.events.empty() && !tutorialOpen()) hint = "NO CLICKS YET: MAKE PATH, OR DOUBLE-CLICK WHERE A CLICK GOES";
            hint = trText(hint);
            if (hint != m_hint->getString()) {
                m_hint->setString(hint.c_str());
                m_hint->limitLabelWidth(m_canvas.size.width - 40.f, 0.5f, 0.2f);
            }
            m_hint->setOpacity(static_cast<GLubyte>(205.f + 50.f * std::sin(m_age * 4.f)));
            if (m_makeLabel) {
                auto name = trText(m_making ? "STOP" : "MAKE PATH");
                if (name != m_makeLabel->getString()) m_makeLabel->setString(name.c_str());
            }
            for (auto [tag, lit] : m_lit) lit->setVisible(tag == TAG_BLOCKS ? m_showBlocks : tag == TAG_MOVERS ? m_showMovers : m_showRecorded);
            m_status->setColor(m_noteTime > 0.f ? ccColor3B { 255, 225, 140 } : ccColor3B { 230, 230, 240 });

            // THE GHOST
            std::string g;
            ccColor3B gc { 235, 235, 245 };
            float progress = m_ghostOk ? std::clamp(m_ghost.progress(), 0.f, 1.f) : 0.f;
            if (!m_ghostOk) {
                g = r.why.empty() ? r.text() : r.why;
                gc = { 255, 200, 120 };
            }
            else if (!m_ghost.done()) {
                g = m_making ? fmt::format("you fly it: {:.1f}%", progress * 100.f) : fmt::format("running... {:.1f}%", progress * 100.f);
            }
            else if (r.kind == GhostResult::Kind::Completed) {
                g = "COMPLETED the level";
                gc = { 120, 255, 170 };
                progress = 1.f;
            }
            else if (r.kind == GhostResult::Kind::Failed) {
                gc = { 255, 120, 130 };
                g = fmt::format("DIES at {:.2f}%  (step {})\n{}{}", r.hitPct, r.hitStamp, macro::modeName(r.hitMode), r.hitPlayer == 2 ? ", Player 2" : "");
                g += "\non " + killerText();
                if (r.lastEvent >= 0 && static_cast<size_t>(r.lastEvent) < m_work.events.size()) {
                    auto const& e = m_work.events[static_cast<size_t>(r.lastEvent)];
                    g += fmt::format("\n{} steps after {} #{}", (r.hitStamp - e.frame) / m_unit, e.down ? "press" : "release", numberOf(e.id));
                }
                if (m_divergeStamp >= 0) g += fmt::format("\nleft your recording at step {}", m_divergeStamp);
            }
            else {
                g = r.text();
                gc = { 255, 214, 140 };
            }
            setLines(m_ghostText, g, GHOST_TEXT);
            m_ghostText->setColor(gc);
            float barW = RIGHT_W - 70.f;
            m_bar->setContentSize({ std::max(1.f, barW * progress), 4.f });
            m_bar->setColor(m_ghost.done() && r.kind == GhostResult::Kind::Completed ? ccColor3B { 90, 255, 140 }
                    : m_ghost.done() && r.kind == GhostResult::Kind::Failed ? ccColor3B { 255, 80, 90 } : ccColor3B { 255, 110, 210 });

            // THE PLAYHEAD, THE SELECTION, THE MACRO
            auto c = count(m_work.events);
            CCPoint head;
            bool haveHead = posAt(m_playhead, head);
            std::string info = fmt::format("PLAYHEAD  step {}\n{}  {}{}\n", m_playhead, haveHead ? fmt::format("{:.2f}%", pctOf(head.x)) : std::string("-"),
                macro::modeName(modeAt(m_playhead)), heldAt(m_work.events, 1, m_playhead) ? "  held" : "");
            if (!m_sel.empty()) {
                Event const* first = nullptr;
                for (auto const& e : m_work.events) {
                    if (m_sel.count(e.id)) {
                        first = &e;
                        break;
                    }
                }
                info += fmt::format("\nSELECTED  {}\n", selectionWord());
                if (first) {
                    auto const* other = first->pair >= 0 ? byId(first->pair) : nullptr;
                    info += fmt::format("{} #{}  step {}{}\n", first->down ? "press" : "release", numberOf(first->down ? first->id : (other ? other->id : first->id)),
                        first->frame, m_work.twoPlayer && first->player == 2 ? "  P2" : "");
                    info += other ? fmt::format("hold {} steps\n", std::abs(other->frame - first->frame) / m_unit) : std::string("no other half\n");
                    int pressId = first->down ? first->id : first->pair;
                    if (auto const* w = pressId >= 0 ? windowOf(pressId) : nullptr) {
                        info += fmt::format("window -{} / +{}{}\n", w->early, w->late, w->early + w->late + 1 <= 2 ? "  TIGHT" : "");
                    }
                }
            }
            info += fmt::format("\nMACRO  {} click{}{}\n", c.presses, c.presses == 1 ? "" : "s", c.synced ? fmt::format(" (+{} sync)", c.synced) : std::string());
            if (m_sel.empty() && c.presses > 0 && !m_making) info += "\nClick a dot to pick it, drag it to move it.";
            setLines(m_info, info, INFO_TEXT);

            std::string fixText = fmt::format("AUTOFIX  {}", m_fixDir == 0 ? "earlier + later" : m_fixDir == 1 ? "earlier only" : "later only");
            if (m_fix == FixState::Searching) {
                fixText += fmt::format("\ntrying {} / {}, lived {}", m_search.tried(), m_search.total(), m_survivors.size());
            }
            else if (m_fix == FixState::Found) {
                if (m_survivorShown < m_survivors.size()) {
                    fixText += fmt::format("\ncandidate {} / {}  score {:.0f} (lower is better)\naccept?", m_survivorShown + 1, m_survivors.size(),
                        m_survivors[m_survivorShown].score);
                }
                else fixText += "\nfound: accept?";
            }
            if (m_winJob.active && !m_winJob.automatic) fixText += fmt::format("\nwindows {} / {}", m_winJob.index + 1, m_winJob.presses.size());
            if (m_route.active) {
                fixText += fmt::format("\nROUTE pin {} / {}  {}", std::min(m_route.pin + 1, m_work.pins.size()), m_work.pins.size(),
                    m_route.waitGhost ? std::string("(ghost)") : fmt::format("try {} / {}", m_route.next, m_route.tries.size()));
                if (m_route.bestMiss >= 0.f) fixText += fmt::format("\nbest pass {:.0f}u", m_route.bestMiss);
            }
            setLines(m_fixLabel, fixText, FIX_TEXT);
            layoutPanel();
        }

        // the right panel from the top down: each block starts under the one above it
        void layoutPanel() {
            float H = m_win.height, px = m_win.width - RIGHT_W + 10.f;
            float buttonsY = std::min(H - TOP_H - 50.f, H - TOP_H - 22.f - m_ghostText->getScaledContentSize().height - 12.f);
            for (auto* item : { m_deathButton, m_rerunButton }) {
                if (item) item->setPositionY(buttonsY);
            }
            float infoTop = buttonsY - 14.f;
            m_info->setPosition({ px, infoTop });
            // (smaller only when there is really no room for all of it. CCNode's own setScale: the label's would break its lines again)
            float tall = m_info->getContentSize().height * INFO_TEXT, space = infoTop - 116.f;
            m_info->CCNode::setScale(tall > space ? std::max(0.5f, INFO_TEXT * space / tall) : INFO_TEXT);
        }
        // ---------------------------------------------------------------- every frame

        void update(float dt) override {
            m_age += dt;
            if (m_exitArmed > 0.f) m_exitArmed -= dt;
            if (m_noteTime > 0.f) m_noteTime -= dt;
            if (GameManager::get()->m_playLayer != m_layer) {
                // the level closed under the editor
                this->unscheduleUpdate();
                this->removeFromParentAndCleanup(true);
                return;
            }
#ifdef GEODE_IS_WINDOWS
            // the middle or the right mouse button moves the view
            bool middle = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
            bool right = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
            CCPoint mouse = geode::cocos::getMousePos();
            if ((middle && m_middle) || (right && m_right)) {
                CCPoint d = mouse - m_lastMouse;
                if (d.x != 0.f || d.y != 0.f) {
                    m_cam = m_cam - CCPoint { d.x / m_zoom, d.y / m_zoom };
                    applyCamera();
                }
            }
            m_middle = middle;
            m_right = right;
            m_lastMouse = mouse;
            auto* kb = CCKeyboardDispatcher::get();
            bool up = (GetAsyncKeyState('W') & 0x8000) != 0, down = (GetAsyncKeyState('S') & 0x8000) != 0;
            if ((up || down) && kb && !kb->getControlKeyPressed() && !synca::ui::numberBusy()) {
                m_cam.y += (up ? 1.f : -1.f) * 420.f * dt / m_zoom;
                applyCamera();
            }
#endif
            // the ghost first, then AutoFix, then the windows (the game is paused: the editor may use a little more)
            double budget = 8.0;
            tickMake(dt);
            if (!m_ghost.done() && m_ghostOk) m_ghost.step(m_layer, budget);
            else if (m_fix == FixState::Searching) tickFix(budget);
            else if (m_route.active) tickRoute(budget);
            else if (m_winJob.active) tickWindows(budget);
            else autoWindows();
            if (m_ghostOk && m_ghost.done() && !m_logged) {
                logResult();
                m_logged = true;
                m_timeDirty = true;
            }
            tickTest(dt);
            placeIcons();
            syncObjects();
            updateTooltip(dt);
            tickTutorial(dt);
            // v1.77.1: the moving objects' paths for the whole level, once the ghost has run (its path gives the triggers their time)
            if (m_showMovers && !m_moversBuilt && (m_ghost.done() || !m_ghostOk)) buildMovers();
            size_t have = m_ghost.samples().size();
            bool done = m_ghost.done();
            m_drawWait -= dt;
            if (m_viewDirty || m_testing || ((have != m_drawnSamples || done != m_wasDone) && m_drawWait <= 0.f) || m_fix == FixState::Found) {
                renderView();
                m_viewDirty = false;
                m_drawnSamples = have;
                m_wasDone = done;
                m_drawWait = 1.f / 30.f;
                m_timeDirty = true;
                if (done && !m_old.empty()) m_old.clear();
            }
            if (m_timeDirty) {
                renderTimeline();
                m_timeDirty = false;
            }
            refreshText();
        }

        // ---------------------------------------------------------------- touches

        // the dots near a point, nearest first
        std::vector<int> under(CCPoint screen, float radius = 10.f) const {
            std::vector<std::pair<float, int>> list;
            for (auto const& e : m_work.events) {
                CCPoint p;
                if (!posOf(e, p)) continue;
                float d = ccpDistance(toScreen(p), screen);
                if (d <= radius) list.push_back({ d - (e.down ? 0.3f : 0.f), e.id });
            }
            std::sort(list.begin(), list.end());
            std::vector<int> out;
            for (auto const& [d, id] : list) out.push_back(id);
            return out;
        }

        bool nearPlayhead(CCPoint screen) const {
            CCPoint head;
            if (!posAt(m_playhead, head)) return false;
            CCPoint s = toScreen(head);
            return ccpDistance(s, screen) <= 15.f || (std::abs(s.x - screen.x) <= 4.f && m_canvas.containsPoint(screen));
        }

        void timelineJump(float screenX) {
            float t = std::clamp((screenX - 12.f) / (m_win.width - 24.f), 0.f, 1.f);
            m_cam.x = t * m_levelLength;
            int stamp = stampAtX(m_cam.x);
            CCPoint p;
            if (posAt(stamp, p)) m_cam.y += (p.y - m_cam.y) * 0.5f;
            m_playhead = std::max(0, stamp);
            applyCamera();
        }

        bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
            auto at = touch->getLocation();
            m_touchStart = m_touchNow = at;
            if (tutorialOpen() && !tutTask()) return true;   // the tour's own buttons are a menu above this; a step with a task lets the editor work
            if (m_showHelp) {
                m_showHelp = false;
                m_helpPanel->setVisible(false);
                return true;
            }
            if (m_making) {
                if (m_canvas.containsPoint(at)) m_makeMouse = m_makeTap[0] = true;
                return true;
            }
            if (at.y < TIME_H) {
                m_timelineDrag = true;
                stopTest();
                timelineJump(at.x);
                return true;
            }
            if (!m_canvas.containsPoint(at)) return true;
            auto* kb = CCKeyboardDispatcher::get();
            bool ctrl = kb && kb->getControlKeyPressed();
            if (m_space) {
                m_panning = true;
                return true;
            }
            // v1.77.0 (M5): a pin under the touch is picked first (dragged to move it)
            if (int pin = pinUnder(at); pin >= 0) {
                m_pinSel = m_pinDrag = pin;
                m_sel.clear();
                m_viewDirty = true;
                return true;
            }
            m_pinSel = -1;
            auto ids = under(at);
            if (!ids.empty()) {
                // the same spot again: the next dot under it (a press and its release can sit on one point)
                int id = ids.front();
                if (!ctrl && ids.size() > 1 && m_sel.size() == 1 && m_sel.count(ids.front())) {
                    auto it = std::find(ids.begin(), ids.end(), *m_sel.begin());
                    id = (it != ids.end() && it + 1 != ids.end()) ? *(it + 1) : ids.front();
                }
                bool twice = id == m_lastPick && m_age - m_lastPickTime < 0.35f;
                m_lastPick = id;
                m_lastPickTime = m_age;
                if (twice) {
                    selectEdge(id, false);
                    selectPairs();   // a double-click: the press with its release
                }
                else if (!m_sel.count(id) || ctrl) {
                    selectEdge(id, ctrl);
                }
                else if (!(kb && kb->getShiftKeyPressed())) {
                    // v1.64.1: the dot you grab moves alone (a press and its release are never dragged together); Shift + drag moves the whole selection
                    selectEdge(id, false);
                }
                if (!ctrl && !m_sel.empty()) {
                    m_dragging = true;
                    m_dragMoved = false;
                    m_dragBase = m_work.events;
                    m_dragIds = selection();
                    m_dragStartX = toWorld(at).x;
                    auto const* e = byId(id);
                    m_dragPerStep = worldPerStep(e ? e->frame : m_playhead);
                    m_dragDelta = 0;
                    m_old = m_ghost.samples();
                }
                m_viewDirty = true;
                return true;
            }
            if (nearPlayhead(at)) {
                m_headDrag = true;
                stopTest();
                m_viewDirty = true;
                return true;
            }
            // empty space: the playhead goes there, a drag selects a box, a double-click puts a click there
            bool twice = m_lastPick == -2 && m_age - m_lastPickTime < 0.35f && ccpDistance(at, m_lastEmpty) < 6.f;
            m_lastPick = -2;
            m_lastPickTime = m_age;
            m_lastEmpty = at;
            if (!ctrl) m_sel.clear();
            m_playhead = std::max(0, stampAtX(toWorld(at).x) / m_unit * m_unit);
            if (twice) {
                addClick(1);
                return true;
            }
            m_boxing = true;
            m_viewDirty = true;
            return true;
        }

        void ccTouchMoved(CCTouch* touch, CCEvent*) override {
            if (m_making) return;
            auto at = touch->getLocation();
            auto prev = m_touchNow;
            m_touchNow = at;
            if (m_timelineDrag) {
                timelineJump(at.x);
                return;
            }
            if (m_pinDrag >= 0 && m_pinDrag < static_cast<int>(m_work.pins.size())) {
                if (m_route.active) stopRoute("ROUTE stopped: the pins changed.");
                CCPoint w = toWorld(at);
                m_work.pins[static_cast<size_t>(m_pinDrag)] = { w.x, w.y };
                m_dirty = true;
                m_viewDirty = true;
                return;
            }
            if (m_panning) {
                CCPoint d = at - prev;
                m_cam = m_cam - CCPoint { d.x / m_zoom, d.y / m_zoom };
                applyCamera();
                return;
            }
            if (m_headDrag) {
                m_playhead = std::max(0, stampAtX(toWorld(at).x));
                m_viewDirty = true;
                m_timeDirty = true;
                return;
            }
            if (m_boxing) {
                m_viewDirty = true;
                return;
            }
            if (m_dragging) {
                float dx = toWorld(at).x - m_dragStartX;
                int delta = static_cast<int>(std::lround(dx / std::max(0.2f, m_dragPerStep))) * m_unit;
                if (delta == m_dragDelta) return;
                auto events = m_dragBase;
                auto r = edit::move(events, m_dragIds, delta, false, m_work.startFrame, m_unit);
                if (!r.ok) {
                    note("Not there: " + r.why);
                    return;
                }
                if (!m_dragMoved) m_history.push(m_dragBase);
                m_dragMoved = true;
                int diff = edit::firstDifference(m_work.events, events);
                int from = diff < 0 ? r.from : diff;
                m_work.events = std::move(events);
                m_dragDelta = delta;
                afterEdit(from, false);
                note(fmt::format("Moved {} {} step{} (the ghost runs it again now).", delta < 0 ? "earlier by" : "later by", std::abs(delta) / m_unit,
                    std::abs(delta) / m_unit == 1 ? "" : "s"));
            }
        }

        void ccTouchEnded(CCTouch* touch, CCEvent*) override {
            m_makeMouse = false;
            if (m_making) return;
            auto at = touch->getLocation();
            if (m_boxing && ccpDistance(at, m_touchStart) > 4.f) {
                CCRect box(std::min(m_touchStart.x, at.x), std::min(m_touchStart.y, at.y), std::abs(at.x - m_touchStart.x), std::abs(at.y - m_touchStart.y));
                for (auto const& e : m_work.events) {
                    CCPoint p;
                    if (posOf(e, p) && box.containsPoint(toScreen(p))) m_sel.insert(e.id);
                }
                if (!m_sel.empty()) act(fmt::format("selected {}", selectionWord()), { 255, 214, 120 });
            }
            if (m_dragging && m_dragMoved) {
                act(fmt::format("moved {} {:+} tick{}", selectionWord(), m_dragDelta / m_unit, std::abs(m_dragDelta / m_unit) == 1 ? "" : "s"));
            }
            m_dragging = m_boxing = m_panning = m_timelineDrag = m_headDrag = false;
            if (m_pinDrag >= 0) sortPins();
            m_pinDrag = -1;
            m_viewDirty = true;
        }

        void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
            ccTouchEnded(touch, event);
        }

        SYNCA_SCROLL_RET scrollWheel(float y, float x) override { wheelBody(y, x); SYNCA_SCROLL_DONE; }
        void wheelBody(float y, float x) {
            (void)x;
            auto* kb = CCKeyboardDispatcher::get();
            CCPoint mouse = geode::cocos::getMousePos();
            if (kb && kb->getShiftKeyPressed()) {
                m_cam.x += (y > 0.f ? 1.f : -1.f) * 120.f / m_zoom;
                applyCamera();
                return;
            }
            zoomAt(mouse, y > 0.f ? 1.f / 1.15f : 1.15f);
        }

        // ---------------------------------------------------------------- keys (the editor is on top of everything while it is open)

        void keyDown(enumKeyCodes key, double) override {
            if (synca::ui::numberBusy()) return;   // typing in a number field
            auto* kb = CCKeyboardDispatcher::get();
            bool ctrl = kb && kb->getControlKeyPressed();
            bool shift = kb && kb->getShiftKeyPressed();
            if (tutorialOpen() && !tutTask()) {
                if (key == KEY_Right || key == KEY_Enter) showTutorial(m_tutIndex + 1);
                else if (key == KEY_Left) showTutorial(std::max(0, m_tutIndex - 1));
                return;
            }
            if (m_making) {
                if (key == KEY_Space || key == KEY_Up) {
                    int p = key == KEY_Up && m_work.twoPlayer ? 1 : 0;
                    if (!m_makeKey[p]) m_makeTap[p] = true;
                    m_makeKey[p] = true;
                }
                else if (key == KEY_Enter || key == KEY_M) stopMake("");
                return;
            }
            switch (key) {
                case KEY_M: startMake(); break;
                case KEY_Space: if (!m_space) startTest(); m_space = true; break;
                case KEY_Delete:
                    if (m_pinSel >= 0 && m_pinSel < static_cast<int>(m_work.pins.size())) {
                        if (m_route.active) stopRoute("ROUTE stopped: the pins changed.");
                        m_work.pins.erase(m_work.pins.begin() + m_pinSel);
                        m_pinSel = -1;
                        m_dirty = true;
                        m_viewDirty = true;
                        act("pin removed", { 120, 255, 220 });
                    }
                    else deleteSelection();
                    break;
                case KEY_K: startRoute(); break;
                case KEY_I: {
#ifdef GEODE_IS_WINDOWS
                    CCPoint mouse = geode::cocos::getMousePos();
                    if (m_canvas.containsPoint(mouse)) {
                        addPin(toWorld(mouse));
                        break;
                    }
#endif
                    CCPoint head;
                    addPin(posAt(m_playhead, head) ? head : m_cam);
                    break;
                }
                case KEY_Backspace: if (m_fix == FixState::Found) rejectFix(); else deleteSelection(); break;
                case KEY_Enter: if (m_fix == FixState::Found) acceptFix(); break;
                case KEY_Z: if (ctrl && shift) redo(); else if (ctrl) undo(); break;
                case KEY_Y: if (ctrl) redo(); break;
                case KEY_C: if (ctrl) copySel(); break;
                case KEY_V: if (ctrl) pasteAt(m_playhead); break;
                case KEY_D: if (ctrl) duplicate(); break;
                case KEY_P: selectPairs(); break;
                case KEY_A:
                    if (ctrl) {
                        m_sel.clear();
                        float l = viewLeft(), r = viewRight();
                        for (auto const& e : m_work.events) {
                            CCPoint p;
                            if (posOf(e, p) && p.x >= l && p.x <= r) m_sel.insert(e.id);
                        }
                        m_viewDirty = true;
                    }
                    else addClick(shift ? 2 : 1);
                    break;
                case KEY_S: if (ctrl) save(); break;
                case KEY_Left: nudge(shift ? (m_sel.empty() ? -10 : -5) : -1); break;
                case KEY_Right: nudge(shift ? (m_sel.empty() ? 10 : 5) : 1); break;
                case KEY_Up: changeHold(shift ? 5 : 1); break;
                case KEY_Down: changeHold(shift ? -5 : -1); break;
                case KEY_Tab: selectNext(shift ? -1 : 1); break;
                case KEY_T: startTest(); break;
                case KEY_G: startFix(); break;
                case KEY_R: rerun(); break;
                case KEY_F: fitLevel(); break;
                case KEY_X: goToDeath(); break;
                case KEY_F1: toggleHelp(); break;
                case KEY_Home: focus({ 0.f, m_cam.y }); break;
                case KEY_End: focus({ m_levelLength, m_cam.y }); break;
                default: break;
            }
        }

        void keyUp(enumKeyCodes key, double) override {
            if (key == KEY_Space) m_space = false;
            if (key == KEY_Space || key == KEY_Up) m_makeKey[key == KEY_Up && m_work.twoPlayer ? 1 : 0] = false;
        }

        // Escape (the game sends it here; it is not handled in keyDown as well, so one press is one step back)
        void keyBackClicked() override {
            if (tutorialOpen()) {
                closeTutorial(false);
                return;
            }
            if (m_showHelp) {
                m_showHelp = false;
                m_helpPanel->setVisible(false);
            }
            else if (m_making) stopMake("");
            else if (m_fix != FixState::Off) stopFix("AutoFix cancelled.");
            else if (!m_sel.empty()) {
                m_sel.clear();
                m_viewDirty = true;
            }
            else exitEditor();
        }

        void toggleHelp() {
            m_showHelp = !m_showHelp;
            m_helpPanel->setVisible(m_showHelp);
        }

        void rerun() {
            m_old = m_ghost.samples();
            m_ghostOk = m_ghost.begin(m_layer, m_work);
            m_logged = false;
            if (!m_ghostOk) note(m_ghost.result().text());
            else note("The ghost runs the whole macro again from 0%.");
            act("ghost again from 0%", { 200, 200, 255 });
            m_viewDirty = true;
        }

        void goToDeath() {
            auto const& r = m_ghost.result();
            if (r.hitStamp < 0) {
                note(m_ghost.done() ? std::string("The ghost does not die.") : std::string("The ghost is still running."));
                return;
            }
            m_playhead = r.hitStamp;
            m_zoom = std::max(m_zoom, 1.1f);
            focus({ r.hitX, r.hitY });
        }

        // ---------------------------------------------------------------- buttons

        void onButton(CCObject* sender) {
            if (sender->getTag() != TAG_MAKE) stopMake("");
            switch (sender->getTag()) {
                case TAG_MAKE: startMake(); break;
                case TAG_MINUS: nudge(-1); break;
                case TAG_PLUS: nudge(1); break;
                case TAG_ADD: addClick(1); break;
                case TAG_DELETE: deleteSelection(); break;
                case TAG_UNDO: undo(); break;
                case TAG_REDO: redo(); break;
                case TAG_TEST: startTest(); break;
                case TAG_FIX: startFix(); break;
                case TAG_SAVE: save(); break;
                case TAG_EXIT: exitEditor(); break;
                case TAG_HOLD_MINUS: changeHold(-1); break;
                case TAG_HOLD_PLUS: changeHold(1); break;
                case TAG_COPY: copySel(); break;
                case TAG_PASTE: pasteAt(m_playhead); break;
                case TAG_RERUN: rerun(); break;
                case TAG_KEYS: toggleHelp(); break;
                case TAG_FIT: fitLevel(); break;
                case TAG_WINDOW: startWindows(false); break;
                case TAG_WINDOWS: startWindows(true); break;
                case TAG_DEATH: goToDeath(); break;
                case TAG_PAIR: selectPairs(); break;
                case TAG_RECORDED:
                    m_showRecorded = !m_showRecorded;
                    m_viewDirty = true;
                    note(m_showRecorded ? "Your recording is drawn (grey)." : "Your recording is hidden.");
                    break;
                case TAG_ACCEPT: acceptFix(); break;
                case TAG_REJECT: rejectFix(); break;
                case TAG_DIR:
                    m_fixDir = (m_fixDir + 1) % 3;
                    Mod::get()->setSavedValue<int64_t>("mc-fix-dir", m_fixDir);
                    break;
                case TAG_ZOOM_IN: zoomAt({ m_canvas.getMidX(), m_canvas.getMidY() }, 1.25f); break;
                case TAG_ZOOM_OUT: zoomAt({ m_canvas.getMidX(), m_canvas.getMidY() }, 1.f / 1.25f); break;
                case TAG_START: focus({ 0.f, m_cam.y }); break;
                case TAG_END: focus({ m_levelLength, m_cam.y }); break;
                case TAG_BLOCKS:
                    m_showBlocks = !m_showBlocks;
                    Mod::get()->setSavedValue("mc-editor-blocks", m_showBlocks);
                    note(m_showBlocks ? fmt::format("Blocks shown ({} in the level; the game's pictures up close, their shapes when far).", m_blockCount) : std::string("Blocks hidden."));
                    break;
                case TAG_MOVERS:
                    m_showMovers = !m_showMovers;
                    Mod::get()->setSavedValue("mc-editor-movers", m_showMovers);
                    m_viewDirty = true;
                    note(m_showMovers ? fmt::format("Moving objects: {} paths in orange ({} objects, the whole level).", m_movers.size(), m_moverObjects)
                                      : std::string("Moving objects' paths hidden."));
                    break;
                case TAG_PIN: {
                    CCPoint head;
                    addPin(posAt(m_playhead, head) ? head : m_cam);
                    break;
                }
                case TAG_ROUTE: startRoute(); break;
                case TAG_ROUTE_CLEAR:
                    if (m_route.active) stopRoute("");
                    if (!m_work.pins.empty()) {
                        act(fmt::format("{} pins removed", m_work.pins.size()), { 120, 255, 220 });
                        m_work.pins.clear();
                        m_pinSel = -1;
                        m_dirty = true;
                        m_viewDirty = true;
                    }
                    break;
                case TAG_TUTORIAL: showTutorial(0); break;
                default: break;
            }
        }
    };

    PathEditor* PathEditor::s_open = nullptr;
}

namespace synca::mc {
    void openEditor() {
        PathEditor::show();
        // v1.64.1: the EDITOR button grows over the whole screen and the editor appears under it
        auto win = CCDirector::get()->getWinSize();
        synca::theme::morphFlash(CCRect(0.f, 0.f, win.width, win.height), 0.95f);
    }

    bool editorOpen() {
        return PathEditor::s_open != nullptr;
    }
}
