#pragma once

// THE FRAME STEPPER'S HISTORY, BY MEMORY (v1.65.0). The history kept a full copy of the game state every 60 steps, up to 1600 of them,
// whatever their size. In a level full of triggers (Sakupen Circles) one copy is large, so the history alone could take gigabytes and
// the game was killed when memory ran out (no crash screen: the most likely cause of the crash while placing checkpoints there). Now
// each copy is weighed (the process's memory before and after it) and the history is kept under a budget: the older half is thinned
// first, the newest copies always stay, and a heavy level keeps them further apart. Plain C++ (unit tested).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace synca::hb {

    struct Entry {
        int frame = 0;
        size_t bytes = 0;
    };

    inline size_t total(std::vector<Entry> const& list) {
        size_t sum = 0;
        for (auto const& e : list) sum += e.bytes;
        return sum;
    }

    // the indices to drop (ascending) so that the rest fits `budget`: every other entry of the older part first (the history stays
    // spread over the whole attempt), then the oldest ones; the newest `keepNewest` are never dropped
    inline std::vector<size_t> toDrop(std::vector<Entry> const& list, size_t budget, size_t keepNewest) {
        std::vector<size_t> drop;
        size_t sum = total(list);
        if (sum <= budget || list.size() <= keepNewest) return drop;
        size_t protectedFrom = list.size() - keepNewest;   // indices >= this stay
        std::vector<bool> gone(list.size(), false);
        // pass 1: thin the older part, every other entry, again and again
        for (int round = 0; round < 8 && sum > budget; ++round) {
            bool any = false;
            bool odd = false;
            for (size_t i = 0; i < protectedFrom && sum > budget; ++i) {
                if (gone[i]) continue;
                odd = !odd;
                if (odd) continue;   // keep one, drop the next
                gone[i] = true;
                sum -= list[i].bytes;
                any = true;
            }
            if (!any) break;
        }
        // pass 2: the oldest first
        for (size_t i = 0; i < protectedFrom && sum > budget; ++i) {
            if (gone[i]) continue;
            gone[i] = true;
            sum -= list[i].bytes;
        }
        for (size_t i = 0; i < list.size(); ++i) {
            if (gone[i]) drop.push_back(i);
        }
        return drop;
    }

    // the steps between two copies: the normal spacing, wider when copies are so heavy that fewer than `wantEntries` would fit the budget
    inline int spacing(int base, size_t averageBytes, size_t budget, size_t wantEntries) {
        if (averageBytes == 0 || budget == 0 || wantEntries == 0) return base;
        double need = static_cast<double>(averageBytes) * static_cast<double>(wantEntries) / static_cast<double>(budget);
        if (need <= 1.0) return base;
        int k = static_cast<int>(need + 0.999);
        return base * std::clamp(k, 1, 32);
    }
}
