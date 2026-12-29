#include <unordered_set>
#include "trigger_plan.hpp"
#include "game_state.hpp"
#include "engine.hpp"

namespace synca {

    bool hasType(uint64_t mask, GameObject* object) {
        auto type = static_cast<unsigned>(object->m_objectType);
        return type < 64 && ((mask >> type) & 1);
    }

    float speedPortalValue(int id) {
        switch (id) {
            case 200: return 0.7f;
            case 201: return 0.9f;
            case 202: return 1.1f;
            case 203: return 1.3f;
            case 1334: return 1.6f;
            default: return 0.f;
        }
    }

    float stepScale() {
        float dt = buf.tickLength;
        if (!(dt > 0.001f && dt < 2.f)) {
            return 1.f;
        }
        return std::clamp(TICK / dt, 0.25f, 8.f);
    }

    int st(int ticks240) {
        if (ticks240 <= 0) {
            return ticks240;
        }
        return std::max(1, static_cast<int>(std::lround(ticks240 * stepScale())));
    }

    int humanMinGap() {
        return std::max(2, st(std::clamp(buf.humanGap, 2, 12)));
    }

    int updateAlternatePhase(bool wasDown, int observedTicks) {
        auto& samples = wasDown ? buf.altDownSamples : buf.altUpSamples;
        auto& count = wasDown ? buf.altDownSampleCount : buf.altUpSampleCount;
        auto& next = wasDown ? buf.altDownSampleNext : buf.altUpSampleNext;
        auto& estimate = wasDown ? buf.altDownEvery : buf.altUpEvery;
        int sample = std::clamp(observedTicks, st(2), st(40));
        if (count > 0) {
            int error = sample - estimate;
            altForecast.n = std::min(altForecast.n + 1, 400);
            if (altForecast.n >= 400) { altForecast.absSum = altForecast.absSum * 3 / 4; altForecast.sum = altForecast.sum * 3 / 4; }
            altForecast.absSum += std::abs(error);
            altForecast.sum += error;
            altForecast.last = error;
        }
        samples[next] = sample;
        next = (next + 1) % static_cast<int>(samples.size());
        count = std::min(count + 1, static_cast<int>(samples.size()));

        std::array<int, 7> ordered = samples;
        std::sort(ordered.begin(), ordered.begin() + count);
        int median = ordered[count / 2];
        estimate = count == 1 ? median : std::clamp((estimate + median + 1) / 2, st(2), st(40));
        return estimate;
    }

    bool alternatePhaseStable(bool wasDown) {
        auto const& samples = wasDown ? buf.altDownSamples : buf.altUpSamples;
        int count = wasDown ? buf.altDownSampleCount : buf.altUpSampleCount;
        int required = std::clamp(studio.altSamples, 3, static_cast<int>(samples.size()));
        if (count < required) {
            return false;
        }
        int next = wasDown ? buf.altDownSampleNext : buf.altUpSampleNext;
        std::array<int, 7> recent{};
        for (int i = 0; i < count; ++i) {
            int index = (next - 1 - i + static_cast<int>(samples.size())) % static_cast<int>(samples.size());
            recent[i] = samples[index];
        }

        std::array<int, 7> deviations{};
        std::array<int, 7> ordered = recent;
        std::sort(ordered.begin(), ordered.begin() + required);
        int median = ordered[required / 2];
        for (int i = 0; i < required; ++i) deviations[i] = std::abs(recent[i] - median);
        std::sort(deviations.begin(), deviations.begin() + required);
        if (deviations[required / 2] <= st(studio.altTolerance)) {
            return true;
        }

        int history = std::min(count, static_cast<int>(samples.size()));
        int tolerance = st(studio.altTolerance);
        for (int period = 2; period <= history / 2; ++period) {
            bool repeats = true;
            for (int i = 0; i + period < history; ++i) {
                if (std::abs(recent[i] - recent[i + period]) > tolerance) {
                    repeats = false;
                    break;
                }
            }
            if (repeats) return true;
        }
        return false;
    }

    AlternatePhaseForecast alternatePhaseForecast(bool wasDown) {
        AlternatePhaseForecast forecast;
        auto const& samples = wasDown ? buf.altDownSamples : buf.altUpSamples;
        int sampleCount = wasDown ? buf.altDownSampleCount : buf.altUpSampleCount;
        int count = std::min(sampleCount, std::clamp(studio.altSamples, 1, static_cast<int>(samples.size())));
        int next = wasDown ? buf.altDownSampleNext : buf.altUpSampleNext;
        if (count <= 0) return forecast;

        std::array<int, 7> recent{};
        for (int i = 0; i < count; ++i) {
            int index = (next - 1 - i + static_cast<int>(samples.size())) % static_cast<int>(samples.size());
            recent[i] = samples[index];
        }

        int period = 0;
        int tolerance = st(studio.altTolerance);
        for (int candidate = 1; candidate <= count / 2; ++candidate) {
            bool repeats = true;
            for (int i = 0; i + candidate < count; ++i) {
                if (std::abs(recent[i] - recent[i + candidate]) > tolerance) {
                    repeats = false;
                    break;
                }
            }
            if (repeats) {
                period = candidate;
                break;
            }
        }

        if (period > 0) {

            forecast.count = period;
            for (int i = 0; i < period; ++i) {
                forecast.intervals[i] = recent[period - 1 - i];
            }
        }
        else {
            std::array<int, 7> ordered = recent;
            std::sort(ordered.begin(), ordered.begin() + count);
            forecast.intervals[0] = ordered[count / 2];
            forecast.count = 1;
        }
        return forecast;
    }

    void resetAlternateRhythm() {
        buf.altDownSamples.fill(0);
        buf.altUpSamples.fill(0);
        buf.altDownSampleCount = buf.altUpSampleCount = 0;
        buf.altDownSampleNext = buf.altUpSampleNext = 0;
        buf.altDownEvery = buf.altUpEvery = st(7);
        buf.altRapid = 0;
        buf.altWaveDelay = 0;
    }

    ccColor3B lineColor(std::string const& line) {
        auto starts = [&](char const* prefix) { return line.rfind(prefix, 0) == 0; };
        if (starts("SAVED") || starts("MORE TIME")) return { 120, 255, 140 };
        if (starts("ORB") || starts("orb")) return { 90, 220, 255 };
        if (starts("AUTO")) return { 200, 150, 255 };
        if (starts("no save")) return { 175, 175, 190 };
        if (starts("skip") || starts("prediction budget")) return { 255, 180, 80 };
        if (starts("drift")) return { 255, 240, 150 };
        if (starts("ghost killed") || starts("  hitbox")) return { 255, 120, 120 };
        if (starts("perf")) return { 150, 200, 255 };
        if (starts("F6") || starts("stage") || starts("v2") || starts("path") || starts("Click") || starts("CBF")) return { 255, 215, 90 };
        if (starts("pass")) return { 140, 150, 170 };
        if (starts("memory")) return { 255, 150, 220 };
        if (starts("console")) return { 150, 255, 200 };
        return { 255, 255, 255 };
    }

