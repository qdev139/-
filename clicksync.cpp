#include "macro.hpp"
#include "clicksync.hpp"

#include <Geode/fmod/fmod.hpp>
#include <chrono>
#include <cmath>
#include <deque>
#include <fstream>
#include <mutex>
#include <random>

#ifdef GEODE_IS_WINDOWS
#include <windows.h>
#endif

// CLICK SYNC (v1.54.0): the alpha's CLICK SYNC tab.
//
// LOG MY CLICKS: every click of yours is written to clicklogs/clicks-<date>.csv: press or release, when you made it and when the game took it
// (the PC's clock, microseconds). The video tool (synca-clicksync.exe, tools/clicksync_core.hpp) reads these.
// THE MIC: Synca listens to your default microphone (FMOD's recording, in a 4 s ring) while any feature below needs it.
// CLICK SOUNDS IN THE GAME: when the game takes a click, its sound plays in the game's own audio (OBS track 1): a sound of your click pack
// (ZCB folders clicks / releases), or, with no pack, the sound your mic heard when you clicked, cut out of the mic (it plays as soon as the mic
// has it, which is the clip's length after you clicked).
// LIVE MIC SYNC: your mic goes out to VB-CABLE ("CABLE Input") Delay ms late, and every click's sound in it is moved from when you made it to
// when the game took it. In OBS the mic is "CABLE Output" and the game is delayed by the same Delay, so both line up.
// HEAR YOURSELF: 1 = the moved clicks in your headphones, 2 = all of the delayed mic.

namespace synca::clicksync {

    namespace {
        struct Settings {
            bool gameClicks = false, log = false, live = false;
            int length = 180, volume = 100, delay = 60, micVolume = 100, hear = 0, hearVolume = 100;
            std::string pack;
        } cfg;

        using Clock = std::chrono::steady_clock;

        int64_t unixUs() {
            return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        }

        // ---- the mic ring
        std::mutex lock;
        FMOD::System* own = nullptr;       // Synca's own FMOD: the mic and the VB-CABLE output
        FMOD::Sound* recSound = nullptr;
        int recRate = 48000;
        unsigned recLast = 0;               // last read position in the record sound (samples)
        unsigned recLength = 0;
        std::vector<float> ring;            // mono, RING_SECONDS long
        constexpr int RING_SECONDS = 4;
        int64_t micTotal = 0;               // samples ever written
        Clock::time_point micAt;            // when micTotal was last moved
        bool micOn = false;
        std::string micName, cableName, lastError;
        int cableDriver = -1;

        float micAtIndex(int64_t index) {
            if (index < 0 || index >= micTotal || micTotal - index >= static_cast<int64_t>(ring.size())) return 0.f;
            return ring[static_cast<size_t>(index % static_cast<int64_t>(ring.size()))];
        }

        int64_t micIndexAt(Clock::time_point t) {
            double back = std::chrono::duration<double>(micAt - t).count();
            return micTotal - static_cast<int64_t>(back * recRate);
        }

        // ---- clicks (raw = when you made it, delivered = when the game took it), in mic samples
        struct Moved {
            int64_t raw = 0, del = -1;   // del < 0: the game has not taken it yet
            uint32_t id = 0;
            bool locked = false;         // the output has reached it: where it plays is final
        };
        uint32_t nextId = 0;
        std::deque<Moved> moved;
        struct Raw {
            bool down;
            int64_t us;
            Clock::time_point at;
            int64_t mic;       // where it is on the mic, measured once
            uint32_t id;
        };
        std::deque<Raw> raws[2];
        constexpr int CLICK_MAX_MS = 80;   // a click's own sound; a longer window carries your voice with it
        // v1.63.0: where every press / release of yours starts on the mic (a click's sound ends where the next one starts: never carried twice)
        std::deque<int64_t> rawMarks;

        // the end of a click's own sound: its length, or where the next press / release of yours starts on the mic
        int64_t preSamples() { return recRate / 100; }   // 10 ms before the click
        int64_t clickSamples() { return static_cast<int64_t>(std::min(cfg.length, CLICK_MAX_MS) / 1000.0 * recRate); }

