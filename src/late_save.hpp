#pragma once

// LATE CLICK RESCUE (Macro 2.0, milestone 5) and the INPUT TRAIL: late_save.cpp.
//
// Presses only, never releases. A press of yours always goes to the game at once (nothing is delayed). The game's own player code (a hidden
// ghost, through the real level) plays that press from your icon at that moment: if it lives, nothing happens. If it dies, the same press is played 1, 2, 3 ... ticks earlier from the exact copy of each of those
// ticks, up to the gamemode's limit (never past the global maximum); the first earlier tick whose trajectory lives is used: your icon takes
// that trajectory's state (position, speed, gravity, the spin as the game turned it tick by tick). The game's time is never changed.
// THE WAVE (v1.0.41) is not put anywhere else: a late press makes it climb steeper than 45 degrees for some ticks (Bend), like a mini wave,
// until the game's own code (the same ghost) proves that it gets past.

#include <string>

class PlayLayer;
class PlayerObject;
class GameObject;

namespace synca::late {
    inline constexpr char const* LIMIT_KEYS[8] = { "late-limit-cube", "late-limit-ship", "late-limit-ball", "late-limit-ufo", "late-limit-wave",
        "late-limit-robot", "late-limit-spider", "late-limit-swing" };
    inline constexpr int LIMIT_DEFAULTS[8] = { 6, 4, 4, 4, 4, 6, 4, 4 };

    struct Settings {
        // the input trail (drawing only)
        bool trail = false;
        bool trailHitbox = false;      // your hitbox every tick, green holding / red not
        bool trailClicks = false;      // white circle where you pressed, white square where you released
        bool trailPath = false;        // your path as blue rings

        // late click rescue
        bool rescue = false;
        int limit[8] = { 6, 4, 4, 4, 4, 6, 4, 4 };   // ticks (at 240 TPS) per gamemode, 0 = off: cube ship ball ufo wave robot spider swing
        int maxLimit = 10;                           // the global maximum: no gamemode goes past it
        int budgetMs = 10;                            // one rescue may compute this long, then it gives up (your press stays as it was)
        bool show = true;                            // every attempt drawn on the level, with the legend
        bool earlyRelease = true;                    // an early release just before the late press may be put later too
        bool glide = true;                           // the picture slides onto the new way
        int pastDeath = 14;                          // a rescue must live this many ticks past where the late press died
    };
    inline Settings settings;

    // the wave moves `slope` times as far up or down for `left` more ticks, while the button is held
    struct Bend {
        float slope = 1.f;
        int left = 0;
    };
    inline Bend bend;                  // your icon's
    inline Bend* ghostBend = nullptr;  // a checked copy's own; none = a ghost of the buffer, which follows your icon's
    // right after an icon's update (`before` = its height before it), before its collisions
    void bendStep(PlayerObject* p, float before);

    void load();
    void beforeStep(PlayLayer* layer);
    void afterStep(PlayLayer* layer);
    // every frame, at its end (the rescue's glide of the picture)
    void frame(float dt);
    void onReset(PlayLayer* layer);
    void onQuit();
    // a press or release the game took (after the buffer); `injected` = given by the buffer or a macro, never rescued
    void onDelivered(PlayLayer* layer, bool down, bool isPlayer1, bool injected);
    // a gamemode's limit as used: its own, never past the global maximum (ticks at 240 TPS)
    int limitFor(int mode);
    std::string statusLine();
    // every value of an icon (position, speed, spin) into a hidden copy
    void copyIcon(PlayerObject* dst, PlayerObject* src);
}
