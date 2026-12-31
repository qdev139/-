// The sound of click sync, checked with made-up recordings whose right answer is known.
#include "../../src/clip_audio.hpp"
#include <cstdio>
#include <fstream>
#include <random>
#include <string>
using namespace synca::clip::audio;
#ifdef OLD_ENDS   // (a mixer from before v1.0.21 has no pieces that are only the end of a click)
static bool onlyEnd(Piece const&) { return false; }
#else
static bool onlyEnd(Piece const& p) { return p.end; }
#endif

static int bad = 0;
static void check(bool ok, char const* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++bad;
}

struct Setup {
    double latency = 0.027, frame = 1.0 / 240.0, noise = 0.004, hum = 0.0, micClock = 1.0;
    int clicks = 60;
    double seconds = 30.0;
};
struct Run {
    double worst = 0.0, average = 0.0;
    int wrongPlace = 0;
    Report report;
};

static Run run(Setup const& s, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<float> gauss(0.f, 1.f);
    constexpr int RATE = 48000;
    std::vector<Click> clicks;
    std::vector<double> finger;
    double t = 1.0;
    for (int i = 0; i < s.clicks; ++i) {
        t += i % 2 ? 0.05 + u(rng) * 0.12 : 0.08 + u(rng) * 0.6;
        if (t > s.seconds - 1.0) break;
        double raw = std::ceil(t / s.frame) * s.frame;                        // the game sees it on its next frame
        double held = i % 3 == 0 ? 0.0 : std::floor(u(rng) * 8.0) / 240.0;    // 0 .. 7 ticks
        finger.push_back(t);
        double del = raw + held;
        if (!clicks.empty()) del = std::max(del, clicks.back().del + 0.02);     // (a release never comes before its press; closer ones cannot be told apart by ear)
        clicks.push_back({ i % 2 == 0, raw, del });
    }
    double real = RATE * s.micClock;
    std::vector<float> mic(static_cast<size_t>(s.seconds * real));
    for (size_t i = 0; i < mic.size(); ++i) {
        double k = static_cast<double>(i);
        mic[i] = gauss(rng) * static_cast<float>(s.noise) + static_cast<float>(s.hum * std::sin(6.2831853 * 140.0 * k / RATE) * (0.6 + 0.4 * std::sin(k / 9000.0)));
    }
    for (double f : finger) {
        auto at = static_cast<size_t>((f + s.latency) * real);
        for (size_t k = 0; k < 2400 && at + k < mic.size(); ++k) mic[at + k] += 0.45f * std::exp(-static_cast<float>(k) / 260.f) * std::cos(static_cast<float>(k) * 0.62f);
    }
    Tape m, g;
    m.start(1, RATE);
    g.start(2, RATE);
    for (size_t i = 0; i < mic.size(); i += 480) {
        size_t n = std::min<size_t>(480, mic.size() - i);
        m.add(mic.data() + i, n, static_cast<double>(i + n) / real);
    }
    Mixer mix(g, m);
    mix.prepare(clicks);
    auto total = static_cast<long long>(s.seconds * RATE);
    std::vector<int16_t> out(static_cast<size_t>(total) * 2);
    for (long long i = 0; i < total; i += 4800) mix.render(i, static_cast<int>(std::min<long long>(4800, total - i)), out.data() + i * 2);
    // listen to the finished sound again: is there a click where the game took each one, and none where only the finger was?
    Tape heard;
    heard.start(1, RATE);
    std::vector<float> mono(static_cast<size_t>(total));
    for (size_t i = 0; i < mono.size(); ++i) mono[i] = out[i * 2] / 32767.f;
    heard.add(mono.data(), mono.size(), s.seconds);
    auto at = onsets(heard);
    Run r;
    r.report = mix.report;
    for (auto const& c : clicks) {
        double best = 1.0;
        for (double o : at) best = std::min(best, std::abs(o / RATE - c.del));
        r.worst = std::max(r.worst, best);
        r.average += best / static_cast<double>(clicks.size());
    }
    for (double o : at) {
        double best = 1.0;
        for (auto const& c : clicks) best = std::min(best, std::abs(o / RATE - c.del));
        if (best > 0.004) ++r.wrongPlace;
    }
    return r;
}

static void say(char const* name, Run const& r) {
    std::printf("      %s: %d clicks, %d found, %d moved | off by %.2f ms at most, %.3f on average | %d sounds in a wrong place | mic late %.1f ms\n", name,
        r.report.clicks, r.report.found, r.report.moved, r.worst * 1000.0, r.average * 1000.0, r.wrongPlace, r.report.latencyMs);
}

// A PLAYER AS THEY ARE: a release is much softer than a press, a key touches twice (contact, then the bottom), its sound rings on, some clicks come
// in fast spam, and the speakers may play the game into the microphone. Judged by the truth (where each sound really lands in the finished track),
// not by listening with the same ear again. "right" = within one tick (4.2 ms) of the moment the game took the click.
struct Player {
    double noise = 0.004, voice = 0.0, music = 0.0, soft = 0.12, spam = 0.4, frame = 1.0 / 480.0, latency = 0.058;
    double seconds = 60.0;
    double jump = 0.0, wander = 0.0;   // the microphone's delay changes by this half way / swings by this
};
struct Score {
    int clicks = 0, right = 0, found = 0, held = 0, heldRight = 0;
    int presses = 0, pressRight = 0, aside = 0;   // v1.0.21 releases in fast spam that went out of the way of a press
    double percent() const { return 100.0 * right / std::max(1, clicks); }
};