        int64_t ownEnd(int64_t from, int64_t len) {
            int64_t end = from + len;
            int64_t gap = recRate / 1000;   // 1 ms
            for (int64_t mark : rawMarks) {
                if (mark > from + gap && mark < end) {
                    end = mark;
                    break;
                }
            }
            return end;
        }

        // ---- the log file
        std::ofstream logFile;

        // ---- click packs
        std::vector<FMOD::Sound*> packClicks, packReleases;
        std::string loadedPack;
        std::mt19937 rng { 12345u };

        // ---- mic clips waiting to be played in the game
        struct Pending {
            int64_t from = 0, length = 0;
        };
        std::deque<Pending> clips;
        std::vector<std::pair<FMOD::Sound*, Clock::time_point>> clipSounds;   // released 2 s after they started

        // ---- output streams
        FMOD::Sound* cableStream = nullptr;
        FMOD::Channel* cableChannel = nullptr;
        FMOD::Sound* hearStream = nullptr;
        FMOD::Channel* hearChannel = nullptr;
        constexpr int OUT_RATE = 48000;
        struct Cursor {
            double mic = -1.0;   // mic index the next output sample reads
        } cableCursor, hearCursor;

        FMOD::System* gameSystem() {
            auto* engine = FMODAudioEngine::sharedEngine();
            return engine ? engine->m_system : nullptr;
        }

        // one output sample (mono) at a mic position: the mic with the clicks moved (mode 2), or only the moved clicks (mode 1)
        // v1.63.0: a moved click's own piece of the mic ends where the next click starts (the windows overlapped in fast clicking: a release
        // was carried inside the press's window, so it was heard twice), with the same weight for the cut and the paste (smooth fades)
        float weightAt(int64_t k, int64_t span) {
            int64_t fade = std::min<int64_t>(recRate / 333, span / 2);   // 3 ms
            if (fade <= 0) return 1.f;
            if (k < fade) return 0.5f - 0.5f * std::cos(3.14159265f * static_cast<float>(k) / static_cast<float>(fade));
            if (k >= span - fade) return 0.5f - 0.5f * std::cos(3.14159265f * static_cast<float>(span - 1 - k) / static_cast<float>(fade));
            return 1.f;
        }

        // The output has reached a click: decide ONCE whether it moves. Deciding later would leave it where it was made AND play it
        // again where the game took it (a double click).
        void lockClicks(int64_t m, int64_t pre) {
            for (auto& c : moved) {
                if (c.locked || m < c.raw - pre) continue;
                c.locked = true;
                // not taken yet, or moved by under 5 ms: it stays, and the mic is not touched
                if (c.del < 0 || std::abs(c.del - c.raw) < recRate / 200) c.del = c.raw;
            }
        }

        float renderAt(double pos, int mode, int64_t pre, int64_t len) {
            int64_t m = static_cast<int64_t>(pos);
            float base = 0.f;
            if (mode == 2) base = micAtIndex(m);
            float add = 0.f;
            for (size_t j = 0; j < moved.size(); ++j) {
                auto const& c = moved[j];
                if (!c.locked || (mode == 2 && c.del == c.raw)) continue;
                int64_t from = c.raw - pre;
                int64_t span = len + pre;
                if (j + 1 < moved.size()) span = std::min(span, moved[j + 1].raw - pre - from);
                if (span <= 0) continue;
                if (mode == 2) {
                    int64_t k = m - from;
                    if (k >= 0 && k < span) base -= micAtIndex(m) * weightAt(k, span);   // cut out where you made it (once)
                }
                int64_t k = m - (c.del - pre);
                if (k < 0 || k >= span) continue;
                add += micAtIndex(from + k) * weightAt(k, span);   // where the game took it
            }
            return base + add;
        }

