#pragma once

// CLICK SYNC, THE SOUND (plain C++, tested by tools/tests/clip_audio_test.cpp).
//
// The recorder (clip_recorder.cpp) keeps the game's sound, your microphone and the time of every click on one clock. Here they become one sound
// track: every click is found on the microphone (its real first sample, not the time the game saw it), cut out there, and put where the game took
// the click after the buffer. What the click leaves behind is filled with a long, quiet piece of the room's own noise, so a fan does not blink. A
// click that was not held back stays exactly as it was recorded.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <vector>

namespace synca::clip::audio {

    // 16-bit sound in pieces of memory (a long recording never moves in memory), with the clock beside it: which sample came at which second
    class Tape {
    public:
        static constexpr size_t PIECE = 96000;
        int channels = 1, rate = 48000;

        void start(int ch, int hz) {
            std::lock_guard g(m_lock);
            channels = std::max(1, ch);
            rate = hz;
            m_pieces.clear();
            m_marks.clear();
            m_put = 0;
        }

        // `frames` samples (interleaved, -1 .. 1) that ended at second `now` of the recording. A hole (the source stood still) becomes silence.
        void add(float const* data, size_t frames, double now) {
            std::lock_guard g(m_lock);
            double wanted = now * rate - static_cast<double>(frames);
            double have = static_cast<double>(size());
            bool hole = false;
            if (wanted - have > (m_marks.empty() ? 0.0 : 0.12 * rate)) {
                for (auto n = static_cast<size_t>(wanted - have) * static_cast<size_t>(channels); n > 0; --n) put(0);
                hole = !m_marks.empty();
            }
            for (size_t i = 0; i < frames * static_cast<size_t>(channels); ++i) put(static_cast<int16_t>(std::clamp(data[i], -1.f, 1.f) * 32767.f));
            if (hole || m_marks.empty() || now - m_marks.back().t >= 0.25) m_marks.push_back({ now, static_cast<double>(size()), hole });
        }

        size_t size() const { return m_put / static_cast<size_t>(channels); }   // samples per channel

        float at(long long i, int ch) const {
            if (i < 0 || i >= static_cast<long long>(size())) return 0.f;
            size_t k = static_cast<size_t>(i) * static_cast<size_t>(channels) + static_cast<size_t>(channels > ch ? ch : 0);
            return static_cast<float>((*m_pieces[k / PIECE])[k % PIECE]) / 32767.f;
        }

        // between two samples
        float read(double pos, int ch) const {
            auto a = static_cast<long long>(std::floor(pos));
            auto u = static_cast<float>(pos - static_cast<double>(a));
            float x = at(a, ch);
            return u < 1e-4f ? x : x + (at(a + 1, ch) - x) * u;
        }

        // sample = offset + slope * second: the source's own clock against the PC's (a sound card is never exactly 48000 Hz). v1.0.11: up to 1 % off
        // is believed, and there is a piece of its own after every hole
        struct Line {
            struct Part { double t, i, offset, slope; };   // from second t / sample i on
            std::vector<Part> parts { { 0.0, 0.0, 0.0, 48000.0 } };
            Part const& of(double v, double Part::* key) const {
                size_t k = parts.size() - 1;
                while (k > 0 && parts[k].*key > v) --k;
                return parts[k];
            }
            double index(double t) const { auto const& p = of(t, &Part::t); return p.offset + p.slope * t; }
            double second(double i) const { auto const& p = of(i, &Part::i); return (i - p.offset) / p.slope; }
        };

        Line line() const {
            Line l;
            l.parts.clear();
            for (size_t from = 0; from < m_marks.size();) {
                size_t to = from + 1;
                while (to < m_marks.size() && !m_marks[to].hole) ++to;
                double mt = 0.0, mi = 0.0, n = static_cast<double>(to - from);
                for (size_t k = from; k < to; ++k) {
                    mt += m_marks[k].t / n;
                    mi += m_marks[k].i / n;
                }
                double tt = 0.0, ti = 0.0;
                for (size_t k = from; k < to; ++k) {
                    tt += (m_marks[k].t - mt) * (m_marks[k].t - mt);
                    ti += (m_marks[k].t - mt) * (m_marks[k].i - mi);
                }
                // (a short piece cannot tell the two clocks apart: the one before it, or the plain rate)
                double slope = l.parts.empty() ? static_cast<double>(rate) : l.parts.back().slope;
                double span = m_marks[to - 1].t - m_marks[from].t;
                if (tt > 0.0 && span > 6.0) {
                    if (double s = ti / tt; std::abs(s / rate - 1.0) < 0.01) slope = s;
                }
                l.parts.push_back({ m_marks[from].t, m_marks[from].i, mi - slope * mt, slope });
                from = to;
            }
            if (l.parts.empty()) l.parts.push_back({ 0.0, 0.0, 0.0, static_cast<double>(rate) });
            return l;
        }

    private:
        struct Mark { double t, i; bool hole = false; };

        void put(int16_t v) {
            if (m_put / PIECE >= m_pieces.size()) m_pieces.push_back(std::make_unique<std::array<int16_t, PIECE>>());
            (*m_pieces[m_put / PIECE])[m_put % PIECE] = v;
            ++m_put;
        }

        std::mutex m_lock;   // (one thread writes; the reading begins when the recording is over)
        std::vector<std::unique_ptr<std::array<int16_t, PIECE>>> m_pieces;
        std::vector<Mark> m_marks;
        size_t m_put = 0;
    };

    struct Click {
        bool down = true;
        double raw = 0.0;    // the second of the recording you made it
        double del = -1.0;   // the second the game took it (below 0 = never)
        bool made = false;   // v1.0.22 no finger made it (the spam assist did); raw = del
        bool p2 = false;
    };

    // v1.0.22 stretches of fast spam: four presses within a third of a second (the seconds of presses, in order)
    struct Spam {
        std::vector<std::pair<double, double>> parts;   // (from .. to)
        Spam(std::vector<double> const& presses) {
            for (size_t k = 0; k + 3 < presses.size(); ++k) {
                if (presses[k + 3] - presses[k] > 0.333) continue;
                if (!parts.empty() && presses[k] <= parts.back().second) parts.back().second = presses[k + 3];
                else parts.push_back({ presses[k], presses[k + 3] });
            }
        }
        bool at(double t) const {   // (with the release of its last press)
            for (auto const& p : parts) if (t >= p.first - 0.001 && t <= p.second + 0.110) return true;
            return false;
        }
    };

    // v1.0.22 THE CLICKS NO FINGER MADE that belong into the video: the ones that fill a gap in your own spam. The button really changes there (when you
    // die or start over the game lets go again and again), and you click yourself right before and after it: what flies by itself stays silent.
    inline std::vector<Click> fillers(std::vector<Click> const& all) {
        std::vector<Click> taken, out;
        for (auto const& c : all) if (c.del >= 0.0) taken.push_back(c);
        std::stable_sort(taken.begin(), taken.end(), [](Click const& a, Click const& b) { return a.del < b.del; });
        std::vector<double> presses;
        for (auto const& c : taken) if (c.down && (presses.empty() || c.del - presses.back() >= 0.025)) presses.push_back(c.del);
        Spam spam(presses);
        for (size_t i = 0; i < taken.size(); ++i) {
            auto const& c = taken[i];
            if (!c.made || !spam.at(c.del)) continue;
            bool fits[2] = { false, false }, yours[2] = { false, false }, twin = false;
            for (int side = 0; side < 2; ++side) {
                bool first = true;
                for (size_t k = i; side ? ++k < taken.size() : k-- > 0;) {
                    auto const& o = taken[k];
                    if (std::abs(o.del - c.del) > 0.25) break;
                    if (o.p2 != c.p2) continue;
                    if (first) fits[side] = o.down != c.down;
                    first = false;
                    yours[side] = yours[side] || !o.made;
                    twin = twin || (o.down == c.down && std::abs(o.del - c.del) < 0.025);
                }
            }
            if (fits[0] && fits[1] && yours[0] && yours[1] && !twin) out.push_back(c);
        }
        return out;
    }

    struct Report {
        int clicks = 0;      // that the game took
        int found = 0;       // heard on the microphone
        int again = 0;       // of those: only at the second, closer look (v1.0.8)
        int byClock = 0;     // too soft to be heard: placed by the moment you made it (v1.0.8)
        int moved = 0;       // held back by the buffer, so moved in the video
        int borrowed = 0;    // v1.0.11: not on the microphone at all (its noise suppression cut them out): they got the sound of a clear click
        int loose = 0;       // v1.0.14 click sounds beside your clicks that belong to none the game took: taken out
        int merged = 0;      // v1.0.14 clicks the game took so close to another one that they share its sound
        int spam = 0;        // v1.0.21 clicks made in fast spam
        int filled = 0;      // v1.0.22 clicks no finger made that got a sound
        int own = 0;         // of those: a clear click of yours from the same recording (the others: the click pack or the made one)
        double latencyMs = 0.0, averageMs = 0.0, biggestMs = 0.0;
        double micSeconds = 0.0, micLoudest = 0.0;   // (0 seconds = no microphone, a loudest of 0 = it was muted)
    };