static Score play(Player const& s, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<float> gauss(0.f, 1.f);
    constexpr int RATE = 48000;
    std::vector<Click> clicks;
    std::vector<double> finger, lates;
    std::vector<float> mic(static_cast<size_t>(s.seconds * RATE));
    float low = 0.f;
    for (size_t i = 0; i < mic.size(); ++i) {
        double k = static_cast<double>(i), beat = std::fmod(k / RATE, 0.46);
        low += (gauss(rng) - low) * 0.2f;
        mic[i] = gauss(rng) * static_cast<float>(s.noise)
            + static_cast<float>(s.voice * std::sin(6.2831853 * 150.0 * k / RATE + 2.0 * std::sin(k / 3000.0)) * std::max(0.0, std::sin(k / 21000.0)))
            + static_cast<float>(s.music * (0.5 * std::sin(6.2831853 * 440.0 * k / RATE) + std::exp(-beat * 30.0) * low * 2.0));
    }
    double t = 1.0;
    bool fast = false;
    int left = 0;
    for (int i = 0; t < s.seconds - 1.0; ++i) {
        if (--left < 0) {
            fast = u(rng) < s.spam;
            left = 10 + static_cast<int>(u(rng) * 16.0);
        }
        bool down = i % 2 == 0;
        if (fast) t += 0.028 + u(rng) * 0.035;                        // 8 .. 16 clicks a second
        else t += down ? 0.12 + u(rng) * 0.5 : 0.05 + u(rng) * 0.15;
        double raw = t + u(rng) * s.frame, held = u(rng) < 0.35 ? 0.0 : u(rng) * u(rng) * 0.11;
        double del = raw + held;
        if (!clicks.empty()) del = std::max(del, clicks.back().del + 0.0042);
        clicks.push_back({ down, raw, del });
        finger.push_back(t);
        // the sound of the key
        double loud = down ? 0.25 + u(rng) * 0.35 : (0.25 + u(rng) * 0.35) * s.soft * (0.6 + u(rng) * 0.9);
        double pitch = down ? 0.35 + u(rng) * 0.1 : 0.5 + u(rng) * 0.12, ring = down ? 420.0 : 230.0;
        double lateNow = s.latency + (t > s.seconds / 2.0 ? s.jump : 0.0) + s.wander * std::sin(t * 0.25);
        lates.push_back(lateNow);
        auto at = static_cast<size_t>((t + lateNow) * RATE);
        auto second = static_cast<size_t>((0.003 + u(rng) * 0.004) * RATE);   // (the bottom of the key, louder than the first touch)
        for (size_t k = 0; k < 4800 && at + k < mic.size(); ++k) {
            double v = 0.55 * std::exp(-static_cast<double>(k) / 90.0) * std::cos(static_cast<double>(k) * 0.9);
            if (down && k >= second) v += std::exp(-static_cast<double>(k - second) / ring) * std::cos(static_cast<double>(k - second) * pitch);
            if (!down) v += 0.6 * std::exp(-static_cast<double>(k) / ring) * std::cos(static_cast<double>(k) * pitch);
            mic[at + k] += static_cast<float>(loud * v);
        }
    }
    Tape m, g;
    m.start(1, RATE);
    g.start(2, RATE);
    for (size_t i = 0; i < mic.size(); i += 480) {
        size_t n = std::min<size_t>(480, mic.size() - i);
        m.add(mic.data() + i, n, static_cast<double>(i + n) / RATE);
    }
    Mixer mix(g, m);
    mix.prepare(clicks);
    Score r;
    r.clicks = static_cast<int>(clicks.size());
    r.found = mix.report.found;
    for (size_t i = 0; i < clicks.size(); ++i) {
        // where this sound comes out: where it lies on the microphone, and as far on as the piece that holds its first moment is moved
        double plain = finger[i] + lates[i] - mix.report.latencyMs / 1000.0, out = plain;
        for (auto const& p : mix.pieces()) {
            if (onlyEnd(p)) continue;
            double from = static_cast<double>(p.from) / RATE;
            if (plain + 0.0005 >= from && plain + 0.0005 < from + static_cast<double>(p.span) / RATE) out = plain + static_cast<double>(p.shift) / RATE;
        }
        bool ok = std::abs(out - clicks[i].del) <= 0.0042;
        if (clicks[i].down) {
            ++r.presses;
            r.pressRight += ok;
        }
        else if (!ok && std::abs(out - clicks[i].del) <= 0.0162) {   // (only one right beside a press may, and it must be further from it than before)
            double was = 9.0, now = 9.0;
            for (auto const& c : clicks) if (c.down) { was = std::min(was, std::abs(c.del - clicks[i].del)); now = std::min(now, std::abs(c.del - out)); }
            if (was < 0.022 && now > was) {
                ok = true;
                ++r.aside;
            }
        }
        if (ok) ++r.right;
        if (clicks[i].del - clicks[i].raw > 0.0042) {
            ++r.held;
            if (ok) ++r.heldRight;
        }
    }
    return r;
}

static double players(char const* name, Player const& s) {
    Score all;
    for (unsigned seed = 11; seed < 15; ++seed) {
        auto r = play(s, seed);
        all.clicks += r.clicks;
        all.right += r.right;
        all.found += r.found;
        all.held += r.held;
        all.heldRight += r.heldRight;
        all.presses += r.presses;
        all.pressRight += r.pressRight;
        all.aside += r.aside;
    }
    std::printf("      %s: %d clicks, %d found (%.0f %%) | right within one tick: %.1f %% | of the held ones: %.1f %% | presses %.1f %% | %d releases went aside\n", name, all.clicks, all.found,
        100.0 * all.found / all.clicks, all.percent(), 100.0 * all.heldRight / std::max(1, all.held),
        100.0 * all.pressRight / std::max(1, all.presses), all.aside);
    return all.percent();
}

// v1.0.9 WHAT IS LEFT BEHIND: a key is touched some ms before the game knows of it. Nothing of a moved click may stay where the finger was (it was
// heard as a second, cut off click), and what fills the gap must be plain room noise (a few ms of sound going round and round ring like a spring).
static void leftovers(bool quick) {
    constexpr int RATE = 48000;
    std::mt19937 rng(77);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<float> gauss(0.f, 1.f);
    std::vector<Click> clicks;
    std::vector<double> places;
    std::vector<float> mic(static_cast<size_t>(60 * RATE));
    for (auto& x : mic) x = gauss(rng) * 0.002f;
    double t = 1.0;
    for (int i = 0; t < 58.0; ++i) {
        bool down = i % 2 == 0;
        t += down ? 0.30 + u(rng) * 0.2 : quick ? 0.112 + u(rng) * 0.012 : 0.16 + u(rng) * 0.1;   // (quick: the release comes just after the press's own sound)
        double raw = t + u(rng) / 480.0, del = raw + 0.045 + u(rng) * 0.03;
        clicks.push_back({ down, raw, del });
        places.push_back(t);
        double loud = down ? 0.5 : 0.2;
        auto touch = static_cast<size_t>((t + 0.058 - 0.007) * RATE), hit = static_cast<size_t>((t + 0.058) * RATE);
        for (size_t k = 0; k < 4800; ++k) {
            mic[touch + k] += static_cast<float>(loud * 0.10 * std::exp(-static_cast<double>(k) / 70.0) * std::cos(static_cast<double>(k) * 1.1));
            mic[hit + k] += static_cast<float>(loud * std::exp(-static_cast<double>(k) / 330.0) * std::cos(static_cast<double>(k) * 0.4));
        }
    }
    Tape m, g;
    m.start(1, RATE);
    g.start(2, RATE);
    for (size_t i = 0; i < mic.size(); i += 480) m.add(mic.data() + i, 480, static_cast<double>(i + 480) / RATE);
    Mixer mix(g, m);
    mix.prepare(clicks);
    std::vector<int16_t> out(mic.size() * 2);
    for (size_t i = 0; i < mic.size(); i += 4800) mix.render(static_cast<long long>(i), 4800, out.data() + i * 2);
    auto at = [&](double s, long long k) { return out[static_cast<size_t>(std::llround(s * RATE) + k) * 2] / 32767.0; };
    double loudest = 0.0, ring = 0.0;
    int holes = 0;
    for (size_t i = 0; i < clicks.size(); ++i) {
        double was = places[i] + 0.058 - mix.report.latencyMs / 1000.0;
        // from before the first touch to just before the moved click begins
        long long n = std::llround((clicks[i].del - 0.016 - (was - 0.012)) * RATE);
        for (long long k = 0; k < n; ++k) loudest = std::max(loudest, std::abs(at(was - 0.012, k)));
        // does the filling repeat itself?
        long long from = std::llround(0.014 * RATE), len = n - from;
        if (len < RATE / 100) continue;
        ++holes;
        for (long long lag = 40; lag < len / 2; ++lag) {
            double a = 0.0, b = 0.0, c = 0.0;
            for (long long k = from; k + lag < n; ++k) {
                double x = at(was - 0.012, k), y = at(was - 0.012, k + lag);
                a += x * y;
                b += x * x;
                c += y * y;
            }
            ring = std::max(ring, a / std::sqrt(b * c + 1e-12));
        }
    }
    std::printf("      left behind: %.4f at most (the room %.4f, a click 0.5) | the filling repeats itself: %.2f (%d gaps)\n", loudest, 0.002 * 4.5, ring, holes);
    if (!quick) check(loudest < 0.014, "nothing of a moved click stays where the finger was (no second, cut off click)");
    check(ring < 0.45, "the gap is plain noise (no spring sound)");
}