        void fill(float* out, unsigned frames, Cursor& cursor, int mode, float gain) {
            std::lock_guard g(lock);
            double step = static_cast<double>(recRate) / OUT_RATE;
            double target = static_cast<double>(micTotal) - cfg.delay / 1000.0 * recRate;
            // jump only at the start, after a mic restart, or when far behind (a load screen). Small drift is closed by playing
            // 0.5 % faster or slower: a jump back repeats sound (double click), a jump forward drops it (cut voice)
            if (cursor.mic == -1.0 || cursor.mic > micTotal + recRate / 2 || target - cursor.mic > 0.5 * recRate) {
                cursor.mic = target - frames * step;
            }
            double drift = target - cursor.mic;
            if (drift > 0.03 * recRate) step *= 1.005;
            else if (drift < -0.03 * recRate) step *= 0.995;
            int64_t pre = preSamples();
            int64_t len = clickSamples();
            for (unsigned i = 0; i < frames; ++i) {
                float v = 0.f;
                // the mic has not been read this far yet (a slow frame): wait for it, nothing is skipped
                if (micOn && cursor.mic < static_cast<double>(micTotal)) {
                    lockClicks(static_cast<int64_t>(cursor.mic), pre);
                    v = renderAt(cursor.mic, mode, pre, len) * gain;
                    cursor.mic += step;
                }
                v = std::clamp(v, -1.f, 1.f);
                out[i * 2] = v;
                out[i * 2 + 1] = v;
            }
        }

        FMOD_RESULT F_CALL readCable(FMOD_SOUND*, void* data, unsigned int bytes) {
            fill(static_cast<float*>(data), bytes / 8, cableCursor, 2, cfg.micVolume / 100.f);
            return FMOD_OK;
        }
        FMOD_RESULT F_CALL readHear(FMOD_SOUND*, void* data, unsigned int bytes) {
            fill(static_cast<float*>(data), bytes / 8, hearCursor, cfg.hear >= 2 ? 2 : 1, cfg.hearVolume / 100.f);
            return FMOD_OK;
        }

        FMOD::Sound* makeStream(FMOD::System* sys, FMOD_SOUND_PCMREAD_CALLBACK cb) {
            FMOD_CREATESOUNDEXINFO ex {};
            ex.cbsize = sizeof(ex);
            ex.numchannels = 2;
            ex.defaultfrequency = OUT_RATE;
            ex.format = FMOD_SOUND_FORMAT_PCMFLOAT;
            ex.decodebuffersize = 512;
            ex.length = static_cast<unsigned>(OUT_RATE * 2 * sizeof(float) * 5);
            ex.pcmreadcallback = cb;
            FMOD::Sound* s = nullptr;
            if (sys->createSound(nullptr, FMOD_OPENUSER | FMOD_CREATESTREAM | FMOD_LOOP_NORMAL, &ex, &s) != FMOD_OK) return nullptr;
            return s;
        }

        bool needMic() {
            bool packOn = !cfg.pack.empty() && !(packClicks.empty() && packReleases.empty());
            return cfg.live || cfg.hear > 0 || (cfg.gameClicks && !packOn);
        }

        bool startOwn() {
            if (own) return true;
            if (FMOD::System_Create(&own) != FMOD_OK || !own) {
                own = nullptr;
                lastError = "FMOD could not start";
                return false;
            }
            // VB-CABLE's input is an output device to Windows
            cableDriver = -1;
            cableName.clear();
            int drivers = 0;
            own->getNumDrivers(&drivers);
            for (int i = 0; i < drivers; ++i) {
                char name[256] = {};
                own->getDriverInfo(i, name, sizeof(name), nullptr, nullptr, nullptr, nullptr);
                std::string n = name;
                if (n.find("CABLE Input") != std::string::npos) {
                    cableDriver = i;
                    cableName = n;
                    break;
                }
            }
            if (cableDriver >= 0) own->setDriver(cableDriver);
            if (own->init(32, FMOD_INIT_NORMAL, nullptr) != FMOD_OK) {
                own->release();
                own = nullptr;
                lastError = "FMOD could not open the output";
                return false;
            }
            return true;
        }

