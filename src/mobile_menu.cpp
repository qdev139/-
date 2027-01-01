#include "synca.hpp"
#include "brand.hpp"
#include "ui_motion.hpp"
#include "ui_kit.hpp"
#include "spam.hpp"
#include "input_scheduler.hpp"
#include "late_save.hpp"

#include <functional>
#include <optional>
#include <sstream>

namespace synca {

namespace {

struct Row {
    enum class Kind { Toggle, Stepper, Button, Header } kind = Kind::Button;
    std::string label;
    std::function<bool()> on;
    std::function<std::string()> value;
    std::function<void(int)> change;
    std::function<void()> press;
    bool rebuildsMenu = false;
};

Row header(char const* label) {
    Row r;
    r.kind = Row::Kind::Header;
    r.label = label;
    return r;
}

Row button(char const* label, std::function<void()> press) {
    Row r;
    r.kind = Row::Kind::Button;
    r.label = label;
    r.press = std::move(press);
    return r;
}

Row stepper(char const* label, std::function<std::string()> value, std::function<void(int)> change) {
    Row r;
    r.kind = Row::Kind::Stepper;
    r.label = label;
    r.value = std::move(value);
    r.change = std::move(change);
    return r;
}

Row toggle(char const* label, std::function<bool()> on, std::function<void()> press) {
    Row r;
    r.kind = Row::Kind::Toggle;
    r.label = label;
    r.on = std::move(on);
    r.press = std::move(press);
    return r;
}

Row modToggle(char const* label, char const* key) {
    return toggle(label, [key] { return Mod::get()->getSettingValue<bool>(key); }, [key, label] {
        bool value = !Mod::get()->getSettingValue<bool>(key);
        Mod::get()->setSettingValue<bool>(key, value);
        readSettings();
        saveProfile();
        refreshHeatmap();
        refreshWatermark();
        refreshAutoTag();
        say("{} {}", label, value ? "on" : "off");
    });
}

Row savedToggle(char const* label, char const* key, std::function<bool()> state, std::function<void()> after = {}) {
    return toggle(label, state, [key, state, after] {
        Mod::get()->setSavedValue(key, !state());
        studioReadSettings();
        resetRhythm();
        if (after) after();
    });
}

Row savedInt(char const* label, char const* key, std::function<int()> get, int lo, int hi, int step, char const* unit = "",
    std::function<void()> after = {}) {
    std::string suffix = unit;
    return stepper(label, [get, suffix] { return fmt::format("{}{}", get(), suffix); },
        [key, get, lo, hi, step, after](int dir) {
            int next = std::clamp(get() + dir * step, lo, hi);
            if (next == get()) return;
            Mod::get()->setSavedValue(key, static_cast<int64_t>(next));
            studioReadSettings();
            if (after) after();
        });
}

// an integer mod setting (the WAVE SPAM numbers are settings of the mod, not saved values)
Row modInt(char const* label, char const* key, int lo, int hi, int step, char const* unit = "") {
    std::string suffix = unit;
    return stepper(label, [key, suffix] { return fmt::format("{}{}", Mod::get()->getSettingValue<int64_t>(key), suffix); },
        [key, lo, hi, step](int dir) {
            int current = static_cast<int>(Mod::get()->getSettingValue<int64_t>(key));
            int next = std::clamp(current + dir * step, lo, hi);
            if (next == current) return;
            Mod::get()->setSettingValue<int64_t>(key, next);
            readSettings();
            resetRhythm();
        });
}

std::string stageName(int stage) {
    stage = std::clamp(stage, 0, STAGE_COUNT - 1);
    if (STAGES[stage].custom) return "PER MODE";
    if (!STAGES[stage].enabled) return "OFF";
    if (STAGES[stage].ticksAll == STAGES[stage].ticksWave) return fmt::format("{:g}f", STAGES[stage].ticksAll * TICK);
    return fmt::format("{:g}f / W{:g}f", STAGES[stage].ticksAll * TICK, STAGES[stage].ticksWave * TICK);
}

std::string ticksText(int ticks) {
    return fmt::format("{}t ({:g}f)", ticks, ticks / 4.0);
}

std::vector<Row> basicRows() {
    static int s_preset = 1;
    static constexpr char const* NAMES[4] = { "Safe", "Balanced", "Aggressive", "Performance" };
    std::vector<Row> rows;
    rows.push_back(stepper("Buffer stage", [] { return stageShortText(); }, [](int dir) { cycleStage(dir); }));

    rows.push_back(stepper("Preset", [] { return std::string(NAMES[s_preset]); }, [](int dir) { s_preset = (s_preset + dir + 4) % 4; }));
    rows.push_back(button("APPLY THE PRESET", [] {
        studioPresetApply(studioBuiltinPreset(s_preset));
        studioReadSettings();
        resetRhythm();
        studioPresetStage(STUDIO_STAGE_CUSTOM);
        say("preset {} applied", NAMES[s_preset]);
    }));
    rows.push_back(modToggle("Low latency", "low-latency"));
    rows.push_back(modToggle("Robust saves", "robust-saves"));
    rows.push_back(modToggle("Practice fix", "practice-fix"));
    rows.push_back(modToggle("Pattern lock", "pattern-lock"));
    rows.push_back(modToggle("Help fast wave clicks", "wave-fast-help"));
    rows.push_back(modToggle("Ship buffering", "ship-buffer"));
    rows.push_back(modToggle("CBF sync", "cbf-sync"));
    rows.push_back(modToggle("Pause menu button", "show-pause-button"));
    rows.push_back(modToggle("Orb / portal prediction", "smart-prediction"));
    return rows;
}

std::vector<Row> smartRows() {
    std::vector<Row> rows;
    rows.push_back(modToggle("Orb alignment", "orb-align"));
    rows.push_back(modToggle("Orb timing", "orb-timing"));
    rows.push_back(modToggle("Level memory", "level-memory"));
    rows.push_back(modToggle("More time at deaths", "more-time-death-spots"));
    rows.push_back(modToggle("Smart UFO", "ufo-smart"));
    rows.push_back(modToggle("Smart ball", "ball-smart"));
    rows.push_back(modToggle("Smart swing", "swing-smart"));
    rows.push_back(modToggle("Smart robot jumps", "robot-smart"));
    rows.push_back(modToggle("Smart spider flips", "spider-smart"));
    rows.push_back(modToggle("Cube spam method", "cube-spam"));
    rows.push_back(modToggle("Avoid moving hazards", "avoid-moving-objects"));
    rows.push_back(modToggle("Predict moving hazards", "predict-moving-objects"));
    rows.push_back(modToggle("Wave safety margin", "wave-safety-margin"));
    rows.push_back(modToggle("Training hints", "training-mode"));
    rows.push_back(header("ASSISTS (practice, or in normal runs)"));
    rows.push_back(modToggle("Assists in normal runs", "auto-release-normal-runs"));
    return rows;
}

std::vector<Row> visualRows() {
    std::vector<Row> rows;
    rows.push_back(modToggle("Death heatmap", "death-heatmap"));
    rows.push_back(modToggle("Hide watermark", "hide-watermark"));
    rows.push_back(modToggle("Performance mode", "performance-mode"));
    rows.push_back(modToggle("Explain inputs (debug)", "explain-inputs"));
    rows.push_back(stepper("Physics TPS", [] { return fmt::format("{}", buf.tps); }, [](int dir) {
        int tps = std::clamp(buf.tps + dir * 10, 240, 1000);
        Mod::get()->setSettingValue<int64_t>("tps", tps);
        readSettings();
        refreshWatermark();
    }));
    Row theme = stepper("Color theme", [] { return std::string(STUDIO_THEMES[std::clamp(studio.themeIndex, 0, THEME_COUNT - 1)].name); },
        [](int dir) {
            studio.themeIndex = (studio.themeIndex + dir + THEME_COUNT) % THEME_COUNT;
            Mod::get()->setSavedValue("studio-theme-id", std::string(STUDIO_THEMES[studio.themeIndex].id));
        });
    theme.rebuildsMenu = true;
    rows.push_back(theme);
    static constexpr char const* FX[3] = { "Clean", "Normal", "Full" };
    Row fx = stepper("Effects", [] { return std::string(FX[std::clamp(studio.fxLevel, 0, 2)]); }, [](int dir) {
        studio.fxLevel = std::clamp(studio.fxLevel + dir, 0, 2);
        Mod::get()->setSavedValue("studio-fx-level", static_cast<int64_t>(studio.fxLevel));
    });
    rows.push_back(fx);
    rows.push_back(toggle("Moving background", [] { return motion::settings.live; }, [] {
        Mod::get()->setSavedValue("motion-live", !motion::settings.live);
        motion::load();
    }));
    rows.push_back(toggle("Theme music", [] { return Mod::get()->getSavedValue<bool>("studio-theme-music", true); }, [] {
        Mod::get()->setSavedValue("studio-theme-music", !Mod::get()->getSavedValue<bool>("studio-theme-music", true));
    }));
    rows.push_back(toggle("Theme sounds", [] { return Mod::get()->getSavedValue<bool>("studio-theme-sfx", true); }, [] {
        Mod::get()->setSavedValue("studio-theme-sfx", !Mod::get()->getSavedValue<bool>("studio-theme-sfx", true));
    }));
    static constexpr char const* HUD[3] = { "Watermark", "Console", "Orb dot" };
    static constexpr char const* HUD_KEYS[6] = { "studio-hud-wm-x", "studio-hud-wm-y", "studio-hud-panel-x",
        "studio-hud-panel-y", "studio-hud-dot-x", "studio-hud-dot-y" };
    for (int e = 0; e < 3; ++e) {
        for (int axis = 0; axis < 2; ++axis) {
            int index = e * 2 + axis;
            static std::string labels[6];
            labels[index] = fmt::format("{} {}", HUD[e], axis == 0 ? "X" : "Y");
            rows.push_back(savedInt(labels[index].c_str(), HUD_KEYS[index], [index] { return studio.hudOff[index]; }, -400, 400, 10, "",
                [] { applyHudLayout(); }));
        }
    }
    return rows;
}

// Random window rows: with "random" on, every click uses a window picked between "from" and the normal value above
// (group 0 = gamemodes, 1 = orbs, 2 = release). Rows are only shown for the rows that exist in that group.
void randomWindowRows(std::vector<Row>& rows, int group, std::function<std::string(int)> nameOf) {
    for (int i = 0; i < studioGroupCount(group); ++i) {
        std::string name = nameOf(i);
        rows.push_back(toggle(fmt::format("{} random", name).c_str(), [group, i] { return studioGroupRandom(group, i); }, [group, i] {
            studioSetRandom(group, i, !studioGroupRandom(group, i));
        }));
        rows.push_back(stepper(fmt::format("{} from", name).c_str(), [group, i] {
            return studioGroupRandom(group, i) ? ticksText(studioGroupLow(group, i)) : std::string("(random is off)");
        }, [group, i](int dir) {
            if (!studioGroupRandom(group, i)) return;
            studioSetRandomLow(group, i, studioGroupLow(group, i) + dir * 4);
        }));
    }
}

std::vector<Row> modeRows() {
    std::vector<Row> rows;
    rows.push_back(header("MAX DELAY PER GAMEMODE"));
    for (int i = 0; i < SM_COUNT; ++i) {
        std::string name = std::string(STUDIO_MODES[i].name);
        static std::string labels[SM_COUNT];
        labels[i] = name;
        rows.push_back(stepper(labels[i].c_str(), [i] { return ticksText(studio.modeTicks[i]); }, [i](int dir) {
            int ticks = std::clamp(studio.modeTicks[i] + dir * 4, 0, STUDIO_MODES[i].maxTicks);
            if (ticks == studio.modeTicks[i]) return;
            for (int j = 0; j < SM_COUNT; ++j) {
                if (j != i && !studio.modesLinked) continue;
                int each = std::clamp(ticks, 0, STUDIO_MODES[j].maxTicks);
                Mod::get()->setSettingValue<int64_t>(STUDIO_MODES[j].key, each);
                if (each > 0) Mod::get()->setSavedValue(std::string(STUDIO_MODES[j].key) + "-last", static_cast<int64_t>(each));
            }
            applyStage();
            readSettings();
            refreshWatermark();
        }));
    }
    // v1.84.3: P2 buffer per gamemode (Player 2 in 2-player levels and dual)
    rows.push_back(header("P2 BUFFER PER GAMEMODE"));
    for (int i = 0; i < SM_COUNT; ++i) {
        static std::string p2Labels[SM_COUNT];
        p2Labels[i] = std::string(STUDIO_MODES[i].name) + " P2";
        rows.push_back(toggle(p2Labels[i].c_str(), [i] { return studio.modeP2[i]; }, [i] {
            studio.modeP2[i] = !studio.modeP2[i];
            int mask = 0;
            for (int j = 0; j < SM_COUNT; ++j) mask |= (studio.modeP2[j] ? 1 : 0) << j;
            Mod::get()->setSavedValue<int64_t>("studio-p2-modes", mask);
        }));
    }
    rows.push_back(toggle("Link all modes", [] { return studio.modesLinked; }, [] {
        bool linked = !studio.modesLinked;
        Mod::get()->setSavedValue("studio-modes-linked", linked);
        if (linked) {
            int ticks = studio.modeTicks[SM_CUBE];
            for (int i = 0; i < SM_COUNT; ++i) {
                int each = std::clamp(ticks, 0, STUDIO_MODES[i].maxTicks);
                Mod::get()->setSettingValue<int64_t>(STUDIO_MODES[i].key, each);
                if (each > 0) Mod::get()->setSavedValue(std::string(STUDIO_MODES[i].key) + "-last", static_cast<int64_t>(each));
            }
        }
        studioReadSettings();
        applyStage();
        readSettings();
        refreshWatermark();
    }));
    rows.push_back(header("RANDOM WINDOW (FROM ... UP TO THE MAX ABOVE)"));
    randomWindowRows(rows, 0, [](int i) { return std::string(STUDIO_MODES[i].name); });
    rows.push_back(button("Use my per-gamemode delays", [] { studioSetStage(STUDIO_STAGE_CUSTOM); }));
    // the stage bands: pick one, then its stage and its part of the level (up to ten)
    static int s_band = 0;
    auto band = [] { return s_band = std::clamp(s_band, 0, studio.bandCount - 1); };
    auto set = [](int i, char const* field, int value) {
        Mod::get()->setSavedValue(fmt::format("studio-band{}-{}", i + 1, field), static_cast<int64_t>(value));
        studioReadSettings();
    };
    rows.push_back(header("STAGE BANDS"));
    rows.push_back(savedToggle("Switch the stage by level percent", "studio-progress-stage-bands", [] { return studio.progressStageBands; }));
    rows.push_back(stepper("Band", [band] { return fmt::format("{} / {}", band() + 1, studio.bandCount); }, [band](int dir) { s_band = (band() + dir + studio.bandCount) % studio.bandCount; }));
    rows.push_back(stepper("Stage", [band] { return stageName(studio.bandStage[band()]); }, [band, set](int dir) {
        set(band(), "stage", (studio.bandStage[band()] + dir + STAGE_COUNT) % STAGE_COUNT);
    }));
    rows.push_back(stepper("From %", [band] { return fmt::format("{}%", studio.bandStart[band()]); }, [band, set](int dir) {
        set(band(), "start", std::clamp(studio.bandStart[band()] + dir, 0, 99));
    }));
    rows.push_back(stepper("To %", [band] { return fmt::format("{}%", studio.bandEnd[band()]); }, [band, set](int dir) {
        set(band(), "end", std::clamp(studio.bandEnd[band()] + dir, 0, 100));
    }));
    rows.push_back(button("ADD BAND", [set] {
        int n = studio.bandCount;
        if (n >= PROGRESS_BANDS) return;
        int from = std::min(studio.bandEnd[n - 1], 95);
        Mod::get()->setSavedValue<int64_t>("studio-bands-shown", n + 1);
        set(n, "start", from);
        set(n, "end", std::min(100, from + 20));
        set(n, "stage", studio.bandStage[n - 1]);
        s_band = n;
    }));
    rows.push_back(button("DELETE BAND", [band, set] {
        int n = studio.bandCount;
        if (n <= 1) return;
        for (int i = band(); i + 1 < n; ++i) {   // the ones after it move up
            set(i, "start", studio.bandStart[i + 1]);
            set(i, "end", studio.bandEnd[i + 1]);
            set(i, "stage", studio.bandStage[i + 1]);
        }
        Mod::get()->setSavedValue<int64_t>("studio-bands-shown", n - 1);
        studioReadSettings();
    }));
    return rows;
}

std::vector<Row> orbRows() {
    std::vector<Row> rows;
    rows.push_back(header("ORB TIMING"));
    for (int i = 0; i < SO_COUNT; ++i) {
        rows.push_back(stepper(STUDIO_ORBS[i].name, [i] { return ticksText(studio.orbTicks[i]); }, [i](int dir) {
            int ticks = std::clamp(studio.orbTicks[i] + dir * (studio.orbTicks[i] + dir >= 64 ? 8 : 4), 0, ORB_MAX_TICKS);
            if (ticks == studio.orbTicks[i]) return;
            if (studio.orbTicksLinked) {
                for (int j = 0; j < SO_COUNT; ++j) Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[j].key, ticks);
            }
            else {
                Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[i].key, ticks);
            }
            studioReadSettings();
        }));
    }
    rows.push_back(toggle("Link all orbs", [] { return studio.orbTicksLinked; }, [] {
        bool linked = !studio.orbTicksLinked;
        Mod::get()->setSettingValue<bool>("orb-ticks-linked", linked);
        if (linked) {
            int ticks = studio.orbTicks[SO_YELLOW];
            for (int i = 0; i < SO_COUNT; ++i) Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[i].key, ticks);
        }
        studioReadSettings();
    }));
    rows.push_back(header("RELEASE TICKS (0 = MODE DELAY)"));
    static constexpr char const* RELEASE_NAMES[3] = { "Wave release", "Robot release", "Dash release" };
    static constexpr char const* RELEASE_KEYS[3] = { "wave-release-window", "robot-release-window", "dash-release-window" };
    for (int i = 0; i < 3; ++i) {
        rows.push_back(stepper(RELEASE_NAMES[i], [i] { return ticksText(studio.releaseTicks[i]); }, [i](int dir) {
            int ticks = std::clamp(studio.releaseTicks[i] + dir * 4, 0, 64);
            if (ticks == studio.releaseTicks[i]) return;
            Mod::get()->setSettingValue<int64_t>(RELEASE_KEYS[i], ticks);
            studioReadSettings();
        }));
    }
    rows.push_back(header("RANDOM WINDOW (FROM ... UP TO THE MAX ABOVE)"));
    randomWindowRows(rows, 1, [](int i) { return std::string(STUDIO_ORBS[i].name) + " orb"; });
    randomWindowRows(rows, 2, [](int i) {
        static constexpr char const* NAMES[3] = { "Wave release", "Robot release", "Dash release" };
        return std::string(NAMES[i]);
    });
    return rows;
}

