// THE ALPHA'S TABS (v1.52.0): Presets, Releases, Engine, Level, Experimental, Interface, Click Sync and Stage Bands, built from one list of
// rows each. A row is a section title, a note, a switch, a number with - and +, a row of buttons, or the theme swatches. A key that starts
// with @ is one of Synca's saved values, ! a mod setting shown the other way round, anything else a mod setting.

namespace {

enum class PK { Header, Note, Toggle, Int, Choice, Button, Themes, Effects, Status };

struct PageEntry {
    PK kind;
    char const* label;
    char const* key = nullptr;
    bool defBool = false;
    int defInt = 0, minV = 0, maxV = 100, step = 1;
    int action = 0;
    char const* choices = nullptr;   // PK::Choice: the names of the values minV, minV + 1 ... with a | between them
};

// buttons (PK::Button action ids)
enum PageAction {
    PA_BUILTIN0 = 1, PA_BUILTIN1, PA_BUILTIN2, PA_BUILTIN3, PA_ASSIST0, PA_ASSIST1, PA_ASSIST2, PA_CONFIGS, PA_COPY,
    PA_PASTE, PA_UNDO, PA_CHECK, PA_FORGET, PA_RESCAN, PA_LANGUAGE, PA_MACRO, PA_FOLDER, PA_BUILTIN_PERF,
    PA_CS_PACKS, PA_CS_PACK_NEXT, PA_MYCONFIG, PA_MYCONFIG_SAVE,
    PA_MC_RECORD, PA_MC_PLAY, PA_MC_SAVE, PA_MC_LOAD, PA_MC_CLEAR, PA_MC_FOLDER, PA_MC_GHOST, PA_MC_EDITOR, PA_RENDER_START, PA_RENDER_FOLDER, PA_MC_WINDOW, PA_THEMES,
    PA_BAND_FROM = 100, PA_BAND_TO = 200, PA_BAND_CLEAR = 300
};

#define T(label, key, def) PageEntry { PK::Toggle, label, key, def }
#define N(label, key, def, lo, hi, st) PageEntry { PK::Int, label, key, false, def, lo, hi, st }
#define B(label, id) PageEntry { PK::Button, label, nullptr, false, 0, 0, 0, 1, id }
#define H(label) PageEntry { PK::Header, label }
#define NOTE(label) PageEntry { PK::Note, label }
#define C(label, key, def, last, names) PageEntry { PK::Choice, label, key, false, def, 0, last, 1, 0, names }
#define S(which) PageEntry { PK::Status, "", nullptr, false, 0, 0, 0, 1, which }

std::vector<PageEntry> const& pageEntries(int tab) {
    static std::vector<PageEntry> empty;
    static std::vector<PageEntry> presets = {
        H("My config"), B("My config (DD3V)", PA_MYCONFIG), B("Save my setup as My config", PA_MYCONFIG_SAVE),
        NOTE("The setup the mod's maker plays with: every buffer, orb, release and assist setting. SAVE keeps yours there."),
        H("Buffer presets"), B("Safe", PA_BUILTIN0), B("Balanced", PA_BUILTIN1), B("Aggressive", PA_BUILTIN2), B("Performance", PA_BUILTIN3),
        NOTE("Whole setups: gamemode and orb windows and releases. The spam assist keeps its own level."),
        H("Spam assist only"), B("Safe", PA_ASSIST0), B("Aggressive", PA_ASSIST1), B("Full", PA_ASSIST2),
        NOTE("The level of the spam assist in every gamemode. Your buffer windows stay as they are."),
        H("Saved setups"), B("Configs", PA_CONFIGS), B("Copy setup code", PA_COPY), B("Paste setup code", PA_PASTE),
        B("Undo last preset", PA_UNDO),
    };
    // MACRO 2.0, milestone 1 (macro_session.cpp): record, play, save, load. The lines marked S are live text.
    static std::vector<PageEntry> releases = {
        H("Macro"), B("Open the macro window (F3)", PA_MC_WINDOW),
        NOTE("The bot has its own window now (record, play, editor, speedhack, TPS, frame stepper, guide, render). This tab keeps the same controls."),
        S(1), S(2), S(3),
        B("Record / stop", PA_MC_RECORD), B("Play / stop", PA_MC_PLAY), B("Save", PA_MC_SAVE),
        B("Load next", PA_MC_LOAD), B("Clear", PA_MC_CLEAR), B("Macros folder", PA_MC_FOLDER),
        H("Ghost (whole macro)"), S(5), B("Ghost test", PA_MC_GHOST), B("Open editor", PA_MC_EDITOR),
        NOTE("The ghost plays the loaded macro through this level with the game's own physics, from your icons at 0%, and says where it dies. Play the level from 0% once first."),
        NOTE("The editor shows the macro's path, its clicks, the orbs and portals; the ghost runs again after every edit. AUTOFIX moves the clicks before the death."),
        N("AutoFix range (steps)", "@mc-fix-range", 300, 1, 2000, 10),
        C("AutoFix direction", "@mc-fix-dir", 0, 2, "Both|Earlier|Later"),
        H("Click guide"),
        T("Click guide", "@guide-on", false),
        NOTE("The loaded macro's clicks on the level while you play it yourself: circles that close over 3 s onto where it pressed, a line through the spot, a lane at the top. Notes are sized by the click's measured window (editor: WINDOWS); a red ! = 2 ticks or less."),
        T("Approach circles", "@guide-circles", true), T("Vertical line", "@guide-line", true), T("Rhythm lane", "@guide-lane", true),
        N("Snap: an early press waits for the macro's step (ticks, 0 = off)", "@guide-snap", 0, 0, 12, 1),
        T("Let go at the macro's release", "@guide-letgo", false),
        H("Render (internal recorder)"),
        S(7), S(8),
        B("Render from 0% / stop", PA_RENDER_START), B("Renders folder", PA_RENDER_FOLDER),
        C("Video size", "@render-preset", 1, 4, "Window|1080p|1440p|4K|8K"),
        N("Render FPS", "@render-fps", 60, 24, 240, 6),
        N("Bitrate (Mbps)", "@render-bitrate", 40, 1, 400, 5),
        T("Include audio", "@render-audio", true),
        T("Play the loaded macro while rendering", "@render-play-macro", true),
        N("Seconds after the end", "@render-after-end", 3, 0, 30, 1),
        T("Leave the level when done", "@render-leave", false),
        NOTE("Windows' own encoder (nothing to install): H.264 up to 4096 x 2304, HEVC past it (8K) if this PC has one. The second line above says what this PC really does: a size bigger than the game's window is scaled up, not real."),
        NOTE("Record and Play always start at 0%: pressed in the middle of a level, the level restarts by itself. F3 opens the macro window; MACRO in the pause menu does too."),
        NOTE("Practice builds ONE path: at every checkpoint the exact state of your icons is kept; a respawn puts it back and drops what came after the checkpoint. Leaving the level keeps a copy in macros2/autosave."),
        NOTE("Playback compares your icon with the recorded path every step: the first step it leaves the path is written to the log (DRIFT), with how far after a practice respawn it came."),
        H("While recording or playing"), T("Turn the mod's input buffer off", "@mc-buffer-off", true),
        NOTE("The macro is your clicks as they are (no buffer, no assists). Your stage comes back when the recording / playback ends."),
        T("Turn Click Between Frames off", "@mc-disable-cbf", true),
        NOTE("CBF moves clicks between physics steps; a macro is played on the steps. Your CBF setting comes back when it ends."),
        C("What is kept", "@mc-source", 0, 2, "The game's|My fingers|Both"),
        NOTE("The game's: what it got after the buffer (played back). My fingers: your own clicks (played back). Both: both are kept, the game's are played back."),
        H("Timing (measured)"), S(4),
    };
    // v1.53.0: only settings that no other tab has (the duplicates were removed: smart prediction, robust saves, wave look, path follow,
    // planner, level memory, more time at deaths, heatmap, learn movers, explain inputs, death log are on their own tabs already)
    static std::vector<PageEntry> engine = {
        H("Prediction"),
        T("Full ghost state", "full-ghost-state", true), T("Predict through portals", "predict-through-portals", true),
        T("Assume orb hits", "orb-assume-hit", true), T("Try both orb choices", "orb-try-both", true),
        T("Ignore hazards you touch", "ignore-touching-hazards", true), T("Auto budget", "auto-budget", true),
        H("Saves"), T("Best-effort saves", "best-effort-buffer", true),
        H("Look-ahead"), N("Ground look (ticks)", "ground-horizon", 130, 30, 480, 10),
        H("This level"), T("Settings per level", "per-level-settings", false), B("Forget this level", PA_FORGET),
        NOTE("Forget clears what the mod learned on the level you are in."),
    };
    static std::vector<PageEntry> level = {};
    // LATE CLICK RESCUE (late_save.cpp): its own tab since v1.0.19 (it was in the macro window)
    static std::vector<PageEntry> lateClick = {
        H("Late click rescue"), T("Late click rescue", "@late-rescue-on", false), S(6),
        NOTE("A late press that would kill you: the wave climbs steeper until it is safe, the other gamemodes press a few ticks earlier."),
        T("Fix an early release too", "@late-early-release", true), T("Smooth move after a rescue", "@late-glide", true),
        T("Show rescues on the level", "@late-rescue-show", true),
        H("How far back (ticks)"),
        N("Cube", "@late-limit-cube", 6, 0, 16, 1), N("Ship", "@late-limit-ship", 4, 0, 16, 1), N("Ball", "@late-limit-ball", 4, 0, 16, 1),
        N("UFO", "@late-limit-ufo", 4, 0, 16, 1), N("Wave", "@late-limit-wave", 4, 0, 16, 1), N("Robot", "@late-limit-robot", 6, 0, 16, 1),
        N("Spider", "@late-limit-spider", 4, 0, 16, 1), N("Swing", "@late-limit-swing", 4, 0, 16, 1),
        NOTE("4 ticks = 1 frame. 0 = off for that gamemode."),
        H("Rescue limits"),
        N("Maximum (ticks)", "@late-limit-max", 10, 1, 16, 1), N("Must live past the hit (ticks)", "@late-past-death", 14, 4, 60, 2),
        N("Time budget (ms)", "@late-rescue-budget", 10, 1, 30, 1),
        NOTE("No gamemode goes past the maximum. More ticks past the hit: fewer rescues, but safer ones."),
    };
    static std::vector<PageEntry> experimental = {
        H("On the level (input trail)"),
        T("Trail: hitboxes", "@late-trail-hitbox", false), NOTE("Your hitbox every tick: green while you hold, red while you do not."),
        T("Trail: clicks and releases", "@late-trail-clicks", false), NOTE("White circle = where you pressed, white square = where you released."),
        T("Trail: path", "@late-trail-path", false),
        NOTE("Blue rings = your path, every tick."),
        H("On the level"),
        T("Death warning (click / release)", "@death-warning", false), NOTE("A CLICK! or RELEASE! tag over your icon when what you hold now dies within 20 ticks and the other input lives. It never clicks."),
        T("Showcase mode (hide the visuals)", "@showcase-mode", false), NOTE("Hides every visual in the level: path, trails, guide, stepper HUD, watermark, panel, dots."),
        H("Brain"), T("Explain every death", "@explain-deaths", false), T("Show it on screen", "@explain-deaths-screen", false),
        NOTE("Every death: where, in which gamemode, what killed you and whether you were holding; in the log, and on screen for 4 s."),
        H("Replay ghost"), T("Replay ghost (best attempt)", "@replay-ghost", false), N("Ghost opacity", "@replay-ghost-opacity", 90, 10, 100, 10),
        NOTE("Your furthest attempt this session runs beside you as a see-through icon."),
        H("Debug"), T("Performance log", "perf-log", false), T("Drift check", "drift-check", false),
        T("Hide all messages", "@hide-messages", true), NOTE("On: the mod shows no pop-ups at all (warnings, saved, drift ...). They still go to the log."),
    };
    // the themes, effects, HUD, setup, startup animation and wheel come from the studio page's sections (studioPartsFor)
    static std::vector<PageEntry> iface = {
        H("Menu"), T("Menu sounds", "@studio-menu-sfx", true),
    };
    // CLICK SYNC (v1.54.0, clicksync.cpp): the alpha's page
    static std::vector<PageEntry> clickSync = {
        H("What gets saved"),
        C("Video size", "@clip-size", 1, 3, "720p|1080p|1440p|Window"), N("Pictures a second", "@clip-fps", 60, 30, 120, 30),
        C("Quality", "@clip-quality", 1, 2, "Small file|Good|Best"), N("Longest recording (minutes)", "@clip-minutes", 20, 1, 60, 1),
        T("Stop when I leave the level", "@clip-stop-leave", false), T("REC sign on the screen", "@clip-badge", true),
        NOTE("The sign is only for you: it is not in the video."),
        H("Sound in the video"),
        T("Record my microphone", "@clip-mic", true), T("My voice and the room", "@clip-voice", true),
        N("Microphone volume (%)", "@clip-mic-volume", 100, 0, 300, 10), N("Game volume (%)", "@clip-game-volume", 100, 0, 150, 10),
        N("Click length (ms)", "@clip-click-ms", 110, 40, 300, 10),
        NOTE("Voice and room off: only your clicks are left. The click length is how much sound moves with each click."),
        H("Click sounds in the game"), T("Play my click sounds", "@cs-game-clicks", false),
        N("Click sound length (ms)", "@cs-length", 180, 30, 400, 10), N("Click sound volume (%)", "@cs-volume", 100, 0, 200, 10),
        B("Click packs folder", PA_CS_PACKS), B("Next click pack", PA_CS_PACK_NEXT),
        NOTE("You hear each click when the game takes it: from a ZCB click pack (a folder with clicks and releases), or from your own microphone without one. Quiet while a video is recorded."),
    };
    static std::vector<PageEntry> bands = [] {
        std::vector<PageEntry> v = { H("Stage bands"), T("Switch the stage by level percent", "@studio-progress-stage-bands", false),
            N("Stage outside the bands", "@studio-progress-base-stage", 6, 0, STAGE_COUNT - 1, 1) };
        static constexpr char const* START[PROGRESS_BANDS] = { "@studio-band1-start", "@studio-band2-start", "@studio-band3-start", "@studio-band4-start" };
        static constexpr char const* END[PROGRESS_BANDS] = { "@studio-band1-end", "@studio-band2-end", "@studio-band3-end", "@studio-band4-end" };
        static constexpr char const* STAGE[PROGRESS_BANDS] = { "@studio-band1-stage", "@studio-band2-stage", "@studio-band3-stage", "@studio-band4-stage" };
        static constexpr char const* NAMES[PROGRESS_BANDS] = { "Band 1", "Band 2", "Band 3", "Band 4" };
        for (int i = 0; i < 4; ++i) {   // (only for the search: the Stage bands page builds its own cards, up to ten)
            v.push_back(H(NAMES[i]));
            v.push_back(N("Stage", STAGE[i], 0, 0, STAGE_COUNT - 1, 1));
            v.push_back(N("From %", START[i], 0, 0, 99, 1));
            v.push_back(N("To %", END[i], 0, 0, 100, 1));
            v.push_back(B("From here", PA_BAND_FROM + i));
            v.push_back(B("To here", PA_BAND_TO + i));
        }
        return v;
    }();
    // v1.66.0 HOME: QUICK SETTINGS, only real settings (each row is the same setting as on its own tab)
    static std::vector<PageEntry> home = {
        H("Input"),
        N("TPS", "tps", 240, 240, 1000, 10),
        T("Click Between Frames sync", "cbf-sync", true),
        T("Orb / pad / portal prediction", "smart-prediction", true),
        H("Features"),
        T("Ship: buffer inputs", "ship-buffer", true),
        T("Predict moving hazards", "predict-moving-objects", false),
        T("Late click rescue", "@late-rescue-on", false),
        T("Best-effort buffer", "best-effort-buffer", true),
        H("Recorder"),
        N("Recording FPS", "@render-fps", 60, 24, 240, 6),
        C("Video size", "@render-preset", 1, 4, "Window|1080p|1440p|4K|8K"),
#ifdef SYNCA_GD2091
        H("Geode"),
        T("Hide from Geode's mod list", "@hide-from-modlist", false),
        NOTE("The mod keeps working, only its entry in Geode's list goes. It works at once, also while the list is open. This menu still opens with its key."),
#ifdef GEODE_IS_WINDOWS
        T("Hide in the mods folder", "@hide-in-folder", false),
        NOTE("The mod's file in geode/mods becomes a hidden file. It still loads. To see it: Explorer > View > Show > Hidden items."),
#endif
#endif
        H("Open"),
        B("Macro window", PA_MC_WINDOW), B("Macro editor", PA_MC_EDITOR), B("Themes", PA_THEMES),
        NOTE("The STAGE of the buffer is at the top right; every other setting has its own page in the row of tabs."),
    };
    switch (tab) {
        case 22: return home;
        case 14: return presets;
        case 15: return releases;
        case 16: return engine;
        case 17: return level;
        case 18: return experimental;
        case 19: return iface;
        case 20: return clickSync;
        case 21: return bands;
        case 23: return lateClick;
        default: return empty;
    }
}

#undef T
#undef N
#undef B
#undef H
#undef NOTE
#undef S
#undef C

bool pageBool(PageEntry const& e) {
    std::string key = e.key ? e.key : "";
    if (key.empty()) return false;
    if (key[0] == '@') return Mod::get()->getSavedValue<bool>(key.substr(1), e.defBool);
    if (key[0] == '!') return !Mod::get()->getSettingValue<bool>(key.substr(1));
    return Mod::get()->getSettingValue<bool>(key);
}

void pageSetBool(PageEntry const& e, bool value) {
    std::string key = e.key ? e.key : "";
    if (key.empty()) return;
    if (key[0] == '@') Mod::get()->setSavedValue(key.substr(1), value);
    else if (key[0] == '!') Mod::get()->setSettingValue<bool>(key.substr(1), !value);
    else Mod::get()->setSettingValue<bool>(key, value);
}

int pageInt(PageEntry const& e) {
    std::string key = e.key ? e.key : "";
    if (key.empty()) return 0;
    if (key[0] == '@') return static_cast<int>(Mod::get()->getSavedValue<int64_t>(key.substr(1), e.defInt));
    return static_cast<int>(Mod::get()->getSettingValue<int64_t>(key));
}

void pageSetInt(PageEntry const& e, int value) {
    std::string key = e.key ? e.key : "";
    value = std::clamp(value, e.minV, e.maxV);
    if (key.empty()) return;
    if (key[0] == '@') Mod::get()->setSavedValue<int64_t>(key.substr(1), value);
    else Mod::get()->setSettingValue<int64_t>(key, value);
}

// everything that reads these values, read again
void pageApply() {
    readSettings();
    applyStage();
    studioReadSettings();
    synca::late::load();
    synca::mc::guide::load();
    synca::render::load();
    synca::mc::updateEnvironment();
    synca::clicksync::load();
    synca::clip::load();
    synca::features::load();
    synca::updater::hideFile();
    refreshWatermark();
    if (auto* layer = GameManager::get()->m_playLayer) updateProgressStageBand(layer);
}

// the Macro tab's live lines (S(n)): rebuilt with the page, and every 0.15 s while it is open (onFastRefresh)
std::string statusText(int which) {
    switch (which) {
        case 1: return synca::mc::stateLine();
        case 2: return synca::mc::macroLine();
        case 3: return synca::mc::messageLine();
        case 4: return synca::mc::timingLine();
        case 5: return synca::mc::ghostLine();
        case 6: return synca::late::statusLine();
        case 7: return synca::render::status();
        case 8: return synca::render::support();
        default: return {};
    }
}

// (a note's height is only guessed here, for the page's length: flowCards measures the real one)
float noteRow(char const* text) { return 24.f + 12.f * static_cast<float>(std::strlen(text) / 60); }
float pageRowHeight(PageEntry const& e) {
    switch (e.kind) {
        case PK::Header: return 34.f;
        case PK::Note: return noteRow(e.label) + 4.f;
        case PK::Status: return 26.f;
        case PK::Themes: return 52.f;
        case PK::Effects: return 40.f;
        default: return 38.f;
    }
}

} // namespace

