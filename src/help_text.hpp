#pragma once

#include <vector>

// The text of the HELP screen: one short entry (a name and one or two lines) for every setting of a tab, in the order
// the tab shows them. Plain ASCII only (the menu fonts do not have fancy punctuation).
namespace synca {

    struct HelpEntry {
        char const* name;
        char const* text;
    };

    inline char const* helpTitle(int tab) {
        static constexpr char const* TITLES[] = {
            "BASIC // INPUT HELP", "SMART // PREDICTION HELP", "VISUALS // FEEDBACK HELP",
            "GAMEMODE // WINDOW HELP", "ORB // TIMING HELP", "KEYBINDS // CONTROL HELP",
            "GRAPH // RHYTHM HELP", "", "BUFFER TUNING // HELP", "ASSIST // TUNING HELP",
            "STRAIGHT FLY // GUARD HELP", "FUN // HELP", "DISPLAY // PICTURE HELP", "LANGUAGE // HELP", "PRESETS // HELP",
            "MACRO // HELP", "ENGINE // PREDICTION HELP", "TERMINAL // HELP", "EXPERIMENTAL // HELP", "INTERFACE // MACRO HELP",
            "CLICK SYNC // HELP", "STAGE BANDS // HELP", "BASIC // INPUT HELP", "LATE CLICK // HELP"
        };
        return TITLES[tab < 0 || tab > 23 ? 0 : tab];
    }