// THE SPAM ASSIST (v1.0.15): its switch, one level for every gamemode, and each gamemode's own settings, which can be copied to another one
std::vector<Row> assistRows() {
    static std::optional<SpamMode> s_copied;
    static constexpr int ORDER[SM_COUNT] = { SM_WAVE, SM_CUBE, SM_SHIP, SM_BALL, SM_UFO, SM_ROBOT, SM_SPIDER, SM_SWING };
    static std::string names[SM_COUNT];
    std::vector<Row> rows;
    auto cps = [](int value) { return fmt::format("{} CPS", value); };
    rows.push_back(header("SPAM ASSIST"));
    rows.push_back(savedToggle("Help me while I spam", "studio-alt-enabled", [] { return studio.altOn; }, [] { refreshAutoTag(); }));
    rows.push_back(stepper("Every gamemode", [] {
        int now = spam::presetNow();
        return std::string(now < 0 ? "Mixed" : spam::LEVEL_NAMES[now]);
    }, [](int dir) {
        int now = spam::presetNow();
        spam::preset(now < spam::L_SAFE ? static_cast<int>(spam::L_SAFE) : now + dir);
        refreshAutoTag();
    }));
    rows.push_back(savedToggle("Orb spam", "spam-orbs", [] { return studio.spamOrbs; }));
    rows.push_back(modToggle("Also in normal runs", "auto-release-normal-runs"));
    for (int mode : ORDER) {
        names[mode] = STUDIO_MODES[mode].name;
        auto change = [mode](auto&& edit) {
            return [mode, edit](int dir) {
                edit(studio.spam[mode], dir);
                spam::save(mode);
                refreshAutoTag();
            };
        };
        rows.push_back(header(names[mode].c_str()));
        rows.push_back(stepper("Level", [mode] { return std::string(spam::LEVEL_NAMES[studio.spam[mode].level]); },
            change([](SpamMode& s, int dir) { s.level = std::clamp(s.level + dir, 0, static_cast<int>(spam::L_FULL)); })));
        rows.push_back(stepper("Starts at", [mode, cps] { return cps(studio.spam[mode].start); },
            change([](SpamMode& s, int dir) { s.start = std::clamp(s.start + dir, spam::START_LOW, spam::START_HIGH); })));
        rows.push_back(stepper("Longest wait", [mode] { return studio.spam[mode].wait > 0 ? ticksText(studio.spam[mode].wait) : std::string("AUTO"); },
            change([](SpamMode& s, int dir) { s.wait = std::clamp(s.wait + dir, 0, spam::WAIT_HIGH); })));
        if (mode == SM_WAVE) {
            rows.push_back(stepper("Full flies at", [mode, cps] { return cps(studio.spam[mode].cps); },
                change([](SpamMode& s, int dir) { s.cps = std::clamp(s.cps + dir, spam::CPS_LOW, spam::CPS_HIGH); })));
        }
        rows.push_back(button("Copy", [mode] {
            s_copied = studio.spam[mode];
            ::synca::notify(fmt::format("{}: {}", trText("Copied"), trText(STUDIO_MODES[mode].name)), geode::NotificationIcon::Success);
        }));
        rows.push_back(button("Paste", [mode] {
            if (!s_copied) {
                ::synca::notify(trText("Pick a gamemode and press Copy first."), geode::NotificationIcon::Warning);
                return;
            }
            studio.spam[mode] = *s_copied;
            spam::save(mode);
            refreshAutoTag();
        }));
        rows.push_back(button("Copy to every mode", [mode] {
            SpamMode from = studio.spam[mode];
            for (auto& m : studio.spam) m = from;
            spam::saveAll();
            refreshAutoTag();
        }));
    }
    return rows;
}

