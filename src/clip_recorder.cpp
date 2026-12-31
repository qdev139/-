#ifdef _WIN32
#include "render_encoder.hpp"
#include <shellapi.h>
#endif
#include "macro.hpp"
#include "macro_session.hpp"
#include "clip_recorder.hpp"
#include "clip_audio.hpp"
#include "clicksync.hpp"
#include "render.hpp"
#include "theme_view.hpp"

#include <Geode/fmod/fmod.hpp>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>

// CLICK SYNC, THE RECORDER (see clip_recorder.hpp).
//
// THE PICTURE: the finished frame is made smaller on the GPU and read back a few frames later (nothing waits for the GPU). A thread turns it into
// the encoder's format and writes it; a picture that is missing (a lag spike, a slow encoder) is filled with the one before, so the video keeps
// the real time.
// THE SOUND: a tap on the game's mixer and the microphone, each with its own clock marks (clip_audio.hpp).
// THE END: the encoded picture is copied as it is into the finished file, with the new sound under it.

namespace synca::clip {
#ifdef _WIN32
    namespace enc = synca::render::enc;
#endif
    namespace {
        using Clock = std::chrono::steady_clock;

        State st = State::Idle;
        std::string error;
        int changes = 1;
        std::vector<Saved> list;
        bool listRead = false;

        std::string utf8(std::filesystem::path const& p) {
            auto s = p.u8string();
            return std::string(s.begin(), s.end());
        }

