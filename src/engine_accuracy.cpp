#include "engine.hpp"

// Two small self-checks that keep the assist honest on every device:
//
//  1. DEVICE CALIBRATION. Every click's ghost runs are timed. A click that ran out of time (or used almost all of it) is
//     "strained". Too many strained clicks in a row shorten the look-ahead a little (down to 45%), a long calm stretch
//     lengthens it again. The result is saved, so the next level starts with what this device can really afford.
//
//  2. PREDICTION ACCURACY. A SAVED click is a promise: "with this timing you live for N more ticks (unless you click again)".
//     The promise is HELD if you are still alive when it runs out or when you click again; it is BROKEN if you die before.
//     The counters are written into the console export / last-death file.

namespace synca {

    namespace {
        constexpr double MIN_SCALE = 0.45;
        constexpr int WINDOW = 8;
        constexpr char SAVED_KEY[] = "studio-calib-scale";

        bool g_loaded = false;
        double g_usAcc = 0.0;
        double g_tickAcc = 0.0;
        double g_usPerTick = 0.0;
        int g_window = 0;
        int g_strained = 0;
        int g_lastReported = -1;

        struct Claim {
            bool open = false;
            int from = 0;
            int until = 0;
            bool effort = false;
            int slice = 0;
        };
        Claim g_claim;
        int g_held = 0;
        int g_broken = 0;
        int g_effortHeld = 0;
        int g_effortBroken = 0;

        void saveScale() {
            Mod::get()->setSavedValue<double>(SAVED_KEY, horizonScale);
        }
    }

    void loadCalibration() {
        if (g_loaded) {
            return;
        }
        g_loaded = true;
        // a phone starts a little shorter than a PC (a ghost tick is several times slower there) until it has measured itself
        horizonScale = std::clamp(Mod::get()->getSavedValue<double>(SAVED_KEY, IS_PHONE ? 0.8 : 1.0), MIN_SCALE, 1.0);
    }

    void calibrateClick() {
        double ticks = calibTicks;
        double us = calibUs;
        lastClickSimMs = us / 1000.0;
        calibTicks = 0.0;
        calibUs = 0.0;
        // the cost of one ghost tick is measured on every device (v1.46.3: the visual extras of a click are sized with it)
        // (v1.0.23: not from a handful of ticks: there the start of a run is most of the time, and the PC looked five times slower than it is)
        if (ticks >= 40.0) {
            g_usAcc += us;
            g_tickAcc += ticks;
            if (g_tickAcc >= 600.0) {
                double now = g_usAcc / g_tickAcc;
                g_usPerTick = g_usPerTick <= 0.0 ? now : g_usPerTick * 0.7 + now * 0.3;
                g_usAcc = 0.0;
                g_tickAcc = 0.0;
            }
        }
        if (!buf.autoCalibrate) {
            horizonScale = 1.0;
            g_loaded = false;   // reload the saved device scale if auto-calibrate is switched on again
            return;
        }
        loadCalibration();
        if (ticks < 1.0) {
            // this click ran no prediction at all (a plain pass-through): nothing to learn from it
            return;
        }

        bool strained = buf.simAborted || clickMs() > buf.budgetMs * 0.75;
        ++g_window;
        if (strained) {
            ++g_strained;
        }
        if (g_window < WINDOW) {
            return;
        }
        double before = horizonScale;
        if (g_strained >= 2) {
            horizonScale = std::max(MIN_SCALE, horizonScale * 0.8);
        }
        else if (g_strained == 0 && horizonScale < 1.0) {
            horizonScale = std::min(1.0, horizonScale * 1.08);
        }
        if (std::abs(horizonScale - before) > 0.001) {
            saveScale();
            int pct = static_cast<int>(std::lround(horizonScale * 100.0));
            if (pct != g_lastReported) {
                g_lastReported = pct;
                say("calibration: {} of the last {} clicks ran out of time, so the look-ahead is now {}% ({:.1f} us per ghost tick on this device)",
                    g_strained, g_window, pct, g_usPerTick);
            }
        }
        g_window = 0;
        g_strained = 0;
    }

    double usPerGhostTick() {
        return g_usPerTick > 0.0 ? g_usPerTick : (IS_PHONE ? 45.0 : 14.0);
    }

    int scaledHorizon(int ticks, int floorTicks240) {
        if (!buf.autoCalibrate || horizonScale >= 0.999) {
            return ticks;
        }
        return std::max(std::min(ticks, st(floorTicks240)), static_cast<int>(std::lround(ticks * horizonScale)));
    }

    // ---- prediction accuracy -------------------------------------------------------------------------------------------

    void notePrediction(int surviveTicks, bool bestEffort, int slice) {
        if (surviveTicks < st(8) || g_p2.active) {
            return;
        }
        g_claim.open = true;
        g_claim.from = tickCount;
        g_claim.until = tickCount + std::min(surviveTicks, st(480));
        g_claim.effort = bestEffort;
        g_claim.slice = slice;
    }

    static void resolveHeld() {
        if (!g_claim.open) {
            return;
        }
        // a promise that was cancelled a moment later by your next click says nothing either way
        if (tickCount - g_claim.from >= st(16)) {
            ++g_held;
            if (g_claim.effort) {
                ++g_effortHeld;
            }
        }
        g_claim.open = false;
    }

    void predictionEdge() {
        resolveHeld();
    }

    void predictionTick() {
        if (g_claim.open && tickCount >= g_claim.until) {
            resolveHeld();
        }
    }

    void predictionDeath(float percent) {
        if (!g_claim.open) {
            return;
        }
        if (tickCount >= g_claim.until) {
            resolveHeld();   // the promise had already run out: this death does not break it
            return;
        }
        if (tickCount >= g_claim.from) {
            ++g_broken;
            if (g_claim.effort) {
                ++g_effortBroken;
            }
            say("PREDICTION BROKEN at {:.1f}%: a {}save promised {}t of life from the click {}t earlier, you died {}t before it ran out",
                percent, g_claim.effort ? "best-effort " : "", g_claim.until - g_claim.from, tickCount - g_claim.from, g_claim.until - tickCount);
            // Best-effort saves do not promise the whole look-ahead, but the
            // predicted survival interval above is still a concrete promise.
            // If the player dies before that interval ends, teach memory too.
            memoryBroken(g_claim.slice);
            say("memory: the ghost was wrong at this spot, the next saves here get a longer look-ahead, a safety check and a centred timing");
        }
        g_claim.open = false;
    }

    void predictionReset() {
        g_claim.open = false;
    }

    std::string accuracyText() {
        int total = g_held + g_broken;
        std::string text;
        if (total == 0) {
            text = "prediction accuracy: no saved clicks judged yet";
        }
        else {
            text = fmt::format("prediction accuracy: {:.0f}% ({} held, {} broken by a death)", 100.0 * g_held / total, g_held, g_broken);
            int effort = g_effortHeld + g_effortBroken;
            if (effort > 0) {
                text += fmt::format(" | best-effort saves {:.0f}% ({} of {})", 100.0 * g_effortHeld / effort, g_effortHeld, effort);
            }
        }
        text += fmt::format("\ndevice: {} | look-ahead {}%", g_usPerTick > 0.0 ? fmt::format("{:.1f} us per ghost tick", g_usPerTick) : std::string("not measured yet"),
            static_cast<int>(std::lround(horizonScale * 100.0)));
        if (!buf.autoCalibrate) {
            text += " (auto-calibrate off)";
        }
        return text;
    }

}
