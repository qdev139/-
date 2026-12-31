#pragma once

// MACRO CORE (Macro 2.0, milestone 1): the one-path input timeline and the macro file format. Plain C++, no Geode and no game code, so
// it is unit tested on its own (tools/tests/macro_core_test.cpp). The game side is macro_session.cpp.
//
// ONE PATH. A macro is one list of input events in game order. Practice never makes branches: when the game goes back to an earlier step
// (a respawn at a checkpoint, a restart, the frame stepper going back), every event from that step on is dropped (truncateFrom) and the
// held state is matched to what the game really holds there (syncHeld), so the list always describes the path that reached this point.
//
// EVENTS. Every press and release the game takes is kept, in the order it came, with the game's step counter (m_currentProgress) at
// that moment. Nothing is merged: three edges in one step are three events. A release is linked to the press it ends (pair), per player.
// Player 2 is only a separate player in 2-player levels; in a dual section driven by one input the event is Player 1's with FLAG_SHARED.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace synca::mc {

    constexpr int FORMAT_VERSION = 2;
    constexpr char const* FORMAT_MAGIC = "SYNCA-MACRO";

    enum EventFlags : uint8_t {
        FLAG_SHARED = 1,   // one input that drives both icons (dual with one input)
        FLAG_SYNC = 2,     // not your finger: added so the macro's held state matches the game's (start, respawn, end)
    };

    struct Event {
        int id = 0;
        int frame = 0;          // the game's step counter when the game took the input
        uint8_t player = 1;     // 1, or 2 = Player 2's own input in a 2-player level
        bool down = false;
        uint8_t flags = 0;
        int pair = -1;          // id of the linked press / release, -1 = none (an open press)
        uint8_t mode = 0;       // gamemode of that icon at the event
        float x = 0.f, y = 0.f; // where that icon was
        float frac = 0.f;       // v1.77.0 (M4): where inside its step the input ARRIVED (0..1, measured with the clock; the game still applies it
                                // on the step: metadata, never used to shift the event)
    };

    // v1.77.0 (M4) TIMELINE MARKERS: what the LEVEL did to the icon (never an input): a gamemode portal, gravity, size, dual, a teleport,
    // an orb used. Recorded for the editor and the drift report; playback never sends anything for them.
    enum class MarkerKind : uint8_t { Mode = 1, Gravity = 2, Size = 3, Dual = 4, Teleport = 5, Orb = 6 };

    struct Marker {
        int frame = 0;
        MarkerKind kind = MarkerKind::Mode;
        uint8_t player = 1;
        int value = 0;          // Mode: the new gamemode; Gravity: 1 = upside down; Size: 1 = mini; Dual: 1 = on; Orb: the object id
        float x = 0.f, y = 0.f;
    };

    inline char const* markerName(MarkerKind k) {
        switch (k) {
            case MarkerKind::Mode: return "gamemode";
            case MarkerKind::Gravity: return "gravity";
            case MarkerKind::Size: return "size";
            case MarkerKind::Dual: return "dual";
            case MarkerKind::Teleport: return "teleport";
            case MarkerKind::Orb: return "orb";
        }
        return "?";
    }

    // v1.77.0 (M5) PATH PINS: points you put on the level in the editor; the ghost's path is measured against them (a guide, not an input)
    struct Pin {
        float x = 0.f, y = 0.f;
    };

    struct PathPoint {
        int frame = 0;
        float x = 0.f, y = 0.f;
        uint8_t mode = 0;
        bool second = false;    // Player 2's position is valid (dual or 2-player)
        float x2 = 0.f, y2 = 0.f;
        // v1.82.0 FOLLOW THE PATH: the icons' exact physics state after this step (playback puts it back every step, so the run is the
        // recorded one even where the game's physics would land a little differently). Saved in the optional "state" section.
        bool exact = false;
        bool held = false, held2 = false;
        float mx = 0.f, my = 0.f, rot = 0.f;      // the physics position (m_position) and the rotation
        double vy = 0.0;
        float mx2 = 0.f, my2 = 0.f, rot2 = 0.f;
        double vy2 = 0.0;
    };

    // a click's measured timing window (the editor's WINDOWS, with the ghost): how many steps earlier and later the whole click still lives
    struct Window {
        int id = 0;        // the press
        int early = 0;
        int late = 0;
    };

    struct Macro {
        std::string name;
        int levelId = 0;
        std::string levelName;
        std::string gdVersion = "2.2081";
        int tps = 240;
        int startFrame = 0;          // the step the recording began at (0 = the start of the level)
        bool twoPlayer = false;
        int source = 0;              // 0 = what the game got (after the buffer), 1 = your fingers, 2 = both kept
        long long created = 0;       // unix seconds
        std::vector<Event> events;   // the path that is played
        std::vector<Event> raw;      // your fingers (source 1 or 2)
        std::vector<PathPoint> path; // where the icons were, every step
        std::vector<int> anchors;    // steps the recording went back to (practice respawns)
        std::vector<Window> windows; // measured windows (optional; the click guide sizes its notes by them)
        std::vector<Marker> markers; // v1.77.0: what the level did to the icons (optional)
        std::vector<Pin> pins;       // v1.77.0: the editor's path pins (optional)
        int cbf = -1;                // v1.77.0: Click Between Frames during the recording: -1 unknown, 0 off, 1 on
        float speed = 1.f;           // v1.77.0: the game speed (time scale) during the recording
        int nextId = 1;
    };

    // ---------------------------------------------------------------- pairs (v1.77.0, M5: kept by id, not by position)

    // every link is mutual, a press before its release, same player: the stored links can be trusted
    inline bool pairsValid(std::vector<Event> const& list) {
        std::unordered_map<int, size_t> at;
        at.reserve(list.size());
        for (size_t i = 0; i < list.size(); ++i) {
            if (!at.emplace(list[i].id, i).second) return false;   // a duplicate id
        }
        for (size_t i = 0; i < list.size(); ++i) {
            auto const& e = list[i];
            if (e.pair < 0) continue;
            auto it = at.find(e.pair);
            if (it == at.end()) return false;
            auto const& o = list[it->second];
            if (o.pair != e.id || o.player != e.player || o.down == e.down) return false;
            size_t press = e.down ? i : it->second, release = e.down ? it->second : i;
            if (press > release || list[press].frame > list[release].frame) return false;
        }
        return true;
    }

    // ---------------------------------------------------------------- the rate report (v1.77.0, M4: high-frequency macros)

    // what a macro asks of the game, measured honestly: CLICKS per second (press + release = one click) and EDGES per second (every press
    // and every release) over the busiest second, per player; and the steps that hold more than one edge of the same player (the game
    // applies them in order inside one step: a press and its release on one step is a 1-step tap at most, and may not register at all)
    struct Rates {
        int peakClicks = 0;   // presses in the busiest second
        int peakEdges = 0;    // presses + releases in the busiest second
        int crowdedSteps = 0; // steps with 2+ edges of one player
        int sameStepTaps = 0; // a press and its own release on the same step
    };

    inline Rates rates(std::vector<Event> const& list, int stepsPerSecond) {
        Rates r;
        stepsPerSecond = std::max(1, stepsPerSecond);
        for (int player = 1; player <= 2; ++player) {
            std::vector<int> presses, edges;
            int lastFrame = -1, onStep = 0;
            for (auto const& e : list) {
                if (e.player != player || (e.flags & FLAG_SYNC)) continue;
                edges.push_back(e.frame);
                if (e.down) presses.push_back(e.frame);
                if (e.frame == lastFrame) {
                    if (++onStep == 2) ++r.crowdedSteps;
                }
                else {
                    lastFrame = e.frame;
                    onStep = 1;
                }
            }
            auto peak = [&](std::vector<int> const& f) {
                int best = 0;
                size_t lo = 0;
                for (size_t hi = 0; hi < f.size(); ++hi) {
                    while (f[hi] - f[lo] >= stepsPerSecond) ++lo;
                    best = std::max(best, static_cast<int>(hi - lo + 1));
                }
                return best;
            };
            r.peakClicks = std::max(r.peakClicks, peak(presses));
            r.peakEdges = std::max(r.peakEdges, peak(edges));
        }
        std::unordered_map<int, int> frameOf;
        for (auto const& e : list) frameOf[e.id] = e.frame;
        for (auto const& e : list) {
            if (!e.down || e.pair < 0 || (e.flags & FLAG_SYNC)) continue;
            auto it = frameOf.find(e.pair);
            if (it != frameOf.end() && it->second == e.frame) ++r.sameStepTaps;
        }
        return r;
    }

    // ---------------------------------------------------------------- the timeline

    // the input state of `player` after every event at or before `frame`
    inline bool heldAt(std::vector<Event> const& list, int player, int frame) {
        bool held = false;
        for (auto const& e : list) {
            if (e.frame > frame) break;
            if (e.player == player) held = e.down;
        }
        return held;
    }

    // the links from the ORDER alone (what the game does with the edges as they come): a release ends the latest open press of the same
    // player before it. For recordings (an input that arrives for an earlier step) and files whose links are not kept.
    inline void relinkByOrder(std::vector<Event>& list) {
        for (auto& e : list) e.pair = -1;
        for (size_t i = 0; i < list.size(); ++i) {
            auto& e = list[i];
            if (e.down) continue;
            for (size_t j = i; j-- > 0;) {
                auto& p = list[j];
                if (p.player != e.player) continue;
                if (!p.down) break;          // the latest edge before it is a release: this release has no press
                if (p.pair < 0) {
                    p.pair = e.id;
                    e.pair = p.id;
                }
                break;
            }
        }
    }

    // the links again (v1.77.0, M5: by id, not by position): every link that is still valid stays (mutual, same player, the press first),
    // a broken one is undone, and a release left without a press ends the latest open press of the same player before it, when the edge just
    // before it (of that player) is that press or another click's edge (never across a release that has no press)
    inline void relink(std::vector<Event>& list) {
        std::unordered_map<int, size_t> at;
        at.reserve(list.size());
        for (size_t i = 0; i < list.size(); ++i) at[list[i].id] = i;
        for (size_t i = 0; i < list.size(); ++i) {
            auto& e = list[i];
            if (e.pair < 0) continue;
            auto it = at.find(e.pair);
            bool ok = it != at.end();
            if (ok) {
                auto const& o = list[it->second];
                size_t press = e.down ? i : it->second, release = e.down ? it->second : i;
                ok = o.pair == e.id && o.player == e.player && o.down != e.down && press < release && list[press].frame <= list[release].frame;
            }
            if (!ok) e.pair = -1;
        }
        for (size_t i = 0; i < list.size(); ++i) {
            auto& e = list[i];
            if (e.down || e.pair >= 0) continue;
            for (size_t j = i; j-- > 0;) {
                auto& p = list[j];
                if (p.player != e.player) continue;
                if (!p.down && p.pair < 0) break;   // a release with no press before it: this one has none either
                if (p.down && p.pair < 0) {
                    p.pair = e.id;
                    e.pair = p.id;
                    break;
                }
            }
        }
    }

    // a new event, after everything at the same or an earlier step (arrival order kept inside a step)
    inline Event& append(Macro& m, std::vector<Event>& list, Event e) {
        e.id = m.nextId++;
        e.pair = -1;
        auto it = std::upper_bound(list.begin(), list.end(), e.frame, [](int f, Event const& x) { return f < x.frame; });
        bool atEnd = it == list.end();
        it = list.insert(it, e);
        size_t index = static_cast<size_t>(it - list.begin());
        if (!atEnd) {
            relinkByOrder(list);
            return list[index];
        }
        // the usual case (recording): link with the latest open press of the same player
        if (!list[index].down) {
            for (size_t j = index; j-- > 0;) {
                auto& p = list[j];
                if (p.player != list[index].player) continue;
                if (p.down && p.pair < 0) {
                    p.pair = list[index].id;
                    list[index].pair = p.id;
                }
                break;
            }
        }
        return list[index];
    }

    namespace detail {
        // the events that are gone: a kept event linked to one of them is open again (a press whose release went)
        inline void unlinkRemoved(std::vector<Event>& list, std::unordered_set<int> const& removed) {
            if (removed.empty()) return;
            for (auto& e : list) {
                if (e.pair >= 0 && removed.count(e.pair)) e.pair = -1;
            }
        }
    }

    // drop everything the game has not reached again: events at or after `frame`
    inline size_t truncateFrom(std::vector<Event>& list, int frame) {
        std::unordered_set<int> removed;
        for (auto const& e : list) {
            if (e.frame >= frame) removed.insert(e.id);
        }
        if (removed.empty()) return 0;
        list.erase(std::remove_if(list.begin(), list.end(), [frame](Event const& e) { return e.frame >= frame; }), list.end());
        detail::unlinkRemoved(list, removed);
        return removed.size();
    }

    // a practice respawn: the checkpoint was placed when the list had `n` events, and exactly those are in the state it restored
    // (counting, not comparing step numbers, so an input of the checkpoint's own step is kept or dropped as the game did)
    inline size_t truncateToCount(std::vector<Event>& list, size_t n) {
        if (list.size() <= n) return 0;
        std::unordered_set<int> removed;
        for (size_t i = n; i < list.size(); ++i) removed.insert(list[i].id);
        list.resize(n);
        detail::unlinkRemoved(list, removed);
        return removed.size();
    }

    inline void truncatePath(std::vector<PathPoint>& path, int frame) {
        path.erase(std::remove_if(path.begin(), path.end(), [frame](PathPoint const& p) { return p.frame >= frame; }), path.end());
    }

    // the macro holds what the game holds at `frame` (an edge is added at `frame` when they differ); true = an edge was added
    inline bool syncHeld(Macro& m, std::vector<Event>& list, int frame, int player, bool held, uint8_t flags = 0) {
        if (heldAt(list, player, frame) == held) return false;
        Event e;
        e.frame = frame;
        e.player = static_cast<uint8_t>(player);
        e.down = held;
        e.flags = static_cast<uint8_t>(flags | FLAG_SYNC);
        append(m, list, e);
        return true;
    }

    // the end of a recording: an open press gets its release at `endFrame`, so nothing stays held
    inline int finalize(Macro& m, std::vector<Event>& list, int endFrame) {
        std::vector<Event> open;
        for (auto const& e : list) {
            if (e.down && e.pair < 0) open.push_back(e);
        }
        for (auto const& p : open) {
            Event r;
            r.frame = std::max(endFrame, p.frame);
            r.player = p.player;
            r.down = false;
            r.flags = static_cast<uint8_t>((p.flags & FLAG_SHARED) | FLAG_SYNC);
            r.mode = p.mode;
            append(m, list, r);
        }
        return static_cast<int>(open.size());
    }

    struct Counts {
        int presses = 0, releases = 0, synced = 0, open = 0;
    };
    inline Counts count(std::vector<Event> const& list) {
        Counts c;
        for (auto const& e : list) {
            if (e.flags & FLAG_SYNC) ++c.synced;
            else if (e.down) ++c.presses;
            else ++c.releases;
            if (e.down && e.pair < 0) ++c.open;
        }
        return c;
    }

    inline int lastFrame(Macro const& m) {
        int last = m.startFrame;
        if (!m.events.empty()) last = std::max(last, m.events.back().frame);
        if (!m.path.empty()) last = std::max(last, m.path.back().frame);
        return last;
    }

    // how many counter units one physics step is, read from the recorded path (the most common gap between two steps); 1 without a path
    // how much the counter grows in one physics step. A macro with no recorded path (one made in the editor) takes the game's own: 2, measured
    // again in every level (macro_session.cpp, probeStep)
    inline int gameUnit = 2;
    inline int stepUnit(Macro const& m) {
        if (m.path.size() < 2) return gameUnit;
        int counts[9] = {};
        for (size_t i = 1; i < m.path.size(); ++i) {
            int d = m.path[i].frame - m.path[i - 1].frame;
            if (d >= 1 && d <= 8) ++counts[d];
        }
        int best = 1;
        for (int d = 1; d <= 8; ++d) {
            if (counts[d] > counts[best]) best = d;
        }
        return best;
    }

    // v1.0.33: macros made in the editor before counted 1 a step where the game counts 2, so every click of theirs came at half its time.
    // Such a macro (its path grows by 1, or it has no path and an odd step) gets the game's numbers. True when something was changed
    inline bool repairUnit(Macro& m) {
        if (gameUnit < 2 || m.tps != 240) return false;
        bool old = m.path.size() >= 2 ? stepUnit(m) == 1 : std::any_of(m.events.begin(), m.events.end(), [](Event const& e) { return e.frame % 2 != 0; });
        if (!old) return false;
        for (auto* list : { &m.events, &m.raw }) for (auto& e : *list) e.frame *= gameUnit;
        for (auto& p : m.path) p.frame *= gameUnit;
        for (auto& a : m.anchors) a *= gameUnit;
        for (auto& k : m.markers) k.frame *= gameUnit;
        m.startFrame *= gameUnit;
        return true;
    }

    // the recorded path point at or before `frame` (nullptr before the path starts)
    inline PathPoint const* pathAt(Macro const& m, int frame) {
        auto it = std::upper_bound(m.path.begin(), m.path.end(), frame, [](int f, PathPoint const& p) { return f < p.frame; });
        if (it == m.path.begin()) return nullptr;
        return &*(it - 1);
    }

    // ---------------------------------------------------------------- the file format (text, versioned)

    namespace detail {
        inline std::string oneLine(std::string s) {
            for (auto& c : s) {
                if (c == '\n' || c == '\r') c = ' ';
            }
            return s;
        }

        inline void writeEvents(std::ostringstream& out, char const* tag, std::vector<Event> const& list) {
            out << tag << ' ' << list.size() << '\n';
            for (auto const& e : list) {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "%d %d %d %d %d %d %d %.3f %.3f\n", e.id, e.frame, static_cast<int>(e.player), e.down ? 1 : 0,
                    static_cast<int>(e.flags), e.pair, static_cast<int>(e.mode), e.x, e.y);
                out << buf;
            }
        }

        inline bool readEvents(std::istringstream& in, char const* tag, std::vector<Event>& list, std::string& error) {
            std::string word;
            size_t n = 0;
            if (!(in >> word >> n) || word != tag) {
                error = std::string("missing the ") + tag + " section";
                return false;
            }
            if (n > 5000000) {
                error = std::string("too many ") + tag;
                return false;
            }
            list.clear();
            list.reserve(n);
            int lastFrame = -2147483647;
            for (size_t i = 0; i < n; ++i) {
                Event e;
                int player = 0, down = 0, flags = 0, mode = 0;
                if (!(in >> e.id >> e.frame >> player >> down >> flags >> e.pair >> mode >> e.x >> e.y)) {
                    error = std::string("a broken ") + tag + " line (" + std::to_string(i + 1) + ")";
                    return false;
                }
                if ((player != 1 && player != 2) || (down != 0 && down != 1) || e.frame < 0 || e.frame < lastFrame) {
                    error = std::string("a ") + tag + " line out of order or out of range (" + std::to_string(i + 1) + ")";
                    return false;
                }
                lastFrame = e.frame;
                e.player = static_cast<uint8_t>(player);
                e.down = down == 1;
                e.flags = static_cast<uint8_t>(flags);
                e.mode = static_cast<uint8_t>(mode);
                list.push_back(e);
            }
            return true;
        }

        inline std::string restOfLine(std::istringstream& in) {
            std::string rest;
            std::getline(in, rest);
            size_t start = rest.find_first_not_of(' ');
            return start == std::string::npos ? std::string() : rest.substr(start);
        }
    }

    inline std::string write(Macro const& m) {
        std::ostringstream out;
        out << FORMAT_MAGIC << ' ' << FORMAT_VERSION << '\n';
        out << "name " << detail::oneLine(m.name) << '\n';
        out << "level " << m.levelId << ' ' << detail::oneLine(m.levelName) << '\n';
        out << "gd " << detail::oneLine(m.gdVersion) << '\n';
        out << "tps " << m.tps << '\n';
        out << "start " << m.startFrame << '\n';
        out << "players " << (m.twoPlayer ? 2 : 1) << '\n';
        out << "source " << m.source << '\n';
        out << "created " << m.created << '\n';
        detail::writeEvents(out, "events", m.events);
        detail::writeEvents(out, "raw", m.raw);
        out << "path " << m.path.size() << '\n';
        for (auto const& p : m.path) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "%d %.3f %.3f %d %d %.3f %.3f\n", p.frame, p.x, p.y, static_cast<int>(p.mode), p.second ? 1 : 0, p.x2, p.y2);
            out << buf;
        }
        out << "anchors " << m.anchors.size() << '\n';
        for (int a : m.anchors) out << a << '\n';
        if (!m.windows.empty()) {
            out << "windows " << m.windows.size() << '\n';
            for (auto const& w : m.windows) out << w.id << ' ' << w.early << ' ' << w.late << '\n';
        }
        // v1.77.0 optional sections (an older Synca refuses a file that has them: it says the file is cut short)
        size_t nFrac = 0;
        for (auto const* list : { &m.events, &m.raw }) {
            for (auto const& e : *list) if (e.frac > 0.f) ++nFrac;
        }
        if (nFrac > 0) {
            out << "fracs " << nFrac << '\n';
            for (auto const* list : { &m.events, &m.raw }) {
                for (auto const& e : *list) {
                    if (e.frac <= 0.f) continue;
                    char buf[48];
                    std::snprintf(buf, sizeof(buf), "%d %.3f\n", e.id, e.frac);
                    out << buf;
                }
            }
        }
        if (!m.markers.empty()) {
            out << "markers " << m.markers.size() << '\n';
            for (auto const& k : m.markers) {
                char buf[96];
                std::snprintf(buf, sizeof(buf), "%d %d %d %d %.3f %.3f\n", k.frame, static_cast<int>(k.kind), static_cast<int>(k.player), k.value, k.x, k.y);
                out << buf;
            }
        }
        if (!m.pins.empty()) {
            out << "pins " << m.pins.size() << '\n';
            for (auto const& p : m.pins) {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "%.3f %.3f\n", p.x, p.y);
                out << buf;
            }
        }
        // v1.82.0: the exact state of every step that has one (full precision: playback puts these values back)
        size_t nState = 0;
        for (auto const& p : m.path) if (p.exact) ++nState;
        if (nState > 0) {
            out << "state " << nState << '\n';
            for (auto const& p : m.path) {
                if (!p.exact) continue;
                char buf[400];
                bool two = p.second;   // Player 2's values only when Player 2 is there
                std::snprintf(buf, sizeof(buf), "%d %d %.9g %.9g %.9g %.9g %.9g %.17g %d %.9g %.9g %.9g %.9g %.9g %.17g\n", p.frame,
                    (p.held ? 1 : 0) | (two && p.held2 ? 2 : 0), p.x, p.y, p.mx, p.my, p.rot, p.vy, two ? 1 : 0, two ? p.x2 : 0.f, two ? p.y2 : 0.f,
                    two ? p.mx2 : 0.f, two ? p.my2 : 0.f, two ? p.rot2 : 0.f, two ? p.vy2 : 0.0);
                out << buf;
            }
        }
        if (m.cbf >= 0 || m.speed != 1.f) {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "env %d %.4f\n", m.cbf, m.speed);
            out << buf;
        }
        // the links as they are (read back only when they are all valid)
        out << "pairs\n";
        out << "end\n";
        return out.str();
    }

    // nullopt = refused, with the reason in `error` (a file of another version, a broken or cut file)
    inline std::optional<Macro> read(std::string const& text, std::string& error) {
        std::istringstream in(text);
        std::string magic;
        int version = 0;
        if (!(in >> magic >> version) || magic != FORMAT_MAGIC) {
            error = "not a macro file";
            return std::nullopt;
        }
        if (version != FORMAT_VERSION) {
            error = "a macro of format " + std::to_string(version) + " (this version reads format " + std::to_string(FORMAT_VERSION) + ")";
            return std::nullopt;
        }
        Macro m;
        std::string word;
        auto expect = [&](char const* tag) {
            if (!(in >> word) || word != tag) {
                error = std::string("missing '") + tag + "'";
                return false;
            }
            return true;
        };
        int players = 1;
        if (!expect("name")) return std::nullopt;
        m.name = detail::restOfLine(in);
        if (!expect("level") || !(in >> m.levelId)) return std::nullopt;
        m.levelName = detail::restOfLine(in);
        if (!expect("gd")) return std::nullopt;
        m.gdVersion = detail::restOfLine(in);
        if (!expect("tps") || !(in >> m.tps)) return std::nullopt;
        if (!expect("start") || !(in >> m.startFrame)) return std::nullopt;
        if (!expect("players") || !(in >> players)) return std::nullopt;
        if (!expect("source") || !(in >> m.source)) return std::nullopt;
        if (!expect("created") || !(in >> m.created)) return std::nullopt;
        m.twoPlayer = players == 2;
        if (m.tps < 1 || m.tps > 100000 || m.source < 0 || m.source > 2) {
            error = "a value out of range in the header";
            return std::nullopt;
        }
        if (!detail::readEvents(in, "events", m.events, error)) return std::nullopt;
        if (!detail::readEvents(in, "raw", m.raw, error)) return std::nullopt;
        size_t n = 0;
        if (!expect("path") || !(in >> n) || n > 20000000) {
            if (error.empty()) error = "a broken path section";
            return std::nullopt;
        }
        m.path.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            PathPoint p;
            int mode = 0, second = 0;
            if (!(in >> p.frame >> p.x >> p.y >> mode >> second >> p.x2 >> p.y2)) {
                error = "a broken path line (" + std::to_string(i + 1) + ")";
                return std::nullopt;
            }
            p.mode = static_cast<uint8_t>(mode);
            p.second = second == 1;
            m.path.push_back(p);
        }
        if (!expect("anchors") || !(in >> n) || n > 1000000) {
            if (error.empty()) error = "a broken anchors section";
            return std::nullopt;
        }
        for (size_t i = 0; i < n; ++i) {
            int a = 0;
            if (!(in >> a)) {
                error = "a broken anchors line";
                return std::nullopt;
            }
            m.anchors.push_back(a);
        }
        // optional sections, then the end
        if (!(in >> word)) {
            error = "the file is cut short (no 'end')";
            return std::nullopt;
        }
        bool keepPairs = false;
        while (word != "end") {
            if (word == "windows") {
                if (!(in >> n) || n > 5000000) {
                    error = "a broken windows section";
                    return std::nullopt;
                }
                for (size_t i = 0; i < n; ++i) {
                    Window w;
                    if (!(in >> w.id >> w.early >> w.late)) {
                        error = "a broken windows line";
                        return std::nullopt;
                    }
                    m.windows.push_back(w);
                }
            }
            else if (word == "fracs") {
                if (!(in >> n) || n > 10000000) {
                    error = "a broken fracs section";
                    return std::nullopt;
                }
                std::unordered_map<int, float> fr;
                for (size_t i = 0; i < n; ++i) {
                    int id = 0;
                    float f = 0.f;
                    if (!(in >> id >> f)) {
                        error = "a broken fracs line";
                        return std::nullopt;
                    }
                    fr[id] = std::clamp(f, 0.f, 0.999f);
                }
                for (auto* list : { &m.events, &m.raw }) {
                    for (auto& e : *list) {
                        if (auto it = fr.find(e.id); it != fr.end()) e.frac = it->second;
                    }
                }
            }
            else if (word == "markers") {
                if (!(in >> n) || n > 5000000) {
                    error = "a broken markers section";
                    return std::nullopt;
                }
                for (size_t i = 0; i < n; ++i) {
                    Marker k;
                    int kind = 0, player = 0;
                    if (!(in >> k.frame >> kind >> player >> k.value >> k.x >> k.y) || kind < 1 || kind > 6 || (player != 1 && player != 2)) {
                        error = "a broken markers line";
                        return std::nullopt;
                    }
                    k.kind = static_cast<MarkerKind>(kind);
                    k.player = static_cast<uint8_t>(player);
                    m.markers.push_back(k);
                }
            }
            else if (word == "pins") {
                if (!(in >> n) || n > 100000) {
                    error = "a broken pins section";
                    return std::nullopt;
                }
                for (size_t i = 0; i < n; ++i) {
                    Pin p;
                    if (!(in >> p.x >> p.y)) {
                        error = "a broken pins line";
                        return std::nullopt;
                    }
                    m.pins.push_back(p);
                }
            }
            else if (word == "env") {
                if (!(in >> m.cbf >> m.speed) || m.cbf < -1 || m.cbf > 1 || !(m.speed > 0.f) || m.speed > 100.f) {
                    error = "a broken env line";
                    return std::nullopt;
                }
            }
            else if (word == "state") {
                if (!(in >> n) || n > 20000000) {
                    error = "a broken state section";
                    return std::nullopt;
                }
                size_t at = 0;
                for (size_t i = 0; i < n; ++i) {
                    PathPoint s;
                    int held = 0, second = 0;
                    if (!(in >> s.frame >> held >> s.x >> s.y >> s.mx >> s.my >> s.rot >> s.vy >> second >> s.x2 >> s.y2 >> s.mx2 >> s.my2 >> s.rot2 >> s.vy2) ||
                        !std::isfinite(s.vy) || !std::isfinite(s.vy2)) {
                        error = "a broken state line";
                        return std::nullopt;
                    }
                    // onto the path point of the same step (both lists are in step order)
                    while (at < m.path.size() && m.path[at].frame < s.frame) ++at;
                    if (at >= m.path.size() || m.path[at].frame != s.frame) continue;
                    auto& p = m.path[at];
                    p.exact = true;
                    p.held = (held & 1) != 0;
                    p.held2 = (held & 2) != 0;
                    p.x = s.x;
                    p.y = s.y;
                    p.mx = s.mx;
                    p.my = s.my;
                    p.rot = s.rot;
                    p.vy = s.vy;
                    if (second == 1) {
                        p.x2 = s.x2;
                        p.y2 = s.y2;
                        p.mx2 = s.mx2;
                        p.my2 = s.my2;
                        p.rot2 = s.rot2;
                        p.vy2 = s.vy2;
                    }
                }
            }
            else if (word == "pairs") {
                keepPairs = true;
            }
            else {
                error = "an unknown section '" + word + "' (a newer version's file?)";
                return std::nullopt;
            }
            if (!(in >> word)) {
                error = "the file is cut short (no 'end')";
                return std::nullopt;
            }
        }
        int maxId = 0;
        for (auto const& e : m.events) maxId = std::max(maxId, e.id);
        for (auto const& e : m.raw) maxId = std::max(maxId, e.id);
        m.nextId = maxId + 1;
        // v1.77.0: a file that kept its links keeps them when every one is valid (two clicks that overlap stay the clicks you made);
        // otherwise (an old file, a hand edit) they are rebuilt from the order, so a wrong number can never point at the wrong event
        if (!keepPairs || !pairsValid(m.events)) relinkByOrder(m.events);
        if (!keepPairs || !pairsValid(m.raw)) relinkByOrder(m.raw);
        return m;
    }
}
