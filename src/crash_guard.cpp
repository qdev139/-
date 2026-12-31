#include "crash_guard.hpp"
#include "click_stats.hpp"
#include "clip_recorder.hpp"

#include "crash_ring.hpp"
#include "macro.hpp"
#include "macro_core.hpp"
#include "macro_recover.hpp"
#include "macro_session.hpp"
#include "synca.hpp"
#include "ui_motion.hpp"

#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/AppDelegate.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <ctime>
#include <exception>
#include <fstream>
#include <mutex>
#include <new>
#include <thread>

#ifdef GEODE_IS_WINDOWS
#include <psapi.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "psapi.lib")
#endif

using namespace geode::prelude;

// SYNCA CRASH GUARD (v1.65.0): see crash_guard.hpp.

namespace synca::mc {
    std::string guardInfo();   // macro_session.cpp: recording / playback / macro / checkpoints
    bool adoptRecovered(std::string const& text, std::string& outcome);
}
namespace synca::stepper {
    int historyCheckpoints();
    size_t historyBytes();
    size_t emergencyFree(char const* why);
}

namespace synca::cg {

namespace {

    Ring<256, 160> g_ring;
    auto const g_start = std::chrono::steady_clock::now();

    // the status block (rewritten once a second by the main thread; read by the live writer and the fatal handler)
    char g_status[6144] = "starting";
    std::atomic<size_t> g_statusLen { 8 };

    std::atomic<int> g_steps { 0 };
    int g_tpsMeasured = 0;
    float g_second = 0.f;
    float g_live = 0.f;
    size_t g_prevMB = 0;
    std::vector<size_t> g_mbHistory;   // the last 8 seconds
    bool g_high = false;
    float g_frameWorst = 0.f;
    float g_frameSum = 0.f;
    int g_frames = 0;
    std::string g_lastWarn;

    std::filesystem::path g_dir;
    std::filesystem::path g_lastReport;
    bool g_pending = false;
    bool g_hasRecovery = false;

    // ---- the live writer (one slot: the newest text replaces one not written yet)
    std::mutex g_liveMutex;
    std::condition_variable g_liveCv;
    std::string g_liveText;
    bool g_liveDirty = false;
    bool g_liveStop = false;
    bool g_clean = false;

    std::string stamp() {
        auto now = std::chrono::system_clock::now();
        auto t = std::chrono::system_clock::to_time_t(now);
        std::tm local {};
        localtime_s(&local, &t);
        int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
        return fmt::format("{:02}:{:02}:{:02}.{:03}", local.tm_hour, local.tm_min, local.tm_sec, ms);
    }

    std::string dateName() {
        auto t = std::time(nullptr);
        std::tm local {};
        localtime_s(&local, &t);
        return fmt::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
    }