float BufferMenu::genericPageHeight(int tab) {
    auto const& list = pageEntries(tab);
    float h = 170.f;
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].kind == PK::Button && i > 0 && list[i - 1].kind == PK::Button) {
            // buttons share rows of three
            size_t first = i;
            while (first > 0 && list[first - 1].kind == PK::Button) --first;
            if ((i - first) % 3 != 0) continue;
        }
        h += pageRowHeight(list[i]);
    }
    return std::max(MENU_HEIGHT, h + 60.f);
}

void BufferMenu::buildGenericPage(int tab) {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PAD_L = 890.f;
    constexpr float TOGGLE_X = 1122.f;
    float pageHeight = pageHeightFor(tab);
    auto pagePoint = [&](float x, float y) { return CCPoint { x - CONFIG_PANEL_X + SETTINGS_W / 2.f, pageHeight - y }; };
    auto const& list = pageEntries(tab);
    float y = 150.f;
    int rowIndex = 0;
    size_t i = 0;
    while (i < list.size()) {
        auto const& e = list[i];
        int tagBase = static_cast<int>(i);
        if (e.kind == PK::Header) {
            y += 12.f;
            auto* label = synca::trLabel(e.label, synca::fontTitle());   // (the card's title: markCard takes it off the page)
            label->setPosition(pagePoint(912.f, y));
            m_customPage->addChild(label, 1);
            {
                // v1.66.1: an icon before each section name (by what it is about)
                std::string name = synca::lowerAscii(e.label);
                int ic = synca::uiart::IC_SPARK;
                auto has = [&](char const* w) { return name.find(w) != std::string::npos; };
                if (has("rescue") || has("how far back")) ic = synca::uiart::IC_RESCUE;
                else if (has("input") || has("buffer")) ic = synca::uiart::IC_BASIC;
                else if (has("record") || has("render")) ic = synca::uiart::IC_MACRO;
                else if (has("saved") && has("what")) ic = synca::uiart::IC_DISPLAY;
                else if (has("open") || has("config") || has("setup")) ic = synca::uiart::IC_CONFIG;
                else if (has("macro") || has("ghost")) ic = synca::uiart::IC_MACRO;
                else if (has("predict") || has("engine")) ic = synca::uiart::IC_ENGINE;
                else if (has("click") || has("sound")) ic = synca::uiart::IC_CLICKSYNC;
                else if (has("theme") || has("look")) ic = synca::uiart::IC_THEMES;
                else if (has("level")) ic = synca::uiart::IC_LEVEL;
                else if (has("preset")) ic = synca::uiart::IC_PRESETS;
                else if (has("band") || has("stage")) ic = synca::uiart::IC_BANDS;
                markCard(label, ic);
            }
            y += 22.f;
            ++i;
            continue;
        }
        if (e.kind == PK::Status) {
            // a live line (the Macro tab): built from the current state each time the page is drawn
            std::string text = statusText(e.action);
            auto* line = CCLabelBMFont::create(text.c_str(), synca::fontBody());
            line->limitLabelWidth(CARD_W - 16.f, 1.f, 0.4f);
            line->setColor(e.action == 1 ? ccColor3B { 255, 220, 120 } : ccColor3B { 230, 240, 250 });
            line->setPosition(pagePoint(CARD_X, y - 4.f));
            m_customPage->addChild(line, 1);
            m_statusLines.push_back({ line, e.action });
            y += 22.f;
            ++i;
            continue;
        }
        if (e.kind == PK::Note) {
            pageNote(e.label, pagePoint(PAD_L, y - 10.f));
            y += noteRow(e.label);
            ++i;
            continue;
        }
        if (e.kind == PK::Themes) {
            y += 22.f;
            if (auto* plate = gelPanel(CARD_W, 46.f, ccc4(52, 24, 53, 255), 10.f)) {
                plate->setPosition(pagePoint(CARD_X, y));
                m_customPage->addChild(plate, -1);
            }
            for (int t = 0; t < THEME_COUNT; ++t) {
                constexpr float SIZE = 30.f;
                auto* normal = themeSwatch(t, SIZE, t == studio.themeIndex);
                auto* item = CCMenuItemSpriteExtra::create(normal, this, menu_selector(BufferMenu::onTheme));
                item->setTag(100 + t);
                item->setContentSize({ SIZE, SIZE });
                normal->setPosition({ SIZE / 2.f, SIZE / 2.f });
                item->setPosition(pagePoint(CARD_X - 3.f * 38.f + 38.f * t, y));
                m_customMenu->addChild(item);
            }
            y += 30.f;
            ++i;
            continue;
        }
        if (e.kind == PK::Effects) {
            y += 18.f;
            static constexpr char const* FX[3] = { "CLEAN", "NORMAL", "FULL" };
            for (int k = 0; k < 3; ++k) {
                auto* item = actionItem(FX[k], menu_selector(BufferMenu::onFxLevel), k, 86.f, 26.f,
                    studio.fxLevel == k ? ccc4(204, 56, 172, 255) : ccc4(66, 26, 62, 255));
                item->setPosition(pagePoint(CARD_X - 92.f + 92.f * k, y));
                m_customMenu->addChild(item);
            }
            y += 22.f;
            ++i;
            continue;
        }
        if (e.kind == PK::Button) {
            // up to three buttons side by side
            size_t end = i;
            while (end < list.size() && list[end].kind == PK::Button && end - i < 3) ++end;
            int count = static_cast<int>(end - i);
            float w = (CARD_W - 8.f * (count - 1)) / count;
            y += 18.f;
            for (int k = 0; k < count; ++k) {
                auto const& b = list[i + k];
                auto* item = actionItem(b.label, menu_selector(BufferMenu::onGenericAction), b.action, w, 28.f, ccc4(66, 26, 62, 255));
                item->setPosition(pagePoint(CARD_X - CARD_W / 2.f + w / 2.f + (w + 8.f) * k, y));
                m_customMenu->addChild(item);
            }
            y += 20.f;
            i = end;
            continue;
        }
        // a switch or a number: a row on its plate
        y += 18.f;
        if (auto* plate = rowDivider(CARD_W, 32.f)) {   // v1.81.0 no box round the row (the kit)
            plate->setPosition(pagePoint(CARD_X, y));
            m_customPage->addChild(plate, -1);
        }
        auto* label = synca::trLabel(e.label, synca::fontDisplay());
        label->setAnchorPoint({ 0.f, 0.5f });
        synca::fitLabel(label, e.kind == PK::Toggle ? 176.f : e.kind == PK::Choice ? 108.f : 122.f, 29.f, 0.54f, 0.34f, false);
        label->setColor({ 215, 234, 243 });
        label->setPosition(pagePoint(PAD_L, y));
        m_customPage->addChild(label, 1);
        // v1.81.0 the kit's (i) after the name: it opens this page's help
        if (auto* info = synca::kit::artSprite("fxart-icon-info.png", 13.f)) {
            info->setColor(synca::themeColor({ 236, 200, 255 }));
            auto* item = CCMenuItemSpriteExtra::create(info, this, menu_selector(BufferMenu::onHelp));
            synca::motion::Hover::attach(item, 1.15f);
            item->setPosition(pagePoint(PAD_L + label->getScaledContentSize().width + 11.f, y));
            m_customMenu->addChild(item);
        }
        if (e.kind == PK::Toggle) {
            auto* t = toggleItem(tab * 1000 + tagBase, menu_selector(BufferMenu::onGenericToggle), pageBool(e), 56.f, 26.f);
            t->setPosition(pagePoint(TOGGLE_X, y));
            m_customMenu->addChild(t);
        }
        else if (e.kind == PK::Choice) {
            std::string names = e.choices ? e.choices : "";
            int value = std::clamp(pageInt(e), e.minV, e.maxV);
            for (int k = e.minV; k < value; ++k) names = names.find('|') == std::string::npos ? std::string() : names.substr(names.find('|') + 1);
            names = names.substr(0, names.find('|'));
            for (int dir : { -1, 1 }) {
                auto* arrow = arrowItem(dir, menu_selector(BufferMenu::onGenericStep), dir * (tab * 1000 + tagBase + 1), 24.f, 24.f);
                arrow->setPosition(pagePoint(dir < 0 ? 1036.f : 1142.f, y));
                m_customMenu->addChild(arrow);
            }
            if (auto* box = gelPanel(80.f, 22.f, ccc4(40, 16, 58, 235), 9.f, false)) {
                box->setPosition(pagePoint(1089.f, y));
                m_customPage->addChild(box, 1);
                synca::kit::kitFrame(box, 80.f, 22.f, 2, 5, 0.f);
            }
            auto* v = synca::trLabel(names, synca::fontDisplay());
            v->limitLabelWidth(72.f, 0.5f, 0.26f);
            v->setColor(synca::kit::numberColor());
            v->setPosition(pagePoint(1089.f, y));
            m_customPage->addChild(v, 1);
        }
        else {
            int value = pageInt(e);
            bool stage = e.key && std::string(e.key).find("stage") != std::string::npos;
            auto* minus = actionItem("-", menu_selector(BufferMenu::onGenericStep), -(tab * 1000 + tagBase + 1), 26.f, 24.f, ccc4(66, 26, 62, 255));
            auto* plus = actionItem("+", menu_selector(BufferMenu::onGenericStep), tab * 1000 + tagBase + 1, 26.f, 24.f, ccc4(66, 26, 62, 255));
            minus->setPosition(pagePoint(1052.f, y));
            plus->setPosition(pagePoint(1140.f, y));
            m_customMenu->addChild(minus);
            m_customMenu->addChild(plus);
            // v1.82.2: the value sits on its own dark box (it had none)
            if (stage) {
                if (auto* box = live::hexBar(58.f, 22.f)) {
                    box->setPosition(pagePoint(1096.f, y));
                    m_customPage->addChild(box, 1);
                }
                auto* v = synca::trLabel(bandStageName(value), synca::fontDisplay());
                v->limitLabelWidth(56.f, 0.5f, 0.28f);
                v->setColor(synca::kit::numberColor());
                v->setPosition(pagePoint(1096.f, y));
                m_customPage->addChild(v, 1);
            }
            else {
                // v1.63.0: the number itself is a field: click it to type a value, drag it left / right to change it (Shift: big steps)
                synca::ui::NumberSpec spec;
                spec.min = e.minV;
                spec.max = e.maxV;
                spec.step = std::max(1, e.step);
                spec.big = std::max(1, e.step) * 5.0;
                auto const* entry = &e;   // the page lists are static: the entry stays where it is
                auto* field = synca::ui::NumberField::create(spec, [entry] { return static_cast<double>(pageInt(*entry)); }, [entry](double v) {
                    pageSetInt(*entry, static_cast<int>(std::lround(v)));
                    pageApply();
                }, 58.f, 22.f, kCCMenuHandlerPriority - 2, synca::kit::numberColor());
                field->setFont(synca::fontDisplay(), 0.5f);
                field->setClip(m_customScroll);
                field->setPosition(pagePoint(1096.f, y));
                m_customPage->addChild(field, 2);
            }
        }
        y += 20.f;
        ++rowIndex;
        ++i;
    }
    m_genericEndY = y;
}