// v1.0.11 A MICROPHONE WITH NOISE SUPPRESSION: it hands over exact silence and lets clicks through only now and then (measured in a real
// recording: none in the first 11 s, then most of them), (and, made up, a clock that runs 0.23 % off). Every click the game took must be HEARD where it was taken.
struct Gate { double from = 11.0, seconds = 20.0, clock = 0.9977, size = 0.06; bool never = false, spare = false, talk = false; };
static void gated(char const* name, Gate const& s, bool must = true) {
    constexpr int RATE = 48000;
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::vector<Click> clicks;
    std::vector<float> mic(static_cast<size_t>(s.seconds * RATE * s.clock));
    double t = 0.8, before = -1.0;
    for (int i = 0; t < s.seconds - 0.6; ++i) {
        bool down = i % 2 == 0;
        t += down ? 0.09 + u(rng) * 0.5 : 0.045 + u(rng) * 0.02;
        double raw = t + u(rng) / 480.0, del = std::max(before + 0.0042, raw + (u(rng) < 0.4 ? 0.0 : u(rng) * 0.06));
        before = del;
        clicks.push_back({ down, raw, del });
        if (s.never || t < s.from || u(rng) < 0.12) continue;
        auto at = static_cast<size_t>((t + 0.060) * RATE * s.clock);
        for (size_t k = 0; k < 2400 && at + k < mic.size(); ++k) mic[at + k] += static_cast<float>(s.size * (down ? 1.0 : 0.35) * std::exp(-static_cast<double>(k) / 200.0) * std::cos(static_cast<double>(k) * 0.7));
    }
    if (s.talk) for (size_t i = 0; i < mic.size(); ++i) mic[i] += static_cast<float>(0.1 * std::sin(static_cast<double>(i) * 0.02) * std::max(0.0, std::sin(static_cast<double>(i) / 21000.0)));
    Tape m, g;
    m.start(1, RATE);
    g.start(2, RATE);
    for (size_t i = 0; i + 480 <= mic.size(); i += 480) m.add(mic.data() + i, 480, static_cast<double>(i + 480) / (RATE * s.clock));
    Mixer mix(g, m);
#ifndef OLD_MIXER
    if (s.spare) {
        std::vector<float> made(2400);
        for (size_t k = 0; k < made.size(); ++k) made[k] = static_cast<float>(0.5 * std::exp(-static_cast<double>(k) / 200.0) * std::cos(static_cast<double>(k) * 0.7));
        mix.spare[0] = mix.spare[1] = { made };
    }
#endif
    mix.prepare(clicks);
    auto total = static_cast<long long>(s.seconds * RATE);
    std::vector<int16_t> out(static_cast<size_t>(total) * 2);
    for (long long i = 0; i < total; i += 4800) mix.render(i, static_cast<int>(std::min<long long>(4800, total - i)), out.data() + i * 2);
    auto sudden = [&](long long a, long long b) {
        double top = 0.0;
        for (long long k = std::max<long long>(1, a); k < std::min(b, total); ++k) top = std::max(top, std::abs(out[static_cast<size_t>(k) * 2] - out[static_cast<size_t>(k - 1) * 2]) / 32767.0);
        return top;
    };
    int heardHere = 0, presses = 0, silent = 0;
    double quietest = 9.0;
    for (auto const& c : clicks) {
        auto at = std::llround(c.del * RATE);
        double now = sudden(at - 200, at + 200);   // (one tick)
        bool beside = false;   // (v1.0.14 a release right beside a press, or a second one at nearly the same moment, has no sound of its own on purpose)
        for (auto const& o : clicks) beside = beside || (!c.down && o.down && std::abs(o.del - c.del) < 0.0225) || (o.down == c.down && o.del < c.del && c.del - o.del < 0.025);
        if (beside && now <= 0.02) { ++silent; continue; }
        if (now > 0.02) ++heardHere;
        if (c.down) { ++presses; quietest = std::min(quietest, now); }
    }
    // sounds where no click was taken
    int stray = 0;
    for (long long k = 4800, last = -9999; k + 48 < total; k += 48) {
        if (sudden(k, k + 48) < 0.03) continue;
        if (k - last < 1200) { last = k; continue; }
        last = k;
        double best = 9.0;
        for (auto const& c : clicks) best = std::min(best, std::abs(static_cast<double>(k) / RATE - c.del));
        if (best > 0.006) ++stray;
    }
    std::printf("      %s: %zu clicks, %d heard within one tick of where the game took them, %d sounds elsewhere, quietest press %.3f\n", name, clicks.size(), heardHere, stray, quietest);
    if (must) check(heardHere * 100 >= (static_cast<int>(clicks.size()) - silent) * 98 && quietest > 0.02 && stray <= 1, name);
}

