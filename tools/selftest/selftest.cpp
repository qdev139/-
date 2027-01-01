// THE SELF-TEST DRIVER: only in a build configured with -DSORA_SELFTEST=ON, never in the normal package.
// It plays a list of commands (the text file named by the environment variable SORA_TEST_PLAN) in a separate copy of the game and saves
// pictures of the window, so the menu can be looked at without a person clicking through it:
//   wait 0.5            seconds
//   open | close        the menu                      tab 9       a page, at once        theme inferno     a theme by its id
//   click 640 360       a press and release, in picture points from the top left (the 1180 x 680 picture of the menu)
//   drag x y x2 y2 0.3  press, move, release          wheel 640 360 -300                 mouse 640 360     where the menu thinks the cursor is
//   key 27              a key by its number           saved-bool name 1 | saved-int name 3 | setting-bool name 1
//   level 1             plays a main level            console     shows / hides the terminal             say text
//   shot name           a picture: SORA_TEST_OUT\name.bmp         fps name          the frame rate over the next second, into the log
//   quit
#ifdef SORA_SELFTEST

#include <Geode/modify/MenuGameLayer.hpp>
#include "../../src/updater.hpp"
#include "input_scheduler.hpp"
#include <Geode/ui/GeodeUI.hpp>
#include "synca.hpp"
#include "terminal.hpp"
#include "click_stats.hpp"
#include "clip_recorder.hpp"
#include "clicksync.hpp"
#include <random>
#include <thread>
#include "air_way.hpp"
#include "corridor.hpp"
#include "wait_tape.hpp"
#include "engine.hpp"
#include "click.hpp"
#include "practice_fix.hpp"
#include "theme_view.hpp"
#include "sora_scene.hpp"
#include "trigger_plan.hpp"
#include "macro_window.hpp"
#include "macro_session.hpp"

#include <Geode/modify/CCEGLView.hpp>
#include <Geode/modify/MenuLayer.hpp>

#include <fstream>
#include <map>
#include <set>
#include <sstream>

using namespace geode::prelude;

#include "straight.hpp"
#include "late_save.hpp"
#include "miss_meter.hpp"
#include "spam.hpp"
#include "spam.hpp"
#include "shapes.hpp"
#include "spam_map.hpp"
#include <Geode/modify/PlayLayer.hpp>
#include <deque>
#include "lab.inc"
#include "heapcheck.inc"
#include "macro.inc"

namespace {
    std::string env(char const* name) {
        char text[1024] = {};
        GetEnvironmentVariableA(name, text, sizeof(text));
        return text;
    }

    CCPoint g_mouse { -1.f, -1.f };   // where the test's cursor is (the game reads the real one every frame, so it is put back every frame)
    class MouseKeeper : public CCObject {
    public:
        void update(float) override {
            if (g_mouse.x < 0.f) return;
            CCEGLView::get()->m_fMouseX = g_mouse.x;
            CCEGLView::get()->m_fMouseY = g_mouse.y;
        }
    };
    std::string g_shot;      // the picture to take after this frame
    int g_frames = 0;
    double g_worst = 0.0;    // the longest frame since "worst"
    double g_busy = 0.0;     // milliseconds of work (drawing and everything else) in those frames