    // where a sound starts sharply on the microphone (sample numbers). Clicks are high and sudden, a voice is low and swells: only the change
    // from sample to sample is looked at.
    inline std::vector<double> onsets(Tape const& mic) {
        std::vector<double> out;
        int win = std::max(1, mic.rate / 1000);
        size_t blocks = mic.size() / static_cast<size_t>(win);
        if (blocks < 40) return out;
        std::vector<float> env(blocks);
        float last = 0.f;
        for (size_t b = 0; b < blocks; ++b) {
            float m = 0.f;
            for (int k = 0; k < win; ++k) {
                float x = mic.at(static_cast<long long>(b * static_cast<size_t>(win) + static_cast<size_t>(k)), 0);
                m = std::max(m, std::abs(x - last));
                last = x;
            }
            env[b] = m;
        }
        float noise = 0.f;   // the noise of the last moments (rises slowly, falls quickly)
        for (size_t b = 0; b < 32; ++b) noise += env[b] / 32.f;
        size_t before = 0;
        bool have = false;
        for (size_t b = 6; b < blocks; ++b) {
            float lately = 0.f;
            for (size_t k = b - 6; k < b; ++k) lately = std::max(lately, env[k]);
            bool sharp = env[b] > std::max(0.0012f, noise * 4.f) && env[b] > lately * 2.2f;
            if (sharp && (!have || b - before > 12)) {
                // the exact sample: the first one that jumps by a third of what this click reaches in its first 3 ms
                float top = env[b];
                for (size_t k = b; k < std::min(blocks, b + 3); ++k) top = std::max(top, env[k]);
                auto from = static_cast<long long>((b - 1) * static_cast<size_t>(win));
                auto exact = static_cast<long long>(b * static_cast<size_t>(win));
                for (long long i = from + 1; i < from + win * 5; ++i) {
                    if (std::abs(mic.at(i, 0) - mic.at(i - 1, 0)) > std::max(top * 0.3f, lately * 1.5f)) {
                        exact = i;
                        break;
                    }
                }
                out.push_back(static_cast<double>(exact));
                before = b;
                have = true;
            }
            noise += (env[b] - noise) * (env[b] > noise ? 0.004f : 0.05f);
        }
        return out;
    }

    // v1.0.8, THE SECOND LOOK: a click must lie within `reach` samples of `want`. How much more sudden the sound is right after a moment than just
    // before it, for every quarter millisecond: a soft release under the ring of the press, or one in a noisy room, still stands out here.
    // -1 = nothing starts there.
    inline double onsetNear(Tape const& mic, double want, double reach) {
        int step = std::max(1, mic.rate / 4000);
        constexpr int BEFORE = 14, AFTER = 6;   // 3.5 ms, 1.5 ms
        auto first = static_cast<long long>(want - reach) - static_cast<long long>(BEFORE) * step;
        int blocks = static_cast<int>(2.0 * reach) / step + BEFORE + AFTER + 1;
        if (first < 1 || first + static_cast<long long>(blocks) * step >= static_cast<long long>(mic.size())) return -1.0;
        std::vector<double> sum(static_cast<size_t>(blocks) + 1, 0.0);
        for (int b = 0; b < blocks; ++b) {
            double e = 0.0;
            for (int k = 0; k < step; ++k) {
                long long i = first + static_cast<long long>(b) * step + k;
                double d = mic.at(i, 0) - mic.at(i - 1, 0);
                e += d * d;
            }
            sum[static_cast<size_t>(b) + 1] = sum[static_cast<size_t>(b)] + e;
        }
        auto ratio = [&](int b) {
            double after = (sum[static_cast<size_t>(b + AFTER)] - sum[static_cast<size_t>(b)]) / AFTER;
            double before = (sum[static_cast<size_t>(b)] - sum[static_cast<size_t>(b - BEFORE)]) / BEFORE;
            return after / (before + 1e-9 * step);
        };
        int last = blocks - AFTER;
        double best = 0.0;
        int at = -1;
        for (int b = BEFORE; b <= last; ++b) {
            if (double x = ratio(b); x > best) {
                best = x;
                at = b;
            }
        }
        if (at < 0 || best < 2.2) return -1.0;
        return static_cast<double>(first + static_cast<long long>(at) * step);
    }

    // one piece of the microphone that belongs to a click, in samples of the finished sound
    struct Piece {
        long long from = 0, span = 0, shift = 0;
        long long pre = 0;     // how much of it lies before the click itself (the finger touches the key some ms before the game knows of it)
        long long hum = 0;     // where in the room's noise its filling begins
        float gain = 1.f;
        long long sound = 0;   // v1.0.11: where its sound is taken from (as from, unless it is borrowed)
        int spare = -1;        // the sound is not on the microphone but the made / pack one with this number
        bool down = true, cut = true;   // cut = something of the click may lie there, so the place is filled with room noise
        // v1.0.13: a whole clean click laid over the video (what was there is taken out by a Cut): full after `rise`, softer from `hold` to its end
        bool laid = false;
        long long rise = 0, hold = 0;
        long long cleanFrom = 0;
        int clean = -1;        // v1.0.22 its sound without the hiss (m_clean)
        bool end = false;      // v1.0.21 only the end of a click, under one that was cut off (fast spam)
    };

    // v1.0.13 a stretch of the microphone that is taken out (a real click that has its clean sound elsewhere, with everything that belongs to it)
    // v1.0.14 bridge = you talk there: not the room but your voice from that much earlier goes over the hole (0 = the room)
    struct Cut { long long from = 0, to = 0, bridge = 0; bool talk = false; };

    // which of `size` sounds comes next. v1.0.22: with 7, 14, 21 ... of them steps of 7 stood still, and the same sound came again and again
    inline size_t nextOf(size_t turn, size_t size) {
        size_t step = size % 7 ? 7 : size % 5 ? 5 : size % 3 ? 3 : 11;
        return (turn * step + turn / size) % size;
    }

    class Mixer {
    public:
        int rate = 48000;
        float gameVolume = 1.f, micVolume = 1.f;
        bool voice = true;           // false = only the clicks of the microphone
        double clickMs = 110.0;      // a click's own sound, at most
        double gameDelay = 0.0;      // seconds: how much later than it was mixed the game's sound was heard
        // v1.0.11 sounds for clicks the microphone did not hear, when no clear one of yours is on it: releases, presses (at `rate`)
        std::vector<std::vector<float>> spare[2];
        Report report;

        Mixer(Tape const& game, Tape const& mic) : m_game(game), m_mic(mic) {}