// v1.0.12 YOUR PRESS TAKEN FOR YOUR RELEASE. You hold a click about as long as the microphone is late (both some 60 ms), and the headset swallows
// the releases: the sound of each press comes in just when its release was made. Read that way the microphone was "9 ms late", every click counted as
// missing, and the clean copies laid over the video had the real click in them: 2 or 3 sounds for each click (measured in a real video: 1.48).
struct Held { double late = 0.063, holdFrom = 0.050, holdTo = 0.066, press = 0.85, release = 0.06, noise = 0.0, apart = 0.0, soft = 0.3, quiet = 0.12; };   // (apart: how much later than a press a release sounds)
static void oneSoundEach(char const* name, Held const& s, std::vector<Click> clicks = {}) {
    constexpr int RATE = 48000;
    std::mt19937 rng(9);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<float> gauss(0.f, 1.f);
    if (clicks.empty()) {
        double t = 0.8, before = -1.0;
        for (int i = 0; t < 40.0; ++i) {
            bool down = i % 2 == 0;
            t += down ? 0.09 + u(rng) * 0.35 : s.holdFrom + u(rng) * (s.holdTo - s.holdFrom);
            double del = std::max(before + 0.0042, t + (u(rng) < 0.4 ? 0.0 : u(rng) * 0.08));
            before = del;
            clicks.push_back({ down, t, del });
        }
    }
    double seconds = clicks.back().raw + 1.5;
    std::vector<float> mic(static_cast<size_t>(seconds * RATE));
    if (s.noise > 0.0) for (auto& x : mic) x = gauss(rng) * static_cast<float>(s.noise);
    for (auto const& c : clicks) {
        if (u(rng) > (c.down ? s.press : s.release)) continue;
        auto at = static_cast<size_t>((c.raw - u(rng) * 0.002 + s.late + (c.down ? 0.0 : s.apart)) * RATE);
        double size = (s.quiet + u(rng) * (0.24 - s.quiet)) * (c.down ? 1.0 : s.soft);
        for (size_t k = 0; k < 2400 && at + k < mic.size(); ++k) mic[at + k] += static_cast<float>(size * std::exp(-static_cast<double>(k) / 200.0) * std::cos(static_cast<double>(k) * 0.7));
    }
    Tape m, g;
    m.start(1, RATE);
    g.start(2, RATE);
    for (size_t i = 0; i + 480 <= mic.size(); i += 480) m.add(mic.data() + i, 480, static_cast<double>(i + 480) / RATE);
    Mixer mix(g, m);
    std::vector<float> made(2400);
    for (size_t k = 0; k < made.size(); ++k) made[k] = static_cast<float>(0.3 * std::exp(-static_cast<double>(k) / 200.0) * std::cos(static_cast<double>(k) * 0.7));
    mix.spare[0] = mix.spare[1] = { made };
    mix.prepare(clicks);
    auto total = static_cast<long long>(seconds * RATE);
    std::vector<int16_t> out(static_cast<size_t>(total) * 2);
    for (long long i = 0; i < total; i += 4800) mix.render(i, static_cast<int>(std::min<long long>(4800, total - i)), out.data() + i * 2);
    Tape heard;
    heard.start(1, RATE);
    std::vector<float> mono(static_cast<size_t>(total));
    for (size_t i = 0; i < mono.size(); ++i) mono[i] = out[i * 2] / 32767.f;
    heard.add(mono.data(), mono.size(), seconds);
    auto at = onsets(heard);
    int stray = 0, there = 0, strayAfter[2] = { 0, 0 };
    for (double o : at) {
        double best = 9.0;
        for (auto const& c : clicks) best = std::min(best, std::abs(o / RATE - (c.del < 0.0 ? c.raw : c.del)));
        if (best <= 0.006) continue;
        ++stray;
        for (size_t i = clicks.size(); i-- > 0;) if (clicks[i].del >= 0.0 && clicks[i].del < o / RATE) { ++strayAfter[clicks[i].down]; break; }
    }
    int taken = 0;
    for (auto const& c : clicks) {
        if (c.del < 0.0) continue;
        ++taken;
        for (double o : at) if (std::abs(o / RATE - c.del) <= 0.0045) { ++there; break; }
    }
    std::printf("      %s: %d clicks, mic %.1f ms late (really %.0f) | heard where the game took them %d | extra sounds %d (%d after a press, %d after a release) | %.2f sounds a click\n",
        name, taken, mix.report.latencyMs, s.late * 1000.0, there, stray, strayAfter[1], strayAfter[0], static_cast<double>(at.size()) / std::max(1, taken));
    check(std::abs(mix.report.latencyMs - s.late * 1000.0) < 6.0, "the microphone's delay is right");
    check(stray * 100 <= taken * 2 && there * 100 >= taken * 93, name);
}

