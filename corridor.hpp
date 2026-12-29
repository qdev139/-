#pragma once

// THE CORRIDOR (v1.63.0). In the flying parts of a level GD keeps a floor and a ceiling around the height of the portal that started the part
// (GJGameState::m_portalY, eased in after the portal). The ghosts never touched it (a ghost's portal must not move your ground), so a ghost
// always used YOUR corridor: the path editor's ghost, starting at 0% while you were paused somewhere else, started outside it and was
// killed at once "by no object" (the editor's "always dies at 0.11%"), and a live ghost that passed a portal ahead of you kept the old one.
//
// Now the value GD really had is kept along the level as you play (by x), and a ghost's collision check uses the value at ITS place (the
// last one kept at or before it), then yours is put back at once. Parts you have not played yet use the nearest earlier value.

#include <Geode/Geode.hpp>
#include <climits>
#include <cmath>
#include <map>

namespace synca::corridor {
    constexpr float BUCKET = 6.f;   // one value per 6 units of x

    struct Track {
        PlayLayer* layer = nullptr;
        std::map<int, float> byX;
        // v1.77.2: a ghost's estimate where you have not played yet: a gamemode portal the ghost passed sets the part after it (the
        // editor's ghost became a ship past a portal you never reached and kept the cube part's value: the ship was pinned to the floor)
        std::map<int, float> guess;
    };

    inline Track& track() {
        static auto* t = new Track();   // never destroyed (no work at exit)
        return *t;
    }

    // every real step (your icon, alive): GD's value where you are
    inline void record(PlayLayer* layer) {
        if (!layer || !layer->m_player1 || layer->m_player1->m_isDead) return;
        auto& t = track();
        if (t.layer != layer) {
            t.byX.clear();
            t.guess.clear();
            t.layer = layer;
        }
        int b = static_cast<int>(std::floor(layer->m_player1->getPositionX() / BUCKET));
        t.byX[b] = layer->m_gameState.m_portalY;
    }

    // a ghost passed a gamemode portal at (x, y): unless you have played past it (a real value after it is kept), the part after it
    // is guessed from the portal: GD centres a flying part on the portal, never letting its floor go under the ground (y 90):
    // 10 blocks tall for ship / UFO / wave / swing, 8 for ball / spider
    inline void ghostPortal(PlayLayer* layer, float x, float y, GameObjectType type) {
        if (!layer) return;
        auto& t = track();
        if (t.layer != layer) {
            t.byX.clear();
            t.guess.clear();
            t.layer = layer;
        }
        int b = static_cast<int>(std::floor(x / BUCKET));
        if (!t.byX.empty() && t.byX.rbegin()->first > b + 2) return;   // played past it: the real values are there
        using T = GameObjectType;
        float half = 0.f;
        if (type == T::ShipPortal || type == T::UfoPortal || type == T::WavePortal || type == T::SwingPortal) half = 150.f;
        else if (type == T::BallPortal || type == T::SpiderPortal) half = 120.f;
        float value = half > 0.f ? std::max(y, 90.f + half) : y;
        t.guess[b + 1] = value;
    }

    // the value at x (the last kept at or before it; before any, the first kept); `fallback` when nothing is known for this level
    inline float at(PlayLayer* layer, float x, float fallback) {
        auto& t = track();
        if (t.layer != layer || (t.byX.empty() && t.guess.empty())) return fallback;
        int b = static_cast<int>(std::floor(x / BUCKET));
        // the last guess at or before x wins over a real value kept before that guess (the real ones end where you stopped playing)
        int guessKey = INT_MIN;
        float guessValue = fallback;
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
}
