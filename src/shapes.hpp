#pragma once

// THE LEVEL'S SHAPES (v1.0.15; the reader of the old "Alternate Assist 2.0", on its own now). Every hazard, block, slope, portal and orb is read
// once per level. blockedAhead() then says, tick by tick, which heights the icon's middle may not have: spikes as their boxes (turned ones as
// they really stand), saws as circles, things that triggers move where they will be by then. No ghost runs, only reading.

#include "engine.hpp"

namespace synca::shapes {

    // where the icon really is. (For half a second after a mirror portal the game draws it somewhere else, up to 150 units away.)
    inline CCPoint placeOf(PlayerObject* p) { return p->m_position; }

    // where the icon is at the end of a tick, and how big it is there (a size portal on the way changes that)
    struct Leg {
        float x = 0.f, halfW = 4.f, halfH = 4.f;
    };
    // the heights the icon's middle may not have (the shape, grown by the icon's own half height)
    struct Block {
        float lo, hi;
        int id;
        uint8_t kind;   // 0 kills | 1 a block: kills head on | 3 a block inside a D block: the wave slides along it
    };
    struct Ahead {
        std::vector<std::vector<Block>> at;   // per tick
        int planned = 0, guessed = 0, moved = 0;   // moving things: known from triggers, only seen moving, moved earlier and standing still now
    };
    void blockedAhead(PlayLayer* layer, std::vector<Leg> const& way, Ahead& out);

    // how many things that collide are moving right now between two x
    int movingBetween(float from, float to);

    // what a portal does to an icon that flies through it
    enum Portal : uint8_t { P_END = 0 /* another gamemode, dual, teleport */, P_GRAV_UP, P_GRAV_DOWN, P_GRAV_TOGGLE, P_MINI, P_BIG, P_SPEED };
    struct PortalAt {
        CCRect rect;
        uint8_t what = P_END;
        float speed = 0.f;   // units a second (P_SPEED)
        GameObject* obj = nullptr;
    };
    // the portals whose left edge is between two x, from left to right
    std::vector<PortalAt> const& portals(PlayLayer* layer);
    float unitsPerSecond(float playerSpeed);

    // the free heights around the icon, tick by tick (+-1e9 = open), for the straight fly
    // v1.0.39: it goes on through speed, gravity and size portals; `turns` = how the icon flies in each of these ticks
    struct Turn { bool upside = false, mini = false; };
    inline bool pastPortals = true;   // (test bench: false = the look ends at the first portal, as before v1.0.39)
    bool freeAround(PlayLayer* layer, PlayerObject* p, int ticks, std::vector<std::pair<float, float>>& out, std::vector<Turn>& turns);

    // ORBS: is an orb within reach of the next `ticks` ticks (no = no ghost probe for this press)
    bool orbInReach(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks);
    // the extra look past the orb when it is the last one of a chain
    int orbExtraLook(PlayLayer* layer, PlayerObject* p1, int ticks);
    // a quick double click may be aligned to an orb (orb spam)
    bool orbSpamAllowed(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks, bool idlePress = false);
    // how many orbs are ahead within that many ticks
    int orbCount(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks);

    // the orbs on a way, per tick: the heights (of the icon's middle) each one is touched from
    struct OrbTouch {
        float lo, hi;
        int id;
        bool blue;
    };
    void orbTouches(PlayerObject* p, std::vector<Leg> const& way, std::vector<std::vector<OrbTouch>>& out);

    // the size of the scan (for the log and the test bench)
    size_t count();
    GameObject* objectOf(int id);
    // a new level: read again
    void forget();
}