// v1.0.13 A HEADSET AS IT IS (measured in a real video): it hands some clicks over 10 to 17 ms late, a soft first touch comes well before some hits,
// it swallows two of five, and hisses for a while after each one it lets through. One whole sound for each click, no short one beside it ("spring
// click"), and no hiss that stops within a moment ("little cuts").
struct Headset { double swallow = 0.4, lateOnes = 0.18, touch = 0.18, hiss = 0.003, open = 0.12; bool voice = false; };
static void headset(char const* name, Headset const& s, std::vector<Click> clicks = {}) {
    constexpr int RATE = 48000;
    std::mt19937 rng(21);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<float> gauss(0.f, 1.f);
    if (clicks.empty()) {
        double t = 0.8, before = -1.0;
        for (int i = 0; t < 45.0; ++i) {
            bool down = i % 2 == 0;
            t += down ? 0.10 + u(rng) * 0.35 : 0.045 + u(rng) * 0.02;
            double del = std::max(before + 0.03, t + (u(rng) < 0.5 ? 0.0 : u(rng) * 0.09));
            before = del;
            clicks.push_back({ down, t, del });
        }
    }
    double seconds = clicks.back().raw + 1.5;
    std::vector<float> mic(static_cast<size_t>(seconds * RATE)), open(mic.size(), 0.f);
    for (auto const& c : clicks) {
        if (u(rng) < s.swallow) continue;
        double late = 0.058 + (u(rng) < s.lateOnes ? 0.010 + u(rng) * 0.007 : -u(rng) * 0.002);
        auto at = static_cast<size_t>((c.raw + late) * RATE);
        double size = (0.10 + u(rng) * 0.10) * (c.down ? 1.0 : 0.35);
        for (size_t k = 0; k < 3000 && at + k < mic.size(); ++k) mic[at + k] += static_cast<float>(size * std::exp(-static_cast<double>(k) / 220.0) * std::cos(static_cast<double>(k) * 0.7));
        if (u(rng) < s.touch) {
            size_t first = at - static_cast<size_t>((0.008 + u(rng) * 0.004) * RATE);
            for (size_t k = 0; k < 400; ++k) mic[first + k] += static_cast<float>(size * 0.22 * std::exp(-static_cast<double>(k) / 60.0) * std::cos(static_cast<double>(k) * 0.9));
        }
        for (size_t k = 0; k < static_cast<size_t>(s.open * RATE) && at + k < mic.size(); ++k) open[at + k] = std::max(open[at + k], static_cast<float>(1.0 - static_cast<double>(k) / (s.open * RATE)));
    }
    for (size_t i = 0; i < mic.size(); ++i) {
        mic[i] += gauss(rng) * static_cast<float>(s.hiss) * open[i];
        if (s.voice) mic[i] += static_cast<float>(0.1 * std::sin(static_cast<double>(i) * 0.02) * std::max(0.0, std::sin(static_cast<double>(i) / 21000.0)));
    }
    Tape m, g;
    m.start(1, RATE);
    g.start(2, RATE);
    for (size_t i = 0; i + 480 <= mic.size(); i += 480) m.add(mic.data() + i, 480, static_cast<double>(i + 480) / RATE);
    Mixer mix(g, m);
    mix.clickMs = 300.0;
    mix.prepare(clicks);
    auto total = static_cast<long long>(seconds * RATE);
    std::vector<int16_t> out(static_cast<size_t>(total) * 2);
    for (long long i = 0; i < total; i += 4800) mix.render(i, static_cast<int>(std::min<long long>(4800, total - i)), out.data() + i * 2);
    size_t blocks = static_cast<size_t>(total / 48);
    std::vector<double> env(blocks, 0.0), rms(blocks, 0.0);
    for (size_t b = 1; b < blocks; ++b) for (size_t k = b * 48; k < b * 48 + 48; ++k) {
        env[b] = std::max(env[b], std::abs(out[k * 2] - out[k * 2 - 2]) / 32767.0);
        rms[b] += out[k * 2] / 32767.0 * (out[k * 2] / 32767.0) / 48.0;
    }
    int springs = 0, there = 0, chopped = 0, taken = 0, silent = 0;
    std::vector<double> hits;
    for (size_t b = 10; b + 3 < blocks; ++b) {
        double before = 0.0, now = std::max({ env[b], env[b + 1], env[b + 2] });
        for (size_t q = b - 8; q < b; ++q) before = std::max(before, env[q]);
        if (env[b] > before * 1.7 && now > 0.012 && (hits.empty() || b / 1000.0 - hits.back() > 0.005)) hits.push_back(b / 1000.0);
    }
    for (double h : hits) {
        double best = 9.0;
        for (auto const& c : clicks) best = std::min(best, std::abs(h - c.del));
        if (best > 0.006) ++springs;
    }
    for (auto const& c : clicks) {
        bool beside = false;   // (a release right beside a press has no sound of its own, on purpose)
        if (!c.down) for (auto const& o : clicks) beside = beside || (o.down && std::abs(o.del - c.del) < 0.0225);
        for (auto const& o : clicks) beside = beside || (o.down == c.down && o.del < c.del && c.del - o.del < 0.025);   // (two at nearly the same moment share a sound)
        if (beside) { ++silent; continue; }
        ++taken;
        bool any = false;
        for (double h : hits) any = any || std::abs(h - c.del) <= 0.0045;
        there += any;
        if (!any) {
            double close = 9.0;
            for (auto const& o : clicks) if (&o != &c) close = std::min(close, std::abs(o.del - c.del));
            std::printf("         not heard: a %s at %.3f, %.1f ms from another click\n", c.down ? "press" : "release", c.del, close * 1000.0);
        }
    }
    if (!s.voice) for (size_t b = 4; b + 8 < blocks; ++b) {   // hiss that was there for 3 ms and is gone 3 ms later
        double a = std::sqrt((rms[b - 3] + rms[b - 2] + rms[b - 1]) / 3.0), z = std::sqrt((rms[b + 3] + rms[b + 4] + rms[b + 5]) / 3.0);
        double old2 = b > 11 ? std::sqrt((rms[b - 11] + rms[b - 10] + rms[b - 9]) / 3.0) : 0.0;   // (a click that rings out falls all the time, that is no cut)
        if (a > 0.0012 && z < a * 0.12 && old2 < a * 1.8) { ++chopped; b += 8; }
    }
    std::printf("      %s: %d clicks (and %d releases right beside a press), heard where the game took them %d | spring clicks %d | hiss cut off %d times\n", name, taken, silent, there, springs, chopped);
    check(there * 100 >= taken * 97 && springs * 100 <= taken && chopped * 100 <= taken * 2, name);
}