std::vector<Row> gapRows() {
    std::vector<Row> rows;
    rows.push_back(header("STRAIGHT FLY (TIGHT GAPS)"));
    rows.push_back(savedToggle("Center me in tight gaps", "studio-sf-enabled", [] { return studio.sfOn; }));
    rows.push_back(savedInt("Center strength", "studio-sf-strength", [] { return studio.sfStrength; }, 10, 100, 10, "%"));
    rows.push_back(savedInt("Dead zone", "studio-sf-dead", [] { return studio.sfDead; }, 0, 6, 1, "t"));
    rows.push_back(savedInt("Tight gap size (ship)", "studio-sf-room", [] { return studio.sfRoom; }, 40, 300, 10, ""));
    rows.push_back(savedInt("Allowed drift (ship)", "studio-sf-drift", [] { return studio.sfDrift; }, 0, 12, 1, ""));
    rows.push_back(savedInt("Line height (ship)", "studio-sf-height", [] { return studio.sfHeight; }, -60, 60, 5, "%"));
    rows.push_back(savedInt("Look ahead (ship)", "studio-sf-look", [] { return studio.sfLook; }, 48, 120, 6, "t"));
    rows.push_back(header("SHIP GUARD (TIGHT SHIP PARTS)"));
    rows.push_back(savedToggle("Switch the ship for me", "studio-ship-guard", [] { return studio.shipGuard; }));
    rows.push_back(savedInt("Ship clicks a second", "studio-sf-cps", [] { return studio.sfCps; }, 6, 20, 1, ""));
    rows.push_back(savedInt("From level", "studio-ship-guard-from", [] { return studio.shipGuardFrom; }, 0, 99, 5, "%"));
    rows.push_back(savedInt("To level", "studio-ship-guard-to", [] { return studio.shipGuardTo; }, 1, 100, 5, "%"));
    return rows;
}

