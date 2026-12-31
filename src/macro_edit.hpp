#pragma once

// MACRO 2.0, milestone 3: THE EDITOR'S OPERATIONS on a macro's event list. Plain C++ (no game code), unit tested on its own
// (tools/tests/macro_edit_test.cpp). The editor screen is macro_editor.cpp.
//
// v1.63.0, FREE EDITING: a press and a release are two edges you move on their own, anywhere (the old rule that refused a move past
// another edge and an added click "in the way" is gone: a 120 CPS spam is a click every 2 steps). What an edge means comes from the order
// on the timeline: every release ends the press before it, a press while held and a release while up do nothing (exactly as the game
// takes them), so the ghost plays whatever order you make. Only "before the start of the macro" is refused.
// Every result says from which step the macro changed, so the ghost runs again only from the saved state before it.

#include "macro_core.hpp"

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace synca::mc::edit {

    struct Result {
        bool ok = false;
        std::string why;            // refused: the reason (nothing was changed)
        int from = 0;               // the earliest step the change touches
        std::vector<int> select;    // the ids to select after it
    };

    inline Result refuse(std::string why) {
        Result r;
        r.why = std::move(why);
        return r;
    }

    inline int indexOf(std::vector<Event> const& list, int id) {
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i].id == id) return static_cast<int>(i);
        }
        return -1;
    }

    // the ids with the other half of every click among them (a press brings its release and the other way round)
    inline std::vector<int> withPairs(std::vector<Event> const& list, std::vector<int> const& ids) {
        std::set<int> all(ids.begin(), ids.end());
        for (int id : ids) {
            int i = indexOf(list, id);
            if (i >= 0 && list[static_cast<size_t>(i)].pair >= 0) all.insert(list[static_cast<size_t>(i)].pair);
        }
        return { all.begin(), all.end() };
    }

    // the order of every player's edges (the ids in list order), the thing an edit must not change by accident
    inline std::vector<int> orderOf(std::vector<Event> const& list, int player) {
        std::vector<int> out;
        for (auto const& e : list) {
            if (e.player == player) out.push_back(e.id);
        }
        return out;
    }

    // events sorted by step; events on the same step keep the order they had (so a press stays before its release on one step)
    inline void sortStable(std::vector<Event>& list) {
        std::stable_sort(list.begin(), list.end(), [](Event const& a, Event const& b) { return a.frame < b.frame; });
    }

    // ADD CLICK (free): a press at `frame` and its release `hold` steps later, for `player`. Never refused (but before the start):
    //  - inside a hold of that player it is a re-click: the hold lets go at `frame` and is pressed again the next step (until its release)
    //  - when the next edge of that player is nearer than `hold`, the release goes one step before it (at least on the press's own step)
    // `unit` = counter units per step
    inline Result addClick(Macro& m, std::vector<Event>& list, int player, int frame, int hold, uint8_t flags, uint8_t mode, int minFrame = 0,
        int unit = 1) {
        if (frame < minFrame) return refuse("before the start of the macro");
        hold = std::max(0, hold);
        unit = std::max(1, unit);
        Event edge;
        edge.player = static_cast<uint8_t>(player);
        edge.flags = flags;
        edge.mode = mode;
        Result r;
        r.ok = true;
        r.from = frame;
        if (heldAt(list, player, frame)) {
            Event release = edge;
            release.frame = frame;
            release.down = false;
            int releaseId = append(m, list, release).id;
            Event press = edge;
            press.frame = frame + unit;
            press.down = true;
            int pressId = append(m, list, press).id;
            relink(list);
            r.select = { releaseId, pressId };
            return r;
        }
        int next = 1 << 30;
        for (auto const& e : list) {
            if (e.player != player || e.frame < frame) continue;
            if (e.frame == frame && !e.down) continue;   // a release on this very step comes before the new press
            next = std::min(next, e.frame);
        }
        int releaseAt = frame + hold;
        if (next != (1 << 30) && releaseAt >= next) releaseAt = std::max(frame, next - unit);
        Event press = edge;
        press.frame = frame;
        press.down = true;
        int pressId = append(m, list, press).id;
        Event release = edge;
        release.frame = releaseAt;
        release.down = false;
        int releaseId = append(m, list, release).id;
        relink(list);
        r.select = { pressId, releaseId };
        return r;
    }

    // DELETE (free): a press takes its release with it (a release with no press means nothing); a release alone goes alone (that hold then
    // lasts until the next release)
    inline Result remove(std::vector<Event>& list, std::vector<int> const& ids) {
        std::set<int> gone;
        for (int id : ids) {
            int i = indexOf(list, id);
            if (i < 0) continue;
            auto const& e = list[static_cast<size_t>(i)];
            gone.insert(id);
            if (e.down && e.pair >= 0) gone.insert(e.pair);
        }
        if (gone.empty()) return refuse("nothing selected");
        int from = 1 << 30;
        for (auto const& e : list) {
            if (gone.count(e.id)) from = std::min(from, e.frame);
        }
        if (from == 1 << 30) return refuse("nothing selected");
        list.erase(std::remove_if(list.begin(), list.end(), [&](Event const& e) { return gone.count(e.id) > 0; }), list.end());
        relink(list);
        Result r;
        r.ok = true;
        r.from = from;
        return r;
    }

    // MOVE (free): the events `delta` steps (with the other half of each click when `keepPairs`), past other edges too: the timeline's
    // order decides what each edge does from then on. Refused only before `minFrame`.
    // v1.77.0 (M5) A CLICK STAYS A CLICK: the links are kept by id, and an edge moved alone never crosses its own other half: a press moved
    // past its release takes the release with it (the hold you had stays), a release moved before its press stops on the press's step (one
    // step after it when the hold was longer). Other clicks are never touched.
    inline Result move(std::vector<Event>& list, std::vector<int> const& ids, int delta, bool keepPairs, int minFrame = 0, int unit = 1) {
        auto chosen = keepPairs ? withPairs(list, ids) : ids;
        if (chosen.empty()) return refuse("nothing selected");
        if (delta == 0) {
            Result r;
            r.ok = true;
            r.select = chosen;
            return r;
        }
        std::set<int> moving(chosen.begin(), chosen.end());
        unit = std::max(1, unit);
        auto copy = list;
        int from = 1 << 30;
        for (auto& e : copy) {
            if (!moving.count(e.id)) continue;
            from = std::min({ from, e.frame, e.frame + delta });
            e.frame += delta;
            if (e.frame < minFrame) return refuse("it would go before the start of the macro");
        }
        if (from == 1 << 30) return refuse("nothing selected");
        // the other half of a click that moved alone, where the move would put it on the wrong side
        std::unordered_map<int, size_t> at;
        for (size_t i = 0; i < copy.size(); ++i) at[copy[i].id] = i;
        std::vector<int> pulled;
        for (int id : chosen) {
            auto it = at.find(id);
            if (it == at.end()) continue;
            auto const& e = copy[it->second];
            if (e.pair < 0 || moving.count(e.pair)) continue;
            auto pit = at.find(e.pair);
            if (pit == at.end()) continue;
            auto& other = copy[pit->second];
            int hold = 0;   // the hold before the move
            for (auto const& o : list) {
                if (o.id == e.id) hold += e.down ? -o.frame : o.frame;
                if (o.id == other.id) hold += other.down ? -o.frame : o.frame;
            }
            hold = std::max(0, hold);
            if (e.down && other.frame < e.frame) {
                other.frame = e.frame + hold;   // the press passed its release: the release goes with it
                pulled.push_back(other.id);
                from = std::min(from, other.frame);
            }
            else if (!e.down && e.frame < other.frame) {
                copy[it->second].frame = other.frame + (hold >= unit ? unit : 0);   // the release stops at its press
            }
        }
        // edges that land on the same step keep the order they had (a release moved onto the step of the next press stays before it);
        // a press and its own release on one step: the press first
        sortStable(copy);
        for (size_t i = 0; i < copy.size(); ++i) {
            if (copy[i].down || copy[i].pair < 0) continue;
            for (size_t j = i + 1; j < copy.size() && copy[j].frame == copy[i].frame; ++j) {
                if (copy[j].id == copy[i].pair) {
                    // its own press is later on the same step: the release goes right after it
                    std::rotate(copy.begin() + static_cast<std::ptrdiff_t>(i), copy.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                        copy.begin() + static_cast<std::ptrdiff_t>(j) + 1);
                    --i;   // the event now at i is new: look at it too
                    break;
                }
            }
        }
        list = std::move(copy);
        relink(list);
        chosen.insert(chosen.end(), pulled.begin(), pulled.end());
        Result r;
        r.ok = true;
        r.from = from;
        r.select = chosen;
        return r;
    }

    // HOLD: every selected click's release `delta` steps later (shorter with a negative delta, never before its press)
    inline Result changeHold(std::vector<Event>& list, std::vector<int> const& ids, int delta) {
        std::vector<int> releases;
        std::vector<int> keepSelected;
        for (int id : withPairs(list, ids)) {
            int i = indexOf(list, id);
            if (i < 0) continue;
            auto const& e = list[static_cast<size_t>(i)];
            keepSelected.push_back(id);
            if (!e.down && e.pair >= 0) {
                int p = indexOf(list, e.pair);
                if (p >= 0 && list[static_cast<size_t>(p)].frame > e.frame + delta) return refuse("the hold cannot be shorter than 0 steps");
                releases.push_back(id);
            }
        }
        if (releases.empty()) return refuse("no click with a release selected");
        auto r = move(list, releases, delta, false);
        if (r.ok) r.select = keepSelected;
        return r;
    }

    // COPY / PASTE: the selected clicks, whole, with their steps counted from the first one
    struct Clip {
        std::vector<Event> events;
    };

    inline Clip copy(std::vector<Event> const& list, std::vector<int> const& ids) {
        Clip c;
        std::set<int> chosen;
        for (int id : withPairs(list, ids)) chosen.insert(id);
        int first = 1 << 30;
        for (auto const& e : list) {
            if (chosen.count(e.id)) {
                c.events.push_back(e);
                first = std::min(first, e.frame);
            }
        }
        for (auto& e : c.events) e.frame -= first;
        return c;
    }

    // the clip at step `at` (free: over other clicks too, the timeline's order decides)
    inline Result paste(Macro& m, std::vector<Event>& list, Clip const& clip, int at, int minFrame = 0) {
        if (clip.events.empty()) return refuse("nothing copied");
        if (at < minFrame) return refuse("before the start of the macro");
        Result r;
        for (auto e : clip.events) {
            e.frame += at;
            r.select.push_back(append(m, list, e).id);
        }
        relink(list);
        r.ok = true;
        r.from = at;
        return r;
    }

    // UNDO / REDO: whole event lists (an edit is small next to them, and a whole list can never be put back half)
    class History {
    public:
        explicit History(size_t limit = 100) : m_limit(limit) {}

        void push(std::vector<Event> const& before) {
            m_undo.push_back(before);
            if (m_undo.size() > m_limit) m_undo.erase(m_undo.begin());
            m_redo.clear();
        }

        // the last push was not a change after all (a drag that did not move)
        void dropLast() {
            if (!m_undo.empty()) m_undo.pop_back();
        }

        bool undo(std::vector<Event>& now) {
            if (m_undo.empty()) return false;
            m_redo.push_back(now);
            now = std::move(m_undo.back());
            m_undo.pop_back();
            return true;
        }

        bool redo(std::vector<Event>& now) {
            if (m_redo.empty()) return false;
            m_undo.push_back(now);
            now = std::move(m_redo.back());
            m_redo.pop_back();
            return true;
        }

        size_t undoCount() const { return m_undo.size(); }
        size_t redoCount() const { return m_redo.size(); }

        void clear() {
            m_undo.clear();
            m_redo.clear();
        }

    private:
        size_t m_limit;
        std::vector<std::vector<Event>> m_undo, m_redo;
    };

    // the first step two event lists differ at (for undo / redo: the ghost runs again from there); -1 = the same
    inline int firstDifference(std::vector<Event> const& a, std::vector<Event> const& b) {
        size_t n = std::min(a.size(), b.size());
        for (size_t i = 0; i < n; ++i) {
            if (a[i].frame != b[i].frame || a[i].down != b[i].down || a[i].player != b[i].player) return std::min(a[i].frame, b[i].frame);
        }
        if (a.size() == b.size()) return -1;
        if (a.size() > n) return a[n].frame;
        return b[n].frame;
    }
}