void BufferMenu::refreshStatusLines() {
    for (auto const& [line, which] : m_statusLines) {
        if (!line) continue;
        std::string text = statusText(which);
        if (text == line->getString()) continue;
        line->setString(text.c_str());
        bool wide = line->getTag() > 0;   // (a line that says how much room it has)
        line->limitLabelWidth(wide ? static_cast<float>(line->getTag()) : SETTINGS_W - 24.f, wide ? 1.4f : 1.f, 0.4f);
    }
}

void BufferMenu::keepScrollRebuild() {
    // the page is drawn again with its new values, and the list stays where you scrolled it
    float keep = m_customScroll ? m_customScroll->m_contentLayer->getPositionY() : 0.f;
    int tab = m_tab;
    this->retain();
    geode::queueInMainThread([self = this, keep, tab] {
        if (self->getParent() && self->m_tab == tab) {
            self->selectTab(tab);
            if (self->m_customScroll) self->m_customScroll->m_contentLayer->setPositionY(keep);
        }
        self->release();
    });
}

void BufferMenu::onGenericToggle(CCObject* sender) {
    int tag = sender->getTag();
    auto const& list = pageEntries(tag / 1000);
    size_t index = static_cast<size_t>(tag % 1000);
    if (index >= list.size()) return;
    pageSetBool(list[index], !pageBool(list[index]));
    pageApply();
    bool on = pageBool(list[index]);
    playUiSound(on ? "synca-ui-on.wav" : "synca-ui-off.wav");
    updateToggleVisual(typeinfo_cast<CCMenuItemSpriteExtra*>(sender), on);   // (the switch itself: the page need not be built again)
    paintSiteIcons();
}

