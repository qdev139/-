#include "macro.hpp"
#include "clicksync.hpp"
#include "clip_recorder.hpp"

#include <Geode/fmod/fmod.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <deque>
#include <mutex>
#include <random>
#include <thread>

#ifdef GEODE_IS_WINDOWS
#include <windows.h>
#endif

// CLICK SYNC (v1.54.0): the alpha's CLICK SYNC tab.
//
// THE MIC: Synca listens to one microphone (FMOD's recording, in a 4 s ring) only while something below needs it.
// v1.0.9 everything that touches the device (opening, closing, reading it) is done by a thread of its own: Windows takes up to a second to open or
// close a microphone, and the game stood still for that long when a recording began or ended and at TEST MIC.
// CLICK SOUNDS IN THE GAME: when the game takes a click, its sound plays in the game's own audio: a sound of your click pack (ZCB folders
// clicks / releases), or, with no pack, the sound your mic heard when you clicked, cut out of the mic (it plays as soon as the mic has it,
// which is the clip's length after you clicked).
// THE RECORDER (clip_recorder.cpp) takes the microphone from here too. (The live way over VB-CABLE is gone: the recorder needs no cable.)

namespace synca::clicksync {

    namespace {
        struct Settings {
            bool gameClicks = false;
            int length = 180, volume = 100;
            std::string pack;
        } cfg;

        using Clock = std::chrono::steady_clock;

        // ---- the mic ring
        std::mutex lock;
        FMOD::System* own = nullptr;       // Synca's own FMOD: the mic (only the mic's thread touches it)
        FMOD::Sound* recSound = nullptr;
        int recRate = 48000;
        unsigned recLast = 0;               // last read position in the record sound (samples)
        unsigned recLength = 0;
        std::vector<float> ring;            // mono, RING_SECONDS long
        constexpr int RING_SECONDS = 4;
        int64_t micTotal = 0;               // samples ever written
        Clock::time_point micAt;            // when micTotal was last moved
        std::atomic<bool> micOn { false }, opening { false };
        std::atomic<int> epoch { 0 };       // another number = the mic was opened again, positions from before mean nothing
        std::mutex textLock;                // the names and the error
        std::string micName, lastError;
        std::vector<std::string> allNames;
        bool namesRead = false;
        void failed(char const* why) {
            std::lock_guard g(textLock);
            lastError = why;
        }
        // what the game wants of the mic's thread
        std::mutex askLock;
        std::condition_variable ask, answered;
        bool threadUp = false, askOn = false, askNames = false;
        std::string askName;
        std::mutex sinkLock;
        std::string wantedMic;              // the microphone you chose (empty = Windows' default one)
        int micDriver = 0;
        bool held = false, quiet = false;   // the recorder needs the mic; it also keeps the click sounds of the game silent meanwhile
        MicSink sink;
        std::atomic<float> level { 0.f };

        float micAtIndex(int64_t index) {
            if (index < 0 || index >= micTotal || micTotal - index >= static_cast<int64_t>(ring.size())) return 0.f;
            return ring[static_cast<size_t>(index % static_cast<int64_t>(ring.size()))];
        }

        int64_t micIndexAt(Clock::time_point t) {
            double back = std::chrono::duration<double>(micAt - t).count();
            return micTotal - static_cast<int64_t>(back * recRate);
        }

        // ---- clicks (raw = when you made it, delivered = when the game took it), in mic samples
        uint32_t nextId = 0;
        struct Raw {
            bool down;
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

        FMOD::System* gameSystem() {
            auto* engine = FMODAudioEngine::sharedEngine();
            return engine ? engine->m_system : nullptr;
        }

        // a clip's fades in and out
        float weightAt(int64_t k, int64_t span) {
            int64_t fade = std::min<int64_t>(recRate / 333, span / 2);   // 3 ms
            if (fade <= 0) return 1.f;
            if (k < fade) return 0.5f - 0.5f * std::cos(3.14159265f * static_cast<float>(k) / static_cast<float>(fade));
            if (k >= span - fade) return 0.5f - 0.5f * std::cos(3.14159265f * static_cast<float>(span - 1 - k) / static_cast<float>(fade));
            return 1.f;
        }

        bool needMic() {
            bool packOn = !cfg.pack.empty() && !(packClicks.empty() && packReleases.empty());
            return held || (cfg.gameClicks && !packOn);
        }

        bool startOwn() {
            if (own) return true;
            if (FMOD::System_Create(&own) != FMOD_OK || !own) {
                own = nullptr;
                failed("FMOD could not start");
                return false;
            }
            if (own->init(32, FMOD_INIT_NORMAL, nullptr) != FMOD_OK) {
                own->release();
                own = nullptr;
                failed("FMOD could not open the output");
                return false;
            }
            return true;
        }