    size_t readPrivateMB() {
#ifdef GEODE_IS_WINDOWS
        PROCESS_MEMORY_COUNTERS_EX pmc {};
        if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc)) return pmc.PrivateUsage / (1024 * 1024);
#endif
        return 0;
    }

    size_t physicalMB() {
#ifdef GEODE_IS_WINDOWS
        MEMORYSTATUSEX m { sizeof(MEMORYSTATUSEX) };
        if (GlobalMemoryStatusEx(&m)) return static_cast<size_t>(m.ullTotalPhys / (1024 * 1024));
#endif
        return 8192;
    }

    // the warning level: the setting, or 70 % of the PC's memory (at most 12 GB)
    size_t warnMB() {
        auto set = Mod::get()->getSavedValue<int64_t>("cg-warn-mb", 0);
        if (set > 0) return static_cast<size_t>(set);
        return std::min<size_t>(physicalMB() * 7 / 10, 12288);
    }

    void writeLive(std::string const& text, bool final) {
        std::error_code ec;
        auto path = g_dir / "session.live";
        auto tmp = g_dir / "session.live.tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) return;
            out << text;
            if (final) out << "\n(the session ended normally)\n";
        }
        std::filesystem::rename(tmp, path, ec);
    }

    void liveThread() {
        std::unique_lock lock(g_liveMutex);
        while (!g_liveStop) {
            g_liveCv.wait(lock, [] { return g_liveDirty || g_liveStop; });
            if (g_liveStop) break;
            std::string text = std::move(g_liveText);
            g_liveDirty = false;
            bool clean = g_clean;
            lock.unlock();
            if (!clean) writeLive(text, false);
            lock.lock();
        }
    }

    std::string sessionHeader() {
        std::string gd = "2.2081";
        return fmt::format("でいびっど {} | Geode {} | Geometry Dash {} | {}", Mod::get()->getVersion().toVString(), Loader::get()->getVersion().toVString(), gd,
#ifdef GEODE_IS_WINDOWS
            "Windows"
#else
            "Android"
#endif
        );
    }

    std::string playerLine(char const* name, PlayerObject* p) {
        if (!p) return fmt::format("{}: none", name);
        return fmt::format("{}: {} x {:.2f} y {:.2f} | y speed {:.4f} | rot {:.1f} | gravity {} | speed {:.2f} | {} | {}", name, macro::modeName(studioModeOf(p)),
            p->getPositionX(), p->getPositionY(), p->m_yVelocity, p->getRotation(), p->m_isUpsideDown ? "flipped" : "normal", p->m_playerSpeed,
            p->m_vehicleSize < 1.f ? "mini" : "big", p->m_isDead ? "dead" : "alive");
    }

    void rebuildStatus(size_t mb) {
        std::string s;
        s.reserve(4096);
        s += sessionHeader();
        s += fmt::format("\nup {:.0f} s | memory {} MB (warning at {} MB) | 8 s growth {:+} MB | frames {:.1f} ms avg, {:.1f} ms worst\n",
            std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count(), mb, warnMB(),
            g_mbHistory.empty() ? 0 : static_cast<long long>(mb) - static_cast<long long>(g_mbHistory.front()), g_frames ? g_frameSum / g_frames * 1000.f : 0.f,
            g_frameWorst * 1000.f);
        float speed = CCDirector::get()->getScheduler()->getTimeScale();
        s += fmt::format("TPS asked {} | measured {} steps a second | game speed {:.2f}x\n", buf.tps, g_tpsMeasured, speed);
        if (auto* layer = GameManager::get()->m_playLayer) {
            auto* level = layer->m_level;
            s += fmt::format("level: {} (id {}) | step {} | {:.2f}% | {}{}{}\n", level ? std::string(level->m_levelName) : std::string("?"),
                level ? level->m_levelID.value() : 0, layer->m_gameState.m_currentProgress, layer->getCurrentPercent(),
                layer->m_isPracticeMode ? "practice" : "normal", layer->m_gameState.m_isDualMode ? " | DUAL" : "",
                level && level->m_twoPlayerMode ? " | 2-player" : "");
            s += playerLine("P1", layer->m_player1) + "\n";
            if (layer->m_gameState.m_isDualMode || (level && level->m_twoPlayerMode)) s += playerLine("P2", layer->m_player2) + "\n";
        }
        else {
            s += "level: none open\n";
        }
        s += mc::guardInfo();
        s += fmt::format("\nframe stepper history: {} saved states, about {} MB (budget {} MB)\n", stepper::historyCheckpoints(),
            stepper::historyBytes() / (1024 * 1024), historyBudgetMB());
        if (!g_lastWarn.empty()) s += "last warning: " + g_lastWarn + "\n";
        size_t n = std::min(s.size(), sizeof g_status - 1);
        std::memcpy(g_status, s.data(), n);
        g_status[n] = '\0';
        g_statusLen.store(n, std::memory_order_release);
    }

    // ================================================================ the fatal handler (Windows): buffers and files made at start