        void prepare(std::vector<Click> clicks) {
            m_gameLine = m_game.line();
            m_micLine = m_mic.line();
            m_pieces.clear();
            m_cuts.clear();
            m_clean.clear();
            report = {};
            m_latency = 0.0;
            report.micSeconds = static_cast<double>(m_mic.size()) / std::max(1, m_mic.rate);
            for (size_t i = 0; i < m_mic.size(); i += 3) report.micLoudest = std::max(report.micLoudest, static_cast<double>(std::abs(m_mic.at(static_cast<long long>(i), 0))));
            // (they are not on the microphone: nothing is looked for)
            std::vector<Click> filled = fillers(clicks);
            clicks.erase(std::remove_if(clicks.begin(), clicks.end(), [](Click const& c) { return c.made; }), clicks.end());
            std::sort(clicks.begin(), clicks.end(), [](Click const& a, Click const& b) { return a.raw < b.raw; });
            double sum = 0.0;
            for (auto const& c : clicks) {
                if (c.del < 0.0) continue;
                ++report.clicks;
                double late = std::max(0.0, c.del - c.raw) * 1000.0;
                sum += late;
                report.biggestMs = std::max(report.biggestMs, late);
            }
            report.averageMs = report.clicks ? sum / report.clicks : 0.0;
            if (clicks.empty()) return;
            if (m_mic.size() == 0) return allSpare(clicks, filled);
            std::vector<double> heard;
            std::vector<double> strong;
            for (double i : onsets(m_mic)) {
                heard.push_back(m_micLine.second(i));
                strong.push_back(sudden(i, 0.0005, 0.012));   // (a key touches softly some ms before it hits the bottom: the hit counts)
            }
            // (a loud sound says more than the ones that hardly stand out)
            double loudOnes = 1e-6;
            if (!strong.empty()) {
                auto s = strong;
                auto at = s.begin() + static_cast<std::ptrdiff_t>(s.size() * 8 / 10);
                std::nth_element(s.begin(), at, s.end());
                loudOnes = std::max(1e-6, *at);
            }
            // the microphone is late by a fixed time (its driver) and the game sees a click up to one frame late: most clicks agree on it.
            // v1.0.12 A PRESS AND A RELEASE HAVE A DELAY OF THEIR OWN (a button sounds when it hits the bottom, and when it is back up: up to 25 ms
            // apart), and the loud presses count more: with one delay for both, the presses of a short hold were read as its releases ("9 ms late")
            // and the real clicks stayed in the video beside their clear copies, two or three sounds for each click.
            constexpr double TOLERANCE = 0.009;
            constexpr int LOW = -55, HIGH = 375, APART = 25;   // ms
            std::vector<double> votes[2];
            for (int kind = 0; kind < 2; ++kind) for (int step = LOW; step <= HIGH; ++step) {
                double d = step / 1000.0, n = 0.0;
                for (auto const& c : clicks) {
                    if (c.down != (kind == 1)) continue;
                    double most = 0.0;
                    for (auto it = std::lower_bound(heard.begin(), heard.end(), c.raw + d - TOLERANCE); it != heard.end() && *it <= c.raw + d + TOLERANCE; ++it)
                        most = std::max(most, std::min(1.0, strong[static_cast<size_t>(it - heard.begin())] / loudOnes));
                    n += most;
                }
                votes[kind].push_back(n);
            }
            // the middle of the best delays around one (they are equally good over a few ms)
            auto peakAt = [&](std::vector<double> const& v, int lo, int hi) {
                double most = -1.0;
                int first = lo, last = lo;
                for (int s = lo; s <= hi; ++s) {
                    double x = v[static_cast<size_t>(s - LOW)];
                    if (x > most + 1e-9) {
                        most = x;
                        first = s;
                    }
                    if (x >= most - 1e-9 && s - first <= 18) last = s;
                }
                return std::pair<double, double> { most, (first + last) / 2.0 };
            };
            auto worth = [&](int s) { return votes[1][static_cast<size_t>(s - LOW)] + 0.6 * peakAt(votes[0], s - APART, s + APART).first; };
            double best = 0.0;
            int pressAt = 0;
            for (int s = LOW + APART; s <= HIGH - APART; ++s) if (double x = worth(s); x > best + 1e-9) {
                best = x;
                pressAt = s;
            }
            // your clicks are on it when one delay stands out from all the others (a microphone that swallows most of them still has a few)
            double other = 0.0;   // the best one that is clearly another delay
            for (int s = LOW + APART; s <= HIGH - APART; ++s) if (std::abs(s - pressAt) > 30 + APART) other = std::max(other, worth(s));
            bool there = best >= std::max(1.5, static_cast<double>(clicks.size()) / 6.0) || (best >= 2.4 && best > other * 1.6);
            if (!there) return allSpare(clicks, filled);   // nothing is cut out of your voice
            double middle[2];
            {
                auto p = peakAt(votes[1], pressAt, std::min(pressAt + 18, HIGH));
                bool presses = p.first > 0.0;
                if (!presses) p.second = peakAt(votes[0], std::max(LOW, pressAt - APART), std::min(HIGH, pressAt + APART)).second;
                middle[0] = middle[1] = p.second / 1000.0;
                if (presses) {
                    // the releases by themselves: the sounds that belong to a press are left out (in fast spam they lie close to a release)
                    std::vector<double> rest, restLoud;
                    for (size_t k = 0; k < heard.size(); ++k) {
                        bool press = false;
                        for (auto const& c : clicks) if (c.down && std::abs(heard[k] - c.raw - middle[1]) <= 0.012) { press = true; break; }
                        if (press) continue;
                        rest.push_back(heard[k]);
                        restLoud.push_back(strong[k]);
                    }
                    double full = 1e-6;
                    if (!restLoud.empty()) {
                        auto s = restLoud;
                        std::sort(s.begin(), s.end());
                        full = std::max(1e-6, s[s.size() * 7 / 10]);
                    }
                    size_t releases = 0;
                    std::vector<double> own(static_cast<size_t>(2 * APART + 1), 0.0);
                    for (auto const& c : clicks) {
                        if (c.down) continue;
                        ++releases;
                        for (int o = -APART; o <= APART; ++o) {
                            double want = c.raw + middle[1] + o / 1000.0, most = 0.0;
                            for (auto it = std::lower_bound(rest.begin(), rest.end(), want - 0.005); it != rest.end() && *it <= want + 0.005; ++it)
                                most = std::max(most, std::min(1.0, restLoud[static_cast<size_t>(it - rest.begin())] / full));
                            own[static_cast<size_t>(o + APART)] += most;
                        }
                    }
                    double most = 0.0, alike = 0.0, all2 = 0.0;
                    int first = 0, last = 0;
                    for (int o = -APART; o <= APART; ++o) {
                        double x = own[static_cast<size_t>(o + APART)];
                        all2 += x / static_cast<double>(own.size());
                        if (std::abs(o) <= 4) alike = std::max(alike, x);
                        if (x > most + 1e-9) {
                            most = x;
                            first = o;
                        }
                        if (x >= most - 1e-9 && o - first <= 10) last = o;
                    }
                    // (another delay than the presses' only where it is clearly the better one: a few, and far more than by chance)
                    if (most > alike * 1.35 + 0.5 && most >= std::max(3.0, static_cast<double>(releases) * 0.05) && most > all2 * 2.0) middle[0] += (first + last) / 2000.0;
                }
            }
            bool apart = std::abs(middle[0] - middle[1]) > 0.003;   // (else both kinds tell about the one delay together)
            struct Found {
                double at;
                Click c;
            };
            // the first look: what stands out by itself
            std::vector<double> heardAt(clicks.size(), -1.0), heardLoud(clicks.size(), 0.0);
            size_t next = 0;
            for (size_t i = 0; i < clicks.size(); ++i) {
                double want = clicks[i].raw + middle[clicks[i].down], dist = 0.020;
                size_t pick = heard.size();
                for (size_t k = next; k < heard.size() && heard[k] < want + 0.020; ++k) {
                    if (double d = std::abs(heard[k] - want); d < dist) {
                        dist = d;
                        pick = k;
                    }
                }
                if (pick == heard.size()) continue;
                // (it may be the sound of the next click, not heard for this one)
                if (i + 1 < clicks.size() && std::abs(heard[pick] - clicks[i + 1].raw - middle[clicks[i + 1].down]) + 0.003 < dist) continue;
                next = pick + 1;
                heardAt[i] = heard[pick];
                heardLoud[i] = strong[pick];
            }
            if (std::none_of(heardAt.begin(), heardAt.end(), [](double at) { return at >= 0.0; })) return allSpare(clicks, filled);
            // v1.0.8: the clicks heard clearly say how late the microphone is, and how exactly the game knows the moment of a click. With that every
            // other click is known too: it is looked for again right where it must be, and one that is too soft even for that is placed by the clock.
            // (Before, a click that was not heard stayed where your finger was: about one of six, mostly releases.)
            auto densest = [](std::vector<double> v, double width) {
                std::sort(v.begin(), v.end());
                size_t from = 0, most = 0, at = 0;
                for (size_t to = 0; to < v.size(); ++to) {
                    while (v[to] - v[from] > width) ++from;
                    if (to - from + 1 > most) {
                        most = to - from + 1;
                        at = from;
                    }
                }
                double sumHere = 0.0;
                for (size_t k = at; k < at + most; ++k) sumHere += v[k];
                return sumHere / static_cast<double>(std::max<size_t>(1, most));
            };
            // (each kind by itself; one with next to no sounds goes by the other)
            struct Kind { double usual = 0.0, reach = 0.012, width = 0.008, loud = 0.0; size_t n = 0; } kinds[2];
            for (int kind = 0; kind < 2; ++kind) {
                std::vector<double> v, l;
                for (size_t i = 0; i < clicks.size(); ++i) if ((!apart || clicks[i].down == (kind == 1)) && heardAt[i] >= 0.0) {
                    v.push_back(heardAt[i] - clicks[i].raw);
                    if (clicks[i].down == (kind == 1)) l.push_back(heardLoud[i]);
                }
                auto& k = kinds[kind];
                k.n = v.size();
                if (v.empty()) continue;
                std::sort(v.begin(), v.end());
                std::sort(l.begin(), l.end());
                double spread = v[v.size() * 85 / 100] - v[v.size() * 15 / 100];
                k.width = std::clamp(spread, 0.003, 0.016);
                k.usual = densest(v, k.width);
                k.reach = std::clamp(spread * 0.8 + 0.0015, 0.003, 0.012);
                if (!l.empty()) k.loud = l[l.size() / 2];
            }
            bool sure = (apart ? kinds[0].n + kinds[1].n : kinds[0].n) >= 4;
            for (int kind = 0; kind < 2; ++kind) if (kinds[kind].n < 4 && kinds[1 - kind].n >= 4) {
                kinds[kind].usual = kinds[kind].n ? middle[kind] : kinds[1 - kind].usual;
                kinds[kind].reach = 0.012;
                kinds[kind].width = kinds[1 - kind].width;
                if (kinds[kind].loud <= 0.0) kinds[kind].loud = kinds[1 - kind].loud;
            }
            // (the delay can change on the way: the nearest clicks of the kind that were heard count)
            std::vector<double> late(clicks.size(), 0.0);
            for (size_t i = 0; i < clicks.size(); ++i) {
                auto const& kind = kinds[clicks[i].down];
                late[i] = kind.usual;
                if (!sure) continue;
                std::vector<double> around;
                for (size_t d = 0; d < 90 && around.size() < 21; ++d) {
                    for (size_t k : { i + d, i - d }) if (k < clicks.size() && (!apart || clicks[k].down == clicks[i].down) && heardAt[k] >= 0.0 && (d > 0 || around.empty())) around.push_back(heardAt[k] - clicks[k].raw);
                }
                if (around.size() >= 12) late[i] = densest(around, kind.width);
            }
            std::vector<Found> found;
            std::vector<double> gaps, pressGaps;
            for (size_t i = 0; i < clicks.size(); ++i) {
                auto const& kind = kinds[clicks[i].down];
                double want = clicks[i].raw + late[i], at = heardAt[i];
                if (sure && (at < 0.0 || std::abs(at - want) > kind.reach)) {
                    double sampleAt = onsetNear(m_mic, m_micLine.index(want), kind.reach * m_mic.rate);
                    // v1.0.12 a sound clearly heard a little further off IS the click, unless there is one as clear where it belongs: left out it
                    // stayed in the video, beside the copy put in for it
                    bool clearOne = at >= 0.0 && heardLoud[i] >= kind.loud * 0.35;
                    if (sampleAt >= 0.0 && (!clearOne || sudden(sampleAt, 0.0005, 0.012) >= heardLoud[i] * 0.6)) {
                        at = m_micLine.second(sampleAt);
                        ++report.again;
                    }
                    else if (!clearOne) at = -1.0;
                }
                if (at >= 0.0) {
                    ++report.found;
                    gaps.push_back(at - clicks[i].raw);
                    if (clicks[i].down) pressGaps.push_back(gaps.back());
                } else if (sure) {
                    ++report.byClock;
                    at = want;
                } else {
                    continue;
                }
                if (!found.empty() && at <= found.back().at) at = found.back().at + 0.0005;
                found.push_back({ at, clicks[i] });
            }
            if (gaps.empty() || found.empty()) return allSpare(clicks, filled);
            if (pressGaps.size() >= 4) gaps = pressGaps;   // (the press is the moment you hear)
            // (the largest usual gap: a click the game saw at once)
            size_t ninth = gaps.size() * 9 / 10;
            std::nth_element(gaps.begin(), gaps.begin() + static_cast<std::ptrdiff_t>(ninth), gaps.end());
            m_latency = gaps[ninth];
            report.latencyMs = m_latency * 1000.0;
            auto sample = [&](double t) { return static_cast<long long>(std::llround(t * rate)); };
            // v1.0.9: 14 ms before the click belong to it too (the first touch of the key stayed behind and was heard as a second, cut off click)
            long long longest = std::max<long long>(sample(clickMs / 1000.0), 1);
            auto before = [&](size_t i) {
                double room = i == 0 ? found[i].at : found[i].at - found[i - 1].at;
                return sample(std::clamp(room * 0.35, 0.002, 0.014));
            };
            findRoom();
            // v1.0.11 IS THE CLICK REALLY THERE? A headset's noise suppression cuts clicks out and leaves silence; such a spot used to be moved and
            // counted, and nothing was heard. Those clicks get the sound of a clear one of yours.
            std::vector<double> loud(found.size());
            double usualLoud[2] = { 0.0, 0.0 };
            for (int kind = 0; kind < 2; ++kind) {
                std::vector<double> all2;
                for (size_t i = 0; i < found.size(); ++i) {
                    if (found[i].c.down != (kind == 1)) continue;
                    double nextAt = i + 1 < found.size() ? found[i + 1].at - found[i].at : 1.0;
                    loud[i] = sudden(m_micLine.index(found[i].at), 0.004, std::clamp(nextAt - 0.004, 0.002, 0.025));
                    all2.push_back(loud[i]);
                }
                if (all2.empty()) continue;
                std::sort(all2.begin(), all2.end());
                usualLoud[kind] = all2[all2.size() * 85 / 100];
            }
            // (a release is softer than a press, but not a hundred times: with next to none of them on it the 85 % one is silence too)
            usualLoud[0] = std::max(usualLoud[0], usualLoud[1] * 0.08);
            usualLoud[1] = std::max(usualLoud[1], usualLoud[0] * 0.8);
            double floorHere = std::clamp(roomSudden() * 2.0, 0.0006, std::max(0.0006, usualLoud[1] * 0.4));
            std::vector<size_t> clear[2];
            // v1.0.12 seconds until the next sound of any kind (a copy must hold one click, never two; a key's own second touch is within 12 ms)
            auto quietAfter = [&](double at) {
                auto it = std::upper_bound(heard.begin(), heard.end(), at + 0.0145);
                return it == heard.end() ? 1.0 : *it - at;
            };
            auto isThere = [&](size_t i) { return loud[i] >= std::max(floorHere, usualLoud[found[i].c.down] * 0.12); };
            for (size_t i = 0; i < found.size(); ++i) {
                double nextAt = std::min(i + 1 < found.size() ? found[i + 1].at - found[i].at : 1.0, quietAfter(found[i].at));
                if (nextAt > 0.035 && loud[i] >= std::max(floorHere * 2.0, usualLoud[found[i].c.down] * 0.5) && loud[i] <= usualLoud[found[i].c.down] * 1.6) clear[found[i].c.down].push_back(i);
            }
            // soft microphones: your clicks are brought up to where they are heard over the game
            double peak[2] = { 0.0, 0.0 };
            for (int kind = 0; kind < 2; ++kind) {
                std::vector<double> tops;
                for (size_t i : clear[kind]) tops.push_back(top(found[i].at));
                if (tops.empty()) continue;
                std::sort(tops.begin(), tops.end());
                peak[kind] = tops[tops.size() / 2];
            }
            float lift = peak[1] > 0.0 && micVolume > 0.f ? static_cast<float>(std::clamp(0.30 / (peak[1] * micVolume), 1.0, 4.0)) : 1.f;
            // v1.0.13 ONE WHOLE CLICK EACH. Measured in a real video: a headset hands some clicks over 10 to 17 ms late (they counted as missing, and
            // the clean copy was heard with the real one right behind it: "a very short click, then the normal one"), and each piece took a bit of
            // hiss along that ended within 2 ms (a little cut on most clicks). So now each click the game took gets exactly one sound, its own where
            // that is whole and by itself, else a whole one from the same recording, with a soft end; the real sounds all around are taken out.
            std::vector<long long> attack;
            for (double h : heard) attack.push_back(sample(h - m_latency));
            std::vector<char> known(attack.size(), 0);   // (it is the sound of a click)
            auto ms = [&](double x) { return static_cast<long long>(x * rate / 1000.0); };
            auto place = [&](size_t i) { return sample(found[i].at - m_latency); };
            auto claim = [&](long long n) {
                for (size_t k = 0; k < attack.size(); ++k) if (std::llabs(attack[k] - n) <= ms(4)) known[k] = 1;
            };
            for (size_t i = 0; i < found.size(); ++i) claim(place(i));
            for (size_t i = 0; i < found.size(); ++i) {   // the late (or early) ones: nobody's sound close to a click that has none
                if (isThere(i) && loud[i] >= usualLoud[found[i].c.down] * 0.3) {
                    bool mine = false;
                    for (long long a : attack) mine = mine || std::llabs(a - place(i)) <= ms(4);
                    if (mine) continue;
                }
                long long at = place(i), best = ms(30);
                size_t pick = attack.size();
                for (size_t k = 0; k < attack.size(); ++k) {
                    if (known[k] || std::llabs(attack[k] - at) >= best || strong[k] < usualLoud[found[i].c.down] * 0.25) continue;
                    if (i + 1 < found.size() && attack[k] > place(i + 1) - ms(6)) continue;
                    if (i > 0 && attack[k] < place(i - 1) + ms(6)) continue;
                    best = std::llabs(attack[k] - at);
                    pick = k;
                }
                if (pick == attack.size()) continue;
                known[pick] = 1;
                found[i].at = heard[pick];
                double nextAt = i + 1 < found.size() ? found[i + 1].at - found[i].at : 1.0;
                loud[i] = sudden(m_micLine.index(found[i].at), 0.004, std::clamp(nextAt - 0.004, 0.002, 0.025));
            }
            struct Source { long long hit = 0, span = 0; double level = 0.0, body = 0.0; bool good = false, talk = false, whole = false; };
            std::vector<Source> source(found.size());
            auto jump = [&](long long a, long long b) {
                double most = 0.0;
                float last = micAt(a - 1);
                for (long long n = a; n < b; ++n) {
                    float x = micAt(n);
                    most = std::max(most, static_cast<double>(std::abs(x - last)));
                    last = x;
                }
                return most;
            };
            auto power = [&](long long a, long long b) {
                double e = 0.0;
                for (long long n = a; n < b; n += 2) e += static_cast<double>(micAt(n)) * micAt(n);
                return std::sqrt(e / std::max<double>(1.0, static_cast<double>((b - a + 1) / 2)));
            };
            double hiss = m_roomLong > 0 ? power(m_roomFrom, m_roomFrom + m_roomLong) : 0.0;
            for (size_t i = 0; i < found.size(); ++i) {
                auto& s = source[i];
                long long at = place(i), next2 = i + 1 < found.size() ? place(i + 1) : at + rate;
                long long to = std::min(at + ms(16), next2 - ms(2));
                if (to <= at) continue;
                s.level = jump(at - ms(4), to);
                s.hit = at;
                float last = micAt(at - ms(4) - 1);
                for (long long n = at - ms(4); n < to; ++n) {
                    float x = micAt(n);
                    if (std::abs(x - last) >= s.level * 0.5) { s.hit = n; break; }
                    last = x;
                }
                long long room2 = next2 - s.hit;
                bool alone = isThere(i) && s.level >= floorHere * 2.0;
                for (size_t k = 0; k < attack.size(); ++k) {
                    if (attack[k] > s.hit + ms(8)) room2 = std::min(room2, attack[k] - s.hit);
                    else if (attack[k] < s.hit - ms(2) && attack[k] > s.hit - ms(18) && strong[k] > s.level * 0.5) alone = false;   // (the ring of another one)
                }
                if (!alone || room2 < ms(28)) continue;
                if (jump(s.hit + ms(8), s.hit + ms(26)) > s.level * 0.4) continue;   // (a second hit)
                s.body = power(s.hit + ms(2), s.hit + ms(9)) / std::max(1e-9, s.level);
                // it ends where its own ring is over
                long long longest2 = std::min({ room2 - ms(3), std::max(ms(30), ms(clickMs)), ms(120) }), step = ms(2);
                double ring = power(s.hit, s.hit + step);
                s.talk = power(s.hit - ms(24), s.hit - ms(5)) > std::max(hiss * 5.0, 0.004) && power(s.hit + ms(45), s.hit + ms(60)) > std::max(hiss * 5.0, 0.004);
                s.span = s.talk ? std::min(longest2, ms(60)) : longest2;   // (your voice goes on after it: that is not a part of the click)
                for (long long k = ms(12); k + 3 * step < longest2; k += step) {
                    if (power(s.hit + k, s.hit + k + 3 * step) > std::max(hiss * 1.5, ring * 0.008)) continue;
                    s.span = k + step;
                    break;
                }
                s.span = std::max(s.span, std::min(longest2, ms(55)));
                // (not cut off by the next click. v1.0.22 only its length tells: in hiss every ring seems to be over at once)
                s.whole = s.span >= std::min(ms(55), std::max(ms(30), ms(clickMs)));
                s.good = true;
            }
            std::vector<size_t> bank[2];
            double wanted[2] = { 0.0, 0.0 };   // how loud a click of this kind is
            for (int kind = 0; kind < 2; ++kind) {
                std::vector<double> levels, bodies;
                for (size_t i = 0; i < found.size(); ++i) if (source[i].good && found[i].c.down == (kind == 1)) {
                    levels.push_back(source[i].level);
                    bodies.push_back(source[i].body);
                }
                if (levels.empty()) continue;
                std::sort(levels.begin(), levels.end());
                std::sort(bodies.begin(), bodies.end());
                wanted[kind] = levels[levels.size() * 6 / 10];
                double body = bodies[bodies.size() / 2];
                for (size_t i = 0; i < found.size(); ++i) {
                    if (!source[i].good || found[i].c.down != (kind == 1)) continue;
                    // (cut short by the noise suppression, or something else)
                    if (source[i].body < body * 0.45 || source[i].level < wanted[kind] * 0.4 || source[i].level > wanted[kind] * 2.5) { source[i].good = false; continue; }
                    bank[kind].push_back(i);
                }
            }
            // v1.0.14 TWO CLICKS THE GAME TOOK AT NEARLY THE SAME MOMENT ARE HEARD AS ONE. The buffer can let a held press go together with the next one
            // (4 ms apart in a real video), and push a release close to a press: played one after the other that is the "spring click".
            std::vector<double> share(found.size(), 1.0);
            // v1.0.21 FAST SPAM (four presses within a third of a second) HAS RULES OF ITS OWN. The next click comes 25 to 45 ms after each one there, so
            // most sounds on the microphone end cut off, and nearly every release lies close to a press: in a real video 78 of 101 presses were cut
            // short, 20 of 102 releases silent and most of the others turned down. In spam a click that was cut off gets the end of one that rang out,
            // and rings on under the next one as a real button does; a release keeps its loudness and goes a few ms away from the press instead.
            std::vector<char> spam(found.size(), 0);
            std::vector<double> goes(found.size());   // (when it is heard)
            for (size_t i = 0; i < found.size(); ++i) goes[i] = found[i].c.del;
            std::vector<double> fillShare(filled.size(), 1.0), fillGoes(filled.size());
            {
                std::vector<size_t> order;
                for (size_t i = 0; i < found.size(); ++i) if (found[i].c.del >= 0.0) order.push_back(i);
                std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return found[a].c.del < found[b].c.del; });
                double last[2] = { -9.0, -9.0 };
                std::vector<double> presses;
                for (size_t i : order) {
                    int kind = found[i].c.down ? 1 : 0;
                    if (found[i].c.del - last[kind] < 0.025) { share[i] = 0.0; continue; }
                    last[kind] = found[i].c.del;
                    if (kind) presses.push_back(found[i].c.del);
                }
                for (auto const& c : filled) if (c.down) presses.insert(std::upper_bound(presses.begin(), presses.end(), c.del), c.del);
                Spam fast(presses);
                // where a release in spam is heard, and how loud: out of the way of the presses beside it
                auto aside = [&](double was, double& to2) {
                    constexpr double ROOM = 0.022, MOST = 0.016;
                    auto it = std::lower_bound(presses.begin(), presses.end(), was);
                    double lo = it != presses.begin() ? *(it - 1) + ROOM : was, hi = it != presses.end() ? *it - ROOM : was;
                    double to = lo > hi ? (lo + hi) / 2.0 : std::clamp(was, std::min(lo, hi), std::max(lo, hi));
                    to2 = std::clamp(to, was - MOST, was + MOST);
                    double left = 1.0;
                    if (it != presses.end()) left = std::min(left, *it - to2);
                    if (it != presses.begin()) left = std::min(left, to2 - *(it - 1));
                    return left < 0.012 ? 0.0 : std::clamp(0.8 + 0.2 * (left - 0.012) / 0.008, 0.0, 1.0);
                };
                for (size_t i = 0; i < filled.size(); ++i) {
                    fillGoes[i] = filled[i].del;
                    if (!filled[i].down) fillShare[i] = aside(filled[i].del, fillGoes[i]);
                }
                for (size_t i : order) report.spam += spam[i] = fast.at(found[i].c.del) ? 1 : 0;
                for (size_t i : order) {
                    if (found[i].c.down) continue;
                    double beside = 1.0;
                    auto it = std::lower_bound(presses.begin(), presses.end(), found[i].c.del);
                    if (it != presses.end()) beside = std::min(beside, *it - found[i].c.del);
                    if (it != presses.begin()) beside = std::min(beside, found[i].c.del - *(it - 1));
                    double turned = beside < 0.022 ? 0.0 : std::clamp(0.45 + 0.55 * (beside - 0.022) / 0.023, 0.0, 1.0);
                    if (spam[i] && share[i] > 0.0) turned = aside(found[i].c.del, goes[i]);
                    share[i] *= turned;
                }
                for (size_t i : order) report.merged += share[i] <= 0.0;
            }
            // v1.0.14 CLICK SOUNDS THAT ARE NOBODY'S: the microphone hears a click the game never got (a second touch of the button, another key). They
            // stayed in the video 12 to 23 ms after a clean one. Short, sharp, and quiet before and after = a click; a word goes on, so it stays.
            auto sharp = [&](long long a, long long b) {   // (only what jumps: a voice is low, it hardly counts)
                double e = 0.0;
                for (long long n = a; n < b; n += 2) {
                    double d = static_cast<double>(micAt(n)) - micAt(n - 1);
                    e += d * d;
                }
                return std::sqrt(e / std::max<double>(1.0, static_cast<double>((b - a + 1) / 2)));
            };
            std::vector<char> loose(attack.size(), 0);
            if (double least = 0.2 * std::max(wanted[0], wanted[1] * 0.3); least > 0.0) {
                for (size_t k = 0; k < attack.size(); ++k) {
                    if (known[k] || strong[k] < std::max(least, floorHere)) continue;
                    long long at = attack[k], near2 = rate;
                    for (size_t i = 0; i < found.size(); ++i) near2 = std::min(near2, std::llabs(place(i) - at));
                    if (near2 > ms(400)) continue;
                    double body = sharp(at - ms(1), at + ms(7)), before2 = body, after2 = body;
                    for (int step = 0; step < 6; ++step) {
                        before2 = std::min(before2, sharp(at - ms(12 + step * 6), at - ms(4 + step * 6)));
                        after2 = std::min(after2, sharp(at + ms(22 + step * 6), at + ms(30 + step * 6)));
                    }
                    if (std::max(before2, after2) > body * 0.3) continue;
                    loose[k] = known[k] = 1;
                    ++report.loose;
                }
                for (size_t i = 0; i < found.size(); ++i) {   // (and the ones the game was offered but never took)
                    if (found[i].c.del >= 0.0 || !isThere(i)) continue;
                    bool close = false;
                    for (size_t k = i > 6 ? i - 6 : 0; k < std::min(found.size(), i + 7); ++k) close = close || (found[k].c.del >= 0.0 && std::llabs(place(k) - place(i)) < ms(400));
                    if (!close) continue;
                    share[i] = -1.0;
                    ++report.loose;
                }
            }
            // a hole is as long as what is taken out rings; in the middle of your voice it is short, and your voice goes over it
            auto takeOut = [&](long long a, long long b, long long stop) {
                double around = std::max(power(a - ms(26), a - ms(4)), 1e-9);
                bool talk = around > std::max(hiss * 5.0, 0.004) && power(b + ms(20), b + ms(60)) > around * 0.25;
                if (talk) {
                    b = std::min(b, std::max(stop, a + ms(12)));
                    return m_cuts.push_back({ a - ms(3), b, 0, true });   // (which part of your voice: when all the holes are known)
                }
                long long quiet = b;
                while (quiet < stop && power(quiet, quiet + ms(6)) > std::max(hiss * 2.0, 1e-5)) quiet += ms(3);
                b = quiet < stop && quiet < a + ms(470) ? quiet + ms(12) : std::max(b, a + ms(76));   // (never quiet: a voice, only the click goes)
                b = std::min(b, std::max(stop, a + ms(24)));
                if (b > a) m_cuts.push_back({ a - ms(8), b });
            };
            for (size_t k = 0; k < attack.size(); ++k) {
                if (!loose[k]) continue;
                long long stop = attack[k] + ms(500);
                for (size_t o = k + 1; o < attack.size(); ++o) if (!known[o]) { stop = std::min(stop, attack[o] - ms(4)); break; }
                takeOut(attack[k] - ms(4), attack[k] + ms(24), stop);
            }
            // (your voice under a click would be heard twice: where there are enough clicks from quiet moments those are taken)
            for (int kind = 0; kind < 2; ++kind) {
                std::vector<size_t> calm;
                for (size_t i : bank[kind]) if (!source[i].talk) calm.push_back(i);
                if (calm.size() < 3) continue;
                for (size_t i : bank[kind]) if (source[i].talk) source[i].good = false;
                bank[kind] = calm;
            }
            // (the ones that rang out; a recording of nothing but spam may have none: then the longest there are)
            std::vector<size_t> rang[2];
            for (int kind = 0; kind < 2; ++kind) {
                for (size_t i : bank[kind]) if (source[i].whole) rang[kind].push_back(i);
                if (!rang[kind].empty() || !report.spam) continue;
                rang[kind] = bank[kind];
                std::stable_sort(rang[kind].begin(), rang[kind].end(), [&](size_t a, size_t b) { return source[a].span > source[b].span; });
                if (rang[kind].size() > 4) rang[kind].resize(4);
            }
            size_t turn[2] = { 0, 0 }, spamTurn[2] = { 0, 0 };
            // v1.0.22 A NOISY MICROPHONE: every click sound brings its own piece of hiss along, and in spam they lie over each other all the time
            // (2.1 times as loud as between the clicks). The hiss is taken out of the click sounds; the room goes on under them.
            bool noisy = m_roomLong > 0 && hiss * lift * micVolume > 0.003;
            std::vector<int> cleaned(noisy ? source.size() : 0, -1);
            auto unhiss = [&](Piece& p, Source const& s) {
                if (!noisy) return;
                auto& at = cleaned[static_cast<size_t>(&s - source.data())];
                if (at < 0) {
                    at = static_cast<int>(m_clean.size());
                    m_clean.push_back(withoutHiss(s.hit - ms(1.5), s.span + ms(1.5)));
                }
                p.clean = at;
                p.cleanFrom = p.sound - (s.hit - ms(1.5));
            };
            // v1.0.21 a click that was cut off: its own beginning, so no two sound alike, and softly over into the end of a whole one
            auto ending = [&](Piece& p, Source const& s, double like, double loudness) {
                int kind = p.down ? 1 : 0;
                auto const& b = rang[kind];
                auto const& w = source[b[nextOf(spamTurn[kind], b.size())]];
                ++spamTurn[kind];
                long long over = ms(5), early = ms(2), start = s.span - over - early;
                if (start <= ms(8) || w.span <= s.span + ms(8)) return;
                Piece e = p;
                e.end = true;
                e.sound = w.hit + start;
                e.span = w.span - start;
                e.pre = 0;
                e.rise = over;
                e.hold = std::max(over, p.pre + std::max(w.span * 45 / 100, std::min(w.span / 2, ms(28))) - start);
                e.from = p.from + p.pre + start;
                e.gain = lift * static_cast<float>(std::clamp(like / std::max(1e-9, w.level), 0.4, 2.5) * loudness);
                p.hold = p.span - over;
                unhiss(e, w);
                m_pieces.push_back(e);
            };
            for (size_t i = 0; i < filled.size(); ++i) {   // v1.0.22 (one of your own clicks each; under them nothing has to be taken out)
                int kind = filled[i].down ? 1 : 0;
                auto const& b = bank[kind];
                if (b.empty() || fillShare[i] <= 0.0) continue;
                auto const& s = source[b[nextOf(i + 3, b.size())]];
                double like = wanted[kind] * (0.88 + 0.06 * static_cast<double>(i * 5 % 4));
                Piece p;
                p.laid = true;
                p.down = filled[i].down;
                p.pre = p.rise = ms(1.5);
                p.sound = s.hit - p.pre;
                p.span = s.span + p.pre;
                p.hold = p.pre + std::max(s.span * 45 / 100, std::min(s.span / 2, ms(28)));
                p.from = sample(fillGoes[i]) - p.pre;
                p.gain = lift * static_cast<float>(std::clamp(like / std::max(1e-9, s.level), 0.4, 2.5) * fillShare[i]);
                if (!s.whole) ending(p, s, like, fillShare[i]);
                unhiss(p, s);
                m_pieces.push_back(p);
                ++report.filled;
            }
            for (size_t i = 0; i < found.size(); ++i) {
                auto const& f = found[i];
                if (share[i] < 0.0) {
                    takeOut(place(i) - ms(6), place(i) + ms(24), place(i) + ms(300));
                    continue;
                }
                int which = f.c.down ? 1 : 0;
                if (f.c.del >= 0.0 && !bank[which].empty()) {
                    size_t from = i;
                    if (!source[i].good) {
                        auto const& b = bank[which];
                        from = b[nextOf(turn[which], b.size())];
                        ++turn[which];
                        ++report.borrowed;
                        ++report.own;
                    }
                    auto const& s = source[from];
                    long long lead = ms(1.5), own = place(i);
                    Piece p;
                    p.laid = true;
                    p.down = f.c.down;
                    p.sound = s.hit - lead;
                    p.span = s.span + lead;
                    p.pre = p.rise = lead;
                    // v1.0.14 (it began to fade after 12 ms, and a click has not rung out by then: cut off, that is how it sounded)
                    p.hold = lead + std::max(s.span * 45 / 100, std::min(s.span / 2, ms(28)));
                    p.from = own - lead;
                    p.shift = sample(goes[i]) - own;
                    // (as loud as the real one was, but none far off the others)
                    double like = source[i].good ? source[i].level : wanted[which] * (0.88 + 0.06 * static_cast<double>(i * 5 % 4));
                    like = std::clamp(like, wanted[which] * 0.65, wanted[which] * 1.4);
                    p.gain = lift * static_cast<float>(std::clamp(like / std::max(1e-9, s.level), 0.4, 2.5));
                    p.gain *= static_cast<float>(share[i]);
                    if (f.c.del - f.c.raw > 0.0015) ++report.moved;
                    if (spam[i] && !s.whole) ending(p, s, like, share[i]);
                    unhiss(p, s);
                    m_pieces.push_back(p);
                    // out with the real one, and with everything that belongs to it
                    long long a = own - ms(16), b = own + ms(24), stop = own + ms(500);
                    bool something = loud[i] > floorHere;
                    for (size_t k = 0; k < attack.size(); ++k) {
                        long long d = attack[k] - own;
                        if (std::llabs(d) <= ms(35)) {
                            something = true;
                            a = std::min(a, attack[k] - ms(4));
                            b = std::max(b, attack[k] + ms(24));
                        }
                        else if (d > 0 && !known[k]) stop = std::min(stop, attack[k] - ms(4));   // (nobody's: a word, or a click the game did not see)
                    }
                    for (size_t k = i + 1; k < found.size() && k < i + 8; ++k) if (found[k].c.del < 0.0) { stop = std::min(stop, place(k) - ms(14)); break; }
                    if (!something) continue;
                    takeOut(a, b, stop);
                    continue;
                }
                long long pre = before(i);
                Piece p;
                p.pre = pre;
                p.from = sample(f.at - m_latency) - pre;
                p.span = longest + pre;
                p.down = f.c.down;
                p.gain = lift;
                p.sound = p.from;
                if (i + 1 < found.size()) p.span = std::min(p.span, sample(found[i + 1].at - m_latency) - before(i + 1) - p.from);
                if (p.span < 8) continue;
                p.hum = static_cast<long long>(i) * 7919;
                double del = f.c.del;
                if (del >= 0.0 && !isThere(i)) {
                    int kind = f.c.down ? 1 : 0;
                    ++report.borrowed;
                    p.cut = loud[i] > floorHere;
                    long long room2 = longest;
                    if (!clear[kind].empty()) {
                        // (not the same one twice in a row, that is heard as a machine)
                        size_t from = clear[kind][nextOf(turn[kind]++, clear[kind].size())];
                        long long lead = std::min(sample(0.003), before(from));
                        p.sound = sample(found[from].at - m_latency) - lead;
                        if (from + 1 < found.size()) room2 = std::min(room2, sample(found[from + 1].at - m_latency) - before(from + 1) - p.sound);
                        room2 = std::min(room2, lead + sample(quietAfter(found[from].at) - 0.004));
                        p.pre = lead;
                        ++report.own;
                    }
                    else if (!spare[kind].empty()) {
                        p.spare = static_cast<int>(turn[kind]++ % spare[kind].size());
                        room2 = std::min<long long>(room2, static_cast<long long>(spare[kind][static_cast<size_t>(p.spare)].size()));
                        p.gain = 1.f / std::max(0.05f, micVolume);
                        p.sound = 0;
                        p.pre = 0;
                    }
                    else p.sound = p.from;
                    if (p.spare >= 0 || p.sound != p.from) {
                        p.span = std::max<long long>(room2, 8);
                        p.from = sample(f.at - m_latency) - p.pre;
                        p.shift = sample(del) - p.pre - p.from;
                        if (del - f.c.raw > 0.0015) ++report.moved;
                        m_pieces.push_back(p);
                        continue;
                    }
                }
                // (never taken by the game: it stays where it is)
                p.shift = del < 0.0 ? 0 : sample(del) - pre - p.from;
                if (del >= 0.0 && del - f.c.raw > 0.0015) ++report.moved;
                if (std::abs(p.shift) <= rate / 1000) p.shift = 0;   // not held back: it comes out as it is (but nothing may cover it)
                m_pieces.push_back(p);
            }
            std::stable_sort(m_pieces.begin(), m_pieces.end(), [](Piece const& a, Piece const& b) { return a.from < b.from; });
            std::sort(m_cuts.begin(), m_cuts.end(), [](Cut const& a, Cut const& b) { return a.from < b.from; });
            size_t kept = 0;
            for (size_t k = 1; k < m_cuts.size(); ++k) {
                if (m_cuts[k].from <= m_cuts[kept].to + (m_cuts[k].talk && m_cuts[kept].talk ? 0 : ms(25))) {
                    m_cuts[kept].to = std::max(m_cuts[kept].to, m_cuts[k].to);
                    m_cuts[kept].talk = m_cuts[kept].talk && m_cuts[k].talk;
                }
                else m_cuts[++kept] = m_cuts[k];
            }
            if (!m_cuts.empty()) m_cuts.resize(kept + 1);
            // your voice over the holes: the place some way before (or after) that is most like what comes right before the hole, with no click in it
            double allowed = std::max(0.15 * std::max(wanted[0], wanted[1] * 0.3), 1e-4);
            for (auto& c : m_cuts) {
                if (!c.talk) continue;
                long long len = c.to - c.from, w = ms(12);
                double most = 0.3, fits = std::max(allowed, 1.5 * jump(c.from - w, c.from));
                for (int side : { 1, -1 }) for (long long lag = len + ms(6); lag < len + ms(220); lag += 6) {
                    long long from = c.from - side * lag, to = c.to - side * lag;
                    bool clean = true;
                    for (long long o : attack) clean = clean && (o < from - ms(28) || o > to + ms(4));
                    if (!clean) continue;
                    double x = 0.0, e = 1e-12, g = 1e-12;
                    for (long long n = c.from - w; n < c.from; n += 3) {
                        double u = micAt(n), v = micAt(n - side * lag);
                        x += u * v;
                        e += u * u;
                        g += v * v;
                    }
                    double like = x / std::sqrt(e * g) * std::min(1.0, 1.5 * std::sqrt(std::min(e / g, g / e)));   // (and about as loud)
                    if (like <= most || jump(from - ms(2), to + ms(2)) > fits) continue;
                    most = like;
                    c.bridge = side * lag;
                }
            }        }

        // the finished sound, samples from .. from + count (stereo)
        void render(long long from, int count, int16_t* out) const {
            // the pieces that can reach this part (they are in order; a shift is never over a second)
            auto first = std::lower_bound(m_pieces.begin(), m_pieces.end(), from - rate - rate / 2, [](Piece const& p, long long n) { return p.from < n; });
            auto last = std::upper_bound(first, m_pieces.end(), from + count + rate, [](long long n, Piece const& p) { return n < p.from; });
            auto cut = std::lower_bound(m_cuts.begin(), m_cuts.end(), from, [](Cut const& c, long long n) { return c.to <= n; });
            for (int i = 0; i < count; ++i) {
                long long n = from + i;
                float base = micAt(n), keep = voice ? 1.f : 0.f, add = 0.f;
                while (cut != m_cuts.end() && cut->to <= n) ++cut;
                if (voice && cut != m_cuts.end() && n >= cut->from) {
                    float w = ends(n - cut->from, cut->to - cut->from, cut->talk ? rate / 330 : rate / 100);
                    keep *= 1.f - w;
                    if (cut->bridge) add += micAt(n - cut->bridge) * w;
                    else if (m_roomLong > 0) add += room(n) * w;
                }
                for (auto it = first; it != last; ++it) {
                    long long k = n - it->from, m = k - it->shift;
                    bool here = k >= 0 && k < it->span, there = m >= 0 && m < it->span;
                    if (!here && !there) continue;
                    if (it->laid) {
                        if (there) add += (it->clean >= 0 ? cleanAt(*it, m) : micAt(it->sound + m)) * shape(*it, m) * it->gain;
                        continue;
                    }
                    if (it->sound != it->from || it->spare >= 0) {   // v1.0.11 borrowed: laid over what is there
                        if (here && it->cut && voice && m_roomLong > 0) {
                            float wh = weight(k, it->span);
                            add += room(it->hum + k) * wh;
                            keep *= 1.f - wh;
                        }
                        if (there) {
                            float x = it->spare >= 0 ? spare[it->down][static_cast<size_t>(it->spare)][static_cast<size_t>(m)] : micAt(it->sound + m);
                            add += x * (it->spare >= 0 ? tail(m, it->span) : weight(m, it->span)) * it->gain;
                        }
                        continue;
                    }
                    if (it->shift == 0) {
                        float w = weight(k, it->span);
                        keep *= 1.f - w;
                        add += base * w * it->gain;
                        continue;
                    }
                    float wh = here ? weight(k, it->span) : 0.f, wt = there ? weight(m, it->span) : 0.f;
                    if (here && voice && wt < 1.f && m_roomLong > 0) add += room(it->hum + k) * wh * (1.f - wt);
                    keep *= (1.f - wh) * (1.f - wt);
                    if (there) add += micAt(it->from + m) * wt * it->gain;
                }
                float mic = (base * keep + add) * micVolume;
                double at = m_gameLine.index(static_cast<double>(n) / rate - gameDelay);
                for (int c = 0; c < 2; ++c) out[i * 2 + c] = static_cast<int16_t>(soft(m_game.read(at, c) * gameVolume + mic) * 32767.f);
            }
        }

        std::vector<Piece> const& pieces() const { return m_pieces; }

    private:
        // a made sound begins at once (its first sample is the click), only its end is soft
        float tail(long long k, long long span) const {
            long long fade = std::max<long long>(1, std::min<long long>(rate / 200, span / 2));
            return k < span - fade ? 1.f : static_cast<float>(span - k) / static_cast<float>(fade);
        }

        // how suddenly the sound jumps around a sample of the microphone (seconds before and after it)
        double sudden(double at, double pre, double post) const {
            double most = 0.0;
            for (auto i = static_cast<long long>(at - pre * m_mic.rate); i < static_cast<long long>(at + post * m_mic.rate); ++i)
                most = std::max(most, static_cast<double>(std::abs(m_mic.at(i, 0) - m_mic.at(i - 1, 0))));
            return most;
        }
        double top(double second) const {
            double most = 0.0;
            auto at = static_cast<long long>(m_micLine.index(second));
            for (long long i = at - m_mic.rate / 500; i < at + m_mic.rate / 40; ++i) most = std::max(most, static_cast<double>(std::abs(m_mic.at(i, 0))));
            return most;
        }
        double roomSudden() const {
            double most = 0.0;
            for (long long k = 1; k < m_roomLong; ++k) most = std::max(most, static_cast<double>(std::abs(micAt(m_roomFrom + k) - micAt(m_roomFrom + k - 1))));
            return most;
        }

        // not one click of yours is on the microphone: all of them get a spare sound, and nothing is cut out
        void allSpare(std::vector<Click> clicks, std::vector<Click> const& filled) {
            size_t turn[2] = { 0, 0 };
            clicks.insert(clicks.end(), filled.begin(), filled.end());
            std::stable_sort(clicks.begin(), clicks.end(), [](Click const& a, Click const& b) { return a.raw < b.raw; });
            report.filled = static_cast<int>(filled.size());
            for (auto const& c : clicks) {
                int kind = c.down ? 1 : 0;
                if (c.del < 0.0 || spare[kind].empty()) continue;
                Piece p;
                p.down = c.down;
                p.cut = false;
                p.spare = static_cast<int>(turn[kind]++ % spare[kind].size());
                p.from = std::llround(c.raw * rate);
                p.shift = std::llround(c.del * rate) - p.from;
                p.span = std::clamp<long long>(static_cast<long long>(spare[kind][static_cast<size_t>(p.spare)].size()), 8, std::max<long long>(8, std::llround(clickMs / 1000.0 * rate)));
                p.gain = 1.f / std::max(0.05f, micVolume);
                ++report.borrowed;
                if (c.del - c.raw > 0.0015) ++report.moved;
                m_pieces.push_back(p);
            }
        }

        float micAt(long long n) const {
            if (m_mic.size() == 0) return 0.f;
            return m_mic.read(m_micLine.index(static_cast<double>(n) / rate + m_latency), 0);
        }

        // v1.0.9 THE ROOM: the quietest piece of the recording, 60 ms to 0.4 s long. (It was the few ms before each click, there and back again: when
        // the press before it had just ended that was a tone of its own, the spring sound.)
        void findRoom() {
            m_roomLong = 0;
            auto total = static_cast<long long>(m_micLine.second(static_cast<double>(m_mic.size())) * rate) - rate / 4;
            long long block = rate / 50, start = std::max<long long>(rate / 4, static_cast<long long>(m_micLine.second(0.0) * rate) + rate / 4);
            if (total - start < block * 3) return;
            std::vector<double> loud;
            for (long long n = start; n + block <= total; n += block) {
                double e = 0.0;
                for (long long k = 0; k < block; k += 3) {
                    double x = micAt(n + k);
                    e += x * x;
                }
                loud.push_back(e / static_cast<double>(block / 3));
            }
            double floorHere = 1e9;   // (dead silence is a hole in the recording, not a room)
            for (double e : loud) if (e > 1e-11) floorHere = std::min(floorHere, e);
            // v1.0.11 (a microphone with noise suppression is dead silent between its sounds: then silence IS the room)
            if (floorHere > 1e8 || std::count_if(loud.begin(), loud.end(), [](double e) { return e <= 1e-11; }) * 4 > static_cast<std::ptrdiff_t>(loud.size())) return;
            for (size_t want : { size_t { 20 }, size_t { 12 }, size_t { 6 }, size_t { 3 } }) {
                if (loud.size() < want) continue;
                double best = 1e9;
                size_t at = 0;
                for (size_t i = 0; i + want <= loud.size(); ++i) {
                    double most = 0.0, least = 1.0;
                    for (size_t k = i; k < i + want; ++k) {
                        most = std::max(most, loud[k]);
                        least = std::min(least, loud[k]);
                    }
                    if (least > 1e-11 && most < best) {
                        best = most;
                        at = i;
                    }
                }
                if (best > floorHere * 6.0 && want > 3) continue;
                if (best > 1e8) return;
                m_roomFrom = start + static_cast<long long>(at) * block;
                m_roomLong = static_cast<long long>(want) * block;
                return;
            }
        }

        float cleanAt(Piece const& p, long long m) const {
            auto const& c = m_clean[static_cast<size_t>(p.clean)];
            long long k = m + p.cleanFrom;
            return k >= 0 && k < static_cast<long long>(c.size()) ? c[static_cast<size_t>(k)] : 0.f;
        }

        // v1.0.22 a piece of the microphone without its hiss: 5 ms at a time, each pitch is turned down as far as it is no louder than in the quiet room
        std::vector<float> withoutHiss(long long from, long long count) const {
            constexpr int N = 256, HOP = N / 4;
            using Bins = std::array<std::complex<double>, N>;
            auto turn = [](Bins& x, bool back) {   // (Fourier, there and back)
                for (int i = 1, j = 0; i < N; ++i) {
                    int bit = N >> 1;
                    for (; j & bit; bit >>= 1) j ^= bit;
                    j ^= bit;
                    if (i < j) std::swap(x[static_cast<size_t>(i)], x[static_cast<size_t>(j)]);
                }
                for (int len = 2; len <= N; len <<= 1) {
                    auto step = std::polar(1.0, (back ? 2.0 : -2.0) * 3.14159265358979 / len);
                    for (int i = 0; i < N; i += len) {
                        std::complex<double> w = 1.0;
                        for (int k = 0; k < len / 2; ++k, w *= step) {
                            auto a = x[static_cast<size_t>(i + k)], b = x[static_cast<size_t>(i + k + len / 2)] * w;
                            x[static_cast<size_t>(i + k)] = a + b;
                            x[static_cast<size_t>(i + k + len / 2)] = a - b;
                        }
                    }
                }
            };
            auto window = [](int k) { return 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * k / N); };
            Bins x;
            auto load = [&](long long at) {
                for (int k = 0; k < N; ++k) x[static_cast<size_t>(k)] = micAt(at + k) * window(k);
                turn(x, false);
            };
            std::array<double, N> quiet {};
            int parts = 0;
            for (long long at = m_roomFrom; at + N <= m_roomFrom + m_roomLong; at += N / 2, ++parts) {
                load(at);
                for (int k = 0; k < N; ++k) quiet[static_cast<size_t>(k)] += std::norm(x[static_cast<size_t>(k)]);
            }
            std::vector<double> sum(static_cast<size_t>(count), 0.0);
            for (long long at = from - N + HOP; at < from + count; at += HOP) {
                load(at);
                std::array<double, N> keep;
                for (int k = 0; k < N; ++k) {
                    double here = 0.0, noise = 0.0;   // (with its neighbours, or single pitches would chirp)
                    for (int o = -2; o <= 2; ++o) {
                        auto q = static_cast<size_t>((k + o + N) % N);
                        here += std::norm(x[q]);
                        noise += quiet[q] / std::max(1, parts);
                    }
                    keep[static_cast<size_t>(k)] = std::clamp(1.0 - 1.8 * noise / std::max(here, 1e-18), 0.08, 1.0);
                }
                for (int k = 0; k < N; ++k) x[static_cast<size_t>(k)] *= keep[static_cast<size_t>(k)];
                turn(x, true);
                for (int k = 0; k < N; ++k) {
                    long long to = at + k - from;
                    if (to >= 0 && to < count) sum[static_cast<size_t>(to)] += x[static_cast<size_t>(k)].real() / N * window(k) / 1.5;
                }
            }
            return { sum.begin(), sum.end() };
        }

        float room(long long k) const {   // there and back again
            long long r = k % (2 * m_roomLong);
            return micAt(m_roomFrom + (r < m_roomLong ? r : 2 * m_roomLong - 1 - r));
        }

        // whole in the middle, soft for 2 ms at both ends
        float weight(long long k, long long span) const { return ends(k, span, rate / 500); }
        // v1.0.13 a clean click: in within 1.5 ms before the hit, out slowly over the rest of it
        static float shape(Piece const& p, long long m) {
            constexpr float PI = 3.14159265f;
            if (m < p.rise) return 0.5f - 0.5f * std::cos(PI * (static_cast<float>(m) + 0.5f) / static_cast<float>(p.rise));
            if (m < p.hold) return 1.f;
            float w = 0.5f + 0.5f * std::cos(PI * (static_cast<float>(m - p.hold) + 0.5f) / static_cast<float>(std::max<long long>(1, p.span - p.hold)));
            return w * w;
        }
        static float ends(long long k, long long span, long long fade) {
            fade = std::max<long long>(1, std::min<long long>(fade, span / 2));
            long long e = std::min(k, span - 1 - k);
            if (e >= fade) return 1.f;
            return 0.5f - 0.5f * std::cos(3.14159265f * (static_cast<float>(e) + 0.5f) / static_cast<float>(fade));
        }

        // loud parts are rounded off instead of cut hard
        static float soft(float x) {
            float a = std::abs(x);
            if (a <= 0.8f) return x;
            float y = 0.8f + 0.2f * std::tanh((a - 0.8f) / 0.2f);
            return x < 0.f ? -y : y;
        }

        Tape const& m_game;
        Tape const& m_mic;
        Tape::Line m_gameLine, m_micLine;
        double m_latency = 0.0;
        long long m_roomFrom = 0, m_roomLong = 0;
        std::vector<Piece> m_pieces;
        std::vector<Cut> m_cuts;   // (in order, none over another)
        std::vector<std::vector<float>> m_clean;
    };
}