// v1.0.14 WHAT YOU HEAR, against what you did (every version of the mixer can be put through this one): real click times, a button that rings for a while,
// clicks the game never got, a headset that swallows some, and a voice. Counted: sounds that belong to no click ("springs"), presses that are missing,
// how much of a click's ring is left ("cut"), how much of the voice is left.
struct Whole { double swallow = 0.12, nobody = 0.25, hiss = 0.0008; bool voice = false; };
struct Heard { int presses = 0, there = 0, springs = 0, nobody = 0; double ring = 0.0, voice = 0.0, bumps = 0.0; };
static Heard whole(char const* name, Whole const& s, std::vector<Click> const& clicks) {
    constexpr int RATE = 48000;
    std::mt19937 rng(77);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<float> gauss(0.f, 1.f);
    double seconds = clicks.back().raw + 1.5;
    std::vector<float> mic(static_cast<size_t>(seconds * RATE)), talk(mic.size(), 0.f);
    auto put = [&](double second, double size) {
        auto at = static_cast<size_t>(second * RATE);
        double p1 = u(rng) * 0.6, p2 = u(rng) * 6.0;
        for (size_t k = 0; k < 4800 && at + k < mic.size(); ++k) {
            double t = static_cast<double>(k) / RATE;
            mic[at + k] += static_cast<float>(size * (std::exp(-t / 0.003) * std::cos(t * 33000.0 + p1) + 0.30 * std::exp(-t / 0.016) * std::cos(t * 9000.0 + p2)));
        }
    };
    Heard out;
    for (size_t i = 0; i < clicks.size(); ++i) {
        auto const& c = clicks[i];
        if (u(rng) >= s.swallow) put(c.raw + 0.058 + u(rng) * 0.002, (0.10 + u(rng) * 0.05) * (c.down ? 1.0 : 0.35));
        double room = i + 1 < clicks.size() ? clicks[i + 1].raw - c.raw : 1.0;
        if (!c.down && room > 0.17 && u(rng) < s.nobody) {   // (as measured: 111 to 122 ms after a release, the next press 66 ms later)
            ++out.nobody;
            put(c.raw + 0.058 + 0.111 + u(rng) * 0.011, 0.07 + u(rng) * 0.03);
        }
    }
    if (s.voice) for (size_t i = 0; i < talk.size(); ++i) {
        double t = static_cast<double>(i) / RATE, loud = std::max(0.0, std::sin(t * 2.4)), f = 6.28318 * 130.0 * t + 2.0 * std::sin(t * 9.0);
        talk[i] = static_cast<float>(0.09 * loud * (std::sin(f) + 0.6 * std::sin(2 * f + 1) + 0.4 * std::sin(3 * f) + 0.2 * std::sin(5 * f)));
    }
    for (size_t i = 0; i < mic.size(); ++i) mic[i] += talk[i] + gauss(rng) * static_cast<float>(s.hiss);
    Tape m, g;
    m.start(1, RATE);
    g.start(2, RATE);
    for (size_t i = 0; i + 480 <= mic.size(); i += 480) m.add(mic.data() + i, 480, static_cast<double>(i + 480) / RATE);
    Mixer mix(g, m);
    mix.clickMs = 300.0;
    mix.prepare(clicks);
    auto total = static_cast<long long>(seconds * RATE);
    std::vector<int16_t> pcm(static_cast<size_t>(total) * 2);
    for (long long i = 0; i < total; i += 4800) mix.render(i, static_cast<int>(std::min<long long>(4800, total - i)), pcm.data() + i * 2);
    auto at = [&](long long i) { return i < 0 || i >= total ? 0.0 : pcm[static_cast<size_t>(i) * 2] / 32767.0; };
    size_t blocks = static_cast<size_t>(total / 48);
    std::vector<double> env(blocks, 0.0);
    for (size_t b = 1; b < blocks; ++b) for (int k = 0; k < 48; ++k) { long long i = static_cast<long long>(b) * 48 + k; env[b] = std::max(env[b], std::abs(at(i) - 2 * at(i - 1) + at(i - 2))); }
    std::vector<double> hits;
    for (size_t b = 10; b + 3 < blocks; ++b) {
        double before = 0.0, now = std::max({ env[b], env[b + 1], env[b + 2] });
        for (size_t q = b - 3; q < b; ++q) before = std::max(before, env[q]);
        if (env[b] > before * 1.8 && now > 0.03 && (hits.empty() || b / 1000.0 - hits.back() > 0.003)) hits.push_back(b / 1000.0);
    }
    // the sounds there should be: every press, two within 25 ms are one; releases may be there or not
    std::vector<double> want, may;
    for (auto const& c : clicks) (c.down ? want : may).push_back(c.del);
    std::sort(want.begin(), want.end());
    std::vector<double> one;
    for (double w : want) if (one.empty() || w - one.back() >= 0.025) one.push_back(w);
    out.presses = static_cast<int>(one.size());
    std::vector<char> used(one.size(), 0), moved(may.size(), 0);
    for (double h : hits) {
        double best = 9.0;
        size_t which = 0;
        for (size_t k = 0; k < one.size(); ++k) if (std::abs(h - one[k]) < std::abs(best)) { best = h - one[k]; which = k; }
        if (std::abs(best) < 0.0035) { used[which] = 1; continue; }
        double rel = 9.0;
        for (double r : may) rel = std::min(rel, std::abs(h - r));
        if (rel < 0.0035 && std::abs(best) >= 0.020) continue;
        // v1.0.21 in fast spam a release goes a little out of the way of a press: one sound for each, and never right beside a press
        size_t mine = may.size();
        double off = 0.0162;
        for (size_t k = 0; k < may.size(); ++k) if (!moved[k] && std::abs(h - may[k]) < off) { off = std::abs(h - may[k]); mine = k; }
        if (mine < may.size() && std::abs(best) >= 0.018) { moved[mine] = 1; continue; }
        ++out.springs;
    }
    for (char c : used) out.there += c;
    // the ring of the presses that stand alone: 12 to 40 ms after the hit against its first 6 ms (the made sound: 1)
    auto energy = [&](double a, double b) { double e = 0.0; for (auto i = static_cast<long long>(a * RATE); i < static_cast<long long>(b * RATE); ++i) e += at(i) * at(i); return e; };
    std::vector<double> rings;
    for (double w : one) {
        bool alone = true;
        for (auto const& c : clicks) if (std::abs(c.del - w) > 1e-6 && std::abs(c.del - w) < 0.045) alone = false;
        for (auto const& c : clicks) if (std::abs(c.raw - w) < 0.06 && std::abs(c.del - w) > 1e-6) alone = false;
        if (alone) rings.push_back(energy(w + 0.012, w + 0.040) / std::max(1e-9, energy(w - 0.001, w + 0.006)));
    }
    std::sort(rings.begin(), rings.end());
    double ideal = 0.0, first = 0.0;
    for (int k = 0; k < 1920; ++k) { double t = k / 48000.0, x = std::exp(-t / 0.003) * std::cos(t * 33000.0 + 0.3) + 0.30 * std::exp(-t / 0.016) * std::cos(t * 9000.0 + 3.0); if (t < 0.006) first += x * x; if (t >= 0.012) ideal += x * x; }
    if (!rings.empty()) out.ring = 100.0 * rings[rings.size() / 2] / (ideal / first);
    if (s.voice) {   // the low part of the voice, 10 ms at a time: how much of it is there (58 ms earlier than on the microphone)
        double all = 0.0, left = 0.0;
        double lo = 0.0, lt = 0.0;
        std::vector<double> a(static_cast<size_t>(total)), b(static_cast<size_t>(total));
        for (long long i = 0; i < total; ++i) { size_t q = static_cast<size_t>(i) + static_cast<size_t>(0.0595 * RATE); lo += (at(i) - lo) * 0.05; lt += ((q < talk.size() ? talk[q] : 0.f) - lt) * 0.05; a[static_cast<size_t>(i)] = lo; b[static_cast<size_t>(i)] = lt; }
        for (long long i = 480; i + 480 < total; i += 480) {
            double x = 0.0, y = 0.0;
            for (int k = 0; k < 480; ++k) { x += a[static_cast<size_t>(i + k)] * a[static_cast<size_t>(i + k)]; y += b[static_cast<size_t>(i + k)] * b[static_cast<size_t>(i + k)]; }
            if (y / 480.0 < 1e-4) continue;
            ++all;
            left += std::sqrt(x / y) > 0.4 * mix.micVolume;
        }
        out.voice = all > 0.0 ? 100.0 * left / all : 100.0;
    }
    std::printf("      %s: %d of %d presses heard | springs %d (of %d clicks the game never got) | ring left %.0f %%", name, out.there, out.presses, out.springs, out.nobody, out.ring);
    if (s.voice) std::printf(" | voice left %.0f %%", out.voice);
    std::printf("\n");
    return out;
}
static std::vector<Click> wholeTimes(char const* file) {
    std::vector<Click> real;
    if (file) {
        std::ifstream in(file);
        double base = -1.0;
        for (std::string line; std::getline(in, line);) {
            auto a = line.find(','), b = line.find(',', a + 1);
            if (b == std::string::npos) continue;
            double raw = std::stod(line.substr(a + 1, b - a - 1)) / 1e6, del = std::stod(line.substr(b + 1)) / 1e6;
            if (base < 0.0) base = raw - 1.0;
            if (raw - base < 45.0) real.push_back({ line[0] == 'p', raw - base, del - base });
        }
        return real;
    }
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    double t = 0.9, before = -1.0;
    for (int i = 0; t < 40.0; ++i) {
        bool down = i % 2 == 0;
        t += down ? 0.09 + u(rng) * 0.3 : 0.055 + u(rng) * 0.015;
        double del = std::max(before + 0.004, t + (u(rng) < 0.5 ? 0.0005 : u(rng) * 0.11));
        before = del;
        real.push_back({ down, t, del });
    }
    return real;
}