#ifdef GEODE_IS_WINDOWS
    HANDLE g_crashFile = INVALID_HANDLE_VALUE;
    HANDLE g_dumpFile = INVALID_HANDLE_VALUE;
    LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter = nullptr;
    std::terminate_handler g_prevTerminate = nullptr;
    char g_crashBuf[65536];
    std::atomic<bool> g_inHandler { false };

    void put(size_t& used, char const* text) {
        size_t n = strnlen(text, sizeof g_crashBuf);
        if (used + n >= sizeof g_crashBuf) n = sizeof g_crashBuf - used - 1;
        std::memcpy(g_crashBuf + used, text, n);
        used += n;
    }

    void moduleOf(void const* address, char* out, size_t cap, uintptr_t& offset) {
        HMODULE mod = nullptr;
        offset = reinterpret_cast<uintptr_t>(address);
        out[0] = '\0';
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<char const*>(address), &mod) && mod) {
            char path[MAX_PATH];
            DWORD n = GetModuleFileNameA(mod, path, MAX_PATH);
            char const* base = path;
            for (DWORD i = 0; i < n; ++i) if (path[i] == '\\' || path[i] == '/') base = path + i + 1;
            strncpy_s(out, cap, base, _TRUNCATE);
            offset = reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(mod);
        }
        else {
            strncpy_s(out, cap, "?", _TRUNCATE);
        }
    }

    void writeFatal(char const* what, EXCEPTION_POINTERS* ex) {
        if (g_inHandler.exchange(true)) return;   // only once
        size_t used = 0;
        char line[512];
        put(used, "CRASH GUARD: the game stopped here\n");
        put(used, what);
        put(used, "\n");
        if (ex && ex->ExceptionRecord) {
            char mod[128];
            uintptr_t off = 0;
            moduleOf(ex->ExceptionRecord->ExceptionAddress, mod, sizeof mod, off);
            _snprintf_s(line, sizeof line, _TRUNCATE, "exception 0x%08lX at %p (%s + 0x%llX)\n", ex->ExceptionRecord->ExceptionCode,
                ex->ExceptionRecord->ExceptionAddress, mod, static_cast<unsigned long long>(off));
            put(used, line);
            if (ex->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ex->ExceptionRecord->NumberParameters >= 2) {
                _snprintf_s(line, sizeof line, _TRUNCATE, "access violation: %s address %p\n",
                    ex->ExceptionRecord->ExceptionInformation[0] == 0 ? "reading" : ex->ExceptionRecord->ExceptionInformation[0] == 1 ? "writing" : "executing",
                    reinterpret_cast<void*>(ex->ExceptionRecord->ExceptionInformation[1]));
                put(used, line);
            }
        }
        // the return addresses on this thread's stack (the crashing thread), each with its module
        void* frames[48];
        USHORT n = CaptureStackBackTrace(0, 48, frames, nullptr);
        put(used, "stack (return addresses):\n");
        for (USHORT i = 0; i < n; ++i) {
            char mod[128];
            uintptr_t off = 0;
            moduleOf(frames[i], mod, sizeof mod, off);
            _snprintf_s(line, sizeof line, _TRUNCATE, "  %2u  %s + 0x%llX\n", i, mod, static_cast<unsigned long long>(off));
            put(used, line);
        }
        put(used, "\n---- status (last second) ----\n");
        put(used, g_status);
        put(used, "\n---- breadcrumbs (oldest first) ----\n");
        used += g_ring.dump(g_crashBuf + used, sizeof g_crashBuf - used);
        if (g_crashFile != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(g_crashFile, g_crashBuf, static_cast<DWORD>(used), &written, nullptr);
            FlushFileBuffers(g_crashFile);
        }
        if (g_dumpFile != INVALID_HANDLE_VALUE) {
            MINIDUMP_EXCEPTION_INFORMATION info {};
            info.ThreadId = GetCurrentThreadId();
            info.ExceptionPointers = ex;
            info.ClientPointers = FALSE;
            MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), g_dumpFile,
                static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory), ex ? &info : nullptr, nullptr,
                nullptr);
            FlushFileBuffers(g_dumpFile);
        }
    }

    LONG WINAPI onUnhandled(EXCEPTION_POINTERS* ex) {
        writeFatal("an unhandled exception", ex);
        return g_prevFilter ? g_prevFilter(ex) : EXCEPTION_CONTINUE_SEARCH;
    }

    void onTerminate() {
        writeFatal("std::terminate (an exception nobody caught, or out of memory)", nullptr);
        if (g_prevTerminate) g_prevTerminate();
        std::abort();
    }

    void onAbort(int) {
        writeFatal("abort()", nullptr);
    }