    inline std::vector<HelpEntry> const& helpEntries(int tab) {
        static const std::vector<HelpEntry> BASIC = {
            { "STAGE (the arrows at the top right)", "How big the buffer is: 0.5f, 1f, 2f, 4f, 6f or 8f, PER MODE (your own number for each gamemode) or OFF. 1f = 4 ticks." },
            { "LOW LATENCY", "For slow devices, or if the buffer feels like lag: delays are 1 frame at most and every search is capped at 3 ms." },
            { "ROBUST SAVES", "Checks every save again with you a little ahead and behind, and swaps it for a safer timing if there is one. Costs a bit more per save." },
            { "PRACTICE FIX", "Works like fixing a macro in practice mode. Play the level in practice: your clicks up to every checkpoint are kept, and a respawn throws away the ones after it. A finished run counts too. Later, a wave click you make too early waits for its own place on that way, and so does a cube jump that would die. It never clicks for you and cannot fix a late click. FORGET THIS LEVEL clears it. With a delay of 0t it does nothing." },
            { "SHIP BUFFERING", "Buffers ship presses and releases on the preset stages. On PER MODE the Ship number on the Gamemodes tab is used instead." },
            { "CBF SYNC", "For the Click Between Frames mod: predictions start from the exact moment of your click. Does nothing without that mod." },
            { "PAUSE MENU BUTTON", "Adds the button and the stage arrows to the pause menu. The menu key still opens the mod." },
            { "ORB / PORTAL PREDICTION", "Lets the ghost use orbs, pads and portals when it predicts. Turn it off if objects look glitchy." },
        };
        static const std::vector<HelpEntry> SMART = {
            { "ORB ALIGNMENT", "Pressed a little before an orb? The press waits until you are inside the orb so it hits. Not for ship and wave." },
            { "ORB TIMING", "For orbs that only work at one moment inside them: a press that would crash is moved a few ticks later inside the orb." },
            { "ORB TARGET LOCK", "A click that was moved to save you is dropped again when the move would make it use a DIFFERENT orb than your own click, or make it miss the orb it hits now. On by default." },
            { "NEVER MOVE AN ORB CLICK", "A click made while you are touching an orb is passed as you made it, never moved. The strictest orb policy: nothing is ever held for an orb you are on. Off by default (orbs are buffered). ORB POLICY in short: both orb alignment and timing OFF = no click is ever held for an orb; this switch ON = only clicks away from orbs are moved; the default = smart, orb clicks are buffered too." },
            { "LEVEL MEMORY", "Remembers per level which delays worked, where saves failed and where you die. FORGET THIS LEVEL on the This Level tab clears it." },
            { "MORE TIME AT DEATHS", "Where you died 2 or more times, picks the delay that pushes the crash furthest away, so you have more time to react. Needs Level memory." },
            { "SMART UFO", "A UFO crash only counts if one more flap in time could not save you. Fast flapping goes straight through." },
            { "SMART BALL", "Tight ball corridors count as landings, and fast flipping goes straight through." },
            { "SMART SWING", "A swing flip counts as safe if one more flip in time would have saved it. Fast flipping goes straight through." },
            { "AVOID MOVING HAZARDS", "Experimental. If the ghost's path touches something that moved recently, your click is passed through untouched." },
            { "PREDICT MOVING HAZARDS", "Experimental. Moves spikes and saws along their current motion during predictions. Turn Avoid moving hazards off when using it." },
            { "LEARN MOVING HAZARDS", "A hazard that has not started to move has no speed to predict from. With this on the ghost remembers what each moving hazard did on your earlier tries (where YOU were when it started and how it moved), and after two tries that agree it knows the hazard is about to start before it moves. A hazard that moves because of something you do is never used." },
            { "TRAINING HINTS", "The buffer still predicts but never delays a click. A hint tells you how early the click was, so you learn the timing yourself." },
            { "WAVE SAFETY MARGIN", "Wave saves use a delay with one tick of room on both sides. Can add 1 tick to some saves." },
            { "SMART ROBOT JUMPS", "A robot press only counts as a crash if no hold length would save it." },
            { "SMART SPIDER FLIPS", "A flip counts as done once you stand on the new surface for 12 ticks. A crash you could avoid by flipping back counts as safe." },
            { "CUBE SPAM METHOD", "For a cube you click fast (8-10 clicks per second). The look-ahead shrinks to the gap between your clicks and a click only waits a few ticks, so fast cube spam gets buffered too. The numbers are in the Geode settings of the mod." },
            { "ASSISTS IN NORMAL RUNS", "Lets the assists that click for you (spam assist, ship guard) work outside practice mode. An AUTO INPUTS ON tag shows. Never use it for verified or leaderboard runs." },
        };
        static const std::vector<HelpEntry> VISUALS = {
            { "DEATH HEATMAP", "Red marks on the progress bar where you died. Brighter = more deaths." },
            { "DING ON SAVE", "A short ding every time the buffer saves one of your clicks." },
            { "HIDE WATERMARK", "Hides the stage label at the bottom left. It still shows while a custom Physics TPS is on." },
            { "PERFORMANCE MODE", "For PCs that drop frames when you click: predictions get at most 4 ms and the extra checks are off. Saves can be a little less precise." },
            { "EXPLAIN INPUTS (DEBUG)", "Logs why every input was changed or passed through. A busy log: turn it on to see what the mod does, then export it with the log key." },
            { "PHYSICS TPS", "Physics steps per second (240 is the normal game). Any other value changes the physics, so those runs are not legit completions." },
        };
        static const std::vector<HelpEntry> GAMEMODES = {
            { "WINDOW SLIDER (one per gamemode)", "How long an early click of yours may be held back in that mode, in ticks (4 ticks = 1 frame). 0 = no buffer. Type an exact number in the box." },
            { "RANDOM", "Switch it on and the slider gets two handles, FROM and TO, with a box for each. Every click then uses a random window between them, for example 5 to 16." },
            { "BUFFER ON / OFF", "Turns the buffer off for one mode and back on, and keeps its number." },
            { "READOUT", "The window in ticks, frames and milliseconds. Grey means it is not used right now (the stage is not PER MODE)." },
            { "LINK ALL MODES", "Moving one mode moves all of them, including RANDOM and FROM." },
            { "SAFE / BALANCED / AGGRESSIVE", "Fills in every window at once with a small, medium or large set (ship and wave get smaller ones). Fine-tune afterwards." },
            { "WHEN THESE NUMBERS COUNT", "Only on the PER MODE stage, or with 'My delays on every stage' (Buffer Tuning tab). Other stages use their own number." },
        };
        static const std::vector<HelpEntry> ORBS = {
            { "ORB SLIDER (one per orb)", "How long a press may wait for that orb, in ticks (up to 240 = one second). 0 = the shared orb window. Type an exact number in the box." },
            { "RANDOM", "Same as on the Gamemodes tab: two handles, FROM and TO, and every prediction uses a random value between them." },
            { "LINK ALL ORBS", "Moving one orb moves all of them, including RANDOM and FROM." },
            { "WAVE / ROBOT / DASH RELEASE", "How long a RELEASE of yours may be held back in that mode. 0 = the mode's own delay. Nothing is ever released for you. RANDOM works here too." },
        };
        static const std::vector<HelpEntry> KEYBINDS = {
            { "SET KEY", "Tap it, then press the new key. Escape cancels, Backspace takes the key away. Two actions on the same key are marked in red." },
            { "BUFFER ON / OFF", "Switches the buffer off, and back to the stage you were on." },
            { "MORE KEYS", "The actions that have no key until you set one, so that a stray press in a level cannot switch anything." },
            { "PANIC RAW INPUT", "Buffer off right now, and waiting clicks are sent. It never turns itself back on." },
            { "CHANGE STAGE", "Steps through the stages inside a level." },
            { "OPEN THE MENU", "Opens this menu from any screen. Inside a level it pauses first." },
            { "CONSOLE", "Shows or hides the console panel." },
            { "COPY LOG", "Copies the console log to the clipboard, for bug reports." },
            { "FORGET LEVEL", "Clears what Level memory learned about the current level." },
            { "WAVE DIRECT INPUT", "Your wave clicks skip the buffer until you press it again. The spam assist still works. A message says when it goes on." },
        };
        static const std::vector<HelpEntry> GRAPH = {
            { "RHYTHM GRAPH", "How long you held (DOWN) and let go (UP) in your last clicks, in ticks. The yellow line is your usual one. Even bars mean a steady rhythm." },
            { "RHYTHM OFF", "How far your clicks are from your usual one on average, in ticks. Under 1 is very even." },
            { "MANUAL CALIBRATION", "START, then play it with your jump key: click, hold and release. It measures whether you are late or early, and the buffer counts with it." },
        };        static const std::vector<HelpEntry> STUDIO = {
            { "CLICK BIAS", "Tells the assist whether your clicks usually land late (+) or early (-), from -2 to +2 per press of the buttons. MANUAL CALIBRATION below measures it for you." },
            { "ORB MARGIN (TICKS)", "Timing slack an orb click has to survive. Higher = safer, but fewer orb saves." },
            { "SWING LOOK (TICKS)", "How many ticks ahead the swing prediction looks." },
            { "ORB CONFIDENCE DOT", "Shows a small dot that tells how sure the orb prediction is." },
            { "CENTRE SAVES IN THE SAFE WINDOW", "Of the timings that survive, picks the one in the middle of the safe range instead of the earliest, so a save is less fragile." },
            { "ADAPTIVE BUFFER", "Adds a little delay where you keep dying and takes it away as you improve. ADAPTIVE MAX caps the extra (in ticks)." },
            { "EXTRA BUFFER NEAR MY BEST %", "Within 3% of your best progress on this level, the buffer gets NEAR-BEST EXTRA more ticks, for the nervous part of a run." },
            { "MANUAL CALIBRATION", "CALIBRATION at the top of this page. START, then play with your Player 1 jump key (the mouse does nothing). 1 CLICK: press when the ring lands on the hexagon, 8 times. 2 HOLD: press, hold while the ball runs, let go at the end, 4 times. 3 RELEASE: hold early, let go when the ring is full, 4 times. Each part has its bar: early left, late right. The middle of your clicks is the result; APPLY turns that into Click bias." },
            { "PREDICT MOVING HAZARDS", "Moves spikes and saws along their motion while the ghost predicts (the same switch as on the Smart tab)." },
            { "AUTO-ON IN LEVELS WITH MOVERS", "Turns Predict moving hazards on by itself in levels that have moving objects." },
            { "ALLOW ASSISTS IN NORMAL RUNS", "Lets the assists that click for you (spam assist, ship guard) work outside practice mode; an AUTO INPUTS ON tag shows. Never use it for verified or leaderboard runs." },
            { "HIDE THE AUTO INPUTS ON TEXT / AUTO TAG", "Hides that tag, shows it only at the start, in the pause menu and at the end, or makes it see-through (opacity)." },
            { "MY DELAYS ON EVERY STAGE", "Uses your Gamemodes numbers on every stage, not only on PER MODE." },
            { "LONG-DELAY BYPASS (12+ FRAMES)", "Gives very long windows (12 frames or more) extra prediction time on ground clicks, so they do not hitch." },
        };
        static const std::vector<HelpEntry> ASSIST = {
            { "HELP ME WHILE I SPAM", "The switch of the whole spam assist. Off = only the normal buffer. It looks about half a second ahead in the real level: blocks, slopes, spikes, sawblades, moving parts and speed portals." },
            { "SAFE", "Your clicks stay as you make them. Only one that would kill you waits a little. It never clicks for you and works in normal runs." },
            { "AGGRESSIVE", "In the wave every click goes out at the tick that keeps you in the middle, away from walls and sawblades. When your click is late it is made for you at the last moment, and your own click then counts as that one. In the other gamemodes a click may wait longer than with Safe." },
            { "FULL", "While you spam, the assist flies the wave itself (also ball, UFO, spider and swing). Your clicks only tell it that you still spam: stop, and you have the wave back at once. Ship, cube and robot work as with Aggressive." },
            { "CLICKS MADE FOR YOU", "Aggressive and Full only click for you in practice mode, or in normal runs with ALSO IN NORMAL RUNS on. An AUTO INPUTS ON text shows then. Without it they only move your own clicks. Never use it for verified or leaderboard runs." },
            { "THE GAMEMODES", "Tap one to change it. Under each one stands its level and from how many clicks a second it helps. The three big cards on top set the level of all of them at once." },
            { "STARTS AT", "From this many clicks a second on it counts as a spam, for the assist and for the buffer. Below it the buffer works as always. At 10 the assist starts to help once you click 10 times a second, and lets go again when you slow down. With the assist off, the buffer uses the same number." },
            { "LONGEST WAIT", "The most ticks one of your clicks may wait. AUTO = the window your buffer has for this gamemode. Lower feels more direct, higher saves more. A click may wait a few ticks longer than this when it would land right behind the one before it: no tiny double clicks." },
            { "FULL FLIES AT", "Wave only: how many clicks a second Full uses, in an even beat. In a slope only the time up and the time down change. In a tight gap it clicks faster when it has to." },
            { "COPY / PASTE / COPY TO EVERY MODE", "COPY takes the settings of the gamemode you picked, PASTE puts them on another one. COPY TO EVERY MODE gives them to all eight." },
            { "ORB SPAM", "Also helps when you spam through a chain of orbs: a click that would miss its orb waits until it hits." },
        };        static const std::vector<HelpEntry> STRAIGHT = {
            { "HOW STRAIGHT YOU FLY (THE PREVIEW)", "Your ship flies a test tunnel with your settings after each change. White dashes = the line, the band round it = the allowed drift. Pink stones = clicks the assist moved, white stones = clicks that went at once. The orange line is the same flight without the assist." },
            { "CENTER ME IN TIGHT GAPS", "For the ship (the wave is kept in the middle by the spam assist, Aggressive or Full). In a tight gap your clicks and releases wait a few ticks when that keeps you closer to the middle line." },
            { "TIGHT GAP SIZE (SHIP)", "Up to how many units from wall to wall a gap counts as tight (a block is 30). Below it the ship is kept on the line." },
            { "ALLOWED DRIFT (SHIP)", "How far from the line is still fine, in half units. 0 = as straight as it gets. More = fewer corrections." },
            { "LINE HEIGHT (SHIP)", "0 = the middle of the gap. Higher = closer to the ceiling, lower = closer to the floor." },
            { "LOOK AHEAD (SHIP)", "How many ticks ahead the way is planned. More sees steps and curves earlier, but costs more." },
            { "SHIP CLICKS A SECOND", "The rhythm when the ship is switched for you: 13 holds an almost straight line." },
            { "CENTER STRENGTH (%)", "How strongly it pulls toward the middle." },
            { "DEAD ZONE (TICKS)", "Within this many ticks of the middle nothing is changed." },
            { "SWITCH THE SHIP FOR ME (SHIP GUARD)", "In a tight gap the ship flies the line by itself. Elsewhere it switches at the last safe moment when holding or letting go would hit a wall. Your own input comes back as soon as it is safe. Needs Practice or 'Allow assists in normal runs'." },
            { "FROM / TO LEVEL (%)", "The part of the level where ship guard is active, for example 35 to 45 for the ship part of Tidal Wave." },
        };
        static const std::vector<HelpEntry> FUN = {
            { "BUFFER STAGE IN USE", "Shows the current stage in the info lines on the left." },
            { "ASSIST DELAY (LAST CLICK)", "Shows how many ticks the last click was moved." },
            { "SAVES: ATTEMPT / LEVEL", "How many clicks the buffer saved in this attempt and in this level." },
            { "SAVE RATE (% OF CLICKS)", "The share of your presses the buffer saved." },
            { "AVERAGE EARLINESS", "How early your saved clicks were on average." },
            { "WHERE THE LAST SAVES WERE", "The level % of the latest saves." },
            { "CLICK EVENNESS METER", "How even your spam rhythm is, in %." },
            { "MODE AND SPEED NOW", "The gamemode and speed you are in right now." },
            { "NEXT BUSY PART", "How many seconds until the next busy part of the level." },
            { "HARDEST SPOT", "The spot where you died most in this level." },
            { "LAST 5 DEATHS", "The % of your last five deaths." },
            { "AVERAGE DEATH %", "Your average death % in this level." },
            { "PREDICTION TIME + WHY NO SAVE", "How long the last prediction took, and why the last click was not saved." },
            { "CLICK SOUND", "A short sound on every press." },
            { "NEW BEST FLASH", "A flash and a sound when you pass your best." },
            { "SPOT CLEARED FLASH", "A flash when you pass your hardest spot." },
            { "BUFFERED-CLICK FLASH", "A flash when the buffer saves a click." },
            { "WHY YOU DIED", "After a death the end is played again with your last click moved. The terminal then says: you were late or early, the mod waited wrong, something moved that it did not see, or no single click could have saved it. The last 30 deaths are kept in the save folder (deaths) on this PC." },
            { "LATE CLICK HINTS", "A spot you clicked too late at three times or more: a short hint tells you before you are there, for example click 3t sooner." },
            { "TOO EARLY / TOO LATE AFTER A DEATH", "After a death the ghost plays the end again with your last click moved, and says how far off it was in frames (1 frame = 4 ticks), from 0.01 up to the ticks of that gamemode. It says nothing where the ghost does not die where you did, in duals, in platformer levels and while a macro plays." },
            { "RECAP AFTER A DEATH", "A one-line recap after each death: the % and the saves of that attempt." },
            { "RAINBOW INFO TEXT", "The info lines change colour." },
            { "ZEN MODE (HIDE THE HUD)", "Hides the mod's watermark, panel and dots. Every switch here is off by default." },
        };
        static const std::vector<HelpEntry> DISPLAY = {
            { "ADJUST THE PICTURE", "Master switch. Off = the game looks exactly as it did, nothing is drawn. PC only." },
            { "ONLY ON MY MONITOR", "On (the default): brightness, contrast and gamma are put on your monitor itself (its colour table, like the NVIDIA or AMD control panel), so OBS, Discord and screen shares never get them. Vibrance and hue use a screen effect that OBS Game Capture and window shares do not see, but a share of the whole screen does, and it only runs while Geometry Dash is the window in front. The two lines at the bottom of the page say what is being used right now. Off, or when Windows refuses: the colours are drawn into the game's own picture, and everything that records the game sees them." },
            { "BRIGHTNESS", "0% to 100%, 50% = unchanged. Lighter or darker overall. Type an exact number in the box." },
            { "CONTRAST", "50% = unchanged. Lower washes the picture out, higher separates dark from light." },
            { "GAMMA", "50% = unchanged. Lifts or lowers the middle tones without touching pure black and white." },
            { "DIGITAL VIBRANCE", "50% = unchanged. 0% is black and white, 100% is twice as colourful." },
            { "HUE", "50% = unchanged. Turns every colour round the colour wheel, 0% and 100% are opposite ends." },
            { "RESET ALL", "Puts every slider back to 50% and switches the adjustment on. The values are saved for the next time you start the game." },
        };
        static const std::vector<HelpEntry> LANGUAGE = {
            { "LANGUAGES", "18 languages; AUTO follows your Windows language. The menu closes and opens again in the new one. Russian, Ukrainian, Romanian, Polish, Czech and Turkish letters use the Exo 2 font. The long help pages, the changelog and the log stay in English." },
        };
        static const std::vector<HelpEntry> PRESETS = {
            { "MY CONFIG (DD3V)", "Loads the setup saved as My config (every buffer, orb, release and assist setting). SAVE MY SETUP AS MY CONFIG stores yours there." },
            { "BUFFER PRESETS", "SAFE, BALANCED, AGGRESSIVE, PERFORMANCE: the gamemode and orb windows and the releases in one tap. The spam assist keeps its own level. PERFORMANCE is for slow PCs and phones." },
            { "SPAM ASSIST ONLY", "SAFE, AGGRESSIVE or FULL in every gamemode at once: your buffer windows stay as they are." },
            { "CONFIGS", "Opens the CONFIGS window: save named setups, load them, and browse the online list." },
            { "SETUP CODE", "COPY puts your whole setup on the clipboard as text (synca1;...). PASTE loads one, yours or a friend's." },
            { "UNDO LAST PRESET", "Goes back to the setup from before the last preset or paste. Press again to redo." },
        };
        static const std::vector<HelpEntry> RELEASES = {
            { "RECORD / STOP", "Records every press and release the game takes, with the physics step it took it on. It always starts at 0%: pressed in the middle of a level, the level restarts by itself. Press again to stop: a press still held is closed, so nothing stays held." },
            { "ONE PATH IN PRACTICE (PRACTICE FIX)", "The game's own checkpoint does not bring your icon back exactly, and a tiny difference breaks a wave spam later. When you place a checkpoint during a recording, the exact state of both icons is kept with how many inputs the macro had; a respawn there puts the exact state back after the game's reset and drops exactly the inputs that came after the checkpoint. The log says how far off the game's own checkpoint was. A normal restart starts the macro again from 0%." },
            { "DRIFT (PLAYBACK)", "While a macro plays, your icon is compared with the recorded path every step. The first step it leaves the path is written to the log (MACRO DRIFT) with how far it was and how many steps after a practice respawn of the recording; the REC/PLAY tag shows DRIFT." },
            { "PLAY / STOP", "Gives the game every input at the start of the same physics step it was recorded on. Your own clicks are ignored while it plays. It refuses a macro of another level, another 2-player mode or another TPS, and says why on this tab." },
            { "SAVE / LOAD NEXT / CLEAR", "SAVE writes macros2/<name>.synca2 (never over another macro; your own file gets a .bak first). LOAD NEXT steps through the saved macros, this level's first, the newest first. Leaving the level during a recording keeps a copy in macros2/autosave." },
            { "BOT MODE: BUFFER AND CBF OFF", "The mod's input buffer (stage OFF) and Click Between Frames (its own Disable CBF) are switched off while a macro records or plays, while late click rescue is on and while the click guide is on (each needs the game to take your inputs on whole physics steps, untouched), and put back as soon as none of them is (also the next time a level opens if the game closed meanwhile). Two switches in the macro window's SETTINGS (and on this tab) let you keep either one as it is." },
            { "WHAT IS KEPT", "0 = what the game got after the buffer (played back). 1 = your fingers, before the buffer (played back). 2 = both kept, the game's inputs played back." },
            { "MACRO WINDOW (F3)", "The bot's own window, apart from this menu: F3, MACRO in the topbar of this menu, or MACRO in the pause menu (it grows out of the button you pressed and goes back into it; it can stay open while you play; it only takes clicks that land on it; drag it by its title). SETTINGS > SHOWN: the pause-menu buttons, the REC / PLAY tag in the level (off by default). MACRO: record, play, save, load, clear, the path editor, the ghost test, what is kept. TOOLS: the speedhack, TPS, the frame stepper. GUIDE, RENDER: their settings and switches. SETTINGS: bot mode (buffer and CBF off), AutoFix, the keys." },
            { "SPEEDHACK", "Macro window > TOOLS: the whole game runs 0.10x - 4.00x (Shift = steps of 0.25), the music pitched with it when MUSIC FOLLOWS is on; menus and the pause menu stay at normal speed. A macro records and plays on physics steps, so a recording made slowed down plays the same at 1.00x. RESET puts 1.00x back." },
            { "PATH EDITOR", "The macro's path in the level: white (thick while held), Player 2 in a dual teal, your recording grey, a violet dot = a press, a blue ring = a release, a red X = where the ghost dies, your own icon at the playhead. MAKE PATH (M) needs no macro and no playing: the ghost flies on from the playhead at the speed in the box beside it and takes your button (Space or the mouse; Up for Player 2 in a 2-player level). When it dies it goes back a little and you try again from there; Enter or STOP ends it, one UNDO takes it all back. It writes over every click after the playhead. A double-click on empty space or ADD CLICK (A) puts one click there. After every edit the ghost runs again by itself. SAVE keeps the macro, EXIT asks before it drops changes, TOUR explains the editor, KEYS (F1) lists every shortcut." },
            { "AUTOFIX", "In the editor, when the ghost dies: the last 3 clicks before the death are tried moved (the whole click, then its release alone, then its press alone) by 1, 2, 3 ... steps up to the range, earlier first, each with a ghost run from the saved state before the change. The first one that lives 2 seconds past the death (or to the end) is drawn in green and offered: ACCEPT (Enter) applies it (undo works), REJECT (Backspace) looks further, AUTOFIX or Esc cancels. Range and direction are on this tab and in the editor." },
            { "WINDOW / WINDOWS (EDITOR)", "WINDOW measures the selected click, WINDOWS every click before the ghost's death (in the background; again = stop): the whole click is moved 1, 2, 3 ... steps earlier and later (up to 8) with the ghost until it dies; what still lives 1 s past the press is its window, drawn as a bar under it (red = 2 ticks or less) and saved with the macro. The click guide sizes its notes by it." },
            { "CLICK GUIDE", "The loaded macro's clicks (only the recorded or edited ones) on the level while you play it yourself: osu-style circles that close over 3 seconds onto where the macro pressed, a vertical line through that spot, a rhythm lane at the top (the white line is now), holds as bars. Notes are as big as the click's measured window (hollow = not measured); a red ! marks a window of 2 ticks or less. It follows the game's own step counter. Off while a macro records or plays." },
            { "SNAP / LET GO", "SNAP (early only): a press of yours that many ticks or less before the macro's press is held and given at the macro's step (a release before then gives it at once). LET GO: when your hold matches a macro click, it ends at the macro's release (your own release after it is then left out)." },
            { "GHOST TEST (WHOLE MACRO)", "A hidden copy of your icons plays the loaded macro through this level with the game's own physics, from the exact copy of your icons taken when the level started at 0% (play from the start once first). It runs a few ms per frame (more while paused) and says COMPLETED, FAILED at % (step, gamemode, the object it hit, the last input before it) or UNCERTAIN (the level has move, rotate or toggle triggers the ghost does not run, or the icon got stuck). Dual, solo and teleport portals come from the ghost's own collisions. Press again to cancel. Your icons and the level are never changed." },
            { "TIMING (MEASURED)", "One second of level time measured in this level: physics ticks, step calls and the game's step counter. It tells the later tools (editor, late click rescue) what one step is." },
        };
        static const std::vector<HelpEntry> ENGINE = {
            { "FULL GHOST STATE", "The ghost copies everything about your icon (speed, gravity, mini, dash, every flag) before each prediction. Off = a lighter copy." },
            { "PREDICT THROUGH PORTALS", "The ghost goes through gamemode, gravity, size and speed portals in its predictions instead of stopping at them." },
            { "ASSUME ORB HITS / TRY BOTH ORB CHOICES", "The ghost clicks an orb it touches (or tries clicking and not clicking it and keeps the better)." },
            { "IGNORE HAZARDS YOU TOUCH", "A hazard you are already inside when the prediction starts does not count as a death of the ghost." },
            { "AUTO BUDGET", "Lets the time a prediction may take follow how fast your PC runs the ghost." },
            { "BEST-EFFORT SAVES", "When no timing lives, the one that dies latest is used (more time to react) instead of your raw click." },
            { "GROUND LOOK (TICKS)", "How far ahead a cube / robot / ball click is checked." },
            { "SETTINGS PER LEVEL / FORGET", "Keeps a separate setup for every level. FORGET clears what the mod learned on the level you are in (spots, deaths, memory)." },
            { "CLICK CATALOGUE", "Every click is sorted into one of 132 kinds (cube buffer click, ball re-flip, UFO double flap, robot boost release, pink dash orb...). The ghost learns how long YOU hold for each kind; CLICK LIST shows them with counts, RESET clears them." },
            { "FRAME-PERFECT CARE", "After a save the safe window is measured (1 tick = 240 fps frame perfect, 2 = 120 fps, 3-4 = 60 fps); precise clicks get the middle of their window." },
            { "LEDGE JUMPS: HOLD TO THE EDGE", "A press on a platform whose only way on is off its end may be held to the last ticks before the edge (up to 12 frames)." },
            { "GHOST SPEED TEST", "In a level (paused): times the hidden ghost and shows the microseconds per tick and where they go, and lists mods that slow it down." },
            { "DELTA-TIME NORMALIZATION", "After a lag spike the level does not jump ahead: the late time is played over the next few frames. The total stays exact, so the music fits again a moment later. The physics steps themselves are the game's own. Waits while Click Between Frames is installed." },
            { "SUB-FRAME INTERPOLATOR", "Your click can come between two physics steps. The click marks of the input trail (Experimental page) stand at the place where your icon really was, not on the next whole step." },
            { "AUTO-SAFETY GATE", "No click is held back without an end: one that got stuck past its plan for 0.1 s is let go at once, and the terminal says so." },
            { "LAG MAP", "Measures how long each of the mod's jobs takes in every physics step: a card with live bars at the top of the Engine page, a line in the terminal for each spike, and lagmap.txt after the level." },
            { "CRASH-PROOF RUNS", "Keeps a copy of your best % and attempts of every level. If the game closes before it saved, they are put back when you open the level again." },
            { "PERFORMANCE GUARD / GUARD LIMIT", "Shortens the look-ahead only when a click takes longer than the limit (ms)." },
            { "PLAN MY NEXT JUMPS", "Looks about a second ahead for a way through your next jumps, and judges a click by it. Off = each click is only checked on its own (a little less work for a slow PC)." },
            { "OWN BUFFER FOR PLAYER 2", "In 2-player levels each player gets their own queue, rhythm and delay." },
        };
        static const std::vector<HelpEntry> LEVEL = {
            { "ALL / FIXES / ERRORS", "Everything the buffer said since the level was opened, only the clicks it saved or moved for you (green), or only what went wrong: no save, lag, a wrong prediction, your deaths (red)." },
            { "THE LINES", "The newest is at the bottom. Hold the mouse on a line to read all of it, click it to copy it. The green and red marks beside the scroll bar show where the fixes and errors are." },
            { "EXPLAIN EVERY CLICK", "Off: only a few lines are written. On: every click is explained (a little slower in heavy levels)." },
            { "SHOW IT OVER THE LEVEL", "The small terminal on the level while you play. COPY LOG copies all lines with your settings and saves them to console-export.txt." },
            { "THIS LEVEL", "The level scan: what the mod learned about the level you are in." },
            { "SCAN / RESCAN", "Reads the level: gamemodes, orbs, portals, move triggers and the busy parts. RESCAN reads it again." },
            { "SHOW THE NEXT GAMEMODE", "A small tag in the level with the gamemode that comes next." },
            { "MOST DEATHS", "Where you died most on this level, with the gamemode and the count." },
            { "GAMEMODE TIMELINE", "Every part of the level with its gamemode; orange ones are busy." },
        };
        static const std::vector<HelpEntry> EXPERIMENTAL = {
            { "TRAIL: HITBOXES", "Your hitbox every tick: green while you hold, red while you do not." },
            { "TRAIL: CLICKS AND RELEASES", "A white circle where you pressed and a white square where you released." },
            { "TRAIL: PATH", "Your path as small blue rings, every tick." },
            { "DEATH WARNING (CLICK / RELEASE)", "A CLICK! or RELEASE! tag over your icon when what you hold now dies within 20 ticks and the other input lives (checked every 8 steps with the ghost). It never clicks." },
            { "SHOWCASE MODE", "Hides every visual in the level (path, trails, click guide, stepper HUD, watermark, panel, dots) for a clean recording." },
            { "EXPLAIN EVERY DEATH / SHOW IT ON SCREEN", "Every death: the %, the gamemode, what killed you and whether you were holding, in the log; on screen as a card for 4 seconds." },
            { "REPLAY GHOST (BEST ATTEMPT)", "Your furthest attempt this session runs beside you as a see-through icon (your icon, its gamemode and spin). GHOST OPACITY sets how see-through." },
            { "PERFORMANCE LOG / DRIFT CHECK", "Writes how long each click took, and checks the ghost against the real icon, into the log." },
            { "HIDE ALL MESSAGES", "On (the default): the mod shows no pop-ups at all (warnings, saved, drift...). They go to the log (the console key). Also in the macro window's Settings." },
        };
        static const std::vector<HelpEntry> INTERFACE = {
            { "COLOR THEME", "Every theme on a ring: turn it with the wheel or drag it, click a card or one of the small icons to wear it. Under it: the look of the panels, the themes' music and their sounds." },
            { "EFFECTS", "How much glow the menu uses: CLEAN, NORMAL or FULL." },
            { "HUD POSITION", "Nudges the watermark, the console panel and the orb dot (X and Y in pixels). RESET puts them back. The console panel can also be dragged by its head while the level is paused." },
            { "LANGUAGE / SETUP CHECK", "Opens the LANGUAGE tab, looks for settings that cancel each other out." },
            { "HIDE FROM GEODE'S MOD LIST / INVERT SCROLL WHEEL / MENU SOUNDS", "Takes the mod's entry out of Geode's list at once (the mod keeps working), the mouse wheel direction in this menu, the menu's clicks and swooshes." },
            { "FRAME STEPPER (C, V, B)", "C stops the game; V steps one tick at your TPS (1000 TPS = a thousandth of a second; hold it: after a moment 30 steps a second, whatever your FPS), Shift+V = 5 ticks; B steps back as far as the attempt's start: the nearest kept game state (players, objects, triggers, time) is loaded with the game's own checkpoint loader and your inputs are replayed to the tick. Practice mode is never switched on. A click while stopped is taken on the next step." },
            { "UPDATE (BOTTOM BAR)", "Looks on the website for a newer version, downloads it when you say yes, checks it and puts it in place. It starts with the next start of the game; the old version is kept in the save folder." },
            { "SPEED AND TPS", "Speed (0.1x-4x) runs the whole level faster or slower, the sound pitched with it. TPS 240-1000 changes the physics rate. Runs at another speed or TPS are not legit completions." },
            { "RENDER (INTERNAL RECORDER)", "Records the level from 0% to an .mp4 with Windows' own encoder (nothing to install), from the Macro tab: RENDER FROM 0% / STOP. Sizes: the window's own, 1080p, 1440p, 4K, 8K, at 24-240 FPS. H.264 up to 4096 x 2304; 8K needs an HEVC encoder (a GPU that has one): without it 8K is refused before it starts. The second render line says what this PC really does: a size bigger than the game's window is SCALED UP from the window, not real (run the game fullscreen at that size for a real one). Every frame moves the game by exactly 1/FPS, so no frame is lost; the game waits for the encoder. The sound is taken as it plays: if this PC renders slower than real time it drifts (Include audio off = an exact picture). It can play the loaded macro, keeps seconds after the end with a fade, and stops when you leave the level or open another." },
        };
        static const std::vector<HelpEntry> CLICKSYNC = {
            { "RECORD A VIDEO", "Press the key once: the mod is ready. The next level you open is recorded: the picture, the game's sound, your microphone and the exact time of every click. Press the same key again and the video is made by itself: each click is heard where the game took it. If the buffer held your click back for 5 ticks, its sound comes 5 ticks later too. Pressed inside a level, it starts right there." },
            { "WHAT GETS SAVED", "The size, the pictures per second and how good the video looks. LONGEST RECORDING stops it by itself. STOP WHEN I LEAVE makes the video as soon as you leave the level; off, the key alone stops it. The REC sign is only for you: it is not in the video." },
            { "SOUND IN THE VIDEO", "Which microphone, how loud it is and how loud the game is. TEST MIC shows its level, nothing is kept. YOUR VOICE AND ROOM off leaves only your clicks. CLICK LENGTH is how much sound around a click moves with it: longer for a loud mouse, shorter if you talk while you play." },
            { "YOUR VIDEOS", "The last recordings: PLAY opens one, OPEN FOLDER shows them all. 'Moved' is how many clicks the buffer had held back and how far." },
            { "CLICK SOUNDS IN THE GAME", "When the game takes each of your clicks, its sound plays in the game: a sound from your click pack, or with no pack the sound your mic heard when you clicked. LENGTH and VOLUME set the clip. They are quiet while a video is recorded: the recorder puts your real clicks in." },
            { "CLICK PACKS (ZCB)", "Put a ZCB click pack folder (with clicks and releases folders inside) in the clickpacks folder; NEXT CLICK PACK steps through them (and back to none = your mic)." },
        };
        static const std::vector<HelpEntry> BANDS = {
            { "AUTO SWITCH BY LEVEL %", "Changes the buffer stage by where you are in the level, with up to 4 bands." },
            { "BAND CARDS", "Each band: its stage (< >), FROM % and TO % (-5 -1 +1 +5, or type it), FROM HERE / TO HERE take the % you are at in a level, CLEAR empties the band. PER MODE = your Gamemodes numbers." },
        };
        static const std::vector<HelpEntry> LATECLICK = {
            { "LATE CLICK RESCUE (PRESSES ONLY)", "Not a buffer delay: your press came after the moment it needed. Every press goes to the game at once and is checked the moment it comes: the game's own player code (a hidden ghost, through the real level: orbs, pads, portals, collisions) plays that press from your icon right now; if it lives, nothing happens. If it dies, the same press is played from the exact copy of your icon 1, 2, 3 ... ticks earlier (only while your button was up there), up to the gamemode's limit; the first that lives is used at once, before the game even takes your press: your icon takes that trajectory's state (position, speed, gravity, and the cube's spin as the game turned it tick by tick). LIVES: the cube, robot, ball, UFO and spider until the jump that press made has landed; the ship and swing for a short time. THE WAVE is never put anywhere else: a late press makes it climb steeper than 45 degrees, like a mini wave, for as few ticks as it takes to get past (2, 3, 4 or 6 times as steep, the gentlest one that lives); let go and it is a normal wave again. A press after the hit is too late: you die when the game says (no going on inside a spike). THE PICTURE never snaps: your icon keeps its own angle (the game tilts the ship from there), the cube starts its spin like a jump does, the spider gets its dash, and the icon with the newest points of its trail glides onto the rescued path in about a tenth of a second (the hitbox is there at once). The game's time is never changed. Releases are never rescued. Every late press is written to the log (LATE RESCUE applied / refused: the step, the gamemode, the ticks tried, the one used or why none, the positions, the time). A rescued press goes into a recording at the step it was really used (the wave's stays where you pressed; its steeper way is in the recorded path)." },
            { "LIMITS PER GAMEMODE / GLOBAL MAXIMUM", "How many ticks earlier a press of each gamemode may be put (ticks at 240 TPS; 0 = off for that gamemode). For the wave: how many ticks too late a press may be for the steeper climb to make up for it. The global maximum is a hard cap over all of them. Nothing outside the limit is ever tried. AutoFix in the editor has its own range." },
            { "TIME BUDGET / SHOW RESCUES", "A rescue may compute this long (ms), then it gives up and nothing changes. SHOW RESCUES draws every attempt on the level: red = your press as taken (X where it dies), orange = the earlier ticks tried, green = the one used, yellow ring = where you pressed, cyan box = the tick used, -N = the ticks recovered, xN = the wave climbs N times as steep; the legend sits in the bottom-left corner." },
            { "FIX AN EARLY RELEASE TOO", "You let go a moment too soon and pressed again too late: the release may be put later as well. Off: only the press is moved." },
            { "SMOOTH MOVE", "After a rescue the picture of your icon slides onto its new way in 0.12 s. Off: it jumps there at once. The hitbox is the same either way." },
            { "MUST LIVE PAST THE HIT", "A rescue is only used if the icon lives at least this many ticks past the place where the late press would have died. More = fewer rescues, but safer ones." },
        };
        static const std::vector<HelpEntry>* const ALL[] = { &BASIC, &SMART, &VISUALS, &GAMEMODES, &ORBS, &KEYBINDS, &GRAPH, &BASIC, &STUDIO, &ASSIST, &STRAIGHT, &FUN, &DISPLAY,
            &LANGUAGE, &PRESETS, &RELEASES, &ENGINE, &LEVEL, &EXPERIMENTAL, &INTERFACE, &CLICKSYNC, &BANDS, &BASIC, &LATECLICK };
        return *ALL[tab < 0 || tab > 23 ? 0 : tab];    }

}
