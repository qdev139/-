#pragma once

// THE CORRIDOR (v1.63.0). In the flying parts of a level GD keeps a floor and a ceiling around the height of the portal that started the part
// (GJGameState::m_portalY, eased in after the portal). The ghosts never touched it (a ghost's portal must not move your ground), so a ghost
// always used YOUR corridor: the path editor's ghost, starting at 0% while you were paused somewhere else, started outside it and was
// killed at once "by no object" (the editor's "always dies at 0.11%"), and a live ghost that passed a portal ahead of you kept the old one.
//
// Now the value GD really had is kept along the level as you play (by x), and a ghost's collision check uses the value at ITS place (the
// last one kept at or before it), then yours is put back at once. Parts you have not played yet use the nearest earlier value.

#include <Geode/Geode.hpp>
#include <algorithm>
#include <climits>
#include <cmath>
#include <map>

namespace synca::corridor {
    constexpr float BUCKET = 6.f;   // one value per 6 units of x

    inline int exact = 1;   // (test bench) 0: the ghosts pass portals as before v1.0.28

    // v1.0.28: the height belongs to it, and the middle is m_flyCameraTargetY (GJBaseGameLayer::getMinPortalY / getMaxPortalY). m_portalY, which was kept
    // here before, is always 0 in a level: every ghost flew with YOUR floor and ceiling
    struct Ground {
        float y = 0.f, height = 0.f;
        bool free = false;   // free mode: no floor and no ceiling
    };

    struct Track {
        PlayLayer* layer = nullptr;
        std::map<int, Ground> byX;    // (v1.0.28: as you came into the block of x ...
        std::map<int, Ground> after;  // ... and as you left it: a portal in the middle of a block counts from the portal on, not from the block's start)
        int lastBlock = INT_MIN;
        // v1.77.2: a ghost's estimate where you have not played yet: a gamemode portal the ghost passed sets the part after it (the
        // editor's ghost became a ship past a portal you never reached and kept the cube part's value: the ship was pinned to the floor)
        std::map<int, Ground> guess;
    };

    // v1.0.28: what a portal the ghost took sets counts for this one run of the ghost, from that tick on
    struct Run {
        bool on = false, dual = false;
        int block = 0;
        Ground ground;
    };
    inline Run run;
    inline void startRun() { run = Run {}; }

    inline Track& track() {
        static auto* t = new Track();   // never destroyed (no work at exit)
        return *t;
    }

    // a level was opened: nothing is known of it (a new level can stand at the address of the old one, and its floors were taken for this one)
    inline void forget() {
        track() = Track {};
        startRun();
    }

    // (the bindings of 2.2081 have no name for it yet, and call it a whole number)
    inline float& middle(GJGameState& s) {
#ifdef SYNCA_GD2091
        return s.m_flyCameraTargetY;
#else
        return *reinterpret_cast<float*>(&s.m_unkInt14);
#endif
    }

    inline Ground now(PlayLayer* layer) {
        auto& s = layer->m_gameState;
        return { middle(s), s.m_lastModeHeight, s.m_isFreeMode };
    }

    inline void put(PlayLayer* layer, Ground const& g) {
        auto& s = layer->m_gameState;
        middle(s) = g.y;
        s.m_lastModeHeight = g.height;
        s.m_isFreeMode = g.free;
    }

    // every real step (your icon, alive): GD's value where you are
    inline void record(PlayLayer* layer) {
        if (!layer || !layer->m_player1 || layer->m_player1->m_isDead) return;
        auto& t = track();
        if (t.layer != layer) {
            t.byX.clear();
            t.after.clear();
            t.lastBlock = INT_MIN;
            t.guess.clear();
            t.layer = layer;
        }
        int b = static_cast<int>(std::floor(layer->m_player1->getPositionX() / BUCKET));
        if (!exact || b != t.lastBlock) t.byX[b] = now(layer);
        t.after[b] = now(layer);
        t.lastBlock = b;
    }