    void refreshPanel() {
        if (!buf.panel) {
            return;
        }
        bool wasVisible = buf.panel->isVisible();
        buf.panel->setVisible(buf.panelOpen);
        if (!buf.panelOpen) {
            return;
        }
        if (!wasVisible) {
            buf.panel->stopAllActions();
            buf.panel->setScale(0.94f);
            buf.panel->runAction(CCEaseBackOut::create(CCScaleTo::create(0.18f, 1.f)));
        }
        buf.panelTitle->setString(stageText().c_str());
        buf.panelTitle->limitLabelWidth(PANEL_W - 16.f, 0.42f, 0.28f);
        if (buf.panelPerf) {
            buf.panelPerf->setString(fmt::format("LAST  {:.2f} ms  |  {} runs  |  {} ticks",
                buf.lastPerfMs, buf.lastPerfRuns, buf.lastPerfTicks).c_str());
            buf.panelPerf->limitLabelWidth(PANEL_W - 16.f, 0.36f, 0.26f);
        }
        size_t first = buf.logLines.size() > buf.panelLines.size() ? buf.logLines.size() - buf.panelLines.size() : 0;
        for (size_t i = 0; i < buf.panelLines.size(); ++i) {
            auto* label = buf.panelLines[i];
            size_t at = first + i;
            if (at < buf.logLines.size()) {
                auto const& line = buf.logLines[at];
                label->setString(line.c_str());
                label->setColor(lineColor(line));
                label->limitLabelWidth(PANEL_W - 16.f, 0.34f, 0.24f);
            }
            else {
                label->setString("");
            }
        }
    }

    void sayLine(std::string const& msg) {
        exportLines.push_back(fmt::format("[{:>6}] {}", logClock, msg));
        while (exportLines.size() > EXPORT_LINES) {
            exportLines.pop_front();
        }
        buf.logLines.push_back(msg);
        while (buf.logLines.size() > PANEL_LINES) {
            buf.logLines.pop_front();
        }
        if (buf.console) {
            std::printf("[InputBuffer] %s\n", msg.c_str());
        }

        buf.panelDirty = buf.panelOpen;
    }

    bool isGhost(PlayerObject* p) {
        return p && (p == buf.ghost1 || p == buf.ghost2);
    }

    void resetPending() {
        if (!g_p2.active) {
            g_p2.needsReset = true;
        }
        for (auto const& waiting : buf.queue) {
            ledgerMark(waiting.id, 'r');
        }
        buf.queue.clear();
        buf.shift = 0;
        buf.releaseShift = 0;
        resetPathFollow();
    }

    void readSettings() {
        auto* mod = Mod::get();
        buf.smart = mod->getSettingValue<bool>("smart-prediction");
        buf.budgetMs = mod->getSettingValue<double>("sim-budget-ms");
        buf.autoBudget = mod->getSettingValue<bool>("auto-budget");
        buf.groundHorizon = static_cast<int>(mod->getSettingValue<int64_t>("ground-horizon"));
        buf.waveHorizon = static_cast<int>(mod->getSettingValue<int64_t>("wave-horizon"));
        buf.assumeOrbs = mod->getSettingValue<bool>("orb-assume-hit");
        buf.orbClick = buf.assumeOrbs;
        buf.tryBothOrbs = mod->getSettingValue<bool>("orb-try-both");
        buf.avoidMovers = mod->getSettingValue<bool>("avoid-moving-objects");
        buf.driftCheck = mod->getSettingValue<bool>("drift-check");
        buf.spamGap = static_cast<int>(mod->getSettingValue<int64_t>("wave-spam-gap"));
        buf.humanGap = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("human-min-gap")), 2, 12);
        buf.orbAlign = mod->getSettingValue<bool>("orb-align");
        buf.orbSafety = mod->getSettingValue<bool>("orb-safety");
        buf.orbSafetyTouching = mod->getSettingValue<bool>("orb-safety-touching");
        buf.orbTiming = mod->getSettingValue<bool>("orb-timing");
        buf.orbAlignGround = mod->getSettingValue<bool>("orb-align-ground");
        buf.fullState = mod->getSettingValue<bool>("full-ghost-state");
        buf.learn = mod->getSettingValue<bool>("level-memory");
        buf.robotSmart = mod->getSettingValue<bool>("robot-smart");
        buf.spiderSmart = mod->getSettingValue<bool>("spider-smart");
        buf.ufoSmart = mod->getSettingValue<bool>("ufo-smart");
        buf.ballSmart = mod->getSettingValue<bool>("ball-smart");
        buf.swingSmart = mod->getSettingValue<bool>("swing-smart");
        buf.train = mod->getSettingValue<bool>("training-mode");
        buf.perLevel = mod->getSettingValue<bool>("per-level-settings");
        buf.heatmap = mod->getSettingValue<bool>("death-heatmap");
        buf.saveDing = mod->getSettingValue<bool>("save-ding");
#ifdef GEODE_IS_MOBILE
        buf.saveDing = false;
#endif
        buf.moreTime = mod->getSettingValue<bool>("more-time-death-spots");
        buf.perfLog = mod->getSettingValue<bool>("perf-log");
        buf.shipBuffer = mod->getSettingValue<bool>("ship-buffer");
        buf.lateCrash = static_cast<int>(mod->getSettingValue<int64_t>("cube-late-crash"));
        buf.cubeSpam = mod->getSettingValue<bool>("cube-spam");
        buf.cubeSpamCps = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("cube-spam-cps")), 3, 30);
        buf.cubeSpamMargin = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("cube-spam-margin")), 0, 40);
        buf.cubeSpamMaxDelay = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("cube-spam-max-delay")), 2, 40);
        buf.robustSaves = mod->getSettingValue<bool>("robust-saves");
        buf.bestEffort = mod->getSettingValue<bool>("best-effort-buffer");
        buf.autoCalibrate = mod->getSettingValue<bool>("auto-calibrate");
        buf.ignoreTouching = mod->getSettingValue<bool>("ignore-touching-hazards");
        buf.deathLog = mod->getSettingValue<bool>("death-log");
        buf.explain = mod->getSettingValue<bool>("explain-inputs");

        buf.predictMovers = mod->getSettingValue<bool>("predict-moving-objects");
        buf.learnMovers = mod->getSettingValue<bool>("learn-moving-objects");
        if (studio.moversAuto && levelScan.moving > 0) {
            buf.predictMovers = true;
        }
        buf.shipMaxDelay = static_cast<int>(mod->getSettingValue<int64_t>("ship-max-delay"));
        buf.shipSpamGap = static_cast<int>(mod->getSettingValue<int64_t>("ship-spam-gap"));
        buf.cbfSync = mod->getSettingValue<bool>("cbf-sync");
        buf.autoNormalRuns = mod->getSettingValue<bool>("auto-release-normal-runs");
        buf.spamStreak = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("wave-spam-streak")), 2, 6);
        buf.portalPredict = mod->getSettingValue<bool>("predict-through-portals");
        buf.tps = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("tps")), 240, 1000);
        buf.waveV46 = mod->getSettingValue<bool>("wave-v46");
        buf.waveMargin = mod->getSettingValue<bool>("wave-safety-margin");
        buf.orbWindow = static_cast<int>(mod->getSettingValue<int64_t>("orb-align-ticks"));

        buf.lowLatency = mod->getSettingValue<bool>("low-latency");
        if (buf.lowLatency) {
            buf.budgetMs = std::min(buf.budgetMs, 3.0);
            buf.robustSaves = false;
            buf.waveMargin = false;
        }

        buf.perfMode = mod->getSettingValue<bool>("performance-mode");
        if (buf.perfMode) {
            buf.budgetMs = std::min(buf.budgetMs, 4.0);
            buf.robustSaves = false;
            buf.orbTiming = false;
            buf.driftCheck = false;
        }
        buf.userBudget = buf.budgetMs;
#ifdef GEODE_IS_MOBILE
        buf.light = true;
#else
        buf.light = mod->getSettingValue<bool>("light-clicks");