// LATE CLICK RESCUE (the same saved values as the PC menu's Late Click tab)
std::vector<Row> lateRows() {
    static constexpr char const* NAMES[8] = { "Cube", "Ship", "Ball", "UFO", "Wave", "Robot", "Spider", "Swing" };
    auto again = [] { late::load(); };
    std::vector<Row> rows;
    rows.push_back(header("LATE CLICK RESCUE"));
    rows.push_back(savedToggle("Late click rescue", "late-rescue-on", [] { return late::settings.rescue; }, again));
    rows.push_back(savedToggle("Fix an early release too", "late-early-release", [] { return late::settings.earlyRelease; }, again));
    rows.push_back(savedToggle("Smooth move after a rescue", "late-glide", [] { return late::settings.glide; }, again));
    rows.push_back(savedToggle("Show rescues on the level", "late-rescue-show", [] { return late::settings.show; }, again));
    rows.push_back(header("HOW FAR BACK (TICKS)"));
    for (int i = 0; i < 8; ++i) rows.push_back(savedInt(NAMES[i], late::LIMIT_KEYS[i], [i] { return late::settings.limit[i]; }, 0, 16, 1, "t", again));
    rows.push_back(header("RESCUE LIMITS"));
    rows.push_back(savedInt("Maximum (ticks)", "late-limit-max", [] { return late::settings.maxLimit; }, 1, 16, 1, "t", again));
    rows.push_back(savedInt("Must live past the hit (ticks)", "late-past-death", [] { return late::settings.pastDeath; }, 4, 60, 2, "t", again));
    rows.push_back(savedInt("Time budget (ms)", "late-rescue-budget", [] { return late::settings.budgetMs; }, 1, 30, 1, " ms", again));
    return rows;
}