#endif

    // out of memory in Synca's own allocations: free the frame stepper's history once, then let it fail as it would have
    void onOutOfMemory() {
        static std::atomic<int> depth { 0 };
        if (depth.fetch_add(1) == 0) {
            size_t freed = stepper::emergencyFree("an allocation failed");
            depth.fetch_sub(1);
            if (freed > 0) return;   // try the allocation again
        }
        else {
            depth.fetch_sub(1);
        }
        std::set_new_handler(nullptr);
    }

    // ---- the last session's leftovers become a report of their own
    void collectLastSession() {
        std::error_code ec;
        auto live = g_dir / "session.live";
        auto crash = g_dir / "crash-pending.txt";
        auto dump = g_dir / "crash-pending.dmp";
        bool hadLive = std::filesystem::exists(live, ec);
        bool hadCrash = std::filesystem::exists(crash, ec) && std::filesystem::file_size(crash, ec) > 0;
        bool hadDump = std::filesystem::exists(dump, ec) && std::filesystem::file_size(dump, ec) > 0;
        if (hadLive || hadCrash) {
            auto folder = g_dir / "reports" / dateName();
            for (int i = 2; std::filesystem::exists(folder, ec); ++i) folder = g_dir / "reports" / (dateName() + fmt::format("-{}", i));
            std::filesystem::create_directories(folder, ec);
            std::string liveText, crashText;
            if (hadLive) {
                std::ifstream in(live, std::ios::binary);
                liveText.assign(std::istreambuf_iterator<char>(in), {});
            }
            if (hadCrash) {
                std::ifstream in(crash, std::ios::binary);
                crashText.assign(std::istreambuf_iterator<char>(in), {});
            }
            if (hadDump) std::filesystem::rename(dump, folder / "crash.dmp", ec);
            std::string report = "CRASH REPORT\n";
            report += fmt::format("The mod detected an unexpected end of the session before {}.\n\n", dateName());
            if (hadCrash) {
                report += "A fatal error was caught: what it was, where, and the call stack's return addresses are below";
                report += hadDump ? " (crash.dmp next to this file holds the full picture for a debugger).\n\n" : ".\n\n";
                report += crashText;
                report += "\n\n";
            }
            else {
                report += "No crash handler ran: the game was ended from outside (task manager, a forced close, a power loss) or by an error no handler can\n"
                          "catch (out of memory, heap corruption). The last status and breadcrumbs written (at most 2 seconds before the end) follow.\n"
                          "They show what the mod was doing; they do not prove what ended the game.\n\n";
            }
            report += "---- the last live status and breadcrumbs ----\n";
            report += liveText.empty() ? std::string("(none)\n") : liveText;
            {
                std::ofstream out(folder / "report.txt", std::ios::binary);
                out << report;
            }
            std::filesystem::remove(live, ec);
            std::filesystem::remove(crash, ec);
            g_lastReport = folder;
            g_pending = true;
        }
        std::filesystem::remove(dump, ec);
        g_hasRecovery = std::filesystem::exists(liveRecordingPath(), ec);
        if (g_hasRecovery && !g_pending) g_pending = true;   // a recording that was never stopped
    }
}

void crumb(char const* text) {
    char line[200];
    double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count();
    int n = std::snprintf(line, sizeof line, "[%9.3f] %s", t, text ? text : "");
    g_ring.push(line, static_cast<size_t>(std::clamp(n, 0, static_cast<int>(sizeof line) - 1)));
}

void noteStep() {
    g_steps.fetch_add(1, std::memory_order_relaxed);
}

size_t privateMB() {
    return readPrivateMB();
}

bool memoryHigh() {
    return g_high;
}

size_t historyBudgetMB() {
    return static_cast<size_t>(std::clamp<int64_t>(Mod::get()->getSavedValue<int64_t>("stepper-history-mb", 384), 32, 4096));
}

