#include "input_scheduler.hpp"
#include "engine.hpp"
#include "macro_session.hpp"
#include "game_state.hpp"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>

// v1.76.3 (M3): the timing engine. See input_scheduler.hpp.

namespace synca::sched {

TimingInfo const TIMING[TIMING_COUNT] = {
    { "tm-dt-normalize", "Delta-time normalization", false },
    { "tm-interpolate", "Sub-frame interpolator", false },
    { "tm-safety-gate", "Auto-safety gate", true },
    { "tm-lag-map", "Lag map", false },
    { "tm-crash-proof", "Crash-proof runs", true },
};

namespace {
    using clk = std::chrono::steady_clock;

    bool g_optLoaded = false;
    std::array<bool, TIMING_COUNT> g_opt{};

    void loadOptions() {
        if (g_optLoaded) return;
        g_optLoaded = true;
        for (int i = 0; i < TIMING_COUNT; ++i) g_opt[i] = Mod::get()->getSavedValue<bool>(TIMING[i].key, TIMING[i].def);
    }

    // ---- the event ring
    struct Event {
        Stamp at;
        bool down = false;
        bool player1 = true;
        Source src = Source::Other;
        uint8_t result = 0;   // 0 sent, 1 refused (owner), 2 refused (duplicate)
    };
    std::array<Event, 64> g_ring{};
    size_t g_ringNext = 0;
    std::array<long, 7> g_sent{};
    std::array<long, 7> g_refused{};

    struct LastEdge {
        int tick = -1000000;
        bool down = false;
        Source src = Source::Other;
    };
    LastEdge g_last[2];   // [0] Player 1, [1] Player 2

    // ---- tick clock (when the physics ticks happen, for the arrival fraction)
    clk::time_point g_tickAt{};
    double g_tickMs = 1000.0 / 240.0;   // mean time between Player 1 ticks
    bool g_haveTick = false;

    // ---- fractional timing stats
    long g_raw = 0, g_rawMid = 0, g_rawCbf = 0;
    Stamp g_lastRaw;
    double g_rawMs = 0.0;   // how long after the newest step

    // ---- interpolation samples (the icon at the start of the previous and of this tick)
    float g_prevX = 0.f, g_prevY = 0.f, g_curX = 0.f, g_curY = 0.f;
    bool g_haveSamples = false;
    int g_sampleAttempt = -1;

    // ---- dt normalization (ms)
    float g_dtEma = 0.f, g_dtCarry = 0.f, g_frameRaw = 0.f, g_frameEven = 0.f, g_dtBiggest = 0.f;
    long g_dtSpread = 0, g_dtDropped = 0;

    // ---- where the last click was made
    float g_markX = 0.f, g_markY = 0.f;
    int g_markTick = -1000000;

    // ---- safety gate
    long g_gateActs = 0;
    int g_gateLongest = 0;

    // ---- lag map
    TickCost g_cost;
    struct JobStat {
        double sum = 0.0, max = 0.0;
    };
    constexpr int JOBS = 6;
    char const* const JOB_NAMES[JOBS] = { "game update", "predictor", "path planning", "scheduler / delivery", "game-state capture", "click decision" };
    std::array<JobStat, JOBS> g_jobs{};
    long g_lagTicks = 0, g_lagSpikes = 0;
    double g_frameSum = 0.0, g_frameMax = 0.0;
    int g_objectsMax = 0;
    int g_lastSpikeLog = -1000000;
    LagView g_lastLag;   // the last level that was measured

    double jobOf(TickCost const& c, int i) {
        switch (i) {
            case 0: return c.update;
            case 1: return c.predictor;
            case 2: return c.path;
            case 3: return c.scheduler;
            case 4: return c.state;
            default: return c.click;
        }
    }

    std::filesystem::path saveDir() {
        return synca::compat::saveDir();
    }