    void writeBmp(std::string const& path, int w, int h) {
        int row = (w * 3 + 3) & ~3;
        std::vector<uint8_t> px(static_cast<size_t>(row) * h);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) std::swap(px[static_cast<size_t>(y) * row + x * 3], px[static_cast<size_t>(y) * row + x * 3 + 2]);
        }
        BITMAPFILEHEADER file {};
        BITMAPINFOHEADER info {};
        info.biSize = sizeof(info);
        info.biWidth = w;
        info.biHeight = h;
        info.biPlanes = 1;
        info.biBitCount = 24;
        info.biSizeImage = static_cast<DWORD>(px.size());
        file.bfType = 0x4D42;
        file.bfOffBits = sizeof(file) + sizeof(info);
        file.bfSize = file.bfOffBits + info.biSizeImage;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<char const*>(&file), sizeof(file));
        out.write(reinterpret_cast<char const*>(&info), sizeof(info));
        out.write(reinterpret_cast<char const*>(px.data()), static_cast<std::streamsize>(px.size()));
    }

    // a made-up microphone: quiet noise, and a click's sound 27 ms after every press and release of the test (nobody's real microphone is opened)
    struct FakeMic {
        using Clock = std::chrono::steady_clock;
        bool on = false;
        double deafFor = 0.0;   // a headset with noise suppression: exact silence, no click in the first seconds
        Clock::time_point from;
        long long sent = 0;
        std::vector<double> fingers;
        std::mt19937 rng { 7u };

        void start() {
            on = true;
            from = Clock::now();
            sent = 0;
            fingers.clear();
        }
        void finger() { if (on) fingers.push_back(std::chrono::duration<double>(Clock::now() - from).count()); }
        void tick() {
            if (!on) return;
            auto now = Clock::now();
            auto to = static_cast<long long>(std::chrono::duration<double>(now - from).count() * 48000.0) / 480 * 480;   // (a real one comes in pieces of 10 ms)
            if (to <= sent) return;
            std::vector<float> pcm(static_cast<size_t>(to - sent));
            std::normal_distribution<float> noise(0.f, 0.003f);
            bool gate = deafFor > 0.0;
            for (size_t i = 0; i < pcm.size(); ++i) {
                double t = static_cast<double>(sent + static_cast<long long>(i)) / 48000.0 - 0.027;
                float v = gate ? 0.f : noise(rng);
                for (double f : fingers) if (f >= deafFor && t >= f && t < f + 0.05) {
                    auto k = static_cast<float>((t - f) * 48000.0);
                    v += (gate ? 0.05f : 0.4f) * std::exp(-k / 260.f) * std::cos(k * 0.62f);
                }
                pcm[i] = v;
            }
            sent = to;
            synca::clip::feedMic(pcm.data(), pcm.size(), 48000, from + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(static_cast<double>(to) / 48000.0)));
        }
    };
    FakeMic g_mic;

    class Driver : public CCObject {
        std::vector<std::string> m_plan;
        size_t m_next = 0;
        float m_wait = 1.f;
        std::chrono::steady_clock::time_point m_mark {};
        double m_until = 0.0;
        bool m_down = false;
        CCPoint m_from, m_to;
        float m_dragT = 0.f, m_dragLong = 0.f;
        std::string m_fpsName;
        float m_fpsT = 0.f;
        int m_fpsFrom = 0;
        double m_busyFrom = 0.0;
        int m_count = 0, m_lastTick = 0;   // after a hitch: how many physics steps each frame runs
        std::string m_steps;

        // picture points of the 1180 x 680 menu -> the window's own pixels
        static CCPoint toWindow(float x, float y) {
            auto win = CCDirector::get()->getWinSize();
            auto frame = CCEGLView::get()->getFrameSize();
            float fit = std::min(win.width / 1180.f, win.height / 680.f);
            float px = (win.width - 1180.f * fit) / 2.f + x * fit, py = (win.height - 680.f * fit) / 2.f + y * fit;
            return { px * frame.width / win.width, py * frame.height / win.height };
        }

        static void touch(int phase, CCPoint at) {
            auto* view = CCEGLView::get();
            int id = 0;
            float x = at.x, y = at.y;
            view->m_fMouseX = x;
            view->m_fMouseY = y;
            g_mouse = at;
            synca::terminal::testButton = phase < 2 ? 1 : 0;
            if (phase == 0) view->handleTouchesBegin(1, &id, &x, &y, 0.0);
            else if (phase == 1) view->handleTouchesMove(1, &id, &x, &y, 0.0);
            else view->handleTouchesEnd(1, &id, &x, &y, 0.0);
        }

    public:
        void load(std::string const& path) {
            std::ifstream in(path);
            for (std::string line; std::getline(in, line);) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty() && line[0] != '#') m_plan.push_back(line);
            }
            log::info("selftest: {} commands", m_plan.size());
        }

        void step(float dt) {
            g_mic.tick();
            if (lab::busy()) {
                lab::step();
                return;
            }
            if (maclab::g_state) {
                maclab::step();
                return;
            }
            if (m_count > 0) {
                m_steps += fmt::format("{} ", synca::tickCount - m_lastTick);
                m_lastTick = synca::tickCount;
                if (--m_count == 0) log::info("selftest: steps in each frame: {}", m_steps);
                return;
            }
            if (!m_fpsName.empty()) {
                m_fpsT += dt;
                if (m_fpsT >= 1.5f) {
                    log::info("selftest fps {} = {:.0f}, a frame takes {:.2f} ms", m_fpsName, (g_frames - m_fpsFrom) / m_fpsT, (g_busy - m_busyFrom) / std::max(1, g_frames - m_fpsFrom));
                    m_fpsName.clear();
                }
                return;
            }
            if (m_down) {
                m_dragT += dt;
                float k = m_dragLong > 0.f ? std::min(1.f, m_dragT / m_dragLong) : 1.f;
                if (m_dragLong > 0.f) touch(1, { m_from.x + (m_to.x - m_from.x) * k, m_from.y + (m_to.y - m_from.y) * k });
                if (k >= 1.f && m_dragT > 0.05f) {
                    touch(2, m_to);
                    m_down = false;
                }
                return;
            }
            if (!g_shot.empty()) return;   // (the picture is taken at the end of a frame)
            if (m_wait > 0.f) {
                m_wait -= dt;
                return;
            }
            if (m_until > 0.0) {   // (a moment after the mark, whatever the pictures cost)
                if (std::chrono::duration<double>(std::chrono::steady_clock::now() - m_mark).count() < m_until) return;
                m_until = 0.0;
            }
            if (m_next >= m_plan.size()) return;
            std::istringstream line(m_plan[m_next++]);
            log::info("selftest> {}", line.str());
            std::string what, name;
            line >> what;
            if (what == "wait") line >> m_wait;
            else if (what == "sweep") { sweep::g_now = 1 << 30; line >> sweep::g_from >> sweep::g_to >> sweep::g_step >> sweep::g_hold >> sweep::g_goal; sweep::g_now = sweep::g_from; }
            else if (what == "reread") { synca::studioReadSettings(); log::info("fun 20 is {}", synca::studio.fun[20]); }
            else if (what == "buffer") line >> synca::buf.enabled;
            else if (what == "direct") line >> synca::buf.waveDirectSpam;
            else if (what == "mark") m_mark = std::chrono::steady_clock::now();
            else if (what == "until") line >> m_until;
            else if (what == "hitch") {
                int ms = 100;
                line >> ms;
                Sleep(static_cast<DWORD>(ms));
                m_count = 26;
                m_steps.clear();
                m_lastTick = synca::tickCount;
            }
            else if (what == "timing") {
                int i = 0, on = 0;
                line >> i >> on;
                synca::sched::setOption(i, on != 0);
            }
            else if (what == "status") for (int i = 0; i < synca::sched::TIMING_COUNT; ++i) log::info("selftest: {}: {}", synca::sched::TIMING[i].label, synca::sched::optionStatus(i));
            else if (what == "heapcheck") heapcheck::start(env("SORA_TEST_OUT"));
            else if (what == "lab") lab::add(line);
            else if (what == "labrun") lab::g_state = 1;
            else if (what == "macro") maclab::add(line);
            else if (what == "mac") { line >> name; maclab::press(name); }
            else if (what == "rawlevel") { lab::Scene s; line >> s.raw; maclab::openLevel(s); }
            else if (what == "macrorun") { maclab::g_waited = 0; maclab::g_state = GameManager::get()->m_playLayer ? 2 : 1; }
            else if (what == "open") synca::openMenu();
            else if (what == "close") synca::closeMenu();
            else if (what == "tab") {
                int tab = 0;
                line >> tab;
                synca::openMenuTab(tab);
            }
            else if (what == "theme") {
                line >> name;
                auto win = CCDirector::get()->getWinSize();
                synca::menuApplyTheme(synca::themeIndexById(name), { win.width / 2.f, win.height / 2.f });
            }
            else if (what == "icons") {   // icons 0 | 1: the game's own icons on plain black | white (the two together give the cut-out pictures of the website)
                int white = 0;
                line >> white;
                auto* scene = CCScene::create();
                auto win = CCDirector::get()->getWinSize();
                scene->addChild(CCLayerColor::create(white ? ccc4(255, 255, 255, 255) : ccc4(0, 0, 0, 255)));
                auto put = [&](CCNode* n, int i, float size) {
                    if (!n) return;
                    n->setPosition({ win.width * (0.5f + static_cast<float>(i % 4)) / 4.f, win.height * (1.f - (0.5f + static_cast<float>(i / 4)) / 2.f) });
                    n->setScale(size);
                    scene->addChild(n);
                };
                static constexpr IconType TYPES[8] = { IconType::Cube, IconType::Ship, IconType::Ball, IconType::Ufo, IconType::Wave, IconType::Robot, IconType::Spider, IconType::Swing };
                auto icon = [&](int mode) {
                    auto* q = SimplePlayer::create(1);
                    q->updatePlayerFrame(1, TYPES[mode]);
                    q->setColor({ 255, 74, 190 });
                    q->setSecondColor({ 120, 236, 255 });
                    q->disableGlowOutline();
                    return q;
                };
                for (int m = 0; m < 8; ++m) {
                    if (m != 1 && m != 3) { put(icon(m), m, 3.2f); continue; }
                    auto* seat = CCNode::create();   // (the ship and the UFO carry the cube, as in the game)
                    auto* cube = icon(0);
                    cube->setScale(0.55f);
                    cube->setPosition({ 0.f, m == 1 ? 5.f : 8.f });
                    seat->addChild(cube);
                    auto* body = icon(m);
                    body->setPosition({ 0.f, -5.f });
                    seat->addChild(body);
                    put(seat, m, 3.2f);
                }
                CCDirector::get()->replaceScene(scene);
            }
            else if (what == "gallery") synca::theme::openGallery();
            else if (what == "wipe") {   // the page change of the theme now, to another tab
                int tab = 0;
                line >> tab;
                synca::live::tunnel([tab] { synca::openMenuTab(tab); });
            }
            else if (what == "panels") {
                int style = 0;
                line >> style;
                synca::live::setPanels(style);
            }
            else if (what == "update-site") line >> synca::updater::site;
            else if (what == "click" || what == "drag") {
                float x = 0.f, y = 0.f, x2 = 0.f, y2 = 0.f;
                line >> x >> y;
                m_from = m_to = toWindow(x, y);
                m_dragLong = m_dragT = 0.f;
                if (what == "drag") {
                    line >> x2 >> y2 >> m_dragLong;
                    m_to = toWindow(x2, y2);
                }
                touch(0, m_from);
                m_down = true;
            }
            else if (what == "mouse") {
                float x = 0.f, y = 0.f;
                line >> x >> y;
                auto at = toWindow(x, y);
                CCEGLView::get()->m_fMouseX = at.x;
                CCEGLView::get()->m_fMouseY = at.y;
                g_mouse = at;
                auto now = geode::cocos::getMousePos();
                auto win = CCDirector::get()->getWinSize();
                log::info("selftest: mouse set to {:.0f} {:.0f}, the menu sees {:.1f} {:.1f} of {:.0f} {:.0f}", at.x, at.y, now.x, now.y, win.width, win.height);
            }
            else if (what == "wheel") {
                float x = 0.f, y = 0.f, dy = 0.f;
                line >> x >> y >> dy;
                auto at = toWindow(x, y);
                CCEGLView::get()->m_fMouseX = at.x;
                CCEGLView::get()->m_fMouseY = at.y;
                CCMouseDispatcher::get()->dispatchScrollMSG(dy, 0.f);
            }
            else if (what == "keydown" || what == "keyup") {
                int key = 0;
                line >> key;
                CCKeyboardDispatcher::get()->dispatchKeyboardMSG(static_cast<enumKeyCodes>(key), what == "keydown", false, 0.0);
            }
            else if (what == "key") {
                int key = 0;
                line >> key;
                CCKeyboardDispatcher::get()->dispatchKeyboardMSG(static_cast<enumKeyCodes>(key), true, false, 0.0);
                CCKeyboardDispatcher::get()->dispatchKeyboardMSG(static_cast<enumKeyCodes>(key), false, false, 0.0);
            }
            else if (what == "seat") {   // how the game itself seats your cube in the ship, beside our own small ship
                auto tell = [](char const* n, CCNode* s) {
                    if (!s) return;
                    auto box = s->boundingBox();
                    log::info("selftest: SEAT {} at {:.2f} {:.2f} scale {:.3f} z {} box {:.2f} .. {:.2f} high", n, s->getPositionX(), s->getPositionY(), s->getScale(), s->getZOrder(), box.getMinY(), box.getMaxY());
                };
                if (auto* l = PlayLayer::get()) if (auto* p = l->m_player1) {
                    p->toggleFlyMode(true, true);
                    tell("the game's cube", p->m_iconSprite);
                    tell("the game's ship", p->m_vehicleSprite);
                }
                for (int k : { 0, 1 }) if (auto* icon = synca::modeIconNode(k)) {
                    tell(k ? "small ship" : "small cube", icon);
                    for (auto* c : CCArrayExt<CCNode*>(icon->getChildren())) {
                        tell("  part", c);
                        for (auto* d : CCArrayExt<CCNode*>(c->getChildren())) tell("    part", d);
                    }
                }
            }
            else if (what == "saved-bool") {
                int v = 0;
                line >> name >> v;
                Mod::get()->setSavedValue<bool>(name, v != 0);
            }
            else if (what == "saved-int") {
                int64_t v = 0;
                line >> name >> v;
                Mod::get()->setSavedValue<int64_t>(name, v);
            }
            else if (what == "setting-bool") {
                int v = 0;
                line >> name >> v;
                Mod::get()->setSettingValue<bool>(name, v != 0);
            }
            else if (what == "level") {
                int id = 1;
                line >> id;
                if (auto* level = GameLevelManager::get()->getMainLevel(id, false)) CCDirector::get()->replaceScene(PlayLayer::scene(level, false));
            }
            else if (what == "press") {   // the game's own button for so many seconds (the same way a key goes in)
                float seconds = 0.05f;
                line >> seconds;
                if (auto* layer = GameManager::get()->m_playLayer) {
                    g_mic.finger();
                    layer->handleButton(true, 1, true);
                    std::thread([seconds] {
                        std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(seconds * 1000.f)));
                        geode::queueInMainThread([] {
                            g_mic.finger();
                            if (auto* l = GameManager::get()->m_playLayer) l->handleButton(false, 1, true);
                        });
                    }).detach();
                }
            }
            else if (what == "exit") {   // the game closes the normal way
                log::info("selftest: closing");
                geode::utils::game::exit(false);
            }
            else if (what == "lang") {   // a language by its number; every text without a translation is written down
                int n = 0;
                line >> n;
                synca::setUiLanguage(n);
                static std::set<std::string> s_seen;
                synca::trMissing = [](std::string_view text) {
                    std::string one(text);
                    for (char& c : one) if (c == '\n') c = ' ';
                    if (s_seen.insert(one).second) std::ofstream(env("SORA_TEST_OUT") + "\\missing.txt", std::ios::app | std::ios::binary) << one << "\n";
                };
            }
            else if (what == "nomic") {
                Mod::get()->setSavedValue<std::string>("clip-mic-name", "");
                Mod::get()->setSavedValue("clip-mic", false);
                synca::clicksync::load();
            }
            else if (what == "fakemic") {   // (a number: deaf for so many seconds, 999 = always)
                g_mic.deafFor = 0.0;
                line >> g_mic.deafFor;
                g_mic.start();
            }
            else if (what == "loopmic") {   // the PC's own output as the microphone (nobody is recorded, the test copy is silent)
                auto* sys = FMODAudioEngine::sharedEngine()->m_system;
                int drivers = 0, connected = 0;
                sys->getRecordNumDrivers(&drivers, &connected);
                std::string pick;
                for (int i = 0; i < drivers; ++i) {
                    char text[256] = {};
                    sys->getRecordDriverInfo(i, text, sizeof(text), nullptr, nullptr, nullptr, nullptr, nullptr);
                    if (pick.empty() && std::string(text).find("[loopback]") != std::string::npos) pick = text;
                }
                log::info("selftest: {} sound inputs, the PC's own output is '{}'", drivers, pick);
                if (!pick.empty()) {
                    Mod::get()->setSavedValue<std::string>("clip-mic-name", pick);
                    Mod::get()->setSavedValue("clip-mic", true);
                    synca::clicksync::load();
                }
            }
            else if (what == "mic") log::info("selftest: mic running {} '{}' level {:.4f} error '{}'", synca::clicksync::micRunning(), synca::clicksync::micNow(), synca::clicksync::micLevel(), synca::clicksync::micError());
            else if (what == "worst") {
                std::string name;
                line >> name;
                log::info("selftest: the longest frame until {} was {:.1f} ms", name, g_worst);
                g_worst = 0.0;
            }
            else if (what == "mictest") synca::clicksync::hold(!synca::clicksync::micRunning());
            else if (what == "clip") synca::clip::toggle();
            else if (what == "clipwait") {   // until the video is made
                if (synca::clip::state() == synca::clip::State::Making) --m_next;
                else for (auto const& l : synca::buf.logLines) if (l.find("CLIP") != std::string::npos) log::info("selftest: {}", l);
                if (synca::clip::state() != synca::clip::State::Making) log::info("selftest: clip state {} error '{}' videos {}", static_cast<int>(synca::clip::state()), synca::clip::lastError(), synca::clip::saved().size());
            }
            else if (what == "clipcsv") {
                std::ofstream out(std::filesystem::path(env("SORA_TEST_OUT")) / "clicks.csv");
                for (auto const& c : synca::clip::lastClicks()) out << (c.down ? "press," : "release,") << c.raw << ',' << c.del << '\n';
                if (!synca::clip::saved().empty()) std::filesystem::copy_file(synca::clip::saved().front().file, std::filesystem::path(env("SORA_TEST_OUT")) / "clip.mp4", std::filesystem::copy_options::overwrite_existing);
            }
            else if (what == "rhythm") {   // a learned rhythm for the picture of the click graph
                synca::buf.altDownSamples = { 8, 9, 7, 8, 11, 8, 7 };
                synca::buf.altUpSamples = { 12, 10, 11, 14, 11, 10, 12 };
                synca::buf.altDownSampleCount = synca::buf.altUpSampleCount = 7;
                synca::buf.altDownEvery = 8, synca::buf.altUpEvery = 11;
            }
            else if (what == "stats") {
                auto const& r = synca::clickstats::all();
                log::info("selftest: stats all clicks {} moved {} late {} deaths {} attempts {} seconds {} early {} | stage {} band count {} bands on {} base {}", r.clicks, r.moved, r.late, r.deaths, r.attempts, r.seconds, r.early, synca::buf.stage, synca::studio.bandCount, synca::studio.progressStageBands, synca::studio.progressBaseStage);
                for (int i = 0; i < synca::studio.bandCount; ++i) log::info("selftest: band {} {}-{} stage {}", i + 1, synca::studio.bandStart[i], synca::studio.bandEnd[i], synca::studio.bandStage[i]);
            }
            else if (what == "leave") {
                if (auto* l = GameManager::get()->m_playLayer) l->onQuit();
            }
            else if (what == "console") {
                synca::buf.panelOpen = !synca::buf.panelOpen;
                synca::refreshPanel();
            }
            else if (what == "guide") {   // a real press on the tutorial's button: 0 back, 1 next, 2 skip
                int which = 1;
                line >> which;
                auto* menu = CCDirector::get()->getRunningScene()->getChildByIDRecursive("synca-guide-menu");
                auto* item = menu ? menu->getChildByTag(which) : nullptr;
                if (item) {
                    auto size = item->getContentSize();
                    auto at = item->convertToWorldSpace({ size.width / 2.f, size.height / 2.f });
                    auto win = CCDirector::get()->getWinSize();
                    auto frame = CCEGLView::get()->getFrameSize();
                    CCPoint px(at.x * frame.width / win.width, (win.height - at.y) * frame.height / win.height);
                    touch(0, px);
                    touch(2, px);
                }
                else log::info("selftest: no guide on screen");
            }
            else if (what == "lists") {   // where every visible list stands
                std::function<void(CCNode*)> look = [&](CCNode* n) {
                    if (!n->isVisible()) return;
                    if (auto* s = typeinfo_cast<geode::ScrollLayer*>(n)) {
                        log::info("selftest list: y {:.1f}, view {:.1f}, content {:.1f}", s->m_contentLayer->getPositionY(), s->getContentHeight(), s->m_contentLayer->getContentHeight());
                    }
                    if (n->getChildren()) for (auto* c : CCArrayExt<CCNode*>(n->getChildren())) look(c);
                };
                look(CCDirector::get()->getRunningScene());
            }
            else if (what == "type") {   // into the text field that has the focus
                std::getline(line, name);
                for (char c : name.empty() ? name : name.substr(1)) {
                    char one[2] = { c, 0 };
                    CCIMEDispatcher::sharedDispatcher()->dispatchInsertText(one, 1, static_cast<enumKeyCodes>(0));
                }
            }
            else if (what == "window") {
                line >> name;
                if (name == "macro") synca::mc::window::open(0);
                else if (name == "configs") synca::openConfigsWindow();
                else if (name == "online") synca::openOnlineWindow();
                else if (name == "editor") synca::mc::openEditor();
                else if (name == "mobile") synca::openMobileMenu();
                else if (name == "modlist") geode::openModsList();
            }
            else if (what == "say") {
                std::getline(line, name);
                synca::sayLine(name.empty() ? name : name.substr(1));
            }
            else if (what == "shot") {
                line >> name;
                g_shot = env("SORA_TEST_OUT") + "\\" + name + ".bmp";
            }
            else if (what == "fps") {
                line >> m_fpsName;
                m_fpsT = 0.f;
                m_fpsFrom = g_frames;
                m_busyFrom = g_busy;
            }
            else if (what == "windowed") {   // once: the test copy remembers a 1280 x 720 window for its next starts
                auto* gm = GameManager::get();
                for (int k = 0; k < 40; ++k) {
                    auto size = gm->resolutionForKey(k);
                    if (size.width == 1280.f && size.height == 720.f) gm->m_resolution = k;
                }
                gm->setGameVariable("0025", !gm->getGameVariable("0025"));
                gm->save(false);
                log::info("selftest: saved resolution {}, 0025 = {}", gm->m_resolution, gm->getGameVariable("0025"));
            }
            else if (what == "quit") {
                log::info("selftest: done");
                Sleep(400);   // (the log is written by a thread of its own)
                TerminateProcess(GetCurrentProcess(), 0);   // (nothing is saved: the test copy's save is thrown away)
            }
            else log::warn("selftest: unknown command {}", what);
        }
    };
    Driver* g_driver = nullptr;
}