std::vector<Row> studioRows() {
    std::vector<Row> rows;
    rows.push_back(header("AUTO ASSISTS"));
    rows.push_back(modToggle("Predict moving hazards", "predict-moving-objects"));
    rows.push_back(savedToggle("Auto-on in levels with movers", "studio-movers-auto", [] { return studio.moversAuto; }, [] { readSettings(); }));
    rows.push_back(modToggle("Allow assists in normal runs", "auto-release-normal-runs"));
    rows.push_back(savedToggle("Hide the AUTO INPUTS ON text", "studio-auto-tag-hidden", [] { return studio.autoTagHidden; }, [] { refreshAutoTag(); }));
    rows.push_back(savedToggle("Auto tag: start / pause / end", "studio-auto-tag-compact", [] { return studio.autoTagCompact; }, [] { refreshAutoTag(); }));
    rows.push_back(savedInt("Auto tag opacity", "studio-auto-tag-opacity", [] { return studio.autoTagOpacity; }, 25, 100, 5, "%", [] { refreshAutoTag(); }));
    rows.push_back(header("BUFFER"));
    rows.push_back(savedInt("Click bias", "studio-click-bias", [] { return studio.clickBias; }, -8, 8, 1, "t"));
    rows.push_back(savedInt("Orb margin", "studio-orb-margin", [] { return studio.orbMargin; }, 0, 4, 1, "t"));
    rows.push_back(savedInt("Swing look", "studio-swing-look", [] { return studio.swingLook; }, 16, 96, 4, "t"));
    rows.push_back(savedToggle("Orb confidence dot", "studio-orb-conf", [] { return studio.orbConfOn; }, [] { buf.orbConfShown = -1; }));
    rows.push_back(savedToggle("Centre saves in the safe window", "studio-center-saves", [] { return studio.centerSaves; }));
    rows.push_back(savedToggle("Adaptive buffer", "studio-adaptive", [] { return studio.adaptiveOn; }));
    rows.push_back(savedInt("Adaptive max", "studio-adaptive-max", [] { return studio.adaptiveMax; }, 2, 32, 2, "t"));
    rows.push_back(savedToggle("Extra buffer near my best %", "studio-frontier", [] { return studio.frontierOn; }));
    rows.push_back(savedInt("Near-best extra", "studio-frontier-ticks", [] { return studio.frontierTicks; }, 2, 32, 2, "t"));
    rows.push_back(savedToggle("Performance guard", "studio-perf-guard", [] { return studio.perfGuardOn; }));
    rows.push_back(savedInt("Guard limit", "studio-perf-guard-ms", [] { return studio.perfGuardMs; }, 8, 60, 4, " ms"));
    rows.push_back(savedToggle("Own buffer for Player 2", "studio-p2-buffer", [] { return studio.p2Buffer; }, [] { g_p2.needsReset = true; }));
    rows.push_back(savedToggle("My delays on every stage", "studio-stage-bypass", [] { return studio.stageBypass; }, [] { applyStage(); refreshWatermark(); }));
    rows.push_back(savedToggle("Long-delay bypass (12+ frames)", "studio-long-bypass", [] { return studio.longBypass; }));
    rows.push_back(savedToggle("Show the next gamemode", "studio-next-mode", [] { return studio.nextModeHud; }));
    rows.push_back(header("TOOLS"));
    rows.push_back(button("Undo / redo the last preset", [] {
        bool ok = studioUndoSetup();
        if (ok) {
            studioReadSettings();
            applyStage();
            readSettings();
            resetRhythm();
            refreshWatermark();
            applyHudLayout();
        }
        ::synca::notify(ok ? "Setup restored (press again to redo)" : "Nothing to undo yet", ok ? geode::NotificationIcon::Success : geode::NotificationIcon::Warning);
    }));
    rows.push_back(button("CONFIGS: saved setups and the online list", [] { openConfigsWindow(); }));
    rows.push_back(button("ONLINE: configs, macros and profiles to share", [] { openOnlineWindow(); }));
    rows.push_back(button("Copy my setup", [] {
        bool ok = geode::utils::clipboard::write("synca1;" + studioPresetSnapshot());
        ::synca::notify(ok ? "Setup copied to the clipboard" : "Could not copy the setup", ok ? geode::NotificationIcon::Success : geode::NotificationIcon::Error);
    }));
    rows.push_back(button("Load a setup from the clipboard", [] {
        std::string text = geode::utils::clipboard::read();
        if (text.rfind("synca1;", 0) != 0) {
            ::synca::notify("The clipboard has no setup", geode::NotificationIcon::Warning);
            return;
        }
        studioPresetApply(text.substr(7));
        studioReadSettings();
        applyStage();
        readSettings();
        resetRhythm();
        refreshWatermark();
        applyHudLayout();
        ::synca::notify("Setup loaded", geode::NotificationIcon::Success);
    }));
    rows.push_back(button("Check my setup", [] { synca::askWindow("Setup check", studioAdvice(), "OK"); }));
    rows.push_back(modToggle("Click catalogue (132 kinds)", "click-lexicon"));
    rows.push_back(modToggle("Frame-perfect care", "click-fp-care"));
    rows.push_back(modToggle("Ledge jumps: hold to the edge", "click-ledge-hold"));
    rows.push_back(savedToggle("Plan my next jumps", "studio-route-assist", [] { return studio.routeAssist; }));
    rows.push_back(header("TIMING ENGINE"));
    for (int i = 0; i < sched::TIMING_COUNT; ++i) {
        rows.push_back(toggle(sched::TIMING[i].label, [i] { return sched::option(i); }, [i] { sched::setOption(i, !sched::option(i)); }));
    }
    rows.push_back(button("Language (next of 18)", [] {
        setUiLanguage((uiLanguage() + 1) % LANG_COUNT);
        ::synca::notify(fmt::format("Language: {} (close and open the menu)", languageNative(uiLanguage())), geode::NotificationIcon::Success, 2.5f);
    }));
    rows.push_back(button("Click list", [] { geode::MDPopup::create("Click list", clickListMarkdown(), "OK")->show(); }));
#ifdef SYNCA_GD2091
    rows.push_back(savedToggle("Hide from Geode's mod list", "hide-from-modlist", [] { return Mod::get()->getSavedValue<bool>("hide-from-modlist", false); }, [] {}));
#endif
    rows.push_back(button("Copy the log (for a bug report)", [] { exportConsole(); }));
    return rows;
}