    void writeAtomic(std::filesystem::path const& path, std::string const& text) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        auto tmp = path;
        tmp += ".tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) return;
                         out << text;
             out.close();   // a full disk can show only here: never rename a cut-off file over the good one
             if (!out) return;
        }
        std::filesystem::rename(tmp, path, ec);
    }

    float clockFrac() {
        if (!g_haveTick) return 0.f;
        double ms = std::chrono::duration<double, std::milli>(clk::now() - g_tickAt).count();
        return static_cast<float>(std::clamp(ms / std::max(0.5, g_tickMs), 0.0, 0.999));
    }

    void push(Event const& e) {
        g_ring[g_ringNext % g_ring.size()] = e;
        ++g_ringNext;
    }
}

char const* sourceName(Source s) {
    switch (s) {
        case Source::Buffer: return "buffer";
        case Source::Assist: return "assist";
        case Source::Drive: return "drive";
        case Source::Macro: return "macro";
        case Source::Guide: return "guide";
        case Source::Rescue: return "rescue";
        default: return "other";
    }
}

float fracNow() {
    return clockFrac();
}

bool option(int index) {
    loadOptions();
    return index >= 0 && index < TIMING_COUNT && g_opt[index];
}

void setOption(int index, bool on) {
    if (index < 0 || index >= TIMING_COUNT) return;
    loadOptions();
    bool was = g_opt[index];
    g_opt[index] = on;
    Mod::get()->setSavedValue(TIMING[index].key, on);
    if (was == on) return;
    if (index == OPT_DT_NORMALIZE) g_dtCarry = g_dtEma = 0.f;
    // switched on in the middle of a level: it begins at once
    if (index == OPT_CRASH_PROOF && on) {
        if (auto* layer = GameManager::get()->m_playLayer; layer && layer->m_level) {
            progressLevelOpen(layer->m_level);
            progressTick(true);
        }
    }
    say("timing engine: {} {}", TIMING[index].label, on ? "on" : "off");
}

bool allowed(bool down, bool player1, Source src) {
    // a macro that plays owns the button: only its own playback and the click guide may send
    if (mc::blocksInput() && src != Source::Macro && src != Source::Guide) return false;
    auto const& last = g_last[player1 ? 0 : 1];
    // the same edge, the same tick, the same player, from another subsystem: the game already has it
    if (last.tick == tickCount && last.down == down && last.src != src) return false;
    return true;
}

bool execute(GJBaseGameLayer* layer, bool down, bool player1, Source src) {
    if (!layer) return false;
    int idx = static_cast<int>(src);
    Event e;
    e.at = { tickCount, clockFrac() };
    e.down = down;
    e.player1 = player1;
    e.src = src;
    if (!allowed(down, player1, src)) {
        bool owner = mc::blocksInput() && src != Source::Macro && src != Source::Guide;
        e.result = owner ? 1 : 2;
        push(e);
        ++g_refused[idx];
        static int lastSay = -1000000;
        if (tickCount - lastSay > st(60)) {
            lastSay = tickCount;
            say("SCHED: refused a {} from {} ({})", down ? "press" : "release", sourceName(src),
                owner ? "a macro plays and owns the button" : "the same edge was already sent this tick");
        }
        return false;
    }
    push(e);
    ++g_sent[idx];
    g_last[player1 ? 0 : 1] = { tickCount, down, src };
    auto t0 = clk::now();
    bool was = buf.injecting;
    buf.injecting = true;
    layer->handleButton(down, 1, player1);
    buf.injecting = was;
    g_cost.scheduler += std::chrono::duration<double, std::milli>(clk::now() - t0).count();
    return true;
}

void noteDelivered(bool down, bool player1, bool injected) {
    if (injected) return;   // execute already recorded it
    auto& last = g_last[player1 ? 0 : 1];
    last = { tickCount, down, Source::Other };
}

