#include "click.hpp"
#include "death_log.hpp"
#include "geode_compat.hpp"
#include "macro.hpp"
#include "spam.hpp"
#include "straight.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

namespace synca::deaths {
    namespace {
        constexpr size_t KEEP = 30;                         // so many deaths are kept as files
        constexpr size_t BIGGEST_LEVEL = 12u << 20;         // a level text longer than this is not copied
        constexpr float SPOT = 40.f;                        // clicks this close together are the same spot
        constexpr int LATE_FROM = 3, LATE_OF = 8;           // a hint needs this many late clicks among the newest ones there

        char const* const SHORT[] = { "you were late", "you were early", "held too long", "let go too early", "an assist clicked", "not seen coming", "no way through",
            "could not be repeated" };
        static_assert(std::size(SHORT) == static_cast<size_t>(Why::COUNT));

        struct Raw {
            int step;
            float part;
            bool down, p1;
        };
        std::vector<Raw> g_raw;           // your fingers since the attempt began
        int g_step = 0;
        float g_startX = 0.f;
        bool g_whole = true;              // the attempt began at its start (no checkpoint)

        struct Spot {
            float x;
            bool press;
            float late;                   // ticks; below 0 = early or something else
        };
        std::vector<Spot> g_spots;        // where your clicks were late in this level, the newest last
        std::array<int, static_cast<size_t>(Why::COUNT)> g_count {};
        std::string g_key;

        struct Hint {
            float x;
            bool press;
            float late;
            bool told;
        };
        std::vector<Hint> g_hints;

        struct Open {                     // a death that waits for its answer
            bool any = false;
            float percent = 0.f, x = 0.f;
            int mode = 0;
            std::string hitBy, file;
            std::deque<InputEvent> clicks;
        } g_open;

        std::filesystem::path folder() { return synca::compat::saveDir() / "deaths"; }
        std::filesystem::path listFile() { return synca::compat::saveDir() / "death-reasons.txt"; }

        // the disk work is not done by the game's thread
        void later(std::function<void()> job) {
            std::thread([job = std::move(job)] {
                static std::mutex one;
                std::lock_guard g(one);
                job();
            }).detach();
        }

        std::string fileName(std::string text) {
            for (char& c : text) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
            return text.substr(0, 60);
        }

        void readLevel() {
            if (g_key == memoryKey) return;
            g_key = memoryKey;
            g_spots.clear();
            g_count = {};
            if (g_key.empty()) return;
            std::ifstream in(listFile());
            for (std::string line; std::getline(in, line);) {   // key \t percent \t mode \t why \t press \t x \t ticks
                std::istringstream s(line);
                std::string key;
                std::getline(s, key, '\t');
                if (key != g_key) continue;
                float percent = 0.f, x = 0.f, ticks = 0.f;
                int mode = 0, why = 0, press = 0;
                if (!(s >> percent >> mode >> why >> press >> x >> ticks) || why < 0 || why >= static_cast<int>(Why::COUNT)) continue;
                ++g_count[static_cast<size_t>(why)];
                if (x > 0.f) g_spots.push_back({ x, press != 0, static_cast<Why>(why) == Why::YouLate ? ticks : -1.f });
            }
        }

        // the spots you are often late at
        void makeHints() {
            g_hints.clear();
            for (size_t i = g_spots.size(); i-- > 0;) {
                auto const& s = g_spots[i];
                if (std::any_of(g_hints.begin(), g_hints.end(), [&](Hint const& h) { return h.press == s.press && std::abs(h.x - s.x) < SPOT; })) continue;
                std::vector<float> late;
                int seen = 0;
                for (size_t j = i + 1; j-- > 0 && seen < LATE_OF;) {
                    if (g_spots[j].press != s.press || std::abs(g_spots[j].x - s.x) > SPOT) continue;
                    ++seen;
                    if (g_spots[j].late > 0.f) late.push_back(g_spots[j].late);
                }
                if (static_cast<int>(late.size()) < LATE_FROM || late.size() * 2 < static_cast<size_t>(seen)) continue;
                std::nth_element(late.begin(), late.begin() + static_cast<std::ptrdiff_t>(late.size() / 2), late.end());
                g_hints.push_back({ s.x, s.press, late[late.size() / 2], false });
            }
        }