        bool startMic(std::string const& wanted) {
            if (micOn) return true;
            if (!startOwn()) return false;
            int numDrivers = 0, connected = 0;
            own->getRecordNumDrivers(&numDrivers, &connected);
            if (numDrivers <= 0) {
                failed("no microphone found");
                return false;
            }
            char name[256] = {};
            int rate = 48000;
            micDriver = 0;
            for (int i = 0; !wanted.empty() && i < numDrivers; ++i) {
                own->getRecordDriverInfo(i, name, sizeof(name), nullptr, nullptr, nullptr, nullptr, nullptr);
                if (wanted == name) micDriver = i;
            }
            own->getRecordDriverInfo(micDriver, name, sizeof(name), nullptr, &rate, nullptr, nullptr, nullptr);
            {
                std::lock_guard g(textLock);
                micName = name;
            }
            recRate = rate > 8000 ? rate : 48000;
            FMOD_CREATESOUNDEXINFO ex {};
            ex.cbsize = sizeof(ex);
            ex.numchannels = 1;
            ex.format = FMOD_SOUND_FORMAT_PCMFLOAT;
            ex.defaultfrequency = recRate;
            recLength = static_cast<unsigned>(recRate * 4);   // (a level that loads for seconds must not lose any of it)
            ex.length = recLength * sizeof(float);
            if (own->createSound(nullptr, FMOD_OPENUSER | FMOD_LOOP_NORMAL, &ex, &recSound) != FMOD_OK) {
                failed("could not make the mic buffer");
                return false;
            }
            if (own->recordStart(micDriver, recSound, true) != FMOD_OK) {
                recSound->release();
                recSound = nullptr;
                failed("the microphone did not start (Windows privacy settings: let desktop apps use the microphone)");
                return false;
            }
            {
                std::lock_guard g(lock);
                ring.assign(static_cast<size_t>(recRate * RING_SECONDS), 0.f);
                micTotal = 0;
                micAt = Clock::now();
                recLast = 0;
                // positions from the last recording mean nothing now
                rawMarks.clear();
                ++epoch;   // (the game's side forgets its own, tick())
            }
            micOn = true;
            failed("");
            return true;
        }

        void stopMic() {
            if (!micOn) return;
            {
                std::lock_guard g(lock);
                micOn = false;
            }
            if (own) own->recordStop(micDriver);
            level = 0.f;
            if (recSound) recSound->release();
            recSound = nullptr;
        }

        void pollMic() {
            if (!micOn || !own || !recSound) return;
            unsigned pos = 0;
            if (own->getRecordPosition(micDriver, &pos) != FMOD_OK) return;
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
            }
            float peak = 0.f;
            unsigned n1 = p1 ? l1 / static_cast<unsigned>(sizeof(float)) : 0, n2 = p2 ? l2 / static_cast<unsigned>(sizeof(float)) : 0;
            for (unsigned i = 0; i < n1; ++i) peak = std::max(peak, std::abs(static_cast<float*>(p1)[i]));
            for (unsigned i = 0; i < n2; ++i) peak = std::max(peak, std::abs(static_cast<float*>(p2)[i]));
            level = std::max(peak, level * 0.96f);
            if (std::lock_guard g(sinkLock); sink) {
                auto second = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(static_cast<double>(n2) / recRate));
                if (n1) sink(static_cast<float*>(p1), n1, recRate, micAt - second);
                if (n2) sink(static_cast<float*>(p2), n2, recRate, micAt);
            }
            recSound->unlock(p1, p2, l1, l2);
            recLast = pos;
        }

        // ---- the mic's thread
        void readNames() {
            std::vector<std::string> names;
            if (startOwn()) {
                int drivers = 0, connected = 0;
                own->getRecordNumDrivers(&drivers, &connected);
                for (int i = 0; i < drivers; ++i) {
                    char name[256] = {};
                    FMOD_DRIVER_STATE state = 0;
                    own->getRecordDriverInfo(i, name, sizeof(name), nullptr, nullptr, nullptr, nullptr, &state);
                    // (what the PC plays is listed as a microphone too, as "[loopback]": not one)
                    if ((state & FMOD_DRIVER_STATE_CONNECTED) && std::string(name).find("[loopback]") == std::string::npos) names.push_back(name);
                }
            }
            std::lock_guard g(textLock);
            allNames = std::move(names);
            namesRead = true;
        }