Stamp noteRaw(bool down) {
    Stamp s{ tickCount, clockFrac() };
    // with Click Between Frames the click is used inside the physics step: that position is the physics fraction
    float physics = 0.f;
    if (buf.cbfSync && buf.inRealUpdate && std::abs(buf.tickDx) > 0.01f) {
        if (auto* layer = GameManager::get()->m_playLayer; layer && layer->m_player1) {
            physics = std::clamp((layer->m_player1->getPosition().x - buf.tickStartX) / buf.tickDx, 0.f, 0.999f);
        }
    }
    ++g_raw;
    if (physics > 0.f) {
        ++g_rawCbf;
        s.frac = physics;
    }
    else if (s.frac > 0.05f && s.frac < 0.95f) {
        ++g_rawMid;
    }
    g_lastRaw = s;
    g_rawMs = g_haveTick ? std::chrono::duration<double, std::milli>(clk::now() - g_tickAt).count() : 0.0;
    if (option(OPT_INTERPOLATE)) {
        float x = 0.f, y = 0.f;
        // (Click Between Frames has already moved the icon to the moment of the click)
        if (interpolate(physics > 0.f ? 0.f : s.frac, x, y)) {
            g_markX = x;
            g_markY = y;
            g_markTick = tickCount;
            if (buf.explain) say("click {} at tick {}+{:.2f} ({}): icon about x {:.1f} y {:.1f} (an estimate between two physics samples)", down ? "press" : "release",
                s.tick, s.frac, physics > 0.f ? "physics, CBF" : "arrival time", x, y);
        }
    }
    return s;
}

void onTick(PlayerObject* p1) {
    auto now = clk::now();
    if (g_haveTick) {
        double ms = std::chrono::duration<double, std::milli>(now - g_tickAt).count();
        // several ticks can run back to back in one frame: the mean is what the fraction is measured against
        if (ms < 250.0) g_tickMs = g_tickMs * 0.97 + ms * 0.03;
    }
    g_tickAt = now;
    g_haveTick = true;
    if (p1) {
        if (!g_haveSamples || g_sampleAttempt != buf.attemptTick) {
            g_prevX = g_curX = p1->getPositionX();
            g_prevY = g_curY = p1->getPositionY();
            g_haveSamples = true;
            g_sampleAttempt = buf.attemptTick;
        }
        else {
            g_prevX = g_curX;
            g_prevY = g_curY;
            g_curX = p1->getPositionX();
            g_curY = p1->getPositionY();
        }
    }
    if (option(OPT_CRASH_PROOF)) progressTick();
}

float evenFrame(float seconds) {
    static bool const cbf = Loader::get()->isModLoaded("syzzi.click_between_frames");
    float ms = seconds * 1000.f;
    g_frameRaw = g_frameEven = ms;
    if (!option(OPT_DT_NORMALIZE) || seconds <= 0.f || cbf) {
        g_dtCarry = 0.f;
        return seconds;
    }
    if (g_dtEma <= 0.f) g_dtEma = ms;
    if (ms > 250.f) {   // a pause, not a spike: passed on as it is
        g_dtCarry = 0.f;
        ++g_dtDropped;
        return seconds;
    }
    float cap = std::max(g_dtEma * 2.5f, 8.f);
    float total = ms + g_dtCarry;
    float out = std::min(total, cap);
    if (out < total && g_dtCarry <= 0.f) {
        ++g_dtSpread;
        g_dtBiggest = std::max(g_dtBiggest, ms);
    }
    bool plain = g_dtCarry <= 0.f && out >= total;
    g_dtCarry = total - out;
    g_dtEma = g_dtEma * 0.95f + std::min(ms, cap) * 0.05f;
    g_frameEven = out;
    return plain ? seconds : out / 1000.f;
}

float frameDt(float rawDt) {
    return option(OPT_DT_NORMALIZE) && g_frameEven > 0.f ? g_frameEven : rawDt;
}

void attemptStart() {
    g_dtCarry = 0.f;
}

bool interpolate(float frac, float& x, float& y) {
    auto* layer = GameManager::get()->m_playLayer;
    if (!g_haveSamples || !layer || !layer->m_player1) return false;
    float f = std::clamp(frac, 0.f, 1.f);
    // the icon stands where the last step left it; g_cur is where that step began: the next one goes on by about the same way
    auto at = layer->m_player1->getPosition();
    float dx = at.x - g_curX, dy = at.y - g_curY;
    if (std::abs(dx) > 60.f || std::abs(dy) > 60.f) dx = dy = 0.f;   // (a teleport)
    x = at.x + dx * f;
    y = at.y + dy * f;
    return true;
}

