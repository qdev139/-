#pragma once

// MACRO 2.0, milestone 4: AUTOFIX's search order (plain C++, unit tested in tools/tests/macro_autofix_test.cpp). The editor runs every
// candidate with the ghost (a fork of the main run from its saved state before the change) and offers the first one that lives past the
// death to a valid continuation; you accept it (undo works) or reject it (the search goes on).
//
// WHAT IS TRIED, nearest first: the last clicks before the death (the latest first), each moved whole (press and release together), then
// its release alone (a longer or shorter hold), then its press alone; every one by 1, 2, 3 ... steps up to the range, earlier first when
// both directions are on. A move that would pass another click is skipped (counted as tried).

#include "macro_edit.hpp"

#include <vector>

namespace synca::mc::fix {

    enum class Direction { Both = 0, Earlier = 1, Later = 2 };

    enum class Part { Whole = 0, Release = 1, Press = 2 };

    struct Candidate {
        int pressId = -1;
        int releaseId = -1;
        Part part = Part::Whole;
        int delta = 0;          // counter units (steps x the unit)
        int clickFrame = 0;     // where the press was
    };

    inline char const* partName(Part p) {
        switch (p) {
            case Part::Whole: return "the click";
            case Part::Release: return "its release";
            case Part::Press: return "its press";
        }
        return "";
    }

    class Search {
    public:
        // the clicks before `deathStamp` (all players), at most `maxClicks` of them, each shifted up to `range` steps
        void start(std::vector<Event> const& events, int deathStamp, int range, Direction dir, int unit, int maxClicks = 3) {
            m_list.clear();
            m_next = 0;
            unit = std::max(1, unit);
            range = std::clamp(range, 1, 2000);
            std::vector<Event const*> clicks;
            for (auto const& e : events) {
                if (e.down && e.frame <= deathStamp && !(e.flags & FLAG_SYNC)) clicks.push_back(&e);
            }
            std::vector<int> deltas;
            for (int k = 1; k <= range; ++k) {
                if (dir != Direction::Later) deltas.push_back(-k * unit);
                if (dir != Direction::Earlier) deltas.push_back(k * unit);
            }
            int taken = 0;
            for (size_t i = clicks.size(); i-- > 0 && taken < maxClicks; ++taken) {
                auto const& press = *clicks[i];
                for (Part part : { Part::Whole, Part::Release, Part::Press }) {
                    if (part == Part::Release && press.pair < 0) continue;
                    for (int d : deltas) {
                        Candidate c;
                        c.pressId = press.id;
                        c.releaseId = press.pair;
                        c.part = part;
                        c.delta = d;
                        c.clickFrame = press.frame;
                        m_list.push_back(c);
                    }
                }
            }
        }

        bool next(Candidate& out) {
            if (m_next >= m_list.size()) return false;
            out = m_list[m_next++];
            return true;
        }

        size_t tried() const { return m_next; }
        size_t total() const { return m_list.size(); }
        bool empty() const { return m_list.empty(); }

    private:
        std::vector<Candidate> m_list;
        size_t m_next = 0;
    };

    // the event list with the candidate applied; false = that move is not possible (it would pass another click, or go before the start)
    inline bool apply(std::vector<Event> const& events, Candidate const& c, std::vector<Event>& out, int& from, int minFrame = 0) {
        out = events;
        std::vector<int> ids;
        if (c.part == Part::Whole) {
            ids.push_back(c.pressId);
            if (c.releaseId >= 0) ids.push_back(c.releaseId);
        }
        else if (c.part == Part::Release) {
            if (c.releaseId < 0) return false;
            ids.push_back(c.releaseId);
        }
        else {
            // its press alone stays inside its own hold (past the release it would be the whole click moved, tried already)
            if (c.releaseId >= 0) {
                int p = edit::indexOf(events, c.pressId), r = edit::indexOf(events, c.releaseId);
                if (p >= 0 && r >= 0 && events[static_cast<size_t>(p)].frame + c.delta > events[static_cast<size_t>(r)].frame) return false;
            }
            ids.push_back(c.pressId);
        }
        auto r = edit::move(out, ids, c.delta, false, minFrame);
        if (!r.ok) return false;
        // AutoFix (and the windows) only retime a click within its own gap: a try that would carry an edge past another one is skipped
        // (moving freely is for your own edits)
        for (int player = 1; player <= 2; ++player) {
            if (edit::orderOf(out, player) != edit::orderOf(events, player)) return false;
        }
        from = r.from;
        return true;
    }
}