void BufferMenu::onGenericStep(CCObject* sender) {
    int tag = sender->getTag();
    int dir = tag < 0 ? -1 : 1;
    tag = std::abs(tag) - 1;
    auto const& list = pageEntries(tag / 1000);
    size_t index = static_cast<size_t>(tag % 1000);
    if (index >= list.size()) return;
    auto const& e = list[index];
    pageSetInt(e, pageInt(e) + dir * e.step);
    pageApply();
    playUiSound("synca-ui-tick.wav");
    keepScrollRebuild();
}

void BufferMenu::onGenericAction(CCObject* sender) {
    int id = sender->getTag();
    if (id >= PA_BAND_FROM && id < PA_BAND_FROM + PROGRESS_BANDS || (id >= PA_BAND_TO && id < PA_BAND_TO + PROGRESS_BANDS)) {
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer) {
            ::synca::notify("Open a level: HERE takes the percent you are at", geode::NotificationIcon::Warning);
            return;
        }
        int pct = std::clamp(static_cast<int>(layer->getCurrentPercent()), 0, 100);
        bool from = id < PA_BAND_TO;
        int band = from ? id - PA_BAND_FROM : id - PA_BAND_TO;
        Mod::get()->setSavedValue<int64_t>(fmt::format("studio-band{}-{}", band + 1, from ? "start" : "end"), from ? std::min(pct, 99) : pct);
        pageApply();
        keepScrollRebuild();
        return;
    }
    if (id >= PA_BAND_CLEAR && id < PA_BAND_CLEAR + PROGRESS_BANDS) {
        int band = id - PA_BAND_CLEAR;
        Mod::get()->setSavedValue<int64_t>(fmt::format("studio-band{}-start", band + 1), 0);
        Mod::get()->setSavedValue<int64_t>(fmt::format("studio-band{}-end", band + 1), 0);
        pageApply();
        keepScrollRebuild();
        return;
    }
    switch (id) {
        case PA_MYCONFIG: {
            std::string code = Mod::get()->getSavedValue<std::string>("my-config", "");
            if (code.empty()) {
                synca::askWindow("My config", "No config saved yet: set the mod up the way you play, then press Save my setup as My config.", "OK");
                return;
            }
            studioPresetApply(code);
            pageApply();
            applyHudLayout();
            resetRhythm();
            break;
        }
        case PA_MYCONFIG_SAVE:
            Mod::get()->setSavedValue<std::string>("my-config", studioPresetSnapshot());
            synca::askWindow("My config", "Your setup is saved as My config.", "OK");
            return;
        case PA_MC_RECORD: synca::mc::toggleRecord(); break;
        case PA_MC_PLAY: synca::mc::togglePlay(); break;
        case PA_MC_SAVE: synca::mc::save(); break;
        case PA_MC_LOAD: synca::mc::loadNext(); break;
        case PA_MC_CLEAR: synca::mc::clear(); break;
        case PA_MC_FOLDER: synca::mc::openFolder(); return;
        case PA_MC_GHOST: synca::mc::ghostTest(); break;
        case PA_MC_EDITOR: synca::mc::openEditor(); return;
        case PA_RENDER_START: synca::render::startNow(); break;
        case PA_RENDER_FOLDER: synca::render::openFolder(); return;
        case PA_THEMES:
            synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
            synca::theme::openGallery();
            return;
        case PA_MC_WINDOW:
            closeMenu();
            geode::queueInMainThread([] { synca::mc::window::open(); });
            return;
        case PA_CS_PACKS: synca::compat::openFolder(synca::clicksync::packsFolder()); return;
        case PA_CS_PACK_NEXT:
            synca::clicksync::nextPack();
            synca::askWindow("Click pack", synca::clicksync::packStatus(), "OK");
            break;
        case PA_BUILTIN0: case PA_BUILTIN1: case PA_BUILTIN2: case PA_BUILTIN3:
            sender->setTag(id - PA_BUILTIN0);
            onBuiltinPreset(sender);
            sender->setTag(id);
            ::synca::notify("Preset applied (Undo / redo takes it back)", geode::NotificationIcon::Success);
            break;
        case PA_ASSIST0: case PA_ASSIST1: case PA_ASSIST2:
            sender->setTag(id - PA_ASSIST0 + 1);
            onAssistPreset(sender);
            sender->setTag(id);
            ::synca::notify("Spam assist set", geode::NotificationIcon::Success);
            break;
        case PA_CONFIGS: openConfigsWindow(); break;
        case PA_COPY: onSetupCopy(sender); break;
        case PA_PASTE: onSetupPaste(sender); break;
        case PA_UNDO: onSetupUndo(sender); break;
        case PA_CHECK: onSetupCheck(sender); break;
        case PA_FORGET:
            forgetLevelMemory();
            ::synca::notify("This level's memory is forgotten", geode::NotificationIcon::Success);
            break;
        case PA_RESCAN: onRescan(sender); break;
        case PA_LANGUAGE: onLanguage(sender); break;
        case PA_FOLDER: synca::compat::openFolder(synca::compat::saveDir() / "renders"); break;
        default: break;
    }
    keepScrollRebuild();
}