class $modify(SelfTestView, CCEGLView) {
    // always a small window, never the whole screen
    static CCEGLView* createWithFullScreen(std::string const& name, bool borderless) {
        (void)borderless;
        return CCEGLView::createWithRect(name, CCRect { 0.f, 0.f, 1280.f, 720.f }, 1.f);
    }

    static CCEGLView* createWithRect(std::string const& name, CCRect rect, float zoom) {
        log::info("selftest: window asked for {} x {}, made 1280 x 720", rect.size.width, rect.size.height);
        return CCEGLView::createWithRect(name, CCRect { 0.f, 0.f, 1280.f, 720.f }, zoom);
    }

    void swapBuffers() {
        ++g_frames;
        static auto last = std::chrono::steady_clock::now();
        if (!g_shot.empty()) {
            auto size = this->getFrameSize();
            writeBmp(g_shot, static_cast<int>(size.width), static_cast<int>(size.height));
            log::info("selftest: picture {}", g_shot);
            g_shot.clear();
        }
        // The picture is never brought to the screen: with the monitor asleep Windows gives a window 4 frames a second. Each frame is drawn to
        // its end instead (so the time it took can be measured), then the rest of a 1/160 second is given back to the computer
        glFinish();
        auto took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - last).count();
        g_busy += took;
        g_worst = std::max(g_worst, took);
        if (took < 6.0) Sleep(static_cast<DWORD>(6.0 - took));
        last = std::chrono::steady_clock::now();
    }
};