bool clickMark(float& x, float& y) {
    if (!option(OPT_INTERPOLATE) || tickCount - g_markTick > 1) return false;
    x = g_markX;
    y = g_markY;
    return true;
}

int gateMaxWait() {
    return option(OPT_SAFETY_GATE) ? st(24) : 0;
}

void gateNote(char const* why, int waited) {
    ++g_gateActs;
    g_gateLongest = std::max(g_gateLongest, waited);
    static int lastSay = -1000000;
    if (tickCount - lastSay > st(60)) {
        lastSay = tickCount;
        say("GATE: delivered an edge that waited {}t ({})", waited, why);
    }
}

TickCost& costNow() {
    return g_cost;
}

void endTick(float frameMs) {
    TickCost c = g_cost;
    g_cost = {};
    if (!option(OPT_LAG_MAP)) return;
    ++g_lagTicks;
    double total = 0.0;
    int worst = 0;
    for (int i = 0; i < JOBS; ++i) {
        double v = jobOf(c, i);
        total += v;
        g_jobs[i].sum += v;
        g_jobs[i].max = std::max(g_jobs[i].max, v);
        if (v > jobOf(c, worst)) worst = i;
    }
    g_frameSum += frameMs;
    g_frameMax = std::max(g_frameMax, static_cast<double>(frameMs));
    g_objectsMax = std::max(g_objectsMax, c.objects);
    double limit = IS_PHONE ? 8.0 : 4.0;
    if (total > limit) {
        ++g_lagSpikes;
        if (tickCount - g_lastSpikeLog > st(120)) {
            g_lastSpikeLog = tickCount;
            say("LAG MAP: {:.1f} ms in the mod this tick, most in {} ({:.1f} ms) | update {:.1f}, predictor {:.1f}, path {:.1f}, scheduler {:.1f}, state {:.1f}, click {:.1f} | frame {:.1f} ms, {} objects near",
                total, JOB_NAMES[worst], jobOf(c, worst), c.update, c.predictor, c.path, c.scheduler, c.state, c.click, frameMs, c.objects);
        }
    }
}

char const* jobName(int i) {
    return JOB_NAMES[std::clamp(i, 0, JOBS - 1)];
}

LagView lagView() {
    if (g_lagTicks <= 0) return g_lastLag;
    LagView v;
    v.live = true;
    v.ticks = g_lagTicks;
    v.spikes = g_lagSpikes;
    double n = static_cast<double>(g_lagTicks);
    for (int i = 0; i < JOBS; ++i) {
        v.mean[i] = g_jobs[i].sum / n;
        v.worst[i] = g_jobs[i].max;
    }
    v.frameMean = g_frameSum / n;
    v.frameWorst = g_frameMax;
    if (auto* layer = GameManager::get()->m_playLayer; layer && layer->m_level) v.level = std::string(layer->m_level->m_levelName);
    return v;
}

void levelEnd(std::string const& levelName) {
    if (g_lagTicks > 0) {
        g_lastLag = lagView();
        g_lastLag.level = levelName;
        g_lastLag.live = false;
    }
    if (option(OPT_LAG_MAP) && g_lagTicks > 0) {
        std::string text = fmt::format("Lag map: {}\n{} physics ticks, {} spikes (over {} ms of its work in one tick)\n", levelName, g_lagTicks,
            g_lagSpikes, IS_PHONE ? 8 : 4);
        text += fmt::format("frame: mean {:.2f} ms, worst {:.1f} ms\n", g_frameSum / static_cast<double>(g_lagTicks), g_frameMax);
        for (int i = 0; i < JOBS; ++i) {
            text += fmt::format("{:<22} mean {:.3f} ms, worst {:.2f} ms\n", JOB_NAMES[i], g_jobs[i].sum / static_cast<double>(g_lagTicks), g_jobs[i].max);
        }
        text += fmt::format("most objects near the icon in one tick: {}\n", g_objectsMax);
        text += fmt::format("timing: {} clicks, {} arrived mid-tick (clock), {} used mid-tick by Click Between Frames\n", g_raw, g_rawMid, g_rawCbf);
        writeAtomic(saveDir() / "lagmap.txt", text);
    }
    g_jobs = {};
    g_lagTicks = g_lagSpikes = 0;
    g_frameSum = g_frameMax = 0.0;
    g_objectsMax = 0;
    g_haveSamples = false;
    g_haveTick = false;
    g_last[0] = g_last[1] = {};
    g_dtCarry = 0.f;
}