std::vector<Row> socialRows() {
    static constexpr char const* KEYS[3] = { "social-tiktok", "social-discord", "social-github" };
    static constexpr char const* NAMES[3] = { "TikTok", "Discord", "GitHub" };
    std::vector<Row> rows;
    for (int i = 0; i < 3; ++i) {
        rows.push_back(button(NAMES[i], [i] {
            std::string url = socialLink(KEYS[i]);
            if (!url.empty()) geode::utils::web::openLinkInBrowser(url);
        }));
    }
    return rows;
}

std::vector<std::string> changelogLines() {
    std::vector<std::pair<std::string, std::vector<std::string>>> versions = {
        { "v1.19", { "Android build with this phone menu.", "No save sound on phones." } },
        { "v1.18", { "Every mode plans several inputs ahead on the path.", "Jumps are planned 2 seconds ahead and each press is judged by the next jumps.", "Alternate assist keeps room from spikes and blocks.", "A long delay window is searched across its whole length." } },
        { "v1.17", { "Socials links, 2K startup logo and star." } },
        { "v1.16", { "Update popup, menu music, welcome slides." } },
        { "v1.13", { "Graph tab with calibration, search with forecast." } },
    };
    std::vector<std::string> lines;
    for (auto const& [name, items] : versions) {
        lines.push_back(name);
        for (auto const& text : items) {
            std::istringstream wrapped(wrapText(synca::fontBody(), "- " + text, 0.62f, 360.f));
            std::string line;
            while (std::getline(wrapped, line)) lines.push_back(line);
        }
    }
    return lines;
}

struct Widgets {
    Row* row = nullptr;
    CCNode* body = nullptr;
    CCLabelBMFont* value = nullptr;
};

struct Tab {
    char const* name;
    std::function<std::vector<Row>()> make;
    bool text = false;
    std::vector<Row> rows;
    bool made = false;
    std::vector<CCNode*> pages;
    std::vector<std::vector<Widgets>> widgets;
    int pageCount = 1;
};

class MobileMenu : public CCLayerColor {
    static inline MobileMenu* s_instance = nullptr;

    static constexpr int TABS = 10;
    static constexpr int ROWS_PER_PAGE = 6;
    static constexpr int ACTION_BASE = 1000;
    static constexpr int TAB_BASE = 100;
    static constexpr int LINES_PER_PAGE = 9;

    float m_w = 540.f;
    float m_h = 306.f;
    CCNode* m_root = nullptr;
    CCNode* m_pagesLayer = nullptr;
    CCLabelBMFont* m_pageLabel = nullptr;
    CCMenu* m_fixedMenu = nullptr;
    int m_tab = 0;
    int m_pageIndex = 0;
    std::vector<Tab> m_tabs;
    std::vector<std::function<void()>> m_actions;
    std::vector<CCNode*> m_tabLit;
    std::vector<CCNode*> m_tabDim;
    CCNode* m_footer = nullptr;