std::filesystem::path liveRecordingPath() {
    return synca::compat::saveDir() / "macros2" / "autosave" / "recording-live.synca2";
}

std::filesystem::path reportsFolder() {
    return g_dir / "reports";
}

bool reportPending() {
    return g_pending;
}

void frame(float dt) {
    g_frameSum += dt;
    g_frameWorst = std::max(g_frameWorst, dt);
    ++g_frames;
    g_second += dt;
    g_live += dt;
    if (g_second < 1.f) return;
    float elapsed = g_second;
    g_second = 0.f;
    g_tpsMeasured = static_cast<int>(std::lround(g_steps.exchange(0) / std::max(0.05f, elapsed)));
    size_t mb = readPrivateMB();
    g_mbHistory.push_back(mb);
    if (g_mbHistory.size() > 8) g_mbHistory.erase(g_mbHistory.begin());
    // warnings: memory over the level, or a fast climb (not a level loading: the climb must go on for 8 seconds)
    size_t warn = warnMB();
    bool high = mb > warn;
    if (high && !g_high) {
        g_lastWarn = fmt::format("memory {} MB is over {} MB: the frame stepper's history is cut", mb, warn);
        crumbf("WARNING {}", g_lastWarn);
        say("CRASH GUARD: {}", g_lastWarn);
    }
    if (high) stepper::emergencyFree("memory high");
    g_high = high;
    if (g_mbHistory.size() == 8 && g_mbHistory.back() > g_mbHistory.front() + 600) {
        bool climbing = true;
        for (size_t i = 1; i < g_mbHistory.size(); ++i) climbing = climbing && g_mbHistory[i] + 16 >= g_mbHistory[i - 1];
        if (climbing) {
            g_lastWarn = fmt::format("memory climbed {} MB in 8 s (now {} MB)", g_mbHistory.back() - g_mbHistory.front(), mb);
            crumbf("WARNING {}", g_lastWarn);
            say("CRASH GUARD: {}", g_lastWarn);
            g_mbHistory.clear();
        }
    }
    rebuildStatus(mb);
    g_prevMB = mb;
    g_frameWorst = 0.f;
    g_frameSum = 0.f;
    g_frames = 0;
    if (g_live >= 2.f) {
        g_live = 0.f;
        std::string text = "CRASH GUARD live status (rewritten every 2 seconds; deleted when the game closes normally)\n";
        text.append(g_status, g_statusLen.load(std::memory_order_acquire));
        text += "\n---- breadcrumbs (oldest first) ----\n";
        text += g_ring.dumpString();
        {
            std::lock_guard lock(g_liveMutex);
            g_liveText = std::move(text);
            g_liveDirty = true;
        }
        g_liveCv.notify_one();
    }
}

void markClean(char const* why) {
    crumbf("session ends normally ({})", why);
    {
        std::lock_guard lock(g_liveMutex);
        g_clean = true;
        g_liveStop = true;
    }
    g_liveCv.notify_one();
    std::error_code ec;
    std::filesystem::remove(g_dir / "session.live", ec);
#ifdef GEODE_IS_WINDOWS
    if (g_crashFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_crashFile);
        g_crashFile = INVALID_HANDLE_VALUE;
    }
    if (g_dumpFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_dumpFile);
        g_dumpFile = INVALID_HANDLE_VALUE;
    }
#endif
    std::filesystem::remove(g_dir / "crash-pending.txt", ec);
    std::filesystem::remove(g_dir / "crash-pending.dmp", ec);
}

