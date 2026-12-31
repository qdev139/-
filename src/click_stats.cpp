#include "engine.hpp"
#include "click_stats.hpp"
#include "geode_compat.hpp"

#include <chrono>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

using namespace geode::prelude;

namespace synca::clickstats {
    namespace {
        using Clock = std::chrono::steady_clock;
        constexpr size_t MOST_LEVELS = 300;

        struct Press {
            Clock::time_point at;
            int tick = 0, place = -1, mode = 0;
        };

        std::vector<Rec> g_levels;
        Rec g_all;
        int g_open = -1;                 // the open level's place in g_levels
        bool g_loaded = false, g_dirty = false;
        std::deque<Press> g_waiting[2];
        int g_lastTick = -1000000;       // the last click the game got: when, and what became of it
        int g_lastKind = 0;              // 0 on time, 1 moved, 2 too late
        Clock::time_point g_since {}, g_saved {};

        std::filesystem::path file() { return synca::compat::saveDir() / "clickstats.txt"; }

        void load() {
            if (g_loaded) return;
            g_loaded = true;
            g_saved = Clock::now();
            std::ifstream in(file());
            std::string line;
            while (std::getline(in, line)) {
                Rec rec;
                if (!read(line, rec)) continue;
                if (rec.key == "all") g_all = std::move(rec);
                else g_levels.push_back(std::move(rec));
            }
            g_all.key = "all";
        }

        // written beside the old file first, so a crash in the middle never costs the numbers; the disk work is not done by the game's thread
        void save(bool wait) {
            if (!g_loaded || !g_dirty) return;
            g_dirty = false;
            g_saved = Clock::now();
            std::string text = write(g_all) + "\n";
            for (auto const& rec : g_levels) text += write(rec) + "\n";
            auto job = [text = std::move(text), path = file()] {
                static std::mutex one;
                std::lock_guard g(one);
                std::error_code ec;
                auto fresh = path;
                fresh += ".new";
                {
                    std::ofstream out(fresh, std::ios::trunc | std::ios::binary);
                    out << text;
                    if (!out.good()) return;
                }
                std::filesystem::rename(fresh, path, ec);
            };
            if (wait) job();
            else std::thread(std::move(job)).detach();
        }

        int modeOf(PlayerObject* p) {
            if (!p) return SM_CUBE;
            if (p->m_isShip) return SM_SHIP;
            if (p->m_isBall) return SM_BALL;
            if (p->m_isBird) return SM_UFO;
            if (p->m_isDart) return SM_WAVE;
            if (p->m_isRobot) return SM_ROBOT;
            if (p->m_isSpider) return SM_SPIDER;
            if (p->m_isSwing) return SM_SWING;
            return SM_CUBE;
        }

        int placeOf(PlayLayer* layer) {
            if (!layer || layer->m_isPlatformer || layer->m_levelLength <= 0.f) return -1;
            return std::clamp(static_cast<int>(layer->getCurrentPercent() / 100.f * PLACES), 0, PLACES - 1);
        }

        template <class Do>
        void both(Do&& what) {
            if (g_open < 0 || g_open >= static_cast<int>(g_levels.size())) return;
            what(g_levels[static_cast<size_t>(g_open)]);
            what(g_all);
            g_dirty = true;
        }

        void addTime() {
            auto now = Clock::now();
            auto s = std::chrono::duration_cast<std::chrono::seconds>(now - g_since).count();
            if (s < 1) return;
            g_since = now;
            both([&](Rec& r) { r.seconds += static_cast<uint32_t>(std::min<long long>(s, 3600)); });
        }
    }

    std::string write(Rec const& r) {
        std::string name = r.name, key = r.key;
        for (auto* text : { &name, &key }) for (char& c : *text) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        std::string out = key + "\t" + name + "\t2";
        auto add = [&](auto v) {
            out += ' ';
            out += std::to_string(v);
        };
        for (auto v : { r.clicks, r.moved, r.late, r.deaths, r.attempts, r.seconds, r.best }) add(v);
        add(r.early);
        add(r.last);
        auto list = [&](auto const& values) {
            add(values.size());
            for (auto v : values) add(v);
        };
        list(r.hist);
        list(r.where);
        list(r.whereMoved);
        list(r.whereDeaths);
        list(r.modeClicks);
        list(r.modeMoved);
        list(r.modeLate);
        list(r.cause);
        list(r.recent);
        return out;
    }