#endif
        if (buf.light) {
            // light clicks: no extra robustness / drift simulations per click, a smaller click budget (see clickBudget)
            buf.robustSaves = false;
            buf.driftCheck = false;
        }
        // A PC that is not in light mode never has its look-ahead cut: only phones and "Light clicks" calibrate
        if (!buf.light) {
            buf.autoCalibrate = false;
        }
        if (buf.autoCalibrate) {
            loadCalibration();
        }
        else {
            horizonScale = 1.0;
        }
        studioReadSettings();
    }

    void clickBudget() {
        double budget = buf.userBudget;
        if (buf.autoBudget) {
            auto* director = CCDirector::get();
            double interval = director->getAnimationInterval() * 1000.0;
            double frame = director->getDeltaTime() * 1000.0;

            if (interval > 0.0) {
                // Prediction runs on the input thread. A 4 ms minimum can eat
                // multiple frames at high refresh rates (e.g. 480 FPS is 2.08 ms
                // per frame), so scale the search budget with the actual frame.
                budget = std::min(budget, std::max(0.6, interval * 0.6));
            }
            if (interval > 0.0 && frame > interval * 1.5) {
                // After a slow frame, shorten the next search further so the
                // predictor does not compound the hitch.
                budget = std::min(budget, std::max(0.6, interval * 0.4));
            }
        }
        if (buf.light) {
            auto* director = CCDirector::get();
            double interval = director->getAnimationInterval() * 1000.0;
            budget = std::min(budget, std::max(0.6, interval > 0.0 ? interval * 0.55 : 5.0));
        }
        if (tickCount < watchdogUntil) {
            budget = std::min(budget, 3.0);
        }
        buf.budgetMs = budget;
    }

    double ghostRunMs(int ticks) {
        return std::max(0, ticks) * usPerGhostTick() / 1000.0;
    }

    bool ghostRunFits(double elapsedMs, int ticks, double budgetMs) {
        return elapsedMs + ghostRunMs(ticks) <= budgetMs;
    }

    double pathElapsedMs() {
        return buf.pathTimed ? std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - buf.pathStart).count() : 0.0;
    }

    bool pathOverTime() {
        return buf.pathTimed && (buf.pathAborted || pathElapsedMs() > buf.pathBudgetMs);
    }

    std::string forecastText() {
        if (altForecast.n < 6) return "FORECAST -";
        double scale = std::max(0.25f, stepScale());
        double mean = static_cast<double>(altForecast.absSum) / altForecast.n / scale;
        double bias = static_cast<double>(altForecast.sum) / altForecast.n / scale;
        return fmt::format("FORECAST off {:.1f}t (bias {:+.1f}t, {} edges)", mean, bias, altForecast.n);
    }

    void applyStage() {
        auto const& s = STAGES[buf.stage];
        buf.enabled = s.enabled && !buf.suspended;
        studioReadSettings();

        studio.perMode = s.enabled && (s.custom || studio.stageBypass);
        if (studio.perMode) {

            buf.ticksAll = studio.modeTicks[SM_CUBE];
            buf.ticksWave = studio.modeTicks[SM_WAVE];
        }
        else {
            buf.ticksAll = s.ticksAll;
            buf.ticksWave = s.ticksWave;
        }
    }

    void refreshWatermark() {
        if (!buf.watermark) {
            return;
        }

        auto* layer = GameManager::get()->m_playLayer;

        bool hidden = Mod::get()->getSettingValue<bool>("hide-watermark") && buf.tps == 240;
        // the buffer being OFF is always shown (even with the watermark hidden), so a stage key press can never go unnoticed
        buf.watermark->setVisible((!buf.enabled || !hidden) && !(layer && layer->m_isPracticeMode));

        auto tpsText = buf.tps != 240 ? fmt::format("  |  {} TPS", buf.tps) : std::string();
        buf.watermark->setString(fmt::format("Sora  |  {}{}", stageText(), tpsText).c_str());
    }

    void refreshAutoTag() {
        if (!buf.autoTag) {
            return;
        }
        auto* layer = GameManager::get()->m_playLayer;
        bool on = buf.enabled && buf.autoNormalRuns && (pathFollowActive() || studio.shipGuard) && layer &&
            !layer->m_isPracticeMode;
        buf.autoTag->setString("AUTO INPUTS ON");

        buf.autoTag->setOpacity(static_cast<GLubyte>(std::clamp(studio.autoTagOpacity, 25, 100) * 255 / 100));
        buf.autoTag->setVisible(on && !studio.autoTagHidden);
    }

    void updateProgressStageBand(PlayLayer* layer) {
        if (!studio.progressStageBands || !layer || layer->m_isPlatformer || layer->m_levelLength <= 0.f || bandsPausedByHand) {
            return;
        }
        int percent = std::clamp(static_cast<int>(layer->getCurrentPercent()), 0, 100);
        int desired = studio.progressBaseStage;
        int activeBand = -1;

        for (int i = 0; i < PROGRESS_BANDS; ++i) {
            if (studio.bandStart[i] < studio.bandEnd[i] && percent >= studio.bandStart[i] && percent < studio.bandEnd[i]) {
                desired = studio.bandStage[i];
                activeBand = i;
            }
        }

        static int lastBand = -2;
        if (activeBand == lastBand) {
            return;
        }
        lastBand = activeBand;
        desired = std::clamp(desired, 0, STAGE_COUNT - 1);
        if (desired == buf.stage) {
            return;
        }
        buf.stage = desired;
        resetPending();
        if (!buf.autoReleased && buf.appliedInput != buf.realInput) {
            sendButton(layer, buf.realInput);
        }
        applyStage();
        refreshAutoTag();
        refreshWatermark();
        refreshPanel();
        say("progress profile: {}% -> {}", percent, stageText());
    }

    std::string consoleText() {
        auto* mod = Mod::get();
        auto* layer = GameManager::get()->m_playLayer;
        std::string text;
        text += fmt::format("Sora {} console export\n", mod->getVersion().toVString());
        if (layer && layer->m_level) {
            text += fmt::format("Level: {} (id {}){}\n", std::string(layer->m_level->m_levelName), layer->m_level->m_levelID.value(),
                layer->m_isPracticeMode ? ", practice" : "");
        }
        float dt = buf.tickLength > 0.001f ? buf.tickLength : TICK;
        text += fmt::format("{} | physics ~{:.0f} steps/s\n", stageText(), 60.f / dt);
        text += fmt::format("budget {:g} ms | smart {} | full state {} | robust {} | late crash {}\n", buf.budgetMs,
            buf.smart, buf.fullState, buf.robustSaves, buf.lateCrash);
        text += fmt::format("orbs: align {} (ground {}, {}t) timing {} assume {} both {} | memory {} ({} spots)\n", buf.orbAlign,
            buf.orbAlignGround, buf.orbWindow, buf.orbTiming, buf.assumeOrbs, buf.tryBothOrbs, buf.learn, memorySpots());
        text += fmt::format("wave: v4.6 {} margin {} horizon {} spam gap {} | robot smart {} | spider smart {} | ship {} (max {}t)\n",
            buf.waveV46, buf.waveMargin, buf.waveHorizon, buf.spamGap, buf.robotSmart, buf.spiderSmart, buf.shipBuffer, buf.shipMaxDelay);
        text += fmt::format("assists in normal runs {} | path follow {} | ship guard {}\n", buf.autoNormalRuns, studio.pathFollow, studio.shipGuard);
        text += fmt::format("moving objects: avoid {} | predict {}\n", buf.avoidMovers, buf.predictMovers);
        text += fmt::format("debug: drift check {} | path view {} | perf log {} | death log {} | ignore touching {}\n", buf.driftCheck,
            buf.showPath, buf.perfLog, buf.deathLog, buf.ignoreTouching);
        text += fmt::format("studio: per-mode {} | cube {}t ship {}t ball {}t ufo {}t wave {}t robot {}t spider {}t swing {}t | alt {} (max {}t, burst {}t, horizon {}t, modes W/S/B/U/G {},{},{},{},{}, samples {}, tolerance {}t, margin {}t)\n",
            studio.perMode, studio.modeTicks[SM_CUBE], studio.modeTicks[SM_SHIP], studio.modeTicks[SM_BALL], studio.modeTicks[SM_UFO],
            studio.modeTicks[SM_WAVE], studio.modeTicks[SM_ROBOT], studio.modeTicks[SM_SPIDER], studio.modeTicks[SM_SWING], studio.altOn,
            studio.altMaxTicks, studio.altBurstGap, studio.altWaveHorizon, studio.altMode[SM_WAVE], studio.altMode[SM_SHIP], studio.altMode[SM_BALL], studio.altMode[SM_UFO],
            studio.altMode[SM_SWING], studio.altSamples, studio.altTolerance, studio.altMargin);
        text += fmt::format("path: enabled {} | idle trace {} | after-input trace {} | lookahead {}t | refresh {}ms\n",
            buf.showPath, studio.pathShowIdle, studio.pathShowClick, studio.pathHorizon, studio.pathRefreshMs);
        text += fmt::format("explain inputs {} | low latency {} | cbf sync {}{}\n", buf.explain, buf.lowLatency, buf.cbfSync,
            Loader::get()->isModLoaded("syzzi.click_between_frames") ? " (CBF loaded)" : "");

        if (Loader::get()->isModLoaded("square3ang.cbfextrapolate")) {
            text += "CBF Extrapolate loaded (visual only)\n";
        }
        text += accuracyText() + "\n";
        text += clickSummaryLine() + "\n";
        text += "----\n";
        for (auto const& line : exportLines) {
            text += line;
            text += '\n';
        }
        text += ledgerText();

        return text;
    }

    void exportConsole() {
        auto* mod = Mod::get();
        std::string text = consoleText();
        bool copied = geode::utils::clipboard::write(text);
        std::error_code ec;
        std::filesystem::create_directories(synca::compat::saveDir(), ec);
        std::ofstream(synca::compat::saveDir() / "console-export.txt", std::ios::trunc) << text;
        say("console {} ({} lines) + saved to console-export.txt", copied ? "copied to clipboard" : "NOT copied", exportLines.size());
    }

    void autoSaveConsole(float percent) {
        if (!buf.explain || exportLines.empty()) {
            return;
        }
        auto* mod = Mod::get();
        std::string text = fmt::format("AUTO SAVE: died at {:.1f}% | your finger {} | the game holds {} | queue {} | path follow {} | spam {} | auto-released {}\n",
            percent, buf.realInput ? "DOWN" : "up", buf.appliedInput ? "DOWN" : "up", buf.queue.size(), pathFollowActive() ? "on" : "off",
            spamNow() ? "yes" : "no", buf.autoReleased ? "yes" : "no") + consoleText();
        std::error_code ec;
        std::filesystem::create_directories(synca::compat::saveDir(), ec);
        std::ofstream(synca::compat::saveDir() / "console-last-death.txt", std::ios::trunc) << text;
    }

    std::string stageShortText() {
        if (!buf.enabled) return "OFF";
        if (STAGES[buf.stage].custom) return "PER MODE";
        return fmt::format("{:g}F", STAGES[buf.stage].ticksAll * TICK);
    }

    std::string stageText() {
        if (!buf.enabled) {
            return "Buffer: OFF";
        }
        if (studio.perMode && !STAGES[buf.stage].custom) {
            return fmt::format("Buffer {:g}f stage, using your gamemode delays: cube {:g}f / wave {:g}f{}", STAGES[buf.stage].ticksAll * TICK,
                studio.modeTicks[SM_CUBE] * TICK, studio.modeTicks[SM_WAVE] * TICK, studio.altOn ? " / ALT" : "");
        }
        if (STAGES[buf.stage].custom) {
            return fmt::format("Buffer (per mode): cube {:g}f / wave {:g}f{}{}", studio.modeTicks[SM_CUBE] * TICK,
                studio.modeTicks[SM_WAVE] * TICK, studio.altOn ? " / ALT" : "", buf.train ? " [training]" : "");
        }
        return fmt::format("Buffer{}: {:g}f / wave {:g}f{}", STAGES[buf.stage].custom ? " (custom)" : "", buf.ticksAll * TICK,
            buf.ticksWave * TICK, buf.train ? " [training]" : "");
    }

    void dropGhosts() {
        levelScan = {};
        for (auto** g : { &buf.ghost1, &buf.ghost2 }) {
            if (*g) {
                (*g)->removeFromParentAndCleanup(true);
                (*g)->release();
                *g = nullptr;
            }
        }
        if (buf.ghostLayer) {
            buf.ghostLayer->removeAllChildrenWithCleanup(true);
            buf.ghostLayer->release();
            buf.ghostLayer = nullptr;
        }

        buf.panel = nullptr;
        buf.panelTitle = nullptr;
        buf.panelPerf = nullptr;
        buf.panelLegend.clear();
        buf.panelLines.clear();
        buf.pathNode = nullptr;
        buf.keepNode = nullptr;
        buf.trailNode = nullptr;
        buf.pathClip = nullptr;
        buf.pathClipStencil = nullptr;
        buf.autoTag = nullptr;
        buf.nextModeLabel = nullptr;
        buf.funHud = nullptr;
        buf.funFlash = nullptr;
        buf.watermark = nullptr;
        buf.orbDot = nullptr;
        buf.orbConf = 0;
        buf.orbConfShown = -1;
        buf.simulating = false;
        buf.injecting = false;
        buf.rapid = 0;
        resetAlternateRhythm();
        buf.autoReleased = false;
        buf.recordPath = nullptr;
        watched.clear();
        moverTapes.clear();
        recordingMovers.clear();
        // v1.77.3: the hazards seen moving, the movers and the trigger plans point into the level's objects: a level left (or a new one)
        // made them dangling (state::capture read movingNow on the next level: the crash after leaving a level)
        movingNow.clear();
        movers.clear();
        tp::reset();
        state::reset();
        drift.active = false;
        resetPending();

        buf.realInput = false;
        buf.appliedInput = false;
        buf.owner = nullptr;
        buf.injectFlip = false;
        buf.verifyAt = -1;
        buf.verifyTries = 0;
    }

    PlayerObject* makeGhost(PlayLayer* layer) {
        if (!buf.ghostLayer) {
            buf.ghostLayer = CCLayer::create();
            if (!buf.ghostLayer) {
                return nullptr;
            }
            buf.ghostLayer->retain();
        }
        auto* ghost = PlayerObject::create(1, 1, layer, buf.ghostLayer, true);
        if (!ghost) {
            return nullptr;
        }
        ghost->retain();
        ghost->setPosition(CCPoint(0.f, 105.f));
        ghost->setVisible(false);
        buf.ghostLayer->addChild(ghost);
        return ghost;
    }

    void sweepGhostLayer() {
        if (!buf.ghostLayer) {
            return;
        }
        auto* children = buf.ghostLayer->getChildren();
        while (children && children->count() > buf.ghostLayerBase) {
            auto* node = static_cast<CCNode*>(children->lastObject());
            buf.ghostLayer->removeChild(node, true);
        }
    }

    bool gameHolds(PlayerObject* player) {
        if (!player) {
            return false;
        }
        auto it = player->m_holdingButtons.find(static_cast<int>(PlayerButton::Jump));
        return it != player->m_holdingButtons.end() && it->second;
    }

    void swapInputSlot(InputSlot& s) {
        std::swap(buf.realInput, s.realInput);
        std::swap(buf.appliedInput, s.appliedInput);
        std::swap(buf.isPlayer1, s.isPlayer1);
        std::swap(buf.queue, s.queue);
        std::swap(buf.shift, s.shift);
        std::swap(buf.releaseShift, s.releaseShift);
        std::swap(buf.sinceInput, s.sinceInput);
        std::swap(buf.rapid, s.rapid);
        std::swap(buf.altRapid, s.altRapid);
        std::swap(buf.altDownSamples, s.altDownSamples);
        std::swap(buf.altUpSamples, s.altUpSamples);
        std::swap(buf.altDownSampleCount, s.altDownSampleCount);
        std::swap(buf.altUpSampleCount, s.altUpSampleCount);
        std::swap(buf.altDownSampleNext, s.altDownSampleNext);
        std::swap(buf.altUpSampleNext, s.altUpSampleNext);
        std::swap(buf.altDownEvery, s.altDownEvery);
        std::swap(buf.altUpEvery, s.altUpEvery);
        std::swap(buf.altWaveDelay, s.altWaveDelay);
        std::swap(buf.autoReleased, s.autoReleased);
        std::swap(buf.autoDash, s.autoDash);
    }

    bool p2OwnBuffer(PlayLayer* layer) {
        return studio.p2Buffer && layer && layer->m_player2 && layer->m_level && layer->m_level->m_twoPlayerMode &&
            layer->m_gameState.m_isDualMode;
    }

    void syncHeld(PlayLayer* layer) {
        resetPending();
        buf.realInput = buf.appliedInput = gameHolds(layer->m_player1);
    }

    static void injectRaw(PlayLayer* layer, bool down, bool asPlayer1) {
        // v1.76.3 (M3): through the one exit (it refuses an edge a playing macro owns, or one already sent this tick)
        if (!sched::allowed(down, asPlayer1, sched::Source::Buffer)) return;
        buf.appliedInput = down;
        sched::execute(layer, down, asPlayer1, sched::Source::Buffer);
    }

    void sendButton(PlayLayer* layer, bool down) {
        injectRaw(layer, down, buf.isPlayer1 != buf.injectFlip);
        buf.verifyAt = tickCount + st(3);
        buf.verifyDown = down;
        buf.verifyTries = 0;
    }

    void verifyDelivery(PlayLayer* layer, PlayerObject* p1) {
        static int mutedUntil = -1000000;
        if (buf.verifyAt < 0 || tickCount < buf.verifyAt) {
            return;
        }
        buf.verifyAt = -1;
        if (tickCount < mutedUntil || g_p2.active || !p1 || p1->m_isDead || layer->m_isPaused || layer->m_gameState.m_isDualMode) {
            return;
        }
        if (buf.appliedInput != buf.verifyDown || !buf.queue.empty() || pathFollowActive()) {
            return;
        }
        if (gameHolds(p1) == buf.verifyDown) {
            buf.verifyTries = 0;
            return;
        }
        if (buf.verifyTries == 0) {
            buf.injectFlip = !buf.injectFlip;
            buf.verifyTries = 1;
            say("delivery check: the game did not take the {} I sent, trying the other player side", buf.verifyDown ? "press" : "release");
            injectRaw(layer, buf.verifyDown, buf.isPlayer1 != buf.injectFlip);
            buf.verifyAt = tickCount + st(3);
            return;
        }
        buf.injectFlip = !buf.injectFlip;
        buf.verifyTries = 0;
        mutedUntil = tickCount + st(480);
        buf.appliedInput = gameHolds(p1);
        say("delivery check: the game took the {} on neither player side, the buffer now follows what the game holds", buf.verifyDown ? "press" : "release");
    }

    void pressGhost(PlayerObject* ghost, bool down) {
        (ghost == buf.ghost1 ? buf.held1 : buf.held2) = down;
        if (down) {
            ghost->pushButton(PlayerButton::Jump);
        }
        else {
            ghost->releaseButton(PlayerButton::Jump);
        }
    }

    void copyState(PlayerObject* ghost, PlayerObject* real) {
        ghost->setVisible(false);
        ghost->resetTouchedRings(true);
        ghost->copyAttributes(real);
        ghost->setScale(real->getScale());
        ghost->setContentSize(real->getContentSize());
        ghost->m_width = real->m_width;
        ghost->m_height = real->m_height;
        ghost->m_gravityMod = real->m_gravityMod;
        ghost->m_isOnGround = real->m_isOnGround;
        ghost->m_isUpsideDown = real->m_isUpsideDown;
        ghost->m_vehicleSize = real->m_vehicleSize;
        ghost->m_playerSpeed = real->m_playerSpeed;
        ghost->m_isDashing = real->m_isDashing;
        ghost->m_lastActivatedPortal = real->m_lastActivatedPortal;
        if (buf.ghostShiftX != 0.f) {

            CCPoint pos = real->getPosition();
            pos.x += buf.ghostShiftX;
            ghost->setPosition(pos);
            ghost->m_position = pos;
        }

        ghost->m_holdingButtons = real->m_holdingButtons;
        ghost->m_jumpBuffered = real->m_jumpBuffered;
        ghost->m_wasJumpBuffered = real->m_wasJumpBuffered;
        ghost->m_stateJumpBuffered = real->m_stateJumpBuffered;
        ghost->m_stateRingJump = real->m_stateRingJump;
        ghost->m_stateRingJump2 = real->m_stateRingJump2;
        ghost->m_wasRobotJump = real->m_wasRobotJump;
        ghost->m_touchedRing = real->m_touchedRing;
        ghost->m_touchedPad = real->m_touchedPad;
        ghost->m_touchedGravityPortal = real->m_touchedGravityPortal;
        if (!buf.fullState) {
            return;
        }

        ghost->m_isShip = real->m_isShip;
        ghost->m_isBird = real->m_isBird;
        ghost->m_isBall = real->m_isBall;
        ghost->m_isDart = real->m_isDart;
        ghost->m_isRobot = real->m_isRobot;
        ghost->m_isSpider = real->m_isSpider;
        ghost->m_isSwing = real->m_isSwing;
        ghost->m_isGoingLeft = real->m_isGoingLeft;
        ghost->m_isSideways = real->m_isSideways;
        ghost->m_reverseSync = real->m_reverseSync;
        ghost->m_reverseRelated = real->m_reverseRelated;
        ghost->m_maybeReverseSpeed = real->m_maybeReverseSpeed;
        ghost->m_maybeReverseAcceleration = real->m_maybeReverseAcceleration;
        ghost->m_speedMultiplier = real->m_speedMultiplier;
        ghost->m_gravity = real->m_gravity;
        ghost->m_yStart = real->m_yStart;
        ghost->m_fixGravityBug = real->m_fixGravityBug;
        ghost->m_fixRobotJump = real->m_fixRobotJump;
        ghost->m_enable22Changes = real->m_enable22Changes;
        ghost->m_enableImpulseFix = real->m_enableImpulseFix;
        ghost->m_totalTime = real->m_totalTime;

        ghost->m_lastPosition = real->m_lastPosition;

        ghost->m_yVelocity = real->m_yVelocity;
        ghost->m_fallSpeed = real->m_fallSpeed;
        ghost->m_yVelocityBeforeSlope = real->m_yVelocityBeforeSlope;
        ghost->m_yVelocityRelated = real->m_yVelocityRelated;
        ghost->m_yVelocityRelated3 = real->m_yVelocityRelated3;
        ghost->m_groundYVelocity = real->m_groundYVelocity;
        ghost->m_accelerationOrSpeed = real->m_accelerationOrSpeed;
        ghost->m_isAccelerating = real->m_isAccelerating;
        ghost->m_maybeIsFalling = real->m_maybeIsFalling;
        // DUAL (v1.45.0): the hidden Player 2 ghost was a plain player; the game treats its second player differently in places
        // (it is a copy of the real one now, flag included)
        ghost->m_isSecondPlayer = real->m_isSecondPlayer;
        ghost->m_isOnGround2 = real->m_isOnGround2;
        ghost->m_isOnGround3 = real->m_isOnGround3;
        ghost->m_isOnGround4 = real->m_isOnGround4;
        ghost->m_stateOnGround = real->m_stateOnGround;
        ghost->m_lastLandTime = real->m_lastLandTime;
        ghost->m_lastJumpTime = real->m_lastJumpTime;
        ghost->m_lastFlipTime = real->m_lastFlipTime;
        ghost->m_lastSpiderFlipTime = real->m_lastSpiderFlipTime;
        ghost->m_lastGroundedPos = real->m_lastGroundedPos;
        ghost->m_blackOrbRelated = real->m_blackOrbRelated;
        ghost->m_padRingRelated = real->m_padRingRelated;
        ghost->m_ringJumpRelated = real->m_ringJumpRelated;

        ghost->m_isOnSlope = real->m_isOnSlope;
        ghost->m_wasOnSlope = real->m_wasOnSlope;
        ghost->m_slopeVelocity = real->m_slopeVelocity;
        ghost->m_maybeUpsideDownSlope = real->m_maybeUpsideDownSlope;
        ghost->m_currentSlope = real->m_currentSlope;
        ghost->m_currentSlope2 = real->m_currentSlope2;
        ghost->m_currentPotentialSlope = real->m_currentPotentialSlope;
        ghost->m_isCollidingWithSlope = real->m_isCollidingWithSlope;
        ghost->m_collidingWithSlopeId = real->m_collidingWithSlopeId;
        ghost->m_slopeFlipGravityRelated = real->m_slopeFlipGravityRelated;
        ghost->m_slopeAngle = real->m_slopeAngle;
        ghost->m_slopeAngleRadians = real->m_slopeAngleRadians;
        ghost->m_slopeRotation = real->m_slopeRotation;
        ghost->m_currentSlopeYVelocity = real->m_currentSlopeYVelocity;
        ghost->m_isCurrentSlopeTop = real->m_isCurrentSlopeTop;
        ghost->m_slopeStartTime = real->m_slopeStartTime;
        ghost->m_slopeEndTime = real->m_slopeEndTime;
        ghost->m_slopeSlidingMaybeRotated = real->m_slopeSlidingMaybeRotated;
        ghost->m_stateDartSlide = real->m_stateDartSlide;

        ghost->m_lastGroundObject = real->m_lastGroundObject;
        ghost->m_preLastGroundObject = real->m_preLastGroundObject;
        ghost->m_maybeLastGroundObject = real->m_maybeLastGroundObject;
        ghost->m_collidedObject = real->m_collidedObject;
        ghost->m_objectSnappedTo = real->m_objectSnappedTo;
        ghost->m_snapDistance = real->m_snapDistance;
        ghost->m_lastCollisionBottom = real->m_lastCollisionBottom;
        ghost->m_lastCollisionTop = real->m_lastCollisionTop;
        ghost->m_lastCollisionLeft = real->m_lastCollisionLeft;
        ghost->m_lastCollisionRight = real->m_lastCollisionRight;
        ghost->m_collidedTopMinY = real->m_collidedTopMinY;
        ghost->m_collidedBottomMaxY = real->m_collidedBottomMaxY;
        ghost->m_collidedLeftMaxX = real->m_collidedLeftMaxX;
        ghost->m_collidedRightMinX = real->m_collidedRightMinX;

        ghost->m_dashX = real->m_dashX;
        ghost->m_dashY = real->m_dashY;
        ghost->m_dashAngle = real->m_dashAngle;
        ghost->m_dashStartTime = real->m_dashStartTime;
        ghost->m_dashRing = real->m_dashRing;
        ghost->m_dashFireFrame = real->m_dashFireFrame;

        ghost->m_stateForce = real->m_stateForce;
        ghost->m_stateForceVector = real->m_stateForceVector;
        ghost->m_affectedByForces = real->m_affectedByForces;
        ghost->m_stateBoostX = real->m_stateBoostX;
        ghost->m_stateBoostY = real->m_stateBoostY;
#ifndef SYNCA_GD2091   // gone from PlayerObject in 2.2091
        ghost->m_stateNoStickX = real->m_stateNoStickX;
        ghost->m_stateNoStickY = real->m_stateNoStickY;
#endif
        ghost->m_stateHitHead = real->m_stateHitHead;
        ghost->m_stateFlipGravity = real->m_stateFlipGravity;
        ghost->m_stateNoAutoJump = real->m_stateNoAutoJump;
        ghost->m_stateScale = real->m_stateScale;
        ghost->m_maybeStateForce2 = real->m_maybeStateForce2;
    }

    InputKind kindOf(PlayerObject* p) {
        if (!p || p->m_isShip) {
            return InputKind::Other;
        }
        if (p->m_isDart) {
            return InputKind::Wave;
        }
        return p->m_isRobot ? InputKind::Robot : InputKind::Tap;
    }

    void recordRealInput(bool down, PlayerObject* p1) {
        if (down) {
            pressTick = tickCount;
            pressKind = kindOf(p1);
            return;
        }
        if (pressTick < 0) {
            return;
        }
        int held = tickCount - pressTick;
        pressTick = -1;
        clickRelease(held);
        if (buf.autoReleased) {
            return;
        }
        switch (pressKind) {
            case InputKind::Tap: tapHold.add(held); break;
            case InputKind::Robot: robotHold.add(held); break;
            default: break;
        }
    }

    void forgetPress() {
        pressTick = -1;
    }

    int holdEstimate() {
        return tapHold.pick(st(12), 50);
    }

    void watchObject(GameObject* object) {
        auto [it, added] = watched.try_emplace(object, Watched { object->m_positionX, object->m_positionY, -MOVER_TICKS });
        if (added) {
            it->second.rot = object->getRotation();
        }
        if (!added && tickCount - it->second.movedTick < st(MOVER_TICKS)) {
            buf.sawMover = true;
        }
    }

    namespace {
        // two recordings of a hazard agree when it began at the same x of yours, from the same place, and moved the same way
        bool phasesAgree(MoverPhase const& a, MoverPhase const& b) {
            if (std::abs(a.startX - b.startX) > 3.0 || std::abs(a.baseX - b.baseX) > 0.6 || std::abs(a.baseY - b.baseY) > 0.6) {
                return false;
            }
            size_t n = std::min(a.disp.size(), b.disp.size());
            if (n < 6) {
                return false;
            }
            for (size_t i = 0; i < n; ++i) {
                if (std::abs(a.disp[i].first - b.disp[i].first) > 1.5f || std::abs(a.disp[i].second - b.disp[i].second) > 1.5f) {
                    return false;
                }
            }
            return true;
        }

        void closePhase(MoverTape& t) {
            t.recording = false;
            t.quiet = 0;
            t.doneThisAttempt = true;
            if (t.cur.disp.size() < 6) {
                t.cur = {};
                return;
            }
            if (!t.ref.disp.empty() && phasesAgree(t.ref, t.cur)) {
                int confirmations = t.ref.confirmations + 1;
                if (t.cur.disp.size() > t.ref.disp.size()) {
                    t.ref = t.cur;   // a try that went further (the earlier one ended in a death) gives the longer recording
                }
                t.ref.confirmations = confirmations;
            }
            else {
                t.ref = t.cur;
                t.ref.confirmations = 1;
            }
            t.cur = {};
        }
    }

    // a new attempt: a recording that was cut by the death is kept as far as it went, and every hazard stands at its start again
    void moverTapesAttempt() {
        for (auto* object : recordingMovers) {
            auto it = moverTapes.find(object);
            if (it != moverTapes.end() && it->second.recording) closePhase(it->second);
        }
        recordingMovers.clear();
        for (auto& entry : moverTapes) {
            entry.second.doneThisAttempt = false;
        }
    }

    // after the game has put every hazard back where it began: that jump is no movement to learn from or to predict
    void moverTapesResync() {
        for (auto& entry : watched) {
            entry.second.x = entry.first->m_positionX;
            entry.second.y = entry.first->m_positionY;
            entry.second.rot = entry.first->getRotation();
            entry.second.vx = entry.second.vy = entry.second.pvx = entry.second.pvy = entry.second.vrot = 0.0;
            entry.second.movedTick = -MOVER_TICKS;
        }
    }

    void updateWatched() {
        // v1.76.0: once per physics tick (the state capture measures first; a second call the same tick saw no movement and emptied
        // movingNow, so the movers' speeds read as zero for the rest of that tick)
        static int measuredTick = -1000000;
        if (measuredTick == tickCount) return;
        measuredTick = tickCount;
        if (watched.size() > WATCH_LIMIT) {
            watched.clear();
        }
        movingNow.clear();

        double px = 0.0;
        bool prune = false;
        if (auto* layer = GameManager::get()->m_playLayer; layer && layer->m_player1) {
            px = layer->m_player1->getPosition().x;
            prune = true;
        }
        bool learn = buf.learnMovers && prune && tickCount - buf.attemptTick > st(8);
        for (auto it = watched.begin(); it != watched.end();) {
            auto* object = it->first;
            auto& w = it->second;
            if (prune && std::abs(object->m_positionX - px) > 500.0) {
                it = watched.erase(it);
                continue;
            }
            double rot = object->getRotation();
            if (object->m_positionX != w.x || object->m_positionY != w.y || rot != w.rot) {

                double oldX = w.x;
                double oldY = w.y;
                bool consecutive = tickCount - w.movedTick == 1;
                w.pvx = consecutive ? w.vx : 0.0;
                w.pvy = consecutive ? w.vy : 0.0;
                w.vx = object->m_positionX - w.x;
                w.vy = object->m_positionY - w.y;
                double dr = rot - w.rot;
                w.vrot = std::remainder(dr, 360.0);
                w.x = object->m_positionX;
                w.y = object->m_positionY;
                w.rot = rot;
                w.movedTick = tickCount;
                movingNow.push_back(object);

                if (learn && (w.vx != 0.0 || w.vy != 0.0)) {
                    auto found = moverTapes.find(object);
                    bool jump = std::hypot(w.vx, w.vy) > 60.0;   // a hazard that jumps at once cannot be learned from
                    if (jump) {
                        if (found != moverTapes.end() && found->second.recording) {
                            found->second.recording = false;
                            found->second.cur = {};
                            found->second.doneThisAttempt = true;
                        }
                    }
                    else {
                        auto& tape = found != moverTapes.end() ? found->second : moverTapes[object];
                        if (!tape.doneThisAttempt) {
                            if (!tape.recording) {
                                tape.recording = true;
                                tape.quiet = 0;
                                tape.cur = {};
                                tape.cur.startX = px;
                                tape.cur.baseX = oldX;
                                tape.cur.baseY = oldY;
                                recordingMovers.push_back(object);
                            }
                            tape.quiet = 0;
                            if (tape.cur.disp.size() < 480) {
                                tape.cur.disp.push_back({ static_cast<float>(w.x - tape.cur.baseX), static_cast<float>(w.y - tape.cur.baseY) });
                            }
                            else {
                                closePhase(tape);
                            }
                        }
                    }
                }
            }
            else if (tickCount - w.movedTick > 1) {
                w.vx = w.vy = w.pvx = w.pvy = w.vrot = 0.0;
            }
            ++it;
        }
        // a hazard that has stood still for a few ticks has finished its movement: close its recording
        for (size_t i = 0; i < recordingMovers.size();) {
            auto* object = recordingMovers[i];
            auto tape = moverTapes.find(object);
            auto seen = watched.find(object);
            bool keep = false;
            if (tape != moverTapes.end() && tape->second.recording) {
                if (seen == watched.end()) {
                    closePhase(tape->second);
                }
                else if (seen->second.movedTick != tickCount && ++tape->second.quiet >= 6) {
                    closePhase(tape->second);
                }
                else {
                    keep = true;
                }
            }
            if (keep) {
                ++i;
            }
            else {
                recordingMovers.erase(recordingMovers.begin() + static_cast<long>(i));
            }
        }
    }

    void collectMovers() {
        movers.clear();
        if (!buf.predictMovers) {
            return;
        }

        double px = 0.0;
        double py = 0.0;
        if (auto* layer = GameManager::get()->m_playLayer; layer && layer->m_player1) {
            px = layer->m_player1->getPosition().x;
            py = layer->m_player1->getPosition().y;
        }
        // v1.64.0: the hazards the level's triggers will move (when, how far, how long, which easing): known before they move. They come first;
        // the speed of a hazard is only guessed when no trigger of the level explains it.
        std::unordered_set<GameObject*> planned;
        if (tp::ready()) {
            static int calibratedTick = -1;
            bool calibrateNow = calibratedTick != tickCount;
            calibratedTick = tickCount;
            auto const& plans = tp::plansNear(px, py, buf.tickDx, static_cast<double>(st(240)), static_cast<long long>(tickCount));
            for (size_t i = 0; i < plans.size(); ++i) {
                auto const& plan = plans[i];
                Mover m { plan.object, plan.x0, plan.y0, 0.0, 0.0 };
                m.plan = static_cast<int>(i);
                m.rot0 = plan.rot0;
                movers.push_back(m);
                planned.insert(plan.object);
                // the unit check: a planned hazard seen moving now, its real step against the planned one
                if (auto w = watched.find(plan.object); calibrateNow && w != watched.end() && tickCount - w->second.movedTick <= 1) {
                    double x1, y1, r1;
                    bool off;
                    tp::evaluate(plan, 1, x1, y1, r1, off);
                    tp::calibrate(std::hypot(w->second.vx, w->second.vy), std::hypot(x1 - plan.x0, y1 - plan.y0) / std::max(1e-6, tp::unitScale()));
                }
            }
        }
        for (auto* object : movingNow) {
            auto it = watched.find(object);   // looked up first: only a watched object is read
            if (it == watched.end() || planned.count(object)) {
                continue;
            }
            if (std::abs(object->m_positionX - px) > 360.0 || std::abs(object->m_positionY - py) > 240.0) {
                continue;
            }
            auto const& w = it->second;
            if ((w.vx != 0.0 || w.vy != 0.0 || w.vrot != 0.0) && tickCount - w.movedTick <= 1) {
                Mover m { object, object->m_positionX, object->m_positionY, w.vx, w.vy };
                double speed = std::hypot(w.vx, w.vy);
                double prev = std::hypot(w.pvx, w.pvy);
                if (speed > 1e-6 && prev > 1e-6) {
                    double turn = std::remainder(std::atan2(w.vy, w.vx) - std::atan2(w.pvy, w.pvx), 6.283185307179586);
                    double ratio = speed / prev;

                    if (std::abs(turn) > 1e-4 && std::abs(turn) < 0.5 && ratio > 0.8 && ratio < 1.25) {
                        m.turn = turn;
                    }

                    else if (std::abs(turn) <= 1e-4 && std::abs(ratio - 1.0) > 1e-3 && ratio > 0.5 && ratio < 2.0) {
                        m.ax = w.vx - w.pvx;
                        m.ay = w.vy - w.pvy;
                        double along = (m.ax * w.vx + m.ay * w.vy) / speed;
                        double steps = along < 0.0 ? speed / -along : 2.0 * speed / along;
                        m.accelSteps = static_cast<int>(std::min(steps, 1000.0));
                    }
                }
                m.rotX = object->getRotationX();
                m.rotY = object->getRotationY();
                m.vrot = w.vrot;
                movers.push_back(m);
                planned.insert(object);   // the learned "starts later" entry must not add it a second time
            }
        }
        // Hazards that have NOT started to move yet but did, from this x of yours, on at least two earlier tries (see MoverTape): the ghost
        // lets them start when it reaches that x. Only a hazard that still stands where it began counts.
        if (buf.learnMovers) {
            for (auto& entry : moverTapes) {
                auto const& phase = entry.second.ref;
                if (phase.confirmations < 2 || phase.disp.empty() || entry.second.recording) continue;
                auto* object = entry.first;
                if (std::abs(object->m_positionX - phase.baseX) > 1.5 || std::abs(object->m_positionY - phase.baseY) > 1.5) continue;
                if (planned.count(object)) continue;
                double ahead = phase.startX - px;
                if (ahead < -2.0 || ahead > 480.0) continue;
                if (std::abs(object->m_positionX - px) > 560.0 || std::abs(object->m_positionY - py) > 260.0) continue;
                Mover m { object, object->m_positionX, object->m_positionY, 0.0, 0.0 };
                m.phase = &phase;
                m.phaseDelay = static_cast<int>(std::lround(std::max(0.0, ahead) / std::max(0.2, static_cast<double>(std::abs(buf.tickDx)))));
                movers.push_back(m);
            }
        }
        constexpr size_t MAX_MOVERS = 40;
        if (movers.size() > MAX_MOVERS) {
            std::nth_element(movers.begin(), movers.begin() + MAX_MOVERS, movers.end(), [px, py](Mover const& a, Mover const& b) {
                return std::hypot(a.x - px, a.y - py) < std::hypot(b.x - px, b.y - py);
            });
            movers.resize(MAX_MOVERS);
        }
    }

    // a hazard moved by its triggers: where they will have put it after `steps` ticks (steps 0 = back where it really is)
    static void placePlanned(Mover const& m, int steps) {
        auto const& plans = tp::lastPlans();
        if (m.plan < 0 || m.plan >= static_cast<int>(plans.size()) || plans[static_cast<size_t>(m.plan)].object != m.object) return;
        double x, y, rot, sx, sy;
        bool off;
        auto const& plan = plans[static_cast<size_t>(m.plan)];
        tp::evaluateFull(plan, steps, x, y, rot, sx, sy, off);
        if (off && steps > 0) y += 100000.0;   // switched off by a toggle trigger: out of the way
        if (plan.scales) {
            // v1.76.2 (M2): a scale trigger grows / shrinks it (steps 0 puts its own scale back)
            m.object->setScaleX(static_cast<float>(sx));
            m.object->setScaleY(static_cast<float>(sy));
        }
        m.object->setPosition({ static_cast<float>(x), static_cast<float>(y) });
        m.object->m_positionX = x;
        m.object->m_positionY = y;
        if (rot != m.rot0 || steps == 0) m.object->setRotation(static_cast<float>(rot));
        m.object->setObjectRectDirty(true);
        m.object->m_isOrientedBoxDirty = true;
    }

    void placeMovers(int steps) {
        for (auto const& m : movers) {
            if (m.plan >= 0) {
                placePlanned(m, steps);
                continue;
            }
            double x = m.x + m.vx * steps;
            double y = m.y + m.vy * steps;
            if (m.phase && steps > 0 && !m.phase->disp.empty()) {
                // a hazard that starts when you reach its x: still at its place until then, then what it did on the earlier tries
                int tau = steps - m.phaseDelay;
                if (tau > 0) {
                    size_t at = std::min(static_cast<size_t>(tau) - 1, m.phase->disp.size() - 1);
                    x = m.phase->baseX + m.phase->disp[at].first;
                    y = m.phase->baseY + m.phase->disp[at].second;
                }
            }
            if (m.accelSteps > 0 && steps > 0) {

                int n = std::min(steps, m.accelSteps);
                double grow = 0.5 * n * (n + 1);
                x = m.x + m.vx * steps + m.ax * (grow + static_cast<double>(n) * (steps - n));
                y = m.y + m.vy * steps + m.ay * (grow + static_cast<double>(n) * (steps - n));
            }
            if (m.turn != 0.0 && steps > 0) {

                std::complex<double> v { m.vx, m.vy };
                auto rho = std::polar(1.0, m.turn);
                // rho^steps is just the angle times steps: no complex pow on every ghost tick
                auto moved = v * rho * (1.0 - std::polar(1.0, m.turn * steps)) / (1.0 - rho);
                x = m.x + moved.real();
                y = m.y + moved.imag();
            }
            if (m.vrot != 0.0) {
                double spun = steps == 0 ? 0.0 : m.vrot * steps;
                m.object->setRotationX(static_cast<float>(m.rotX + spun));
                m.object->setRotationY(static_cast<float>(m.rotY + spun));
            }
            m.object->setPosition({ static_cast<float>(x), static_cast<float>(y) });
            m.object->m_positionX = x;
            m.object->m_positionY = y;
            m.object->setObjectRectDirty(true);
            m.object->m_isOrientedBoxDirty = true;
        }
    }

    void finishDrift(char const* why) {
        if (!drift.active) {
            return;
        }
        drift.active = false;
        if (drift.compared >= 8) {
            say("drift {:.1f}u max at t{} over {}t{}", drift.maxErr, drift.maxAt, drift.compared, why);
            if (std::string(why) == " (died)") {
                if (drift.maxErr > 3.f) {
                    say("  the real run left the ghost's prediction ({:.1f} units off at t{}): a moving object, an orb or a mismatch the ghost does not know about",
                        drift.maxErr, drift.maxAt);
                }
                else {
                    say("  the real run followed the ghost's prediction ({:.1f} units at most, t{}): the death came after what it looked at, or from something it could not see",
                        drift.maxErr, drift.maxAt);
                }
            }
        }
    }

    void driftStep(PlayerObject* real) {

        if (buf.showPath) {
            auto here = real->getPosition();
            if (!realTrail.empty() && here.x < realTrail.back().pos.x - 30.f) {
                realTrail.clear();
            }
            float err = -1.f;
            if (drift.active && drift.index >= 0 && drift.index < static_cast<int>(drift.path.size())) {
                err = ccpDistance(here, drift.path[drift.index]);
            }
            realTrail.push_back({ here, err });
            while (realTrail.size() > 120) realTrail.pop_front();
        }
        if (!drift.active) {
            return;
        }
        if (drift.index >= 0) {
            if (drift.index >= static_cast<int>(drift.path.size())) {
                finishDrift("");
                return;
            }
            float err = ccpDistance(real->getPosition(), drift.path[drift.index]);
            if (err > drift.maxErr) {
                drift.maxErr = err;
                drift.maxAt = drift.index;
            }
            ++drift.compared;
        }
        ++drift.index;
    }

}