        bool startMic() {
            if (micOn) return true;
            if (!startOwn()) return false;
            int numDrivers = 0, connected = 0;
            own->getRecordNumDrivers(&numDrivers, &connected);
            if (numDrivers <= 0) {
                lastError = "no microphone found";
                return false;
            }
            char name[256] = {};
            int rate = 48000;
            own->getRecordDriverInfo(0, name, sizeof(name), nullptr, &rate, nullptr, nullptr, nullptr);
            micName = name;
            recRate = rate > 8000 ? rate : 48000;
            FMOD_CREATESOUNDEXINFO ex {};
            ex.cbsize = sizeof(ex);
            ex.numchannels = 1;
            ex.format = FMOD_SOUND_FORMAT_PCMFLOAT;
            ex.defaultfrequency = recRate;
            recLength = static_cast<unsigned>(recRate * 2);
            ex.length = recLength * sizeof(float);
            if (own->createSound(nullptr, FMOD_OPENUSER | FMOD_LOOP_NORMAL, &ex, &recSound) != FMOD_OK) {
                lastError = "could not make the mic buffer";
                return false;
            }
            if (own->recordStart(0, recSound, true) != FMOD_OK) {
                recSound->release();
                recSound = nullptr;
                lastError = "the microphone did not start (Windows privacy settings: let desktop apps use the microphone)";
                return false;
            }
            {
                std::lock_guard g(lock);
                ring.assign(static_cast<size_t>(recRate * RING_SECONDS), 0.f);
                micTotal = 0;
                micAt = Clock::now();
                recLast = 0;
                // positions from the last recording mean nothing now
                moved.clear();
                rawMarks.clear();
                clips.clear();
                raws[0].clear();
                raws[1].clear();
            }
            micOn = true;
            lastError.clear();
            return true;
        }

        void stopMic() {
            if (!micOn) return;
            if (own) own->recordStop(0);
            if (recSound) recSound->release();
            recSound = nullptr;
            std::lock_guard g(lock);
            micOn = false;
        }

        void pollMic() {
            if (!micOn || !own || !recSound) return;
            unsigned pos = 0;
            if (own->getRecordPosition(0, &pos) != FMOD_OK) return;
            if (pos == recLast) return;
            unsigned count = pos > recLast ? pos - recLast : recLength - recLast + pos;
            void *p1 = nullptr, *p2 = nullptr;
            unsigned l1 = 0, l2 = 0;
            if (recSound->lock(recLast * sizeof(float), count * sizeof(float), &p1, &p2, &l1, &l2) != FMOD_OK) return;
            {
                std::lock_guard g(lock);
                auto put = [&](void* p, unsigned bytes) {
                    auto* f = static_cast<float*>(p);
                    for (unsigned i = 0; i < bytes / sizeof(float); ++i) {
                        ring[static_cast<size_t>(micTotal % static_cast<int64_t>(ring.size()))] = f[i];
                        ++micTotal;
                    }
                };
                if (p1) put(p1, l1);
                if (p2) put(p2, l2);
                micAt = Clock::now();
                // clicks older than the ring are gone
                while (!moved.empty() && micTotal - moved.front().raw > static_cast<int64_t>(ring.size()) - recRate / 2) moved.pop_front();
            }
            recSound->unlock(p1, p2, l1, l2);
            recLast = pos;
        }

        void startStreams() {
            if (cfg.live && own && cableDriver >= 0 && !cableStream) {
                cableStream = makeStream(own, readCable);
                cableCursor = {};
                if (cableStream) own->playSound(cableStream, nullptr, false, &cableChannel);
            }
            if (!cfg.live && cableStream) {
                if (cableChannel) cableChannel->stop();
                cableStream->release();
                cableStream = nullptr;
                cableChannel = nullptr;
            }
            auto* game = gameSystem();
            if (cfg.hear > 0 && game && !hearStream) {
                hearStream = makeStream(game, readHear);
                hearCursor = {};
                if (hearStream) game->playSound(hearStream, nullptr, false, &hearChannel);
            }
            if (cfg.hear == 0 && hearStream) {
                if (hearChannel) hearChannel->stop();
                hearStream->release();
                hearStream = nullptr;
                hearChannel = nullptr;
            }
        }

