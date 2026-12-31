#pragma once

// MACRO RECOVERY (v1.65.0): a recording saved while the game was running (the live autosave) is checked before it is used again:
// impossible steps and players go, the events are put in step order, a press while the button is already down and a release while it is
// up are dropped (they would desync the playback), an open press at the end is closed, broken path points go. Nothing is guessed: what
// cannot be trusted is removed, and the report says how much. Plain C++ (unit tested).

#include "macro_core.hpp"

#include <cmath>
#include <string>

namespace synca::mc {

    struct RepairReport {
        size_t kept = 0;
        size_t badFrames = 0;
        size_t badPlayers = 0;
        size_t doubledPresses = 0;
        size_t orphanReleases = 0;
        size_t badPath = 0;
        int closedPresses = 0;
        bool usable = false;

        size_t removed() const { return badFrames + badPlayers + doubledPresses + orphanReleases; }
    };

    inline RepairReport repairList(Macro& m, std::vector<Event>& list) {
        RepairReport r;
        constexpr int MAX_FRAME = 100'000'000;
        std::vector<Event> clean;
        clean.reserve(list.size());
        for (auto const& e : list) {
            if (e.frame < 0 || e.frame > MAX_FRAME || !std::isfinite(e.x) || !std::isfinite(e.y)) {
                ++r.badFrames;
                continue;
            }
            if (e.player != 1 && e.player != 2) {
                ++r.badPlayers;
                continue;
            }
            clean.push_back(e);
        }
        std::stable_sort(clean.begin(), clean.end(), [](Event const& a, Event const& b) { return a.frame < b.frame; });
        std::vector<Event> out;
        out.reserve(clean.size());
        bool held[3] = { false, false, false };
        for (auto const& e : clean) {
            if (e.down && held[e.player]) {
                ++r.doubledPresses;
                continue;
            }
            if (!e.down && !held[e.player]) {
                ++r.orphanReleases;
                continue;
            }
            held[e.player] = e.down;
            out.push_back(e);
        }
        list = std::move(out);
        relinkByOrder(list);
        int end = list.empty() ? m.startFrame + 1 : list.back().frame + 1;
        r.closedPresses = finalize(m, list, end);
        r.kept = list.size();
        return r;
    }

    inline RepairReport repair(Macro& m) {
        auto r = repairList(m, m.events);
        if (!m.raw.empty()) repairList(m, m.raw);
        std::vector<PathPoint> path;
        path.reserve(m.path.size());
        for (auto const& p : m.path) {
            if (p.frame < 0 || !std::isfinite(p.x) || !std::isfinite(p.y)) {
                ++r.badPath;
                continue;
            }
            path.push_back(p);
        }
        std::stable_sort(path.begin(), path.end(), [](PathPoint const& a, PathPoint const& b) { return a.frame < b.frame; });
        m.path = std::move(path);
        std::sort(m.anchors.begin(), m.anchors.end());
        m.anchors.erase(std::unique(m.anchors.begin(), m.anchors.end()), m.anchors.end());
        int maxId = 0;
        for (auto const& e : m.events) maxId = std::max(maxId, e.id);
        for (auto const& e : m.raw) maxId = std::max(maxId, e.id);
        m.nextId = std::max(m.nextId, maxId + 1);
        r.usable = !m.events.empty();
        return r;
    }
}