// The window behind the others, and the one that was in front gets the keyboard back
static void toTheBack() {
    HWND mine = nullptr;
    EnumWindows([](HWND w, LPARAM out) -> BOOL {
        DWORD id = 0;
        GetWindowThreadProcessId(w, &id);
        if (id != GetCurrentProcessId() || !IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
        *reinterpret_cast<HWND*>(out) = w;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&mine));
    if (mine) SetWindowPos(mine, HWND_BOTTOM, 60, 60, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    if (HWND before = reinterpret_cast<HWND>(static_cast<uintptr_t>(std::strtoull(env("SORA_TEST_FRONT").c_str(), nullptr, 10)))) SetForegroundWindow(before);
    auto size = CCEGLView::get()->getFrameSize();
    auto* gm = GameManager::get();
    log::info("selftest: the window is {} x {}, resolution {}, 0025 = {}", size.width, size.height, gm->m_resolution, gm->getGameVariable("0025"));
}
class $modify(MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (!g_driver) toTheBack();
        // no sound from the test copy
        if (auto* engine = FMODAudioEngine::sharedEngine(); engine && engine->m_system) {
            FMOD::ChannelGroup* master = nullptr;
            if (engine->m_system->getMasterChannelGroup(&master) == FMOD_OK && master) master->setVolume(0.f);
        }
        if (!g_driver) {
            g_driver = new Driver();
            g_driver->load(env("SORA_TEST_PLAN"));
            CCDirector::get()->getScheduler()->scheduleSelector(schedule_selector(Driver::step), g_driver, 0.f, false);
            CCDirector::get()->getScheduler()->scheduleUpdateForTarget(new MouseKeeper(), -100000, false);
        }
        return true;
    }
};

#endif