        // ---- packs
        void freePack() {
            for (auto* s : packClicks) s->release();
            for (auto* s : packReleases) s->release();
            packClicks.clear();
            packReleases.clear();
            loadedPack.clear();
        }

        void loadPack() {
            if (loadedPack == cfg.pack) return;
            freePack();
            loadedPack = cfg.pack;
            auto* game = gameSystem();
            if (cfg.pack.empty() || !game) return;
            auto root = packsFolder() / cfg.pack;
            std::error_code ec;
            for (auto it = std::filesystem::recursive_directory_iterator(root, ec); it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
                if (ec) break;
                if (!it->is_regular_file()) continue;
                auto ext = it->path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                if (ext != ".wav" && ext != ".ogg" && ext != ".mp3") continue;
                auto folder = it->path().parent_path().filename().string();
                std::transform(folder.begin(), folder.end(), folder.begin(), ::tolower);
                bool release = folder.find("release") != std::string::npos;
                bool click = folder.find("click") != std::string::npos && !release;
                if (!click && !release) continue;
                FMOD::Sound* s = nullptr;
                if (game->createSound(it->path().string().c_str(), FMOD_CREATESAMPLE, nullptr, &s) == FMOD_OK && s) {
                    (release ? packReleases : packClicks).push_back(s);
                }
            }
        }

        void playPack(bool down) {
            auto& list = down ? packClicks : packReleases;
            auto* game = gameSystem();
            if (list.empty() || !game) return;
            std::uniform_int_distribution<size_t> pick(0, list.size() - 1);
            FMOD::Channel* ch = nullptr;
            game->playSound(list[pick(rng)], nullptr, true, &ch);
            if (ch) {
                ch->setVolume(cfg.volume / 100.f);
                ch->setPaused(false);
            }
        }

        // a mic clip whose sound is all in the ring now: into a sound of the game's FMOD, played
        void playClips() {
            auto* game = gameSystem();
            for (auto it = clipSounds.begin(); it != clipSounds.end();) {
                if (Clock::now() - it->second > std::chrono::seconds(2)) {
                    it->first->release();
                    it = clipSounds.erase(it);
                }
                else ++it;
            }
            while (!clips.empty()) {
                auto c = clips.front();
                std::vector<float> pcm;
                {
                    std::lock_guard g(lock);
                    // v1.63.0: the clip stops where your next press / release starts (it was a fixed length, so a quick release was in the
                    // press's clip AND played as its own: a double click); smooth fades in and out (its end was cut hard)
                    int64_t end = ownEnd(c.from, c.length);
                    if (end > micTotal) break;
                    int64_t span = std::max<int64_t>(end - c.from, recRate / 500);
                    pcm.resize(static_cast<size_t>(span));
                    for (int64_t k = 0; k < span; ++k) pcm[static_cast<size_t>(k)] = micAtIndex(c.from + k) * weightAt(k, span);
                }
                clips.pop_front();
                if (!game) continue;
                FMOD_CREATESOUNDEXINFO ex {};
                ex.cbsize = sizeof(ex);
                ex.numchannels = 1;
                ex.format = FMOD_SOUND_FORMAT_PCMFLOAT;
                ex.defaultfrequency = recRate;
                ex.length = static_cast<unsigned>(pcm.size() * sizeof(float));
                FMOD::Sound* s = nullptr;
                if (game->createSound(reinterpret_cast<char const*>(pcm.data()), FMOD_OPENMEMORY | FMOD_OPENRAW | FMOD_CREATESAMPLE, &ex, &s) == FMOD_OK && s) {
                    FMOD::Channel* ch = nullptr;
                    game->playSound(s, nullptr, true, &ch);
                    if (ch) {
                        ch->setVolume(cfg.volume / 100.f);
                        ch->setPaused(false);
                    }
                    clipSounds.push_back({ s, Clock::now() });
                }
            }
        }

        std::string packNameList() {
            std::vector<std::string> names;
            std::error_code ec;
            for (auto const& e : std::filesystem::directory_iterator(packsFolder(), ec)) if (e.is_directory()) names.push_back(e.path().filename().string());
            std::string out;
            for (auto const& n : names) out += (out.empty() ? "" : ", ") + n;
            return out.empty() ? std::string("(none)") : out;
        }
    }