void init() {
    static bool done = false;
    if (done) return;
    done = true;
    g_dir = synca::compat::saveDir() / "crashguard";
    std::error_code ec;
    std::filesystem::create_directories(g_dir / "reports", ec);
    collectLastSession();
    crumbf("session start: {}", sessionHeader());
#ifdef GEODE_IS_WINDOWS
    g_crashFile = CreateFileW((g_dir / "crash-pending.txt").wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    g_dumpFile = CreateFileW((g_dir / "crash-pending.dmp").wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    g_prevFilter = SetUnhandledExceptionFilter(onUnhandled);
    g_prevTerminate = std::set_terminate(onTerminate);
    std::signal(SIGABRT, onAbort);
#endif
    std::set_new_handler(onOutOfMemory);
    rebuildStatus(readPrivateMB());
    std::thread(liveThread).detach();
}

// ================================================================ the report window

namespace {
    class ReportWindow : public CCLayerColor {
        static constexpr float W = 520.f, H = 300.f;
        CCNode* m_panel = nullptr;
        CCLabelBMFont* m_note = nullptr;

    public:
        static void show() {
            auto* scene = CCDirector::get()->getRunningScene();
            if (!scene || scene->getChildByID("synca-crash-report")) return;
            auto* layer = new ReportWindow();
            if (!layer->initWithColor(ccc4(0, 0, 0, 0))) {
                delete layer;
                return;
            }
            layer->autorelease();
            layer->setID("synca-crash-report");
            scene->addChild(layer, 10500);
            layer->build();
        }

        void registerWithTouchDispatcher() override {
            CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 1, true);
        }
        bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }
        void keyBackClicked() override { onDismiss(nullptr); }

        CCMenuItemSpriteExtra* button(char const* text, float w, bool primary, SEL_MenuHandler handler, CCPoint at) {
            auto* body = CCNode::create();
            body->setContentSize({ w, 28.f });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            if (auto* plate = synca::gelPanel(w, 28.f, primary ? ccc4(204, 56, 172, 255) : ccc4(74, 30, 72, 255), 10.f, false)) {
                plate->setPosition({ w / 2.f, 14.f });
                body->addChild(plate);
            }
            auto* label = synca::trLabel(text, synca::fontDisplay());
            synca::fitLabel(label, w - 12.f, 22.f, 0.42f, 0.2f);
            label->setPosition({ w / 2.f, 14.5f });
            body->addChild(label, 2);
            auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, handler);
            item->setPosition(at);
            return item;
        }

        void build() {
            auto win = CCDirector::get()->getWinSize();
            this->setTouchEnabled(true);
            this->setKeypadEnabled(true);
            this->runAction(CCFadeTo::create(0.2f, 170));
            m_panel = CCNode::create();
            m_panel->setContentSize({ W, H });
            m_panel->ignoreAnchorPointForPosition(false);
            m_panel->setAnchorPoint({ 0.5f, 0.5f });
            m_panel->setPosition(win / 2.f);
            float fit = std::min(1.f, std::min((win.width - 20.f) / W, (win.height - 20.f) / H));
            m_panel->setScale(fit * 0.9f);
            m_panel->runAction(CCEaseBackOut::create(CCScaleTo::create(0.3f, fit)));
            this->addChild(m_panel);
            if (auto* back = synca::gelPanel(W, H, ccc4(30, 10, 34, 252), 18.f)) {
                back->setPosition({ W / 2.f, H / 2.f });
                m_panel->addChild(back);
            }
            if (auto* band = synca::gelPanel(W - 24.f, 34.f, ccc4(220, 50, 90, 255), 12.f, false)) {
                band->setPosition({ W / 2.f, H - 30.f });
                m_panel->addChild(band, 1);
            }
            auto* title = synca::trLabel("CRASH DETECTED", synca::fontDisplay());
            synca::fitLabel(title, W - 60.f, 30.f, 0.7f, 0.3f);
            title->setPosition({ W / 2.f, H - 29.f });
            m_panel->addChild(title, 2);
            std::string body = !g_lastReport.empty()
                ? "The mod detected an unexpected termination during your previous session. The report keeps what the mod was doing just before it."
                : "A recording was still running when the game closed last time.";
            if (g_hasRecovery) body += " Your recording was saved while you played: RESTORE brings it back as a new macro (the original is not touched).";
            auto* text = synca::trLabel(body, synca::fontBody());
            text->setColor({ 230, 210, 228 });
            synca::fitLabel(text, W - 50.f, 90.f, 0.8f, 0.5f);
            text->setPosition({ W / 2.f, H - 100.f });
            m_panel->addChild(text, 2);
            m_note = synca::trLabel(" ", synca::fontBody());
            m_note->setColor({ 255, 220, 150 });
            m_note->setPosition({ W / 2.f, 96.f });
            m_panel->addChild(m_note, 2);
            auto* menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_panel->addChild(menu, 3);
            float y = 56.f;
            if (!g_lastReport.empty()) {
                menu->addChild(button("VIEW REPORT", 150.f, true, menu_selector(ReportWindow::onView), { 95.f, y }));
                menu->addChild(button("EXPORT", 110.f, false, menu_selector(ReportWindow::onExport), { 235.f, y }));
            }
            if (g_hasRecovery) {
                menu->addChild(button("RESTORE RECORDING", 170.f, true, menu_selector(ReportWindow::onRestore), { 385.f, y }));
                menu->addChild(button("DISCARD RECORDING", 170.f, false, menu_selector(ReportWindow::onDiscard), { 140.f, y - 34.f }));
            }
            menu->addChild(button("DISMISS", 120.f, false, menu_selector(ReportWindow::onDismiss), { g_hasRecovery ? 380.f : W / 2.f, y - 34.f }));
        }

        void note(std::string const& text) {
            m_note->setString(text.c_str());
            synca::fitLabel(m_note, W - 40.f, 24.f, 0.7f, 0.4f);
        }

        void onView(CCObject*) {
#ifdef GEODE_IS_WINDOWS
            ShellExecuteW(nullptr, L"open", (g_lastReport / "report.txt").wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
        }

        void onExport(CCObject*) {
            // the report's text to the clipboard (paste it anywhere) and its folder opened (crash.dmp is there too)
            std::ifstream in(g_lastReport / "report.txt", std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(in)), {});
            geode::utils::clipboard::write(text);
            synca::compat::openFolder(g_lastReport);
            note("The report is on the clipboard and its folder is open.");
        }

        void onRestore(CCObject*) {
            std::ifstream in(liveRecordingPath(), std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(in)), {});
            std::string outcome;
            bool ok = mc::adoptRecovered(text, outcome);
            note(outcome);
            if (ok) {
                std::error_code ec;
                std::filesystem::rename(liveRecordingPath(), liveRecordingPath().parent_path() / "recording-recovered.synca2", ec);
                g_hasRecovery = false;
            }
        }

        void onDiscard(CCObject*) {
            std::error_code ec;
            std::filesystem::rename(liveRecordingPath(), liveRecordingPath().parent_path() / "recording-discarded.synca2", ec);
            g_hasRecovery = false;
            note("The interrupted recording was set aside (macros2/autosave/recording-discarded.synca2).");
        }

        void onDismiss(CCObject*) {
            g_pending = false;
            this->removeFromParent();
        }
    };
}