    static CCNode* plateBody(char const* text, float w, float h, bool lit, float fontScale) {
        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        body->ignoreAnchorPointForPosition(false);
        body->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* panel = gelPanel(w, h, lit ? ccc4(204, 56, 172, 255) : ccc4(52, 26, 78, 255), h * 0.34f, false)) {
            panel->setPosition({ w / 2.f, h / 2.f });
            body->addChild(panel);
        }
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->limitLabelWidth(w - 8.f, fontScale, 0.2f);
        label->setPosition({ w / 2.f, h / 2.f + 1.f });
        body->addChild(label, 2);
        return body;
    }

    CCMenuItemSpriteExtra* plateButton(char const* text, float w, float h, bool lit, SEL_MenuHandler selector, int tag, float fontScale = 0.5f) {
        auto* item = CCMenuItemSpriteExtra::create(plateBody(text, w, h, lit, fontScale), nullptr, this, selector);
        item->setTag(tag);
        return item;
    }

    CCMenuItemSpriteExtra* toggleButton(float w, float h, int tag, CCNode*& bodyOut) {
        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        body->ignoreAnchorPointForPosition(false);
        body->setAnchorPoint({ 0.5f, 0.5f });
        auto* onPlate = plateBody("ON", w, h, true, 0.46f);
        onPlate->setPosition({ w / 2.f, h / 2.f });
        onPlate->setTag(1);
        body->addChild(onPlate);
        auto* offPlate = plateBody("OFF", w, h, false, 0.46f);
        offPlate->setPosition({ w / 2.f, h / 2.f });
        offPlate->setTag(2);
        body->addChild(offPlate);
        bodyOut = body;
        auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(MobileMenu::onAction));
        item->setTag(tag);
        return item;
    }

    static void showToggle(CCNode* body, bool on) {
        if (!body) return;
        if (auto* a = body->getChildByTag(1)) a->setVisible(on);
        if (auto* b = body->getChildByTag(2)) b->setVisible(!on);
    }

    int addAction(std::function<void()> fn) {
        m_actions.push_back(std::move(fn));
        return ACTION_BASE + static_cast<int>(m_actions.size()) - 1;
    }

    void ensureTab(int tab) {
        auto& t = m_tabs[static_cast<size_t>(tab)];
        if (t.made) return;
        t.made = true;
        if (t.text) {
            int lines = static_cast<int>(changelogLines().size());
            t.pageCount = std::max(1, (lines + LINES_PER_PAGE - 1) / LINES_PER_PAGE);
        }
        else {
            t.rows = t.make();
            t.pageCount = std::max(1, (static_cast<int>(t.rows.size()) + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE);
        }
        t.pages.assign(static_cast<size_t>(t.pageCount), nullptr);
        t.widgets.assign(static_cast<size_t>(t.pageCount), {});
    }

    void buildPage(int tab, int page) {
        auto& t = m_tabs[static_cast<size_t>(tab)];
        float areaX = 142.f;
        float areaW = m_w - areaX - 14.f;
        auto* node = CCNode::create();
        m_pagesLayer->addChild(node);
        t.pages[static_cast<size_t>(page)] = node;
        auto* menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        node->addChild(menu, 6);

        auto addLabel = [&](char const* text, char const* font, float x, float y, float scale, ccColor3B color, bool left, float maxW) {
            auto* label = synca::trLabel(text, font);
            label->setColor(color);
            label->setScale(scale);
            if (maxW > 0.f) label->limitLabelWidth(maxW, scale, 0.2f);
            if (left) label->setAnchorPoint({ 0.f, 0.5f });
            label->setPosition({ x, y });
            node->addChild(label, 3);
            return label;
        };

        if (t.text) {
            auto lines = changelogLines();
            for (int i = 0; i < LINES_PER_PAGE; ++i) {
                int at = page * LINES_PER_PAGE + i;
                if (at >= static_cast<int>(lines.size())) break;
                auto const& line = lines[static_cast<size_t>(at)];
                bool heading = line.size() < 8 && line.rfind('v', 0) == 0;
                addLabel(line.c_str(), heading ? synca::fontDisplay() : synca::fontBody(), areaX + 8.f, m_h - 66.f - i * 21.f,
                    heading ? 0.42f : 0.62f, heading ? ccColor3B { 255, 238, 249 } : ccColor3B { 224, 196, 236 }, true, 0.f);
            }
            return;
        }

        for (int i = 0; i < ROWS_PER_PAGE; ++i) {
            int at = page * ROWS_PER_PAGE + i;
            if (at >= static_cast<int>(t.rows.size())) break;
            Row& row = t.rows[static_cast<size_t>(at)];
            float cy = m_h - 66.f - i * 36.f;
            Widgets w;
            w.row = &row;
            if (row.kind == Row::Kind::Header) {
                addLabel(row.label.c_str(), synca::fontDisplay(), areaX + 6.f, cy, 0.36f, { 255, 190, 230 }, true, areaW - 12.f);
                t.widgets[static_cast<size_t>(page)].push_back(w);
                continue;
            }
            if (row.kind == Row::Kind::Button) {
                auto* item = plateButton(row.label.c_str(), areaW, 32.f, false, menu_selector(MobileMenu::onAction), addAction([this, &row] { runRow(row); }));
                item->setPosition({ areaX + areaW / 2.f, cy });
                menu->addChild(item);
                t.widgets[static_cast<size_t>(page)].push_back(w);
                continue;
            }
            if (auto* plate = gelPanelFlat(areaW, 32.f, ccc4(30, 14, 44, 255), 11.f, false)) {
                plate->setPosition({ areaX + areaW / 2.f, cy });
                node->addChild(plate, 1);
            }
            addLabel(row.label.c_str(), synca::fontDisplay(), areaX + 10.f, cy, 0.38f, { 255, 238, 249 }, true, areaW - 150.f);
            if (row.kind == Row::Kind::Toggle) {
                auto* item = toggleButton(62.f, 26.f, addAction([this, &row] { runRow(row); }), w.body);
                item->setPosition({ areaX + areaW - 38.f, cy });
                menu->addChild(item);
            }
            else {
                auto* minus = plateButton("-", 30.f, 26.f, false, menu_selector(MobileMenu::onAction),
                    addAction([this, &row] { if (row.change) row.change(-1); afterChange(row); }), 0.6f);
                minus->setPosition({ areaX + areaW - 124.f, cy });
                menu->addChild(minus);
                auto* plus = plateButton("+", 30.f, 26.f, false, menu_selector(MobileMenu::onAction),
                    addAction([this, &row] { if (row.change) row.change(1); afterChange(row); }), 0.6f);
                plus->setPosition({ areaX + areaW - 22.f, cy });
                menu->addChild(plus);
                w.value = addLabel("", synca::fontDisplay(), areaX + areaW - 73.f, cy, 0.34f, { 255, 214, 128 }, false, 70.f);
            }
            t.widgets[static_cast<size_t>(page)].push_back(w);
        }
    }

    void runRow(Row& row) {
        if (row.press) row.press();
        afterChange(row);
    }

    void afterChange(Row& row) {
        if (row.rebuildsMenu) {
            reopenMenuLater();
            return;
        }
        refreshPage();
    }

    void refreshPage() {
        auto& t = m_tabs[static_cast<size_t>(m_tab)];
        if (t.text || m_pageIndex >= static_cast<int>(t.widgets.size())) return;
        for (auto& w : t.widgets[static_cast<size_t>(m_pageIndex)]) {
            if (!w.row) continue;
            if (w.row->kind == Row::Kind::Toggle) {
                showToggle(w.body, w.row->on && w.row->on());
            }
            else if (w.row->kind == Row::Kind::Stepper && w.value && w.row->value) {
                std::string text = w.row->value();
                if (text != w.value->getString()) {
                    w.value->setString(text.c_str());
                    w.value->limitLabelWidth(70.f, 0.34f, 0.2f);
                }
            }
        }
    }

    void showPage() {
        ensureTab(m_tab);
        auto& t = m_tabs[static_cast<size_t>(m_tab)];
        m_pageIndex = std::clamp(m_pageIndex, 0, t.pageCount - 1);
        for (auto& other : m_tabs) {
            for (auto* page : other.pages) {
                if (page) page->setVisible(false);
            }
        }
        if (!t.pages[static_cast<size_t>(m_pageIndex)]) buildPage(m_tab, m_pageIndex);
        t.pages[static_cast<size_t>(m_pageIndex)]->setVisible(true);
        refreshPage();
        for (int i = 0; i < TABS; ++i) {
            bool selected = i == m_tab;
            if (m_tabLit[static_cast<size_t>(i)]) m_tabLit[static_cast<size_t>(i)]->setVisible(selected);
            if (m_tabDim[static_cast<size_t>(i)]) m_tabDim[static_cast<size_t>(i)]->setVisible(!selected);
        }
        if (m_footer) m_footer->setVisible(t.pageCount > 1);
        if (m_pageLabel) m_pageLabel->setString(fmt::format("{} / {}", m_pageIndex + 1, t.pageCount).c_str());
    }

    void onAction(CCObject* sender) {
        int index = sender->getTag() - ACTION_BASE;
        if (index >= 0 && index < static_cast<int>(m_actions.size())) {
            auto action = m_actions[static_cast<size_t>(index)];
            if (action) action();
        }
    }

    void onTab(CCObject* sender) {
        int tab = sender->getTag() - TAB_BASE;
        if (tab < 0 || tab >= TABS || tab == m_tab) return;
        m_tab = tab;
        m_pageIndex = 0;
        Mod::get()->setSavedValue("studio-mobile-tab", static_cast<int64_t>(tab));
        showPage();
    }

    void onPageStep(CCObject* sender) {
        auto& t = m_tabs[static_cast<size_t>(m_tab)];
        int dir = sender->getTag() == 1 ? 1 : -1;
        m_pageIndex = (m_pageIndex + dir + t.pageCount) % t.pageCount;
        showPage();
    }

    void onCloseButton(CCObject*) { close(); }

    void reopenMenuLater() {
        int tab = m_tab;
        int page = m_pageIndex;
        queueInMainThread([tab, page] {
            if (s_instance) s_instance->close();
            MobileMenu::open();
            if (s_instance) {
                s_instance->m_tab = tab;
                s_instance->m_pageIndex = page;
                s_instance->showPage();
            }
        });
    }

public:
    static bool gameplayBlocksMenu() {

        auto* layer = GameManager::get()->m_playLayer;
        return layer && !layer->m_isPaused;
    }

    static void open() {
        if (s_instance) {
            s_instance->close();
            return;
        }
        if (gameplayBlocksMenu()) return;
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene) return;
        auto* layer = new MobileMenu();
        if (layer->initWithColor(ccc4(8, 4, 18, 200)) && layer->setup()) {
            layer->autorelease();
            s_instance = layer;
            scene->addChild(layer, 9999);
        }
        else {
            delete layer;
        }
    }

    void close() {
        s_instance = nullptr;
        this->unscheduleAllSelectors();
        this->removeFromParentAndCleanup(true);
        wakeSyncaButton();
        wakeFloatButton();
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 3, true);
    }

    bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }

    void keyBackClicked() override { close(); }

    bool setup() {
        auto win = CCDirector::get()->getWinSize();
        m_w = std::min(win.width - 30.f, 540.f);
        m_h = std::min(win.height - 10.f, 310.f);
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);

        m_tabs = {
            { "BASIC", basicRows }, { "SMART", smartRows }, { "VISUAL", visualRows }, { "MODES", modeRows }, { "ORBS", orbRows },
            { "ASSIST", assistRows }, { "GAP", gapRows }, { "LATE", lateRows }, { "STUDIO", studioRows }, { "CHANGELOG", {}, true }, { "SOCIALS", socialRows },
        };

        m_root = CCNode::create();
        m_root->setContentSize({ m_w, m_h });
        m_root->setPosition({ win.width / 2.f - m_w / 2.f, win.height / 2.f - m_h / 2.f });
        this->addChild(m_root);

        if (auto* panel = gelPanel(m_w, m_h, ccc4(34, 16, 39, 255), 22.f, true)) {
            panel->setPosition({ m_w / 2.f, m_h / 2.f });
            m_root->addChild(panel, 0);
        }
        // v1.79.0 SAKURA GLASS: light drifting in the glass, blossom sprays on two corners, a star
        synca::kit::liquidSheen(m_root, m_w, m_h, 22.f);
        synca::kit::sakuraCorners(m_root, m_w, m_h, 112.f, synca::kit::CORNER_TR | synca::kit::CORNER_BL, 0.3f, 1);
        synca::kit::sparkleStar(m_root, { 8.f, m_h - 6.f }, 24.f, 0.6f, 4);
        synca::kit::kitFrame(m_root, m_w, m_h, 3, 2, -3.f, true);   // v1.80.0 the kit's hand-drawn neon frame
        if (auto* title = synca::brand::word(92.f)) {
            title->setAnchorPoint({ 0.f, 0.5f });
            title->setPosition({ 22.f, m_h - 22.f });
            m_root->addChild(title, 3);
        }
        auto* version = synca::trLabel(Mod::get()->getVersion().toVString().c_str(), synca::fontBody());
        version->setScale(0.6f);
        version->setAnchorPoint({ 0.f, 0.5f });
        version->setColor({ 198, 155, 187 });
        version->setPosition({ 122.f, m_h - 24.f });
        m_root->addChild(version, 3);

        m_pagesLayer = CCNode::create();
        m_root->addChild(m_pagesLayer, 5);

        m_fixedMenu = CCMenu::create();
        m_fixedMenu->setPosition({ 0.f, 0.f });
        m_root->addChild(m_fixedMenu, 8);
        auto* closeButton = plateButton("X", 34.f, 28.f, false, menu_selector(MobileMenu::onCloseButton), 0, 0.5f);
        closeButton->setPosition({ m_w - 28.f, m_h - 22.f });
        m_fixedMenu->addChild(closeButton);

        m_tabLit.assign(TABS, nullptr);
        m_tabDim.assign(TABS, nullptr);
        for (int i = 0; i < TABS; ++i) {
            float tabY = m_h - 50.f - i * 25.f;
            auto* body = CCNode::create();
            body->setContentSize({ 114.f, 22.f });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            auto* dim = plateBody(m_tabs[static_cast<size_t>(i)].name, 114.f, 22.f, false, 0.36f);
            dim->setPosition({ 57.f, 11.f });
            body->addChild(dim);
            auto* lit = plateBody(m_tabs[static_cast<size_t>(i)].name, 114.f, 22.f, true, 0.36f);
            lit->setPosition({ 57.f, 11.f });
            body->addChild(lit);
            m_tabLit[static_cast<size_t>(i)] = lit;
            m_tabDim[static_cast<size_t>(i)] = dim;
            auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(MobileMenu::onTab));
            item->setTag(TAB_BASE + i);
            item->setPosition({ 76.f, tabY });
            m_fixedMenu->addChild(item);
        }

        m_footer = CCNode::create();
        m_root->addChild(m_footer, 9);
        auto* footerMenu = CCMenu::create();
        footerMenu->setPosition({ 0.f, 0.f });
        m_footer->addChild(footerMenu);
        float areaX = 142.f;
        float areaW = m_w - areaX - 14.f;
        auto* prev = plateButton("<", 40.f, 26.f, false, menu_selector(MobileMenu::onPageStep), 0, 0.55f);
        prev->setPosition({ areaX + areaW / 2.f - 56.f, 24.f });
        footerMenu->addChild(prev);
        auto* next = plateButton(">", 40.f, 26.f, false, menu_selector(MobileMenu::onPageStep), 1, 0.55f);
        next->setPosition({ areaX + areaW / 2.f + 56.f, 24.f });
        footerMenu->addChild(next);
        m_pageLabel = synca::trLabel("1 / 1", synca::fontDisplay());
        m_pageLabel->setScale(0.38f);
        m_pageLabel->setColor({ 198, 155, 187 });
        m_pageLabel->setPosition({ areaX + areaW / 2.f, 24.f });
        m_footer->addChild(m_pageLabel);

        m_tab = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("studio-mobile-tab", 0)), 0, TABS - 1);
        showPage();
        return true;
    }
};

}

void openMobileMenu() {
    MobileMenu::open();
}

bool mobileMenuBlockedByGameplay() {
    return MobileMenu::gameplayBlocksMenu();
}

}