    std::filesystem::path packsFolder() {
        auto dir = synca::compat::saveDir() / "clickpacks";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir;
    }

    std::filesystem::path logsFolder() {
        auto dir = synca::compat::saveDir() / "clicklogs";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir;
    }

    void load() {
        auto* mod = Mod::get();
        bool wasLive = cfg.live;
        cfg.gameClicks = mod->getSavedValue<bool>("cs-game-clicks", false);
        cfg.log = mod->getSavedValue<bool>("cs-log", false);
        cfg.live = mod->getSavedValue<bool>("cs-live", false);
        cfg.length = static_cast<int>(mod->getSavedValue<int64_t>("cs-length", 180));
        cfg.volume = static_cast<int>(mod->getSavedValue<int64_t>("cs-volume", 100));
        cfg.delay = static_cast<int>(mod->getSavedValue<int64_t>("cs-delay", 60));
        cfg.micVolume = static_cast<int>(mod->getSavedValue<int64_t>("cs-mic-volume", 100));
        cfg.hear = static_cast<int>(mod->getSavedValue<int64_t>("cs-hear", 0));
        cfg.hearVolume = static_cast<int>(mod->getSavedValue<int64_t>("cs-hear-volume", 100));
        cfg.pack = mod->getSavedValue<std::string>("cs-pack", "");
        loadPack();
        if (needMic()) startMic();
        else stopMic();
        if (cfg.live && !wasLive) {
            startOwn();
            if (cableDriver < 0) {
                FLAlertLayer::create("Live mic sync",
                    "no output named \"CABLE Input\": install VB-CABLE (free, vb-audio.com), then turn this off and on", "OK")->show();
            }
        }
        startStreams();
        if (!cfg.log && logFile.is_open()) logFile.close();
    }

    void onRaw(bool down, bool p2) {
        auto now = Clock::now();   // before the lock: waiting for the audio thread must not move the click
        uint32_t id = ++nextId;
        int64_t mic = 0;
        if (micOn) {
            std::lock_guard g(lock);
            mic = micIndexAt(now);
            if (!moved.empty()) mic = std::max(mic, moved.back().raw + 1);
            moved.push_back({ mic, -1, id });
            rawMarks.push_back(mic - preSamples());
            while (rawMarks.size() > 128 || (!rawMarks.empty() && micTotal - rawMarks.front() > static_cast<int64_t>(recRate) * 3)) rawMarks.pop_front();
        }
        auto& q = raws[p2 ? 1 : 0];
        q.push_back({ down, unixUs(), now, mic, id });
        while (q.size() > 64) q.pop_front();
    }