static void wholeMust(char const* name, Whole const& s, std::vector<Click> const& clicks) {
    auto h = whole(name, s, clicks);
    check(h.there == h.presses && h.springs == 0 && (s.voice ? h.voice >= 95.0 : h.ring >= 95.0), name);
}

#ifndef OLD_ENDS
// v1.0.22 clicks no finger made, the choice of the next sound, and a noisy microphone in fast spam
static void spamExtras() {
    bool stuck = false, missed = false;
    for (size_t size = 1; size <= 60; ++size) {
        std::vector<char> seen(size, 0);
        for (size_t turn = 0; turn < size * size; ++turn) {
            size_t a = nextOf(turn, size);
            seen[a] = 1;
            if (size > 3 && turn + 2 < size * size && a == nextOf(turn + 1, size) && a == nextOf(turn + 2, size)) stuck = true;
        }
        for (char c : seen) missed = missed || !c;
    }
    check(!stuck && !missed, "the next sound: every one has its turn, none three times in a row");
    auto spam = [](double from, int edges, std::vector<Click>& to) { for (int i = 0; i < edges; ++i) to.push_back({ i % 2 == 0, from + i * 0.035, from + i * 0.035 + 0.004 }); };
    auto made = [](bool down, double at) { Click c { down, at, at }; c.made = true; return c; };
    std::vector<Click> c;
    spam(1.0, 12, c);
    c[5] = made(false, 1.179);
    check(fillers(c).size() == 1, "no finger: a release missing in your spam is filled in");
    c.push_back(made(false, 1.395));
    c.push_back(made(false, 1.400));
    check(fillers(c).size() == 1, "no finger: the button let go again after the last release (you died) stays silent");
    c.clear();
    for (int i = 0; i < 40; ++i) c.push_back(made(i % 2 == 0, 1.0 + i * 0.035));
    check(fillers(c).empty(), "no finger: what flies all by itself stays silent");
    c = { { true, 1.0, 1.0 }, made(false, 1.2), { true, 1.4, 1.4 }, { false, 1.5, 1.5 } };
    check(fillers(c).empty(), "no finger: outside fast spam nothing is added");
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<float> gauss(0.f, 1.f);
    std::vector<float> mic(48000 * 14);
    c.clear();
    double t = 1.0;
    for (int part = 0; part < 6; ++part, t += 0.4) for (int i = 0; i < 40; ++i) {
        t += 0.030 + u(rng) * 0.012;
        c.push_back({ i % 2 == 0, t, t + u(rng) * 0.003 });
        if (part == 2 && i == 21) { c.back() = made(false, t); continue; }
        auto at = static_cast<size_t>((t + 0.05) * 48000);
        double size = (0.10 + u(rng) * 0.04) * (i % 2 ? 0.5 : 1.0), p = u(rng) * 6.0;
        for (size_t k = 0; k < 6000 && at + k < mic.size(); ++k) { double s = static_cast<double>(k) / 48000; mic[at + k] += static_cast<float>(size * (std::exp(-s / 0.003) * std::cos(s * 33000.0) + 0.3 * std::exp(-s / 0.016) * std::cos(s * 9000.0 + p))); }
    }
    for (auto& x : mic) x += gauss(rng) * 0.003f;
    Tape m, g;
    m.start(1, 48000);
    g.start(2, 48000);
    for (size_t i = 0; i + 480 <= mic.size(); i += 480) m.add(mic.data() + i, 480, static_cast<double>(i + 480) / 48000);
    Mixer mix(g, m);
    mix.clickMs = 300.0;
    mix.prepare(c);
    int whole = 0, heardToo = 0;
    for (auto const& e : c) {
        double most = 0.0;
        for (auto const& p : mix.pieces()) {
            if (!p.laid || p.end || p.down != e.down || p.gain <= 0.f || std::abs(static_cast<double>(p.from + p.shift + p.pre) / 48000 - e.del) > 0.0162) continue;
            most = std::max(most, static_cast<double>(p.span) / 48.0);
            for (auto const& q : mix.pieces()) if (q.end && q.down == p.down && q.shift == p.shift && q.from > p.from && q.from < p.from + p.span) most = std::max(most, static_cast<double>(q.from + q.span - p.from) / 48.0);
        }
        heardToo += most > 0.0;
        whole += most >= 45.0;
    }
    std::printf("      a noisy microphone, 6 parts of fast spam: %zu clicks, %d heard, %d whole, %d filled in\n", c.size(), heardToo, whole, mix.report.filled);
    check(heardToo == static_cast<int>(c.size()) && whole * 100 >= heardToo * 95 && mix.report.filled == 1, "noisy microphone: every click in fast spam is heard, 95 of 100 whole");
}
#endif