void showReportWindow() {
    ReportWindow::show();
}

}

// the window once, when the main menu first appears after a crash
class $modify(CrashGuardMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        // v1.77.0 (M4): nothing a macro session switched off stays off past a closed game (the CBF mod is loaded by now)
        if (!GameManager::get()->m_playLayer) synca::mc::restoreEnvironmentNow("the main menu");
        if (synca::cg::reportPending()) {
            geode::queueInMainThread([] {
                if (synca::cg::reportPending()) synca::cg::showReportWindow();
            });
        }
        return true;
    }
};

class $modify(CrashGuardAppDelegate, AppDelegate) {
    void trySaveGame(bool force) {
        AppDelegate::trySaveGame(force);
        synca::cg::crumb("the game saved (closing or going to the background)");
    }
};

$on_mod(Loaded) {
    synca::cg::init();
    // once a frame: the monitor (its work is once a second)
    struct Ticker : CCObject {
        void tick(float dt) { synca::cg::frame(dt); }
    };
    static Ticker* ticker = new Ticker();
    CCDirector::get()->getScheduler()->scheduleSelector(schedule_selector(Ticker::tick), ticker, 0.f, kCCRepeatForever, 0.f, false);
}

$on_game(Exiting) {
    synca::clip::closing();
    synca::clickstats::flush();
    synca::mc::restoreEnvironmentNow("the game is closing");
    synca::cg::markClean("the game closed");
}