        void micThread() {
#ifdef GEODE_IS_WINDOWS
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
            std::string open;     // the microphone that is open, or that did not open
            bool tried = false;
            while (true) {
                bool on = false, list = false;
                std::string want;
                {
                    std::unique_lock g(askLock);
                    auto news = [&] { return askNames || askOn != (micOn || tried) || (askOn && askName != open); };
                    if (micOn) ask.wait_for(g, std::chrono::milliseconds(3), news);
                    else ask.wait(g, news);
                    on = askOn;
                    want = askName;
                    list = askNames;
                    askNames = false;
                }
                if (micOn && (!on || want != open)) stopMic();
                if (!on || want != open) tried = false;
                if (on && !micOn && !tried) {
                    open = want;
                    tried = true;
                    startMic(want);
                }
                if (!on) opening = false;
                else if (tried) opening = false;
                if (list) {
                    readNames();
                    answered.notify_all();
                }
                if (own) own->update();
                pollMic();
            }
        }

        void tell(bool on, bool names) {
            {
                std::lock_guard g(askLock);
                if (on && (!askOn || askName != wantedMic)) opening = true;
                askOn = on;
                askName = wantedMic;
                askNames = askNames || names;
                if (!threadUp && (on || names)) {
                    threadUp = true;
                    std::thread(micThread).detach();
                }
            }
            ask.notify_all();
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

    void load() {
        auto* mod = Mod::get();
        cfg.gameClicks = mod->getSavedValue<bool>("cs-game-clicks", false);
        cfg.length = static_cast<int>(mod->getSavedValue<int64_t>("cs-length", 180));
        cfg.volume = static_cast<int>(mod->getSavedValue<int64_t>("cs-volume", 100));
        wantedMic = mod->getSavedValue<std::string>("clip-mic-name", "");
        cfg.pack = mod->getSavedValue<std::string>("cs-pack", "");
        loadPack();
        tell(needMic(), false);
    }

    // v1.0.12 what the game presses and lets go by itself is no click of yours (when you die or start over it lets the button go): it got a clear
    // click sound of its own in the recording, one more after every death
    static bool gameActs = false, finger[2] = { false, false };
    void byGame(bool on) { gameActs = on; }

    void onRaw(bool down, bool p2) {
        if (gameActs) return;
        bool& there = finger[p2 ? 1 : 0];
        if (!down && !there) return;
        there = down;
        clip::onRaw(down, p2);
        auto now = Clock::now();   // before the lock: waiting for the audio thread must not move the click
        uint32_t id = ++nextId;
        int64_t mic = 0;
        if (micOn) {
            std::lock_guard g(lock);
            mic = micIndexAt(now);
            rawMarks.push_back(mic - preSamples());
            while (rawMarks.size() > 128 || (!rawMarks.empty() && micTotal - rawMarks.front() > static_cast<int64_t>(recRate) * 3)) rawMarks.pop_front();
        }
        auto& q = raws[p2 ? 1 : 0];
        q.push_back({ down, now, mic, id });
        while (q.size() > 64) q.pop_front();
    }

    void onDelivered(bool down, bool p2) {
        clip::onTaken(down, p2, gameActs);
        auto now = Clock::now();
        int64_t rawMic = 0;
        uint32_t id = 0;   // stays 0 for an edge no finger of yours made
        // the oldest raw input of the same kind in the last 500 ms (an older one was never taken), this player's side first
        for (int side : { p2 ? 1 : 0, p2 ? 0 : 1 }) {
            auto& q = raws[side];
            while (!q.empty() && now - q.front().at > std::chrono::milliseconds(500)) q.pop_front();
            auto it = std::find_if(q.begin(), q.end(), [down](Raw const& r) { return r.down == down; });
            if (it == q.end()) continue;
            rawMic = it->mic;
            id = it->id;
            q.erase(it);
            break;
        }
        if (cfg.gameClicks && !quiet) {
            if (!packClicks.empty() || !packReleases.empty()) playPack(down);
            else if (micOn && id) {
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
        static int seen = 0;
        if (int now = epoch; now != seen) {
            seen = now;
            raws[0].clear();
            raws[1].clear();
            clips.clear();
        }
        if (cfg.gameClicks && micOn) playClips();
    }

    // a mechanical switch, made here: a sharp tick and two short tones of the case (four a little different ones)
    static std::vector<float> madeClick(bool down, int rate, unsigned seed) {
        std::mt19937 dice(seed * 977u + (down ? 1u : 2u));
        std::uniform_real_distribution<float> u(-1.f, 1.f);
        std::vector<float> out(static_cast<size_t>(rate * (down ? 0.045 : 0.032)));
        float a = (down ? 2350.f : 3300.f) * (1.f + 0.04f * u(dice)), b = (down ? 5200.f : 6400.f) * (1.f + 0.04f * u(dice));
        for (size_t i = 0; i < out.size(); ++i) {
            float t = static_cast<float>(i) / static_cast<float>(rate);
            out[i] = u(dice) * std::exp(-t * 900.f) * 0.8f + std::cos(6.2832f * a * t) * std::exp(-t * 210.f) * 0.5f + std::cos(6.2832f * b * t) * std::exp(-t * 420.f) * 0.4f;
        }
        return out;
    }

    static std::vector<float> samplesOf(FMOD::Sound* s, int rate) {
        std::vector<float> mono;
        FMOD_SOUND_TYPE type;
        FMOD_SOUND_FORMAT format;
        int channels = 0, bits = 0;
        float hz = 0.f;
        unsigned bytes = 0;
        if (s->getFormat(&type, &format, &channels, &bits) != FMOD_OK || s->getDefaults(&hz, nullptr) != FMOD_OK || s->getLength(&bytes, FMOD_TIMEUNIT_PCMBYTES) != FMOD_OK) return mono;
        bool real = format == FMOD_SOUND_FORMAT_PCMFLOAT;
        if (channels < 1 || hz < 4000.f || !(real || format == FMOD_SOUND_FORMAT_PCM16 || format == FMOD_SOUND_FORMAT_PCM24 || format == FMOD_SOUND_FORMAT_PCM32)) return mono;
        void *p1 = nullptr, *p2 = nullptr;
        unsigned n1 = 0, n2 = 0;
        if (s->lock(0, bytes, &p1, &p2, &n1, &n2) != FMOD_OK || !p1) return mono;
        size_t one = static_cast<size_t>(bits / 8), frame = one * static_cast<size_t>(channels), frames = frame ? n1 / frame : 0;
        auto const* raw = static_cast<unsigned char const*>(p1);
        std::vector<float> src(frames);
        for (size_t i = 0; i < frames; ++i) {
            float sum = 0.f;
            for (int c = 0; c < channels; ++c) {
                auto const* at = raw + i * frame + static_cast<size_t>(c) * one;
                if (real) {
                    float v;
                    std::memcpy(&v, at, 4);
                    sum += v;
                }
                else {
                    uint32_t v = 0;
                    for (size_t k = 0; k < one; ++k) v |= static_cast<uint32_t>(at[k]) << (8 * (4 - one + k));
                    sum += static_cast<float>(static_cast<int32_t>(v)) / 2147483648.f;
                }
            }
            src[i] = sum / static_cast<float>(channels);
        }
        s->unlock(p1, p2, n1, n2);
        double step = hz / static_cast<double>(rate);
        for (double at = 0.0; at + 1.0 < static_cast<double>(src.size()); at += step) {
            auto k = static_cast<size_t>(at);
            auto f = static_cast<float>(at - static_cast<double>(k));
            mono.push_back(src[k] * (1.f - f) + src[k + 1] * f);
        }
        return mono;
    }

    std::vector<std::vector<float>> clearClicks(bool down, int rate) {
        std::vector<std::vector<float>> out;
        auto const& list = down || packReleases.empty() ? packClicks : packReleases;
        for (size_t i = 0; i < std::min<size_t>(list.size(), 12); ++i) out.push_back(samplesOf(list[i], rate));
        auto top = [](std::vector<float> const& v) {
            float most = 0.f;
            for (float x : v) most = std::max(most, std::abs(x));
            return most;
        };
        std::erase_if(out, [&](auto const& v) { return v.size() < 64 || top(v) < 0.002f; });
        if (out.empty()) for (unsigned k = 0; k < 4; ++k) out.push_back(madeClick(down, rate, k));
        for (auto& v : out) {
            // the silence before the click goes, and all are equally loud
            float most = top(v);
            size_t from = 0;
            while (from < v.size() && std::abs(v[from]) < most * 0.15f) ++from;
            from = from > static_cast<size_t>(rate / 3000) ? from - static_cast<size_t>(rate / 3000) : 0;
            v.erase(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(from));
            v.resize(std::min(v.size(), static_cast<size_t>(rate / 4)));
            float gain = (down ? 0.42f : 0.26f) / most;
            for (float& x : v) x *= gain;
        }
        return out;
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

    // ---- the recorder's side
    void hold(bool on, MicSink to) {
        held = on;
        quiet = on && to;
        {
            std::lock_guard g(sinkLock);   // (after this the old one is never called again)
            sink = std::move(to);
        }
        tell(needMic(), false);
    }

    float micLevel() { return micOn ? level.load() : 0.f; }
    bool micRunning() { return micOn; }
    bool micOpening() { return opening; }
    std::string micError() {
        std::lock_guard g(textLock);
        return lastError;
    }
    std::string micNow() {
        std::lock_guard g(textLock);
        return micName;
    }

    void warm() { tell(needMic(), true); }

    std::vector<std::string> micNames() {
        tell(needMic(), true);   // (looked up again for the next time: one may have been plugged in)
        std::unique_lock g(textLock);
        answered.wait_for(g, std::chrono::milliseconds(800), [] { return namesRead; });
        return allNames;
    }
}