int main(int argc, char** argv) {
#ifndef OLD_ENDS
    spamExtras();
#endif
    char const* logs[] = { nullptr, argc > 1 ? argv[1] : nullptr };
    for (int k = 0; k < (argc > 1 ? 2 : 1); ++k) {
        char const* file = logs[k];
        auto times = wholeTimes(file);
        wholeMust(file ? "whole clicks: the times of a real recording" : "whole clicks: made-up play", {}, times);
        wholeMust("whole clicks: half of them swallowed", { 0.5 }, times);
        wholeMust("whole clicks: you talk", { 0.12, 0.25, 0.0008, true }, times);
    }
    headset("headset: late clicks, soft touches, hiss", {});
    headset("headset: hardly any click gets through", { 0.75, 0.2, 0.2 });
    headset("headset: nearly all get through", { 0.05, 0.25, 0.25 });
    headset("headset: long loud hiss", { 0.4, 0.18, 0.18, 0.006, 0.25 });
    headset("headset: no hiss", { 0.4, 0.3, 0.0, 0.0 });
    headset("headset: while you talk", { 0.4, 0.18, 0.18, 0.003, 0.12, true });
    oneSoundEach("one sound each: you hold as long as the microphone is late", {});
    oneSoundEach("one sound each: and no release is on it at all", { 0.063, 0.052, 0.060, 0.85, 0.0 });
    oneSoundEach("one sound each: half of the presses are swallowed too", { 0.063, 0.050, 0.066, 0.5, 0.03 });
    oneSoundEach("one sound each: all releases are on it", { 0.063, 0.050, 0.066, 0.95, 0.95 });
    oneSoundEach("one sound each: a room with noise", { 0.063, 0.050, 0.066, 0.85, 0.3, 0.002 });
    oneSoundEach("one sound each: longer holds", { 0.063, 0.09, 0.20, 0.8, 0.1 });
    oneSoundEach("one sound each: a release sounds 9 ms later than a press", { 0.060, 0.045, 0.062, 0.9, 0.7, 0.0, 0.009 });
    oneSoundEach("one sound each: 17 ms later", { 0.052, 0.045, 0.062, 0.9, 0.7, 0.0, 0.017 });
    oneSoundEach("one sound each: 17 ms later, most releases swallowed", { 0.052, 0.045, 0.062, 0.9, 0.15, 0.0, 0.017 });
    oneSoundEach("one sound each: a release sounds 12 ms earlier", { 0.066, 0.045, 0.062, 0.9, 0.7, 0.0, -0.012 });
    // (these four are what the user's video had: 76 to 101 extra sounds in 176 clicks with the mixer of v1.0.11)
    oneSoundEach("one sound each: 9 ms later, soft and swallowed releases", { 0.060, 0.040, 0.066, 0.9, 0.1, 0.0, 0.009, 0.15, 0.04 });
    oneSoundEach("one sound each: 17 ms later, soft and swallowed releases", { 0.052, 0.040, 0.066, 0.9, 0.1, 0.0, 0.017, 0.15, 0.04 });
    oneSoundEach("one sound each: 17 ms later, soft releases", { 0.052, 0.040, 0.066, 0.9, 0.7, 0.0, 0.017, 0.15, 0.04 });
    oneSoundEach("one sound each: 17 ms later, clear releases", { 0.052, 0.040, 0.066, 0.9, 0.7, 0.0, 0.017, 0.5, 0.04 });
    oneSoundEach("one sound each: a fast microphone", { 0.012, 0.050, 0.066, 0.85, 0.06 });
    if (argc > 1) {   // the times of a real click log (press|release,made,taken in microseconds)
        std::ifstream in(argv[1]);
        std::vector<Click> real;
        double base = -1.0;
        for (std::string line; std::getline(in, line);) {
            auto a = line.find(','), b = line.find(',', a + 1);
            if (b == std::string::npos) continue;
            double raw = std::stod(line.substr(a + 1, b - a - 1)) / 1e6, del = std::stod(line.substr(b + 1)) / 1e6;
            if (base < 0.0) base = raw - 1.0;
            if (raw - base < 60.0) real.push_back({ line[0] == 'p', raw - base, del - base });
        }
        oneSoundEach("one sound each: the times of a real recording", {}, real);
        headset("headset: the times of a real recording", {}, real);
    }    gated("the microphone swallows every click of the first 11 s, clock 0.23 % off", {});
    gated("the same for 40 s", { 11.0, 40.0 });
    gated("the same while you talk", { 6.0, 20.0, 0.9977, 0.2, false, false, true });
    gated("the microphone never hears a click: the click pack fills in", { 0.0, 15.0, 1.0, 0.06, true, true });
    leftovers(false);
    leftovers(true);
    {
        Player p;
        check(players("a player, quiet room", p) >= 95.0, "a real player's clicks: 95 of 100 are right within one tick");
        p.noise = 0.012;
        check(players("a player, noisy room", p) >= 90.0, "noisy room: 90 of 100");
        p = {};
        p.voice = 0.2;
        check(players("a player who talks", p) >= 90.0, "talking: 90 of 100");
        p = {};
        p.music = 0.06;
        check(players("the speakers play into the microphone", p) >= 90.0, "speakers: 90 of 100");
        p = {};
        p.soft = 0.04;
        check(players("a very quiet mouse button on release", p) >= 90.0, "very soft releases: 90 of 100");
        p = {};
        p.spam = 1.0;
        check(players("only spam, 8 to 16 clicks a second", p) >= 90.0, "spam: 90 of 100");
        p = {};
        p.jump = 0.012;
        check(players("the microphone's delay jumps by 12 ms half way", p) >= 90.0, "a jump in the delay: 90 of 100");
        p = {};
        p.wander = 0.006;
        check(players("the microphone's delay swings by 6 ms", p) >= 90.0, "a delay that swings: 90 of 100");
        p = {};
        p.frame = 1.0 / 120.0;
        check(players("120 fps", p) >= 90.0, "120 fps: 90 of 100");
        p.frame = 1.0 / 60.0;
        p.noise = 0.012;
        players("60 fps and a noisy room", p);
    }
    {
        auto r = run({}, 1);
        say("quiet room, 240 fps", r);
        check(r.report.found == r.report.clicks, "every click is found");
        check(r.worst < 0.0012, "every click sits where the game took it (within 1.2 ms, under a third of a tick)");
        check(r.wrongPlace == 0, "no click is left where only the finger was");
    }
    {
        Setup s;
        s.frame = 1.0 / 60.0;
        auto r = run(s, 2);
        say("60 fps", r);
        check(r.report.found >= r.report.clicks * 95 / 100 && r.average < 0.002, "60 fps: the game's late look at a click does not matter");
    }
    {
        Setup s;
        s.noise = 0.02;
        s.hum = 0.25;
        s.latency = 0.061;
        auto r = run(s, 3);
        say("loud room and a voice", r);
        check(r.report.found >= r.report.clicks * 9 / 10, "voice and noise: nine clicks of ten are found or more");
    }
    {
        Setup s;
        s.micClock = 1.0002;
        s.seconds = 300.0;
        s.clicks = 700;
        auto r = run(s, 4);
        say("5 minutes, a sound card that runs 0.02 % fast", r);
        check(r.average < 0.0025, "a long recording does not drift (it would be 60 ms at the end)");
    }
    {
        Tape m, g;
        m.start(1, 48000);
        g.start(2, 48000);
        std::vector<float> talk(48000 * 5);
        for (size_t i = 0; i < talk.size(); ++i) talk[i] = 0.3f * static_cast<float>(std::sin(static_cast<double>(i) * 0.02));
        m.add(talk.data(), talk.size(), 5.0);
        Mixer mix(g, m);
        mix.prepare({ { true, 1.0, 1.02 }, { false, 1.5, 1.52 }, { true, 2.0, 2.02 }, { false, 2.5, 2.52 } });
        check(mix.report.found == 0 && mix.pieces().empty(), "clicks that are not on the microphone: the voice is left alone");
        std::vector<int16_t> out(9600);
        mix.render(48000, 4800, out.data());
        bool same = true;
        for (size_t i = 0; i < 4800; ++i) if (std::abs(out[i * 2] / 32767.f - talk[48000 + i]) > 0.001f) same = false;
        check(same, "and it comes out as it went in");
    }
    {
        Tape g;
        g.start(2, 44100);
        std::vector<float> a(44100 * 2, 0.5f);
        g.add(a.data(), 44100, 1.0);
        g.add(a.data(), 44100, 3.0);   // one second without sound in between
        check(g.size() == 44100 * 3 && g.at(60000, 0) == 0.f && g.at(100000, 1) > 0.4f, "a hole in the game's sound becomes silence, the rest stays in time");
    }
    if (bad) std::printf("\n%d FAILED\n", bad);
    else std::printf("\nall good\n");
    return bad;
}