    // the game's own heights: ship / UFO / wave / swing 300, ball 240, spider 270 (cube and robot have a ceiling in a dual only, 270)
    inline float heightOf(PlayerObject* p) {
        if (!p) return 0.f;
        return p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing ? 300.f : p->m_isBall ? 240.f : 270.f;
    }
    inline float heightOf(GameObjectType type) {
        using T = GameObjectType;
        return type == T::ShipPortal || type == T::UfoPortal || type == T::WavePortal || type == T::SwingPortal ? 300.f : type == T::BallPortal ? 240.f : 270.f;
    }

    // a ghost at ghostX went into the part that `portal` starts (its height, how high it is): floor and ceiling are worked out the way the game does it: around the portal, on the grid, never under the ground
    inline void ghostGround(PlayLayer* layer, float ghostX, GameObject* portal, float height, bool dual = false) {
        if (!layer || !portal) return;
        auto* effect = geode::cast::typeinfo_cast<EffectGameObject*>(portal);
        float base = portal->getPositionY() - height * 0.5f;
        if (!effect || !effect->m_cameraDisableGridSnap) base = std::floor(base / 30.f) * 30.f;
        run = { true, dual, static_cast<int>(std::floor(ghostX / BUCKET)), { std::max(90.f, base) + height * 0.5f, height, effect && effect->m_cameraIsFreeMode } };
    }

    // (before v1.0.28)
    inline void ghostPortal(PlayLayer* layer, float x, float y, GameObjectType type) {
        if (!layer) return;
        auto& t = track();
        if (t.layer != layer) {
            t.byX.clear();
            t.guess.clear();
            t.layer = layer;
        }
        int b = static_cast<int>(std::floor(x / BUCKET));
        if (!t.byX.empty() && t.byX.rbegin()->first > b + 2) return;
        using T = GameObjectType;
        float half = 0.f;
        if (type == T::ShipPortal || type == T::UfoPortal || type == T::WavePortal || type == T::SwingPortal) half = 150.f;
        else if (type == T::BallPortal || type == T::SpiderPortal) half = 120.f;
        float value = half > 0.f ? std::max(y, 90.f + half) : y;
        t.guess[b + 1] = { value, layer->m_gameState.m_lastModeHeight, layer->m_gameState.m_isFreeMode };
    }

    // the value at x (the last kept at or before it; before any, the first kept); `fallback` when nothing is known for this level
    inline Ground at(PlayLayer* layer, float x, Ground const& fallback) {
        auto& t = track();
        if (exact && run.on && (t.layer != layer || t.byX.empty())) return run.ground;
        if (t.layer != layer || (t.byX.empty() && t.guess.empty())) return fallback;
        int b = static_cast<int>(std::floor(x / BUCKET));
        if (exact) {
            auto it = t.byX.upper_bound(b);
            bool here = it != t.byX.begin() && (--it)->first == b;
            if (run.on && b >= run.block) return here && !run.dual && b > run.block + 1 ? it->second : run.ground;   // (played past it: the real values)
            if (it == t.byX.end() || it->first > b) return fallback;
            if (!here) return t.after.count(it->first) ? t.after[it->first] : it->second;
            bool yours = layer->m_player1 && static_cast<int>(std::floor(layer->m_player1->getPositionX() / BUCKET)) == b;
            return yours ? fallback : it->second;
        }
        // the last guess at or before x wins over a real value kept before that guess (the real ones end where you stopped playing)
        int guessKey = INT_MIN;
        Ground guessValue = fallback;
        if (auto g = t.guess.upper_bound(b); g != t.guess.begin()) {
            --g;
            guessKey = g->first;
            guessValue = g->second;
        }
        if (t.byX.empty()) return guessKey != INT_MIN ? guessValue : fallback;
        auto it = t.byX.upper_bound(b);
        if (it == t.byX.begin()) return guessKey != INT_MIN ? guessValue : it->second;
        --it;
        if (guessKey > it->first) return guessValue;
        return it->second;
    }

    // while it lives, the level has the floor and the ceiling of the place x (a spider's click looks for them, not only the collisions)
    struct There {
        PlayLayer* layer;
        Ground yours;
        There(PlayLayer* l, float x) : layer(exact ? l : nullptr) {
            if (!layer) return;
            yours = now(layer);
            put(layer, at(layer, x, yours));
        }
        ~There() { if (layer) put(layer, yours); }
        There(There const&) = delete;
        There& operator=(There const&) = delete;
    };
}