std::string statusText() {
    long sent = 0, refused = 0;
    for (int i = 0; i < 7; ++i) {
        sent += g_sent[i];
        refused += g_refused[i];
    }
    std::string text = fmt::format("Scheduler: {} edges sent, {} refused; gate acted {} times (longest wait {}t)", sent, refused, g_gateActs, g_gateLongest);
    if (g_raw > 0) {
        text += fmt::format("\nClicks: {} | mid-tick arrival {} | used mid-tick (CBF) {}", g_raw, g_rawMid, g_rawCbf);
        if (g_rawCbf == 0) text += " - without CBF every click is applied on a tick";
    }
    return text;
}

// ================= crash-proof runs =================

namespace {
    struct Progress {
        int normal = 0, practice = 0, attempts = 0;
        std::string name;
    };
    std::map<std::string, Progress> g_progress;
    bool g_progressLoaded = false;
    std::string g_progressKey;
    Progress g_lastWritten;
    int g_lastCheck = -1000000;

    std::filesystem::path progressPath() {
        return saveDir() / "runs" / "progress.json";
    }

    std::string keyOf(GJGameLevel* level) {
        if (!level) return {};
        if (level->m_levelID.value() > 0) return fmt::format("id{}", level->m_levelID.value());
        return fmt::format("local:{}", std::string(level->m_levelName));
    }

    void loadProgress() {
        if (g_progressLoaded) return;
        g_progressLoaded = true;
        std::ifstream in(progressPath(), std::ios::binary);
        if (!in) return;
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto parsed = matjson::parse(text);
        if (!parsed || !parsed.unwrap().isObject()) {
            // keep the damaged file: the next save would replace every level's backup with only this one
            std::error_code ec;
            auto bad = progressPath();
            bad += ".bad";
            std::filesystem::rename(progressPath(), bad, ec);
            return;
        }
        auto& root = parsed.unwrap();
        for (auto const& [key, v] : root) {
            Progress p;
            p.normal = static_cast<int>(v["normal"].asInt().unwrapOr(0));
            p.practice = static_cast<int>(v["practice"].asInt().unwrapOr(0));
            p.attempts = static_cast<int>(v["attempts"].asInt().unwrapOr(0));
            p.name = v["name"].asString().unwrapOr("");
            g_progress[key] = p;
        }
    }

    void saveProgress() {
        auto root = matjson::Value::object();
        for (auto const& [key, p] : g_progress) {
            auto v = matjson::Value::object();
            v["normal"] = p.normal;
            v["practice"] = p.practice;
            v["attempts"] = p.attempts;
            v["name"] = p.name;
            root[key] = v;
        }
        writeAtomic(progressPath(), root.dump());
    }
}