        std::filesystem::path fromUtf8(std::string const& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

        std::filesystem::path sub(char const* name) {
            auto dir = synca::compat::saveDir() / "clips" / name;
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            return dir;
        }

        void go(State to) {
            st = to;
            ++changes;
        }

        // ---- the card of a video (beside the video's own file: numbers and a few small pictures)
        constexpr char MAGIC[6] = { 'S', 'C', 'L', 'P', '1', '\n' };

        void writeCard(Saved const& s) {
            std::ofstream out(sub("info") / (s.file.stem().wstring() + L".clip"), std::ios::binary);
            auto put = [&](auto const& v) { out.write(reinterpret_cast<char const*>(&v), sizeof(v)); };
            auto text = [&](std::string const& t) {
                put(static_cast<uint32_t>(t.size()));
                out.write(t.data(), static_cast<std::streamsize>(t.size()));
            };
            out.write(MAGIC, sizeof(MAGIC));
            text(utf8(s.file));
            text(s.name);
            put(s.seconds);
            for (int v : { s.clicks, s.found, s.moved, s.w, s.h, s.fps, s.thumbs }) put(static_cast<int32_t>(v));
            put(s.averageMs);
            put(s.biggestMs);
            put(s.when);
            out.write(reinterpret_cast<char const*>(s.strip.data()), static_cast<std::streamsize>(s.strip.size()));
        }

        bool readCard(std::filesystem::path const& path, Saved& s) {
            std::ifstream in(path, std::ios::binary);
            char magic[6] = {};
            in.read(magic, sizeof(magic));
            if (!in || !std::equal(magic, magic + 6, MAGIC)) return false;
            auto get = [&](auto& v) { in.read(reinterpret_cast<char*>(&v), sizeof(v)); };
            auto text = [&](std::string& t) {
                uint32_t n = 0;
                get(n);
                if (!in || n > 4096) return false;
                t.resize(n);
                in.read(t.data(), n);
                return static_cast<bool>(in);
            };
            std::string file;
            if (!text(file) || !text(s.name)) return false;
            s.file = fromUtf8(file);
            get(s.seconds);
            for (int* v : { &s.clicks, &s.found, &s.moved, &s.w, &s.h, &s.fps, &s.thumbs }) {
                int32_t n = 0;
                get(n);
                *v = n;
            }
            get(s.averageMs);
            get(s.biggestMs);
            get(s.when);
            if (!in || s.thumbs < 0 || s.thumbs > 24) return false;
            s.strip.resize(static_cast<size_t>(s.thumbs) * THUMB_W * THUMB_H * 3);
            in.read(reinterpret_cast<char*>(s.strip.data()), static_cast<std::streamsize>(s.strip.size()));
            if (!in) return false;
            std::error_code ec;
            auto bytes = std::filesystem::file_size(s.file, ec);
            if (ec) return false;   // (you moved or deleted the video)
            s.megabytes = static_cast<double>(bytes) / 1048576.0;
            return true;
        }

        struct Shot {
            std::vector<uint8_t> bgra;   // bottom row first
            int w = 0, h = 0;
            long long index = 0;
        };

        struct Job {
            std::mutex lock;
            std::condition_variable wake;
            std::deque<Shot> shots;
            std::vector<std::vector<uint8_t>> spare;
            bool finish = false, failed = false;
            std::string error;
            int w = 1920, h = 1080, fps = 60, bitrate = 20;
            std::filesystem::path work, file;
            std::string level;
            Clock::time_point origin;
            audio::Tape game, mic;
            std::vector<audio::Click> clicks;
            std::vector<std::vector<float>> clear[2];   // v1.0.11 sounds for clicks the microphone did not hear (releases, presses)
            double seconds = 0.0, gameDelay = 0.0;
            Settings with;
            std::atomic<float> progress { 0.f };
            std::atomic<bool> done { false };
            // for the log
            int missed = 0, late = 0;
            double copyMs = 0.0, copyMost = 0.0;
            int copies = 0;
        };
        std::shared_ptr<Job> job;
        std::vector<audio::Click> clicks, before;
        struct Waiting {
            bool down, p2;
            size_t at;
        };
        std::deque<Waiting> waiting;

        double since(Clock::time_point origin) { return std::chrono::duration<double>(Clock::now() - origin).count(); }

        // ---- the game's sound
        std::mutex tapLock;
        std::shared_ptr<Job> tapJob;
        FMOD::DSP* tap = nullptr;

        FMOD_RESULT F_CALL hearGame(FMOD_DSP_STATE*, float* in, float* out, unsigned int length, int inChannels, int* outChannels) {
            int channels = std::max(1, inChannels);
            if (outChannels) *outChannels = inChannels;
            std::memcpy(out, in, sizeof(float) * length * static_cast<size_t>(channels));
            std::shared_ptr<Job> j;
            {
                std::lock_guard g(tapLock);
                j = tapJob;
            }
            if (!j) return FMOD_OK;
            static thread_local std::vector<float> pair;
            pair.resize(static_cast<size_t>(length) * 2);
            for (size_t i = 0; i < length; ++i) {
                pair[i * 2] = in[i * static_cast<size_t>(channels)];
                pair[i * 2 + 1] = channels > 1 ? in[i * static_cast<size_t>(channels) + 1] : pair[i * 2];
            }
            j->game.add(pair.data(), length, since(j->origin));
            return FMOD_OK;
        }

        FMOD::System* gameSystem() {
            auto* engine = FMODAudioEngine::sharedEngine();
            return engine ? engine->m_system : nullptr;
        }

        void addTap() {
            auto* sys = gameSystem();
            if (!sys || tap) return;
            FMOD_DSP_DESCRIPTION desc {};
            desc.pluginsdkversion = FMOD_PLUGIN_SDK_VERSION;
            std::strncpy(desc.name, "sora clip", sizeof(desc.name) - 1);
            desc.numinputbuffers = 1;
            desc.numoutputbuffers = 1;
            desc.read = hearGame;
            if (sys->createDSP(&desc, &tap) != FMOD_OK) {
                tap = nullptr;
                return;
            }
            FMOD::ChannelGroup* master = nullptr;
            if (sys->getMasterChannelGroup(&master) == FMOD_OK && master) master->addDSP(FMOD_CHANNELCONTROL_DSP_TAIL, tap);
        }

        void removeTap() {
            {
                std::lock_guard g(tapLock);
                tapJob.reset();
            }
            if (!tap) return;
            auto* sys = gameSystem();
            FMOD::ChannelGroup* master = nullptr;
            if (sys && sys->getMasterChannelGroup(&master) == FMOD_OK && master) master->removeDSP(tap);
            tap->release();
            tap = nullptr;
        }

        // ---- the microphone (it opens on its own thread, and the sink runs there)
        bool micAsked = false;
        void openMic() {
            micAsked = settings.mic;
            if (settings.mic) clicksync::hold(true, feedMic);
        }

        // did it open?
        void checkMic() {
            if (!micAsked || clicksync::micOpening()) return;
            micAsked = false;
            if (!clicksync::micRunning()) {
                error = clicksync::micError();
                say("CLIP: no microphone: {}", error);
                ::synca::notify(synca::trText("No microphone: the video gets the game's sound only."), NotificationIcon::Warning, 4.f);
            }
        }

#ifdef _WIN32
        // ---- the GPU's part
        namespace gl {
            using Gen = void(APIENTRY*)(GLsizei, GLuint*);
            using Del = void(APIENTRY*)(GLsizei, GLuint const*);
            using Bind = void(APIENTRY*)(GLenum, GLuint);
            using BufferData = void(APIENTRY*)(GLenum, ptrdiff_t, void const*, GLenum);
            using MapBuffer = void*(APIENTRY*)(GLenum, GLenum);
            using UnmapBuffer = GLboolean(APIENTRY*)(GLenum);
            using Storage = void(APIENTRY*)(GLenum, GLenum, GLsizei, GLsizei);
            using Attach = void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint);
            using Status = GLenum(APIENTRY*)(GLenum);
            using Blit = void(APIENTRY*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
            constexpr GLenum PACK = 0x88EB, STREAM_READ = 0x88E1, READ_ONLY = 0x88B8, BGRA = 0x80E1, RGBA8 = 0x8058;
            constexpr GLenum READ_FB = 0x8CA8, DRAW_FB = 0x8CA9, READ_NOW = 0x8CAA, DRAW_NOW = 0x8CA6, RENDERBUFFER = 0x8D41, COLOR0 = 0x8CE0, COMPLETE = 0x8CD5;

            struct Fns {
                Gen genBuffers = nullptr, genFb = nullptr, genRb = nullptr;
                Del delBuffers = nullptr, delFb = nullptr, delRb = nullptr;
                Bind bindBuffer = nullptr, bindFb = nullptr, bindRb = nullptr;
                BufferData data = nullptr;
                MapBuffer map = nullptr;
                UnmapBuffer unmap = nullptr;
                Storage storage = nullptr;
                Attach attach = nullptr;
                Status status = nullptr;
                Blit blit = nullptr;
                bool buffers = false, frames = false;
            };

            Fns const& fns() {
                static Fns const f = [] {
                    Fns n;
                    auto get = [](auto& fn, char const* name) { fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(wglGetProcAddress(name)); };
                    get(n.genBuffers, "glGenBuffers");
                    get(n.delBuffers, "glDeleteBuffers");
                    get(n.bindBuffer, "glBindBuffer");
                    get(n.data, "glBufferData");
                    get(n.map, "glMapBuffer");
                    get(n.unmap, "glUnmapBuffer");
                    get(n.genFb, "glGenFramebuffers");
                    get(n.delFb, "glDeleteFramebuffers");
                    get(n.bindFb, "glBindFramebuffer");
                    get(n.genRb, "glGenRenderbuffers");
                    get(n.delRb, "glDeleteRenderbuffers");
                    get(n.bindRb, "glBindRenderbuffer");
                    get(n.storage, "glRenderbufferStorage");
                    get(n.attach, "glFramebufferRenderbuffer");
                    get(n.status, "glCheckFramebufferStatus");
                    get(n.blit, "glBlitFramebuffer");
                    n.buffers = n.genBuffers && n.delBuffers && n.bindBuffer && n.data && n.map && n.unmap;
                    n.frames = n.genFb && n.delFb && n.bindFb && n.genRb && n.delRb && n.bindRb && n.storage && n.attach && n.status && n.blit;
                    return n;
                }();
                return f;
            }
        }

        struct Pack {
            GLuint id = 0;
            size_t bytes = 0;
            bool pending = false;
            int w = 0, h = 0;
            long long index = 0;
            Clock::time_point at;
            uint8_t const* view = nullptr;   // mapped: it is being copied, copied bytes so far
            size_t copied = 0;
            Shot shot;
        };
        std::array<Pack, 4> packs;
        size_t nextPack = 0;
        GLuint frameBuffer = 0, colorBuffer = 0;
        int frameW = 0, frameH = 0;
        HGLRC context = nullptr;
        bool noBlit = false;
        long long lastIndex = -1;

        // the window was made again (full screen on / off): everything on the old GPU context is gone with it
        void checkContext() {
            auto now = wglGetCurrentContext();
            if (now == context) return;
            context = now;
            packs = {};
            nextPack = 0;
            frameBuffer = colorBuffer = 0;
            frameW = frameH = 0;
        }

        void freeGpu() {
            checkContext();
            auto const& f = gl::fns();
            for (auto& p : packs) if (p.id && f.buffers) f.delBuffers(1, &p.id);
            packs = {};
            nextPack = 0;
            if (f.frames) {
                if (frameBuffer) f.delFb(1, &frameBuffer);
                if (colorBuffer) f.delRb(1, &colorBuffer);
            }
            frameBuffer = colorBuffer = 0;
            frameW = frameH = 0;
        }

        bool makeFrame(int w, int h) {
            auto const& f = gl::fns();
            if (frameBuffer && frameW == w && frameH == h) return true;
            if (!frameBuffer) f.genFb(1, &frameBuffer);
            if (!colorBuffer) f.genRb(1, &colorBuffer);
            f.bindRb(gl::RENDERBUFFER, colorBuffer);
            f.storage(gl::RENDERBUFFER, gl::RGBA8, w, h);
            f.bindRb(gl::RENDERBUFFER, 0);
            f.bindFb(gl::DRAW_FB, frameBuffer);
            f.attach(gl::DRAW_FB, gl::COLOR0, gl::RENDERBUFFER, colorBuffer);
            bool ok = f.status(gl::DRAW_FB) == gl::COMPLETE;
            f.bindFb(gl::DRAW_FB, 0);
            frameW = w;
            frameH = h;
            return ok;
        }

        // A picture that has arrived, to the encoder (never waits for it). It is copied in pieces of most bytes, one a frame: at 480 FPS no frame
        // has to carry a whole picture. True = done with it
        bool collect(Pack& p, size_t most) {
            auto const& f = gl::fns();
            if (!p.view) {
                p.shot = {};
                p.shot.w = p.w;
                p.shot.h = p.h;
                p.shot.index = p.index;
                p.copied = 0;
                std::lock_guard g(job->lock);
                if (job->shots.size() >= 12) {
                    ++job->late;   // the encoder is too slow: the picture before stands in
                    p.pending = false;
                    return true;
                }
                if (!job->spare.empty()) {
                    p.shot.bgra = std::move(job->spare.back());
                    job->spare.pop_back();
                }
            }
            auto t0 = Clock::now();
            if (!p.view) {
                p.shot.bgra.resize(p.bytes);
                f.bindBuffer(gl::PACK, p.id);
                p.view = static_cast<uint8_t const*>(f.map(gl::PACK, gl::READ_ONLY));
                f.bindBuffer(gl::PACK, 0);
                if (!p.view) {
                    p.pending = false;
                    return true;
                }
                ++job->copies;
            }
            size_t now = std::min(p.bytes - p.copied, most);
            std::memcpy(p.shot.bgra.data() + p.copied, p.view + p.copied, now);
            p.copied += now;
            bool whole = p.copied >= p.bytes;
            if (whole) {
                f.bindBuffer(gl::PACK, p.id);
                f.unmap(gl::PACK);
                f.bindBuffer(gl::PACK, 0);
                p.view = nullptr;
                p.pending = false;
            }
            double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
            job->copyMs += ms;
            job->copyMost = std::max(job->copyMost, ms);
            if (!whole) return false;
            {
                std::lock_guard g(job->lock);
                job->shots.push_back(std::move(p.shot));
            }
            job->wake.notify_one();
            return true;
        }

        void capture() {
            checkContext();
            auto const& f = gl::fns();
            auto now = Clock::now();
            // (as much a frame as it takes to be done with a picture before the next one is due)
            static Clock::time_point frameAt = now;
            double part = std::clamp(std::chrono::duration<double>(now - frameAt).count() * job->fps * 1.5, 0.12, 1.0);
            frameAt = now;
            for (size_t i = 0; i < packs.size(); ++i) {
                auto& p = packs[(nextPack + i) % packs.size()];
                if (!p.pending) continue;
                if (now - p.at < std::chrono::milliseconds(7)) break;
                if (!collect(p, static_cast<size_t>(static_cast<double>(p.bytes) * part) + 4096)) break;
            }
            if (!f.buffers) return;
            auto index = static_cast<long long>(since(job->origin) * job->fps);
            if (index <= lastIndex) return;
            auto size = CCEGLView::get()->getFrameSize();
            int w = static_cast<int>(size.width), h = static_cast<int>(size.height);
            if (w < 16 || h < 16) return;   // minimized
            auto& p = packs[nextPack];
            if (p.pending) {
                ++job->missed;
                return;
            }
            lastIndex = index;
            while (glGetError() != GL_NO_ERROR) {}
            GLint readFb = 0, drawFb = 0;
            if (f.frames) {
                glGetIntegerv(gl::READ_NOW, &readFb);
                glGetIntegerv(gl::DRAW_NOW, &drawFb);
            }
            int outW = w & ~1, outH = h & ~1;
            bool scaled = f.frames && !noBlit && makeFrame(job->w, job->h);
            GLint readBuffer = GL_BACK;
            if (f.frames) f.bindFb(gl::READ_FB, 0);
            glGetIntegerv(GL_READ_BUFFER, &readBuffer);
            glReadBuffer(GL_BACK);
            if (scaled) {
                outW = job->w;
                outH = job->h;
                double s = std::min(static_cast<double>(outW) / w, static_cast<double>(outH) / h);
                int dw = std::min(outW, static_cast<int>(w * s + 0.5)), dh = std::min(outH, static_cast<int>(h * s + 0.5));
                if (outW - dw < 4) dw = outW;
                if (outH - dh < 4) dh = outH;
                int x = (outW - dw) / 2, y = (outH - dh) / 2;
                f.bindFb(gl::DRAW_FB, frameBuffer);
                GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
                if (scissor) glDisable(GL_SCISSOR_TEST);
                if (x || y) {
                    GLfloat clear[4] = {};
                    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
                    glClearColor(0.f, 0.f, 0.f, 1.f);
                    glClear(GL_COLOR_BUFFER_BIT);
                    glClearColor(clear[0], clear[1], clear[2], clear[3]);
                }
                f.blit(0, 0, w, h, x, y, x + dw, y + dh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
                if (scissor) glEnable(GL_SCISSOR_TEST);
                f.bindFb(gl::READ_FB, frameBuffer);
            }
            size_t bytes = static_cast<size_t>(outW) * static_cast<size_t>(outH) * 4;
            if (!p.id) f.genBuffers(1, &p.id);
            f.bindBuffer(gl::PACK, p.id);
            if (p.bytes != bytes) {
                f.data(gl::PACK, static_cast<ptrdiff_t>(bytes), nullptr, gl::STREAM_READ);
                p.bytes = bytes;
            }
            glPixelStorei(GL_PACK_ALIGNMENT, 4);
            glReadPixels(0, 0, outW, outH, gl::BGRA, GL_UNSIGNED_BYTE, nullptr);
            f.bindBuffer(gl::PACK, 0);
            if (f.frames) {
                f.bindFb(gl::READ_FB, 0);
                if (readBuffer != GL_BACK) glReadBuffer(static_cast<GLenum>(readBuffer));
                f.bindFb(gl::READ_FB, static_cast<GLuint>(readFb));
                f.bindFb(gl::DRAW_FB, static_cast<GLuint>(drawFb));
            }
            if (glGetError() != GL_NO_ERROR) {
                if (scaled) noBlit = true;   // (this window cannot be made smaller on the GPU: the encoder's thread does it from now on)
                return;
            }
            p.pending = true;
            p.w = outW;
            p.h = outH;
            p.index = index;
            p.at = now;
            nextPack = (nextPack + 1) % packs.size();
        }

        // ---- the encoder's thread
        void thumb(Shot const& s, std::vector<uint8_t>& out) {
            out.resize(static_cast<size_t>(THUMB_W) * THUMB_H * 3);
            for (int y = 0; y < THUMB_H; ++y) {
                for (int x = 0; x < THUMB_W; ++x) {
                    int sum[3] = {};
                    for (int k = 0; k < 9; ++k) {
                        int sx = std::min(s.w - 1, (x * 3 + k % 3) * s.w / (THUMB_W * 3)), sy = std::min(s.h - 1, (y * 3 + k / 3) * s.h / (THUMB_H * 3));
                        auto const* px = s.bgra.data() + (static_cast<size_t>(s.h - 1 - sy) * static_cast<size_t>(s.w) + static_cast<size_t>(sx)) * 4;
                        for (int c = 0; c < 3; ++c) sum[c] += px[2 - c];
                    }
                    for (int c = 0; c < 3; ++c) out[(static_cast<size_t>(y) * THUMB_W + static_cast<size_t>(x)) * 3 + static_cast<size_t>(c)] = static_cast<uint8_t>(sum[c] / 9);
                }
            }
        }

        // the encoded picture copied + the new sound = the finished file
        bool join(Job& j, audio::Mixer const& mix, std::string& why) {
            IMFSourceReader* reader = nullptr;
            IMFSinkWriter* writer = nullptr;
            IMFMediaType* native = nullptr;
            IMFMediaType* aac = nullptr;
            IMFMediaType* pcm = nullptr;
            IMFAttributes* attrs = nullptr;
            auto clean = [&](bool ok, char const* text) {
                if (text) why = text;
                enc::releaseCom(attrs);
                enc::releaseCom(aac);
                enc::releaseCom(pcm);
                enc::releaseCom(native);
                enc::releaseCom(writer);
                enc::releaseCom(reader);
                return ok;
            };
            if (FAILED(MFCreateSourceReaderFromURL(j.work.c_str(), nullptr, &reader)) || !reader) return clean(false, "the recorded picture could not be opened again");
            constexpr auto VIDEO = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
            reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
            reader->SetStreamSelection(VIDEO, TRUE);
            if (FAILED(reader->GetNativeMediaType(VIDEO, 0, &native)) || !native) return clean(false, "the recorded picture has no video in it");
            MFCreateAttributes(&attrs, 1);
            attrs->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);   // (sound and picture come in turns here: neither may hold the other)
            if (FAILED(MFCreateSinkWriterFromURL(j.file.c_str(), nullptr, attrs, &writer))) return clean(false, "the video file could not be made (is the disk full, or the folder gone?)");
            DWORD video = 0, sound = 0;
            if (FAILED(writer->AddStream(native, &video)) || FAILED(writer->SetInputMediaType(video, native, nullptr))) return clean(false, "the picture could not be copied");
            auto rate = static_cast<UINT32>(mix.rate);
            MFCreateMediaType(&aac);
            aac->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            aac->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
            aac->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            aac->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
            aac->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            aac->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
            MFCreateMediaType(&pcm);
            pcm->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            pcm->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
            pcm->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            pcm->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
            pcm->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * 4);
            if (FAILED(writer->AddStream(aac, &sound)) || FAILED(writer->SetInputMediaType(sound, pcm, nullptr))) return clean(false, "Windows' sound encoder refused the sound");
            if (FAILED(writer->BeginWriting())) return clean(false, "the video could not be started");
            auto total = static_cast<long long>(j.seconds * mix.rate);
            long long at = 0;
            bool ok = true;
            auto soundTo = [&](long long to) {
                to = std::min(to, total);
                while (ok && at < to) {
                    int n = static_cast<int>(std::min<long long>(mix.rate / 10, total - at));
                    IMFMediaBuffer* buffer = nullptr;
                    IMFSample* sample = nullptr;
                    auto bytes = static_cast<DWORD>(n * 4);
                    if (FAILED(MFCreateMemoryBuffer(bytes, &buffer))) {
                        ok = false;
                        return;
                    }
                    BYTE* data = nullptr;
                    buffer->Lock(&data, nullptr, nullptr);
                    mix.render(at, n, reinterpret_cast<int16_t*>(data));
                    buffer->Unlock();
                    buffer->SetCurrentLength(bytes);
                    MFCreateSample(&sample);
                    sample->AddBuffer(buffer);
                    sample->SetSampleTime(at * 10000000LL / mix.rate);
                    sample->SetSampleDuration(static_cast<LONGLONG>(n) * 10000000LL / mix.rate);
                    ok = SUCCEEDED(writer->WriteSample(sound, sample));
                    enc::releaseCom(sample);
                    enc::releaseCom(buffer);
                    at += n;
                }
            };
            while (ok) {
                DWORD flags = 0;
                LONGLONG time = 0;
                IMFSample* sample = nullptr;
                HRESULT hr = reader->ReadSample(VIDEO, 0, nullptr, &flags, &time, &sample);
                if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                    enc::releaseCom(sample);
                    break;
                }
                if (!sample) continue;
                soundTo((time + 5000000LL) * mix.rate / 10000000LL);
                ok = ok && SUCCEEDED(writer->WriteSample(video, sample));
                enc::releaseCom(sample);
                j.progress = 0.1f + 0.85f * static_cast<float>(std::clamp(static_cast<double>(time) / 1e7 / std::max(0.1, j.seconds), 0.0, 1.0));
            }
            soundTo(total);
            if (!ok) return clean(false, "the video could not be written (is the disk full?)");
            if (FAILED(writer->Finalize())) return clean(false, "the video could not be finished");
            return clean(true, nullptr);
        }