        // your clicks, your settings and the level of this death
        void keep(PlayLayer* layer) {
            g_open.file.clear();
            auto* level = layer->m_level;
            if (!level || layer->m_isPracticeMode || !g_whole || g_raw.empty()) return;
            std::string text = level->m_levelString;
            if (text.empty() || text.size() > BIGGEST_LEVEL) return;
            std::string name = fileName(memoryKey), levelName = fmt::format("{}-{:x}.level", name, std::hash<std::string>{}(text));
            g_open.file = fmt::format("{}-{}.death", name, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
            std::string out = fmt::format("synca-death 1\nversion {}\nlevel {}\npercent {:.2f}\nx {:.2f}\nstep {}\nstart {:.2f}\nmode {}\ntps {:.1f}\nstage {}\nsetup {}\nclicks {}\n",
                Mod::get()->getVersion().toVString(), levelName, g_open.percent, g_open.x, g_step, g_startX, g_open.mode, static_cast<double>(st(240)), buf.stage, studioPresetSnapshot(), g_raw.size());
            for (auto const& r : g_raw) out += fmt::format("{} {:.3f} {} {}\n", r.step, r.part, r.down ? 1 : 0, r.p1 ? 1 : 2);
            later([text = std::move(text), out = std::move(out), levelName, file = g_open.file, dir = folder()] {
                std::error_code ec;
                std::filesystem::create_directories(dir, ec);
                if (!std::filesystem::exists(dir / levelName, ec)) std::ofstream(dir / levelName, std::ios::binary) << text;
                std::ofstream(dir / file, std::ios::binary) << out;
                // the oldest ones make room, and levels no kept death belongs to
                std::vector<std::filesystem::path> all, levels;
                for (auto const& e : std::filesystem::directory_iterator(dir, ec)) {
                    if (e.path().extension() == ".death") all.push_back(e.path());
                    else if (e.path().extension() == ".level") levels.push_back(e.path());
                }
                if (all.size() <= KEEP) return;
                std::sort(all.begin(), all.end(), [&](auto const& a, auto const& b) {
                    std::error_code e1, e2;
                    return std::filesystem::last_write_time(a, e1) < std::filesystem::last_write_time(b, e2);
                });
                while (all.size() > KEEP) {
                    std::filesystem::remove(all.front(), ec);
                    all.erase(all.begin());
                }
                std::set<std::string> used;
                for (auto const& p : all) {
                    std::ifstream in(p);
                    for (std::string line; std::getline(in, line) && line.rfind("clicks", 0) != 0;) if (line.rfind("level ", 0) == 0) used.insert(line.substr(6));
                }
                for (auto const& p : levels) if (!used.contains(p.filename().string())) std::filesystem::remove(p, ec);
            });
        }

        double at240(int ticks) { return ticks / std::max(0.25, static_cast<double>(stepScale())); }

        // the click the check speaks of, as the buffer knows it
        InputEvent const* clickAt(int tick, bool down) {
            InputEvent const* best = nullptr;
            for (auto const& e : g_open.clicks) {
                if (e.down != down || (e.status != 'x' && e.status != 'p') || std::abs(e.doneTick - tick) > 1) continue;
                if (!best || std::abs(e.doneTick - tick) < std::abs(best->doneTick - tick)) best = &e;
            }
            return best;
        }

        std::string overview() {
            int all = 0;
            for (int n : g_count) all += n;
            std::vector<size_t> order(g_count.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::sort(order.begin(), order.end(), [](size_t a, size_t b) { return g_count[a] > g_count[b]; });
            std::string text = fmt::format("DEATHS here: {}", all);
            for (size_t i : order) if (g_count[i] > 0) text += fmt::format(" | {} {}", SHORT[i], g_count[i]);
            return text;
        }

        void close(Why why, std::string const& text, bool press, float x, double ticks) {
            if (!g_open.any) return;
            g_open.any = false;
            say("DEATH {:.0f}% {}: {}", g_open.percent, scanModeName(g_open.mode), text);
            ++g_count[static_cast<size_t>(why)];
            int all = 0;
            for (int n : g_count) all += n;
            if (all % 5 == 0) say("{}", overview());
            if (x > 0.f) {
                g_spots.push_back({ x, press, why == Why::YouLate ? static_cast<float>(ticks) : -1.f });
                if (g_spots.size() > 4000) g_spots.erase(g_spots.begin(), g_spots.begin() + 1000);
            }
            std::string list = fmt::format("{}\t{:.2f} {} {} {} {:.1f} {:.2f}\n", g_key, g_open.percent, g_open.mode, static_cast<int>(why), press ? 1 : 0, x, ticks);
            std::string line = fmt::format("{} {:.0f}% | {} | why: {}{}\n", g_key.empty() ? std::string("?") : g_key, g_open.percent, scanModeName(g_open.mode), text,
                g_open.file.empty() ? std::string() : " | kept as " + g_open.file);
            later([list, line, file = g_open.file, dir = synca::compat::saveDir(), text] {
                std::ofstream(dir / "death-reasons.txt", std::ios::app | std::ios::binary) << list;
                std::ofstream(dir / "death-log.txt", std::ios::app) << line;
                std::error_code ec;
                if (!file.empty() && std::filesystem::exists(dir / "deaths" / file, ec)) std::ofstream(dir / "deaths" / file, std::ios::app | std::ios::binary) << "why " << text << "\n";
            });
        }

        std::string ticksText(double t) { return t < 0.95 ? fmt::format("{:.1f}t", std::max(0.1, t)) : fmt::format("{:.0f}t", t); }
    }

    bool on() { return Mod::get()->getSavedValue<bool>("why-died", true); }
    bool hintsOn() { return Mod::get()->getSavedValue<bool>("late-hints", true); }

    void beforeStep(PlayLayer* layer) {
        if (buf.simulating || !layer || !layer->m_player1) return;
        float x = layer->m_player1->getPositionX();
        if (g_step == 0) g_startX = x;
        ++g_step;
        if (g_hints.empty() || layer->m_player1->m_isDead || std::abs(buf.tickDx) < 0.05f) return;
        for (auto& h : g_hints) {
            if (h.told) continue;
            float left = (h.x - x) / buf.tickDx;   // ticks until you are there
            if (left > static_cast<float>(st(200)) || left < static_cast<float>(st(24))) continue;
            h.told = true;
            say("HINT: you are usually {} late here, {} a bit sooner", ticksText(h.late), h.press ? "click" : "let go");
            if (!buf.hintLabel) continue;
            buf.hintLabel->setString(fmt::format("{} {} sooner", h.press ? "click" : "let go", ticksText(h.late)).c_str());
            buf.hintLabel->stopAllActions();
            buf.hintLabel->setOpacity(200);
            buf.hintLabel->setScale(0.45f);
            buf.hintLabel->runAction(CCSequence::create(CCDelayTime::create(0.7f), CCFadeOut::create(0.4f), nullptr));
        }
    }

    void onRaw(PlayLayer* layer, bool down, bool isPlayer1) {
        if (!layer || !layer->m_player1 || layer->m_player1->m_isDead || g_raw.size() >= 20000) return;
        bool inside = macro::insideStep();
        float part = 0.f;
        if (inside && buf.inRealUpdate && std::abs(buf.tickDx) > 0.01f) part = std::clamp((layer->m_player1->getPositionX() - buf.tickStartX) / buf.tickDx, 0.f, 0.999f);
        g_raw.push_back({ inside ? std::max(0, g_step - 1) : g_step, part, down, isPlayer1 });
    }

    void onDeath(PlayLayer* layer, GameObject* object) {
        g_open = {};
        if (!on() || !layer || !layer->m_player1) return;
        readLevel();
        g_open.any = true;
        g_open.percent = layer->getCurrentPercent();
        g_open.x = layer->m_player1->getPositionX();
        g_open.mode = studioModeOf(layer->m_player1);
        g_open.hitBy = object ? fmt::format("object {}", object->m_objectID) : std::string("a wall, the floor or the ceiling");
        g_open.clicks = inputLedger;
        keep(layer);
    }

    void answer(Answer const& a) {
        if (!g_open.any) return;
        using Kind = Answer::Kind;
        char const* what = a.press ? "press" : "release";
        if (a.kind == Kind::Lives) return close(Why::Unseen, fmt::format("hit {} that the check run does not hit with the same clicks: something moving or triggered", g_open.hitBy), true, 0.f, 0.0);
        if (a.kind == Kind::Elsewhere) return close(Why::Unsure, fmt::format("hit {}, the check run ends somewhere else, so no reason is given", g_open.hitBy), true, 0.f, 0.0);
        if (a.kind == Kind::NotChecked) return close(Why::Unsure, fmt::format("hit {}, not checked (a dual, two players, a macro or a quick restart)", g_open.hitBy), true, 0.f, 0.0);
        if (a.kind == Kind::NoMove) {
            return close(Why::NoWay, fmt::format("hit {}, your last click moved by up to {}t does not save it: it went wrong before that", g_open.hitBy, a.most), true, 0.f, 0.0);
        }
        auto n = ticksText(a.ticks);
        if (a.afterDeath) return close(Why::YouLate, fmt::format("you clicked {} too late (after the hit)", n), a.press, a.x, a.ticks);
        auto const* e = clickAt(a.tick, a.press);
        if (!e) return close(Why::Assist, fmt::format("an assist made the last {}, {} too {}", what, n, a.dir < 0 ? "late" : "early"), a.press, 0.f, 0.0);
        double waited = at240(std::max(0, e->doneTick - e->capturedTick));
        auto who = e->why.empty() ? std::string() : fmt::format(" ({}: {})", whoName(static_cast<Who>(e->who)), e->why);
        if (a.dir < 0) {   // it had to come earlier
            double yours = a.ticks - waited;
            if (waited >= 1.0 && yours <= 0.5) return close(Why::ModLate, fmt::format("the mod held your {} {} too long, it waited {:.0f}t{}", what, n, waited, who), a.press, 0.f, 0.0);
            return close(Why::YouLate, fmt::format("your {} came {} too late{}", what, ticksText(std::max(0.1, yours)), waited >= 1.0 ? fmt::format(", and the mod waited {:.0f}t on top", waited) : std::string()),
                a.press, a.x, std::max(0.1, yours));
        }
        auto by = static_cast<Who>(e->who);
        if (by == Who::Off || by == Who::Direct || !buf.enabled) return close(Why::YouEarly, fmt::format("your {} came {} too early{}", what, n, who), a.press, a.x, a.ticks);
        int most = studio.modeTicks[std::clamp(g_open.mode, 0, SM_COUNT - 1)];
        if (waited + a.ticks > most + 0.5) {
            return close(Why::YouEarly, fmt::format("your {} came {:.0f}t too early, more than the {}t this gamemode may wait", what, waited + a.ticks, most), a.press, a.x, waited + a.ticks);
        }
        close(Why::ModEarly, fmt::format("the mod let your {} go {} too early, it waited {:.0f}t{}", what, n, waited, who), a.press, 0.f, 0.0);
    }

    void onReset(PlayLayer* layer) {
        if (g_open.any) answer({});   // (restarted before the check was done)
        g_raw.clear();
        g_step = 0;
        g_whole = layer && !layer->m_isPracticeMode;
        readLevel();
        if (on() && hintsOn()) makeHints();
        else g_hints.clear();
    }

    void onQuit() {
        if (g_open.any) answer({});
        g_raw.clear();
        g_hints.clear();
        g_spots.clear();
        g_count = {};
        g_key.clear();
        g_step = 0;
    }
}