void progressLevelOpen(GJGameLevel* level) {
    g_progressKey.clear();
    if (!option(OPT_CRASH_PROOF) || !level) return;
    loadProgress();
    g_progressKey = keyOf(level);
    if (g_progressKey.empty()) return;
    int normal = level->m_normalPercent.value();
    int practice = level->m_practicePercent;
    int attempts = level->m_attempts.value();
    auto it = g_progress.find(g_progressKey);
    if (it != g_progress.end()) {
        auto const& saved = it->second;
        std::string restored;
        // a completion (100 %) is never put back here: the game gives it with its own completion flow
        if (saved.normal > normal && saved.normal < 100) {
            level->m_normalPercent = saved.normal;
            restored += fmt::format("best normal run {}% -> {}%\n", normal, saved.normal);
            normal = saved.normal;
        }
        if (saved.practice > practice && saved.practice < 100) {
            level->m_practicePercent = saved.practice;
            restored += fmt::format("best practice run {}% -> {}%\n", practice, saved.practice);
            practice = saved.practice;
        }
        if (saved.attempts > attempts) {
            level->m_attempts = saved.attempts;
            restored += fmt::format("attempts {} -> {}\n", attempts, saved.attempts);
            attempts = saved.attempts;
        }
        if (!restored.empty()) {
            writeAtomic(saveDir() / "runs" / "recovery.txt",
                fmt::format("Crash-proof runs: \"{}\" had less progress in the game's save than the mod's backup\n(the game probably closed "
                            "before it saved). Put back:\n{}",
                    std::string(level->m_levelName), restored));
            say("CRASH-PROOF: restored the progress of this level from the mod's backup (runs/recovery.txt)");
        }
    }
    g_lastWritten = { normal, practice, attempts, std::string(level->m_levelName) };
}

void progressTick(bool now) {
    if (g_progressKey.empty() || (!now && tickCount - g_lastCheck < st(240))) return;
    g_lastCheck = tickCount;
    auto* layer = GameManager::get()->m_playLayer;
    if (!layer || !layer->m_level) return;
    auto* level = layer->m_level;
    Progress p{ level->m_normalPercent.value(), level->m_practicePercent, level->m_attempts.value(), std::string(level->m_levelName) };
    if (p.normal == g_lastWritten.normal && p.practice == g_lastWritten.practice && p.attempts == g_lastWritten.attempts) return;
    auto& slot = g_progress[g_progressKey];
    slot.normal = std::max(slot.normal, p.normal);
    slot.practice = std::max(slot.practice, p.practice);
    slot.attempts = std::max(slot.attempts, p.attempts);
    slot.name = p.name;
    g_lastWritten = p;
    saveProgress();
}

std::string optionStatus(int index) {
    bool on = option(index);
    auto* layer = GameManager::get()->m_playLayer;
    switch (index) {
        case OPT_DT_NORMALIZE: {
            static bool const cbf = Loader::get()->isModLoaded("syzzi.click_between_frames");
            if (!on) return "Off: after a lag spike the level jumps ahead.";
            if (cbf) return "Waiting: Click Between Frames times the frames itself.";
            if (!g_dtSpread) return "On: no lag spike so far.";
            return fmt::format("On: {} lag spikes evened out, the biggest {:.0f} ms.", g_dtSpread, g_dtBiggest);
        }
        case OPT_INTERPOLATE:
            if (!on) return "Off: click marks stand on whole ticks.";
            if (!g_raw) return "On: click marks stand between the ticks.";
            return fmt::format("On: your last click came {:.1f} ms after a step.", g_rawMs);
        case OPT_SAFETY_GATE:
            if (!on) return "Off: a stuck click may wait too long.";
            if (!g_gateActs) return "On: no click got stuck so far.";
            return fmt::format("On: {} stuck clicks let go, the longest after {} ticks.", g_gateActs, g_gateLongest);
        case OPT_LAG_MAP: {
            if (!on) return "Off: nothing is measured.";
            auto v = lagView();
            if (!v.ticks) return "On: play a level, then look here.";
            double sum = 0.0;
            for (double m : v.mean) sum += m;
            return fmt::format("On: {:.2f} ms per tick, {} spikes.", sum, v.spikes);
        }
        case OPT_CRASH_PROOF: {
            if (!on) return "Off: a crash can lose your best %.";
            loadProgress();
            if (layer && layer->m_level && !g_progressKey.empty())
                return fmt::format("On: this level is safe at {}%, {} attempts.", std::max(g_lastWritten.normal, 0), g_lastWritten.attempts);
            return fmt::format("On: {} levels are safe.", g_progress.size());
        }
        default: return {};
    }
}

}