    bool read(std::string const& line, Rec& r) {
        size_t a = line.find('\t');
        size_t b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos || a == 0) return false;
        r = {};
        r.key = line.substr(0, a);
        r.name = line.substr(a + 1, b - a - 1);
        std::istringstream in(line.substr(b + 1));
        int version = 0;
        in >> version;
        if (version != 2) return false;
        for (auto* v : { &r.clicks, &r.moved, &r.late, &r.deaths, &r.attempts, &r.seconds, &r.best }) in >> *v;
        in >> r.early >> r.last;
        auto list = [&](auto& values) {
            size_t n = 0;
            in >> n;
            for (size_t i = 0; i < n && in; ++i) {
                uint32_t v = 0;
                in >> v;
                if (i < values.size()) values[i] = v;
            }
        };
        list(r.hist);
        list(r.where);
        list(r.whereMoved);
        list(r.whereDeaths);
        list(r.modeClicks);
        list(r.modeMoved);
        list(r.modeLate);
        list(r.cause);
        size_t n = 0;
        in >> n;
        if (!in) return false;
        for (size_t i = 0; i < n && i < RECENT; ++i) {
            int v = 0;
            if (!(in >> v)) return false;
            r.recent.push_back(v);
        }
        return true;
    }

    void open(PlayLayer* layer) {
        load();
        g_open = -1;
        g_waiting[0].clear();
        g_waiting[1].clear();
        g_lastTick = -1000000;
        g_since = Clock::now();
        auto* level = layer ? layer->m_level : nullptr;
        if (!level) return;
        std::string name = level->m_levelName;
        int id = level->m_levelID.value();
        std::string key = id > 0 ? std::to_string(id) : "my:" + name;
        auto it = std::find_if(g_levels.begin(), g_levels.end(), [&](Rec const& r) { return r.key == key; });
        if (it == g_levels.end()) {
            if (g_levels.size() >= MOST_LEVELS) {   // the one not played for the longest time makes room (it stays counted in "all levels")
                g_levels.erase(std::min_element(g_levels.begin(), g_levels.end(), [](Rec const& x, Rec const& y) { return x.last < y.last; }));
            }
            g_levels.push_back({});
            it = g_levels.end() - 1;
            it->key = key;
        }
        it->name = name;
        it->last = static_cast<int64_t>(std::time(nullptr));
        g_open = static_cast<int>(it - g_levels.begin());
    }

    void attempt() {
        both([](Rec& r) { ++r.attempts; });
        g_waiting[0].clear();
        g_waiting[1].clear();
        g_lastTick = -1000000;
        addTime();
        if (g_dirty && Clock::now() - g_saved > std::chrono::seconds(60)) save(false);
    }

    void onRaw(PlayLayer* layer, bool down, bool p2) {
        if (!down || g_open < 0) return;
        auto& q = g_waiting[p2 ? 1 : 0];
        q.push_back({ Clock::now(), tickCount, placeOf(layer), modeOf(p2 && layer->m_player2 ? layer->m_player2 : layer->m_player1) });
        if (q.size() > 32) q.pop_front();
    }

    void onDelivered(PlayLayer*, bool down, bool p2) {
        if (!down || g_open < 0) return;
        auto& q = g_waiting[p2 ? 1 : 0];
        auto now = Clock::now();
        while (!q.empty() && now - q.front().at > std::chrono::milliseconds(1000)) q.pop_front();   // (it was never taken)
        if (q.empty()) return;   // not a click of yours
        auto press = q.front();
        q.pop_front();
        // in ticks of 240 a second, whatever the game runs at
        int ticks = std::max(0, static_cast<int>(std::lround(static_cast<float>(tickCount - press.tick) / std::max(0.25f, stepScale()))));
        bool late = ticks == 0 && buf.lastNoSaveTick == press.tick;
        g_lastTick = tickCount;
        g_lastKind = late ? 2 : ticks > 0 ? 1 : 0;
        both([&](Rec& r) {
            ++r.clicks;
            r.modeClicks[static_cast<size_t>(press.mode)]++;
            if (press.place >= 0) r.where[static_cast<size_t>(press.place)]++;
            if (late) {
                ++r.late;
                r.modeLate[static_cast<size_t>(press.mode)]++;
            }
            else {
                r.hist[static_cast<size_t>(std::min(ticks, EARLY - 1))]++;
            }
            if (ticks > 0) {
                ++r.moved;
                r.early += static_cast<uint64_t>(ticks);
                r.modeMoved[static_cast<size_t>(press.mode)]++;
                if (press.place >= 0) r.whereMoved[static_cast<size_t>(press.place)]++;
            }
            r.recent.push_back(late ? LATE : std::min(ticks, 126));
            if (r.recent.size() > static_cast<size_t>(RECENT)) r.recent.erase(r.recent.begin());
        });
    }

    void onDeath(PlayLayer* layer) {
        int since = tickCount - g_lastTick, place = placeOf(layer);
        int why = since > st(120) ? 0 : g_lastKind == 2 ? 1 : g_lastKind == 1 ? 2 : 3;
        uint32_t percent = place >= 0 ? static_cast<uint32_t>(std::clamp(layer->getCurrentPercent(), 0.f, 100.f)) : 0;
        bool normal = layer && !layer->m_isPracticeMode && !layer->m_isTestMode;
        both([&](Rec& r) {
            ++r.deaths;
            ++r.cause[static_cast<size_t>(why)];
            if (place >= 0) r.whereDeaths[static_cast<size_t>(place)]++;
            if (normal) r.best = std::max(r.best, percent);
        });
        g_waiting[0].clear();
        g_waiting[1].clear();
        g_lastTick = -1000000;
    }

    void close() {
        addTime();
        g_open = -1;
        // (a level that was opened and left without one click is not kept)
        std::erase_if(g_levels, [](Rec const& r) { return r.clicks == 0 && r.deaths == 0; });
        save(false);
    }

    void flush() {
        addTime();
        save(true);
    }

    Rec const& all() {
        load();
        return g_all;
    }

    std::vector<Rec const*> levels() {
        load();
        std::vector<Rec const*> out;
        for (auto const& r : g_levels) if (r.clicks > 0 || r.deaths > 0) out.push_back(&r);
        std::stable_sort(out.begin(), out.end(), [](Rec const* a, Rec const* b) { return a->last > b->last; });
        return out;
    }

    Rec const* find(std::string const& key) {
        load();
        for (auto const& r : g_levels) if (r.key == key) return &r;
        return nullptr;
    }

    std::string currentKey() {
        return g_open >= 0 && g_open < static_cast<int>(g_levels.size()) ? g_levels[static_cast<size_t>(g_open)].key : std::string();
    }

    void forget(std::string const& key) {
        load();
        std::string openKey = currentKey();
        auto wipe = [](Rec& r) {
            Rec fresh;
            fresh.key = r.key;
            fresh.name = r.name;
            fresh.last = r.last;
            r = fresh;
        };
        if (key.empty()) {
            wipe(g_all);
            std::erase_if(g_levels, [&](Rec const& r) { return r.key != openKey; });
            for (auto& r : g_levels) wipe(r);
        }
        else if (key == openKey) wipe(g_levels[static_cast<size_t>(g_open)]);
        else std::erase_if(g_levels, [&](Rec const& r) { return r.key == key; });
        g_open = -1;
        for (size_t i = 0; i < g_levels.size(); ++i) if (!openKey.empty() && g_levels[i].key == openKey) g_open = static_cast<int>(i);
        g_dirty = true;
        save(false);
    }
}