// LATE CLICK (v1.0.39): what a rescue does as a small film, its switches, and every limit as a dial. The settings are the rows of pageEntries(23)
void BufferMenu::buildLatePage() {
    auto const& list = pageEntries(23);
    auto entry = [&](std::string const& key) {
        for (size_t i = 0; i < list.size(); ++i) if (list[i].key && key == list[i].key) return static_cast<int>(i);
        return 0;
    };
    ClipMenu* menu = nullptr;
    ccColor3B const white { 255, 238, 249 }, pale { 238, 206, 240 };
    {
        constexpr float W = 744.f, H = 272.f;
        auto* card = wideCard(0, 2, H, synca::trText("LATE CLICK RESCUE"), synca::uiart::IC_RESCUE, menu);
        auto* state = shellLabel(statusText(6), synca::fontBody(), { 255, 220, 120 }, W - 60.f, 22.f, 1.4f, 0.5f);
        state->setPosition({ 30.f, H - 54.f });
        state->setTag(static_cast<int>(W) - 60);
        card->addChild(state, 3);
        m_statusLines.push_back({ state, 6 });
        m_lateName = shellLabel(" ", synca::fontDisplay(), { 255, 255, 255 }, 200.f, 20.f, 0.48f, 0.3f, false);
        m_lateName->setPosition({ 170.f, -12.f });
        auto* demo = view::LateDemo::create(W - 60.f, 116.f, m_lateName, [this] { return static_cast<float>(synca::late::limitFor(m_lateMode)); });
        demo->setPosition({ 30.f, 76.f });
        demo->addChild(m_lateName, 4);
        card->addChild(m_lateFilm = demo, 3);
        m_lateWave = view::BendFilm::create(W - 60.f, 152.f);
        m_lateWave->setPosition({ 30.f, 50.f });
        card->addChild(m_lateWave, 3);
        auto word = [&](char const* text, float x, ccColor3B c) {
            auto* l = shellLabel(synca::trText(text), synca::fontDisplay(), white, 100.f, 20.f, 0.48f, 0.26f, false);
            l->setColor(c);
            l->setPosition({ x, -12.f });
            demo->addChild(l, 4);
        };
        word("Your press", demo->press(), view::late());
        word("The hit", demo->hit() + 8.f, { 255, 120, 134 });
        auto* note = synca::trLabel("A late press that would kill you: the wave climbs steeper until it is safe, the other gamemodes press a few ticks earlier.", synca::fontBody());
        synca::wrapLabel(note, W - 60.f, 1.25f);
        note->setAnchorPoint({ 0.f, 0.5f });
        note->setColor({ 224, 190, 226 });
        note->setPosition({ 30.f, 28.f });
        card->addChild(note, 3);
    }
    {
        constexpr float W = 364.f, H = 272.f;
        auto* card = wideCard(2, 1, H, synca::trText("Switches"), synca::uiart::IC_BASIC, menu);
        static constexpr char const* KEYS[4] = { "@late-rescue-on", "@late-early-release", "@late-glide", "@late-rescue-show" };
        for (int i = 0; i < 4; ++i) {
            int at = entry(KEYS[i]);
            float y = H - 76.f - 50.f * static_cast<float>(i);
            auto* label = shellLabel(synca::trText(list[static_cast<size_t>(at)].label), synca::fontDisplay(), white, W - 130.f, 24.f, 0.54f, 0.3f);
            label->setPosition({ 24.f, y });
            card->addChild(label, 3);
            fadeBand(card, 14.f, y - 25.f, W - 28.f, 1.f, themeColor({ 255, 150, 224 }), 90, 2);
            auto* t = toggleItem(23 * 1000 + at, menu_selector(BufferMenu::onGenericToggle), pageBool(list[static_cast<size_t>(at)]), 66.f, 30.f);
            t->setPosition({ W - 56.f, y });
            menu->addChild(t);
        }
    }
    // a dial, and under (or beside) it the number with - and +
    auto stepper = [&](CCNode* card, int at, CCPoint mid, float w) {
        auto const* e = &list[static_cast<size_t>(at)];
        for (int dir : { -1, 1 }) {
            auto* b = actionItem(dir < 0 ? "-" : "+", menu_selector(BufferMenu::onLateStep), dir * (at + 1), 26.f, 26.f, ccc4(66, 26, 62, 255));
            b->setPosition({ mid.x + static_cast<float>(dir) * (w / 2.f + 16.f), mid.y });
            menu->addChild(b);
        }
        synca::ui::NumberSpec spec;
        spec.min = e->minV;
        spec.max = e->maxV;
        spec.step = e->step;
        spec.big = e->step * 5.0;
        auto* field = synca::ui::NumberField::create(spec, [e] { return static_cast<double>(pageInt(*e)); }, [this, at](double v) { lateSet(at, static_cast<int>(std::lround(v))); },
            w, 26.f, kCCMenuHandlerPriority - 2, synca::kit::numberColor());
        field->setFont(synca::fontDisplay(), 0.56f);
        field->setClip(m_customScroll);
        field->setPosition(mid);
        card->addChild(field, 12);
    };
    auto dial = [&](CCNode* card, int at, CCPoint mid, float r, float delay) {
        auto const* e = &list[static_cast<size_t>(at)];
        auto* d = view::Dial::create(r, delay, [e] { return static_cast<float>(pageInt(*e) - e->minV) / static_cast<float>(std::max(1, e->maxV - e->minV)); }, {}, 3.2f);
        d->setPosition(mid);
        card->addChild(d, 3);
    };
    {
        constexpr float W = 1124.f, H = 224.f;
        auto* card = wideCard(0, 3, H, synca::trText("How far back (ticks)"), synca::uiart::IC_RESCUE, menu);
        for (int i = 0; i < SM_COUNT; ++i) {
            int at = entry(std::string("@") + synca::late::LIMIT_KEYS[i]);
            float x = 82.f + (W - 164.f) / 7.f * static_cast<float>(i);
            dial(card, at, { x, 130.f }, 40.f, 0.1f + 0.05f * static_cast<float>(i));
            if (auto* icon = synca::modeIconNode(i)) {
                icon->setScale(icon->getScale() * 1.05f);
                icon->setPosition({ x, 130.f });
                card->addChild(icon, 4);
            }
            stepper(card, at, { x, 62.f }, 50.f);
        }
        auto* note = shellLabel(synca::trText("4 ticks = 1 frame. 0 = off for that gamemode."), synca::fontBody(), pale, W - 60.f, 22.f, 1.4f, 0.5f, false);
        note->setPosition({ W / 2.f, 24.f });
        card->addChild(note, 3);
    }
    {
        constexpr float W = 1124.f, H = 186.f;
        auto* card = wideCard(0, 3, H, synca::trText("Rescue limits"), synca::uiart::IC_ENGINE, menu);
        static constexpr char const* KEYS[3] = { "@late-limit-max", "@late-past-death", "@late-rescue-budget" };
        static constexpr int ICONS[3] = { synca::uiart::IC_RESCUE, synca::uiart::IC_LEVEL, synca::uiart::IC_ENGINE };
        for (int i = 0; i < 3; ++i) {
            int at = entry(KEYS[i]);
            float x = 76.f + 364.f * static_cast<float>(i);
            dial(card, at, { x, 100.f }, 36.f, 0.15f + 0.08f * static_cast<float>(i));
            if (auto* icon = synca::kit::icon(ICONS[i], 24.f, themeColor({ 255, 206, 240 }))) {
                icon->setPosition({ x, 100.f });
                card->addChild(icon, 4);
            }
            auto* label = shellLabel(synca::trText(list[static_cast<size_t>(at)].label), synca::fontDisplay(), white, 230.f, 24.f, 0.54f, 0.3f);
            label->setPosition({ x + 58.f, 120.f });
            card->addChild(label, 3);
            stepper(card, at, { x + 120.f, 82.f }, 64.f);
        }
        auto* note = shellLabel(synca::trText("No gamemode goes past the maximum. More ticks past the hit: fewer rescues, but safer ones."), synca::fontBody(), pale, W - 60.f, 22.f, 1.4f, 0.5f, false);
        note->setPosition({ W / 2.f, 26.f });
        card->addChild(note, 3);
    }
    showLate();
}

