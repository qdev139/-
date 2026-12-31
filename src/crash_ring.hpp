#pragma once

// CRASH GUARD, THE BREADCRUMBS (v1.65.0): the last things Synca did, in a ring of fixed slots made once at start. Writing one is a copy
// of at most W bytes (no allocation, no lock): safe on the input path and readable from a crash handler. Plain C++ (unit tested).

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace synca::cg {

    template <size_t N, size_t W>
    class Ring {
    public:
        // one line (cut at W - 1 bytes); written by one thread (the game's main thread)
        void push(char const* text, size_t len) {
            uint64_t at = m_head.load(std::memory_order_relaxed);
            char* slot = m_text[at % N];
            size_t n = std::min(len, W - 1);
            std::memcpy(slot, text, n);
            slot[n] = '\0';
            m_head.store(at + 1, std::memory_order_release);
        }
        void push(char const* text) { push(text, std::strlen(text)); }

        uint64_t written() const { return m_head.load(std::memory_order_acquire); }
        size_t size() const { return static_cast<size_t>(std::min<uint64_t>(written(), N)); }

        // the lines oldest first, each ended by '\n', into a buffer made before (a crash handler may not allocate); returns the bytes written
        size_t dump(char* out, size_t cap) const {
            if (!out || cap == 0) return 0;
            uint64_t head = written();
            uint64_t first = head > N ? head - N : 0;
            size_t used = 0;
            for (uint64_t i = first; i < head; ++i) {
                char const* line = m_text[i % N];
                size_t n = strnlen(line, W);
                if (used + n + 1 >= cap) break;
                std::memcpy(out + used, line, n);
                used += n;
                out[used++] = '\n';
            }
            out[used < cap ? used : cap - 1] = '\0';
            return used;
        }

        std::string dumpString() const {
            std::string s(N * W + 1, '\0');
            s.resize(dump(s.data(), s.size()));
            return s;
        }

        // the newest line (empty if none)
        std::string last() const {
            uint64_t head = written();
            if (head == 0) return {};
            char const* line = m_text[(head - 1) % N];
            return std::string(line, strnlen(line, W));
        }

    private:
        char m_text[N][W] {};
        std::atomic<uint64_t> m_head { 0 };
    };
}