        void work(std::shared_ptr<Job> j) {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);   // (the game comes first)
            HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            MFStartup(MF_VERSION);
            enc::Config cfg;
            cfg.path = j->work.wstring();
            cfg.width = j->w;
            cfg.height = j->h;
            cfg.fps = j->fps;
            cfg.bitrateMbps = j->bitrate;
            IMFSinkWriter* writer = nullptr;
            DWORD video = 0, none = 0;
            enc::Info info;
            std::string why;
            bool ok = enc::open(cfg, writer, video, none, info, why);
            if (!ok) {   // without the graphics card's encoder
                enc::releaseCom(writer);
                cfg.hardware = false;
                ok = enc::open(cfg, writer, video, none, info, why);
            }
            enc::Workers pool(std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 4, 0, 4));
            auto buffers = std::make_shared<enc::BufferPool>();
            enc::Fit fit;
            size_t frameBytes = static_cast<size_t>(j->w) * static_cast<size_t>(j->h) * (info.nv12 ? 3 : 8) / 2;
            enc::PooledBuffer* before = nullptr;
            long long written = 0;   // the next picture's number
            std::vector<std::vector<uint8_t>> thumbs;
            double thumbEvery = 1.0, nextThumb = 0.4;
            auto put = [&](enc::PooledBuffer* buffer, long long index) {
                buffers->waitBelow(enc::IN_FLIGHT + 1, 3000);
                IMFSample* sample = nullptr;
                MFCreateSample(&sample);
                sample->AddBuffer(buffer);
                LONGLONG start = enc::frameTime(index, j->fps);
                sample->SetSampleTime(start);
                sample->SetSampleDuration(enc::frameTime(index + 1, j->fps) - start);
                if (FAILED(writer->WriteSample(video, sample))) {
                    ok = false;
                    why = "a picture could not be written (is the disk full?)";
                }
                enc::releaseCom(sample);
            };
            while (true) {
                Shot shot;
                bool have = false;
                {
                    std::unique_lock g(j->lock);
                    j->wake.wait(g, [&] { return !j->shots.empty() || j->finish; });
                    if (!j->shots.empty()) {
                        shot = std::move(j->shots.front());
                        j->shots.pop_front();
                        have = true;
                    }
                }
                if (!have) break;
                if (ok && shot.index >= written) {
                    while (ok && before && written < shot.index) put(before, written++);
                    written = shot.index;
                    if (fit.sw != shot.w || fit.sh != shot.h) fit = enc::makeFit(j->w, j->h, shot.w, shot.h);
                    enc::Picture pic { shot.bgra.data(), shot.w, shot.h, true };
                    auto* buffer = enc::PooledBuffer::create(buffers, frameBytes);
                    if (info.nv12) enc::toNv12(pic, fit, 256, buffer->data(), pool);
                    else enc::toRgb32(pic, fit, 256, buffer->data(), pool);
                    buffer->SetCurrentLength(static_cast<DWORD>(frameBytes));
                    put(buffer, written++);
                    if (before) before->Release();
                    before = buffer;
                    if (double t = static_cast<double>(shot.index) / j->fps; t >= nextThumb) {
                        thumbs.emplace_back();
                        thumb(shot, thumbs.back());
                        if (thumbs.size() >= 24) {
                            for (size_t i = 0; i < 12; ++i) thumbs[i] = std::move(thumbs[i * 2]);
                            thumbs.resize(12);
                            thumbEvery *= 2.0;
                        }
                        nextThumb = t + thumbEvery;
                    }
                }
                std::lock_guard g(j->lock);
                if (!ok) {
                    j->failed = true;
                    j->error = why;
                }
                if (j->spare.size() < 6) j->spare.push_back(std::move(shot.bgra));
            }
            // the picture stays until the sound ends
            auto frames = static_cast<long long>(j->seconds * j->fps);
            while (ok && before && written < frames) put(before, written++);
            if (before) before->Release();
            if (ok && written == 0) {
                ok = false;
                why = "no picture was recorded";
            }
            if (writer) {
                if (ok && FAILED(writer->Finalize())) {
                    ok = false;
                    why = "the recorded picture could not be finished";
                }
                enc::releaseCom(writer);
            }
            j->progress = 0.05f;
            audio::Mixer mix(j->game, j->mic);
            mix.rate = j->game.rate == 44100 && j->game.size() ? 44100 : 48000;
            mix.gameVolume = static_cast<float>(j->with.gameVolume) / 100.f;
            mix.micVolume = static_cast<float>(j->with.micVolume) / 100.f;
            mix.voice = j->with.voice;
            mix.clickMs = j->with.clickMs;
            mix.gameDelay = j->gameDelay;
            for (int down = 0; down < 2; ++down) mix.spare[down] = std::move(j->clear[down]);
            if (ok) {
                mix.prepare(j->clicks);
                j->progress = 0.1f;
                ok = join(*j, mix, why);
            }
            MFShutdown();
            if (SUCCEEDED(co)) CoUninitialize();
            std::error_code ec;
            std::filesystem::remove(j->work, ec);
            if (!ok) std::filesystem::remove(j->file, ec);
            Saved card;
            if (ok) {
                auto const& r = mix.report;
                card.file = j->file;
                card.name = j->level;
                card.seconds = static_cast<float>(j->seconds);
                card.clicks = static_cast<int>(std::count_if(j->clicks.begin(), j->clicks.end(), [](audio::Click const& c) { return c.down && !c.made; }));   // (you count presses)
                card.found = r.found;
                card.moved = static_cast<int>(std::count_if(j->clicks.begin(), j->clicks.end(), [](audio::Click const& c) { return c.down && c.del - c.raw > 0.0015; }));
                card.averageMs = static_cast<float>(r.averageMs);
                card.biggestMs = static_cast<float>(r.biggestMs);
                card.w = j->w;
                card.h = j->h;
                card.fps = j->fps;
                card.when = static_cast<int64_t>(std::time(nullptr));
                size_t n = std::min<size_t>(thumbs.size(), 12);
                card.thumbs = static_cast<int>(n);
                for (size_t i = 0; i < n; ++i) {
                    auto const& t = thumbs[i * thumbs.size() / n];
                    card.strip.insert(card.strip.end(), t.begin(), t.end());
                }
                writeCard(card);
            }
            j->progress = 1.f;
            std::string log = fmt::format("{:.1f} s, {}x{} at {} FPS, {} ({}), {} pictures, {} too late, {} missed | copying a picture {:.2f} ms, {:.2f} at most | {} clicks, {} on the mic ({} at the second look), {} too soft and placed by the clock, {} not really heard and given a clear sound ({} of them your own), {} sounds of no click taken out, {} shared a sound, {} in fast spam, {} no finger made and given a sound, {} moved, mic {:.1f} ms late, longest wait {:.1f} ms | mic: {}",
                j->seconds, j->w, j->h, j->fps, info.encoder, info.gpu ? "graphics card" : "processor", written, j->late, j->missed, j->copies ? j->copyMs / j->copies : 0.0, j->copyMost,
                mix.report.clicks, mix.report.found, mix.report.again, mix.report.byClock, mix.report.borrowed, mix.report.own, mix.report.loose, mix.report.merged, mix.report.spam, mix.report.filled, mix.report.moved, mix.report.latencyMs, mix.report.biggestMs,
                mix.report.micSeconds < 0.5 ? std::string("none") : fmt::format("{:.0f} s, loudest {:.1f} %{}", mix.report.micSeconds, mix.report.micLoudest * 100.0, mix.report.micLoudest < 0.004 ? " (silent: muted?)" : ""));
            geode::queueInMainThread([ok, why, log, file = j->file, clicksThere = mix.report.clicks, missing = mix.report.borrowed] {
                listRead = false;
                job.reset();
                go(State::Idle);
                error = ok ? "" : why;
                log::info("clip: {} | {}", ok ? "saved" : "failed: " + why, log);
                say("CLIP: {} | {}", ok ? "saved " + utf8(file.filename()) : "failed: " + why, log);
                if (!ok) ::synca::notify(fmt::format("{} {}", synca::trText("No video:"), why), NotificationIcon::Error, 5.f);
                else if (missing > 4 && missing * 3 > clicksThere)
                    ::synca::notify(synca::trText("Video saved. Your microphone missed many clicks: they got a clear click sound."), NotificationIcon::Warning, 5.f);
                else ::synca::notify(synca::trText("Video saved. It is on the Click Sync page."), NotificationIcon::Success, 4.f);
            });
            j->done = true;
        }

        std::string cleanName(std::string const& name) {
            std::string out;
            for (char c : name) {
                auto u = static_cast<unsigned char>(c);
                if (std::isalnum(u) || c == ' ' || c == '-' || c == '_') out.push_back(c);
            }
            return out.empty() ? std::string("level") : out;
        }

        void begin(PlayLayer* layer) {
            auto size = CCEGLView::get()->getFrameSize();
            int w = static_cast<int>(size.width), h = static_cast<int>(size.height);
            if (w < 16 || h < 16) return;   // (minimized: the next frame tries again)
            static constexpr int HEIGHT[4] = { 720, 1080, 1440, 100000 };
            int want = HEIGHT[std::clamp(settings.size, 0, 3)];
            if (h > want) {
                w = static_cast<int>(std::lround(static_cast<double>(w) * want / h));
                h = want;
            }
            w = std::max(16, w & ~1);
            h = std::max(16, h & ~1);
            auto j = std::make_shared<Job>();
            j->w = w;
            j->h = h;
            j->fps = std::clamp(settings.fps, 30, 120);
            if (!enc::h264Fits(w, h, j->fps)) j->fps = 60;
            static constexpr double BITS[3] = { 0.09, 0.16, 0.28 };   // per point and picture
            j->bitrate = std::clamp(static_cast<int>(BITS[std::clamp(settings.quality, 0, 2)] * w * h * j->fps / 1e6 + 0.5), 4, 120);
            j->with = settings;
            j->level = layer && layer->m_level ? std::string(layer->m_level->m_levelName) : std::string("level");
            auto now = std::time(nullptr);
            std::tm local {};
            localtime_s(&local, &now);
            auto name = fmt::format("{} {:04}-{:02}-{:02} {:02}-{:02}-{:02}", cleanName(j->level), local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
            j->file = render::folder() / (name + " clicks.mp4");
            j->work = sub("work") / (name + ".mp4");
            int rate = 48000;
            if (auto* sys = gameSystem()) {
                FMOD_SPEAKERMODE mode;
                int raw = 0, blocks = 0;
                unsigned block = 0;
                sys->getSoftwareFormat(&rate, &mode, &raw);
                if (sys->getDSPBufferSize(&block, &blocks) == FMOD_OK && rate > 0) j->gameDelay = std::clamp((blocks - 1.5) * block / rate, 0.0, 0.2);
            }
            j->game.start(2, rate > 8000 ? rate : 48000);
            j->mic.start(1, 48000);
            clicks.clear();
            waiting.clear();
            lastIndex = -1;
            noBlit = false;
            j->origin = Clock::now();
            job = j;
            {
                std::lock_guard g(tapLock);
                tapJob = j;
            }
            addTap();
            std::thread(work, j).detach();
            error.clear();
            go(State::Recording);
            say("CLIP: recording {} ({}x{}, {} FPS, {} Mbit/s, sound {} Hz heard {:.0f} ms late, microphone: {})", utf8(j->file.filename()), w, h, j->fps, j->bitrate, rate, j->gameDelay * 1000.0,
                clicksync::micRunning() ? clicksync::micNow() : "none");
        }

        void stop() {
            if (st != State::Recording || !job) return;
            auto j = job;
            j->seconds = since(j->origin);
            // (pictures still on their way from the graphics card are left out: waiting for them held the game up; the last one stays instead)
            removeTap();
            clicksync::hold(false);
            freeGpu();
            if (j->with.mic || j->mic.size() > 0) {
                int rate = j->game.rate == 44100 && j->game.size() ? 44100 : 48000;   // (the mixer's)
                for (int down = 0; down < 2; ++down) j->clear[down] = clicksync::clearClicks(down == 1, rate);
            }
            {
                std::lock_guard g(j->lock);
                j->clicks = clicks;
                j->finish = true;
            }
            j->wake.notify_all();
            before = clicks;
            clicks.clear();
            waiting.clear();
            go(State::Making);
        }

        // ---- the small sign: drawn after the picture was taken, so the video never has it
        Ref<CCNode> badge;
        CCDrawNode* badgeDraw = nullptr;
        CCLabelBMFont* badgeText = nullptr;
        HGLRC badgeContext = nullptr;

        void drawBadge() {
            if (!settings.badge || st == State::Idle || menuIsOpen()) return;
            if (!badge || badgeContext != wglGetCurrentContext()) {
                badgeContext = wglGetCurrentContext();
                badge = CCNode::create();
                badgeDraw = CCDrawNode::create();
                badge->addChild(badgeDraw);
                badgeText = CCLabelBMFont::create(" ", synca::fontDisplay());
                badgeText->setAnchorPoint({ 0.f, 0.5f });
                badgeText->setPosition({ 13.f, 0.f });
                badge->addChild(badgeText, 1);
            }
            auto win = CCDirector::get()->getWinSize();
            float t = static_cast<float>(std::fmod(std::chrono::duration<double>(Clock::now().time_since_epoch()).count(), 1000.0));
            float beat = 0.5f + 0.5f * std::sin(t * 4.2f);
            badge->setPosition({ 12.f, win.height - 13.f });
            std::string text;
            if (st == State::Recording) {
                int s = static_cast<int>(seconds());
                text = fmt::format("{}:{:02}", s / 60, s % 60);
            }
            else if (st == State::Armed) text = synca::trText("Open a level");
            else text = fmt::format("{:.0f}%", progress() * 100.f);
            if (text != badgeText->getString()) badgeText->setString(text.c_str());
            badgeText->setScale(0.36f);
            badgeText->setColor({ 255, 240, 250 });
            badgeDraw->clear();
            std::array<CCPoint, 6> hex;
            auto shape = [&](float r) {
                for (size_t i = 0; i < 6; ++i) {
                    float a = 3.14159265f / 6.f + static_cast<float>(i) * 3.14159265f / 3.f;
                    hex[i] = CCPoint(std::cos(a) * r, std::sin(a) * r);
                }
            };
            ccColor4F none { 0.f, 0.f, 0.f, 0.f };
            float wide = 18.f + badgeText->getScaledContentSize().width;
            badgeDraw->drawRect({ -8.f, -7.5f }, { wide, 7.5f }, { 0.f, 0.f, 0.f, 0.42f }, 0.f, none);
            if (st == State::Recording) {
                shape(5.6f + 1.4f * beat);
                badgeDraw->drawPolygon(hex.data(), 6, { 0.5f * (1.f - beat), 0.05f, 0.2f * (1.f - beat), 0.5f * (1.f - beat) }, 0.f, none);
                shape(4.6f);
                badgeDraw->drawPolygon(hex.data(), 6, { 1.f, 0.16f, 0.42f, 1.f }, 0.f, none);
                // how loud the microphone is
                if (clicksync::micRunning()) {
                    float lit = std::sqrt(std::clamp(clicksync::micLevel(), 0.f, 1.f));
                    badgeDraw->drawRect({ -6.f, -7.f }, { -6.f + (wide + 4.f) * lit, -5.8f }, { 1.f, 0.45f, 0.8f, 1.f }, 0.f, none);
                }
            }
            else {
                shape(4.6f);
                badgeDraw->drawPolygon(hex.data(), 6, none, 0.9f, { 1.f, 0.35f, 0.7f, 1.f });
                if (st == State::Making) badgeDraw->drawRect({ -6.f, -7.f }, { -6.f + (wide + 4.f) * progress(), -5.8f }, { 1.f, 0.45f, 0.8f, 1.f }, 0.f, none);
                else {
                    shape(1.f + 1.8f * beat);
                    badgeDraw->drawPolygon(hex.data(), 6, { 1.f, 0.35f, 0.7f, 1.f }, 0.f, none);
                }
            }
            badge->visit();
        }
#endif
    }

    bool works() {
#ifdef _WIN32
        return true;
#else
        return false;
#endif
    }

    void load() {
        auto* mod = Mod::get();
        auto number = [&](char const* key, int def, int lo, int hi) { return std::clamp(static_cast<int>(mod->getSavedValue<int64_t>(key, def)), lo, hi); };
        settings.size = number("clip-size", 1, 0, 3);
        settings.fps = number("clip-fps", 60, 30, 120);
        settings.quality = number("clip-quality", 1, 0, 2);
        settings.minutes = number("clip-minutes", 20, 1, 60);
        settings.micVolume = number("clip-mic-volume", 100, 0, 300);
        settings.gameVolume = number("clip-game-volume", 100, 0, 150);
        settings.clickMs = number("clip-click-ms", 110, 40, 300);
        settings.mic = mod->getSavedValue<bool>("clip-mic", true);
        settings.voice = mod->getSavedValue<bool>("clip-voice", true);
        settings.stopOnLeave = mod->getSavedValue<bool>("clip-stop-leave", false);
        settings.badge = mod->getSavedValue<bool>("clip-badge", true);
        static bool first = true;
        if (first) {   // what a crash left behind (only half a picture, no sound)
            first = false;
            std::error_code ec;
            for (auto const& e : std::filesystem::directory_iterator(sub("work"), ec)) if (e.path().extension() == ".mp4") std::filesystem::remove(e.path(), ec);
        }
    }

    State state() { return st; }
    int version() { return changes; }
    std::string lastError() { return error; }
    float progress() { return job ? job->progress.load() : 0.f; }

    float seconds() {
        if (!job) return 0.f;
        return static_cast<float>(st == State::Recording ? since(job->origin) : job->seconds);
    }

    void toggle() {
#ifdef _WIN32
        switch (st) {
            case State::Making:
                ::synca::notify(synca::trText("Your last video is still being made."), NotificationIcon::Info, 2.5f);
                return;
            case State::Armed:
                clicksync::hold(false);
                go(State::Idle);
                ::synca::notify(synca::trText("Recording cancelled."), NotificationIcon::Info, 2.f);
                return;
            case State::Recording:
                stop();
                playUiSound("synca-ui-off.wav");
                return;
            case State::Idle: break;
        }
        if (render::active() || render::armed()) {
            ::synca::notify(synca::trText("Stop the render of the macro window first."), NotificationIcon::Warning, 3.f);
            return;
        }
        load();
        error.clear();
        openMic();
        go(State::Armed);
        if (!GameManager::get()->m_playLayer) {
            playUiSound("synca-ui-on.wav");
            ::synca::notify(synca::trText("Ready: the next level you open is recorded. The same key stops it."), NotificationIcon::Success, 3.f);
        }
#else
        ::synca::notify(synca::trText("The recorder works on Windows only."), NotificationIcon::Warning, 3.f);
#endif
    }

    std::vector<Saved> const& saved() {
        if (listRead) return list;
        listRead = true;
        list.clear();
        std::error_code ec;
        for (auto const& e : std::filesystem::directory_iterator(sub("info"), ec)) {
            if (e.path().extension() != ".clip") continue;
            Saved s;
            if (readCard(e.path(), s)) list.push_back(std::move(s));
        }
        std::sort(list.begin(), list.end(), [](Saved const& a, Saved const& b) { return a.when > b.when; });
        if (list.size() > 30) list.resize(30);
        return list;
    }

    void play(std::filesystem::path const& file) {
#ifdef _WIN32
        ShellExecuteW(nullptr, L"open", file.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
        (void)file;
#endif
    }

    void openFolder() { render::openFolder(); }

    void feedMic(float const* pcm, size_t frames, int rate, Clock::time_point end) {
        std::shared_ptr<Job> j;
        {
            std::lock_guard g(tapLock);
            j = tapJob;
        }
        if (!j) return;
        if (j->mic.size() == 0) j->mic.start(1, rate);
        double now = std::chrono::duration<double>(end - j->origin).count();
        if (now > 0.0) j->mic.add(pcm, frames, now);
    }

    std::vector<audio::Click> const& lastClicks() { return before; }

    void onRaw(bool down, bool p2) {
        if (st != State::Recording || !job) return;
        waiting.push_back({ down, p2, clicks.size() });
        clicks.push_back({ down, since(job->origin), -1.0, false, p2 });
        if (waiting.size() > 128) waiting.pop_front();
    }

    void onTaken(bool down, bool p2, bool byGame) {
        if (st != State::Recording || !job) return;
        double now = since(job->origin);
        while (!waiting.empty() && now - clicks[waiting.front().at].raw > 0.5) waiting.pop_front();   // (the game never took it)
        for (bool side : { p2, !p2 }) {
            auto it = std::find_if(waiting.begin(), waiting.end(), [&](Waiting const& w) { return w.down == down && w.p2 == side; });
            if (it == waiting.end()) continue;
            clicks[it->at].del = now;
            waiting.erase(it);
            return;
        }
        if (!byGame) clicks.push_back({ down, now, now, true, p2 });   // v1.0.22 (which of them get a sound: audio::fillers)
    }

    void onQuit() {
#ifdef _WIN32
        if (st == State::Recording && settings.stopOnLeave) stop();
#endif
    }

    void closing() {
#ifdef _WIN32
        auto j = job;
        if (!j) return;
        stop();
        for (int i = 0; i < 400 && !j->done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));   // (20 s at most)
#endif
    }

    void frameTick() {
#ifdef _WIN32
        if (st == State::Idle) return;
        checkMic();
        if (st == State::Armed) {
            if (auto* layer = GameManager::get()->m_playLayer; layer && !menuIsOpen()) begin(layer);
        }
        if (st == State::Recording && job) {
            bool failed = false;
            {
                std::lock_guard g(job->lock);
                failed = job->failed;
            }
            if (failed || since(job->origin) > settings.minutes * 60.0) stop();
            else capture();
        }
        drawBadge();
#endif
    }
}

$on_mod(Loaded) {
    synca::clip::load();
    listenForKeybindSettingPresses("bind-clip-record", [](Keybind const&, bool down, bool repeat, double) {
        // (not while you type into a text field, and not in the path editor)
        bool picking = (synca::clip::pickingKey && synca::menuIsOpen()) || std::chrono::steady_clock::now() - synca::clip::pickedAt < std::chrono::milliseconds(300);
        if (down && !repeat && !picking && !synca::mc::editorOpen() && !CCIMEDispatcher::sharedDispatcher()->hasDelegate()) synca::clip::toggle();
        return false;
    });
}