// the film says which gamemode it shows
void BufferMenu::showLate() {
    if (!m_lateName) return;
    m_lateWave->setVisible(m_lateMode == SM_WAVE);
    m_lateFilm->setVisible(m_lateMode != SM_WAVE);
    int ticks = synca::late::limitFor(m_lateMode);
    std::string name = synca::trText(synca::scanModeName(m_lateMode));
    m_lateName->setString((ticks ? fmt::format("{}: {} {}", name, ticks, synca::trText("ticks earlier")) : fmt::format("{}: {}", name, synca::trText("OFF"))).c_str());
}

void BufferMenu::lateSet(int index, int value) {
    auto const& e = pageEntries(23)[static_cast<size_t>(index)];
    pageSetInt(e, value);
    pageApply();
    for (int i = 0; i < SM_COUNT; ++i) if (std::string("@") + synca::late::LIMIT_KEYS[i] == e.key) m_lateMode = i;
    showLate();
}

void BufferMenu::onLateStep(CCObject* sender) {
    int tag = sender->getTag();
    int index = std::abs(tag) - 1;
    auto const& e = pageEntries(23)[static_cast<size_t>(index)];
    lateSet(index, pageInt(e) + (tag < 0 ? -e.step : e.step));
    playUiSound("synca-ui-tick.wav");
}