    void onDelivered(bool down, bool p2) {
        auto now = Clock::now();
        int64_t delUs = unixUs();
        int64_t rawUs = delUs;
        int64_t rawMic = 0;
        uint32_t id = 0;   // stays 0 for an edge no finger of yours made
        // the oldest raw input of the same kind in the last 500 ms (an older one was never taken), this player's side first
        for (int side : { p2 ? 1 : 0, p2 ? 0 : 1 }) {
            auto& q = raws[side];
            while (!q.empty() && now - q.front().at > std::chrono::milliseconds(500)) q.pop_front();
            auto it = std::find_if(q.begin(), q.end(), [down](Raw const& r) { return r.down == down; });
            if (it == q.end()) continue;
            rawUs = it->us;
            rawMic = it->mic;
            id = it->id;
            q.erase(it);
            break;
        }
        if (cfg.log) {
            if (!logFile.is_open()) {
                auto t = std::time(nullptr);
                std::tm local {};
#ifdef GEODE_IS_WINDOWS
                localtime_s(&local, &t);
#else
                localtime_r(&t, &local);
#endif
                auto path = logsFolder() / fmt::format("clicks-{:04}-{:02}-{:02}_{:02}-{:02}-{:02}.csv", local.tm_year + 1900, local.tm_mon + 1,
                    local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
                logFile.open(path, std::ios::app);
            }
            if (logFile.is_open()) logFile << (down ? "press" : "release") << ',' << rawUs << ',' << delUs << '\n' << std::flush;
        }
        if (micOn && id) {
            std::lock_guard g(lock);
            for (auto& c : moved) {
                if (c.id == id && !c.locked) c.del = micIndexAt(now);
            }
        }
        if (cfg.gameClicks) {
            if (!packClicks.empty() || !packReleases.empty()) playPack(down);
            // with live mic sync on, the recording already has your click: a second copy in the game audio doubles it
            else if (micOn && id && !(cfg.live && cableStream)) {
                std::lock_guard g(lock);
                Pending p;
                p.from = rawMic - preSamples();
                p.length = preSamples() + clickSamples();
                clips.push_back(p);
            }
        }
    }

    void tick() {
        // the first frame the game's sound is up: the saved settings are applied (the mic starts only if something needs it)
        static bool loaded = false;
        if (!loaded && FMODAudioEngine::sharedEngine() && FMODAudioEngine::sharedEngine()->m_system) {
            loaded = true;
            load();
        }
        if (own) own->update();
        pollMic();
        if (cfg.gameClicks && micOn) playClips();
    }

    void nextPack() {
        std::vector<std::string> names = { "" };
        std::error_code ec;
        for (auto const& e : std::filesystem::directory_iterator(packsFolder(), ec)) if (e.is_directory()) names.push_back(e.path().filename().string());
        auto it = std::find(names.begin(), names.end(), cfg.pack);
        size_t next = it == names.end() ? 0 : (static_cast<size_t>(it - names.begin()) + 1) % names.size();
        Mod::get()->setSavedValue<std::string>("cs-pack", names[next]);
        load();
    }

    std::string packStatus() {
        if (cfg.pack.empty()) return fmt::format("No click pack: your mic's sounds are used.\nPacks in the folder: {}", packNameList());
        return fmt::format("Click pack: {} ({} clicks, {} releases)\nPacks in the folder: {}", cfg.pack, packClicks.size(), packReleases.size(), packNameList());
    }

    void openTool() {
#ifdef GEODE_IS_WINDOWS
        auto exe = synca::compat::resourcesDir() / "synca-clicksync.exe";
        std::error_code ec;
        if (!std::filesystem::exists(exe, ec)) {
            FLAlertLayer::create("Click Sync", "The tool is missing from the mod's files (synca-clicksync.exe).", "OK")->show();
            return;
        }
        std::wstring cmd = L"\"" + exe.wstring() + L"\" --logs \"" + logsFolder().wstring() + L"\" --length " + std::to_wstring(cfg.length);
        STARTUPINFOW si {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi {};
        std::vector<wchar_t> line(cmd.begin(), cmd.end());
        line.push_back(0);
        if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, logsFolder().wstring().c_str(), &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        else {
            FLAlertLayer::create("Click Sync", "Windows did not start the tool.", "OK")->show();
        }
#else
        FLAlertLayer::create("Click Sync", "The video tool runs on Windows.", "OK")->show();
#endif
    }

    std::string statusText() {
        startOwn();
        std::string mic = micOn ? fmt::format("listening to {} ({} Hz)", micName, recRate) : "off (nothing needs it)";
        std::string cable = cableDriver >= 0 ? fmt::format("found: {}", cableName) : "NOT FOUND: install VB-CABLE (free, vb-audio.com)";
        std::string live = cfg.live ? (cableStream ? fmt::format("ON, {} ms late", cfg.delay) : "on, waiting for VB-CABLE") : "off";
        return fmt::format(
            "Mic: {}\nVB-CABLE: {}\nLive mic sync: {}{}\n\nOBS: mic source = CABLE Output. Game capture: Filters > Render Delay {} ms "
            "(or Advanced Audio Properties > Sync Offset {} ms on the game audio).",
            mic, cable, live, lastError.empty() ? "" : "\nProblem: " + lastError, cfg.delay, cfg.delay);
    }
}
