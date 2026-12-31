#ifdef _WIN32
#include "render_encoder.hpp"
#include <psapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <shobjidl.h>
#pragma comment(lib, "pdh.lib")
#endif
#include "macro.hpp"
#include "macro_session.hpp"
#include "render.hpp"
#include "clip_recorder.hpp"

#include <Geode/modify/CCEGLView.hpp>
#include <Geode/fmod/fmod.hpp>
#include <Geode/utils/file.hpp>
#include <array>
#include <atomic>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <mutex>
#include <thread>

// THE INTERNAL RECORDER (v1.62.0). See render.hpp; the encoder core is render_encoder.hpp.
//
// WHY IT GOT SLOWER AND SLOWER BEFORE: the sound was taken live from FMOD in real time while the picture moved 1 / FPS per frame. A render
// slower than real time made the sound run ahead of the picture; Media Foundation's writer keeps samples to interleave the two streams, so
// it held more and more of them (memory, then time) and the render crawled. Now every frame carries the game's level time and the encoder
// lays exactly one frame's worth of the decoded song under it: both streams advance together, nothing piles up.
//
// THE PICTURE: read with glReadPixels into one of two pixel buffers on the GPU (asynchronous: the copy to memory happens a frame later,
// when the GPU is done), in BGRA, then converted to NV12 on the encoder's thread pool. Frame memory is reused. The queue holds at most 6
// frames; the game waits when it is full (it can never grow). A frame that cannot be read is counted as dropped and shown, never hidden.
//
// MEASURED: capture (GPU to memory), wait (the game waiting for the encoder), convert (to NV12), encode (Media Foundation): p50 / p95 / p99
// over the last 600 frames; frames rendered and encoded per second; the queue; the process's memory and CPU; the GPU's 3D and video-encode
// engines (Windows' GPU counters, for this process).

namespace synca::render {

    namespace {
        struct Frame {
            std::vector<uint8_t> bgra;   // bottom-up BGRA, srcW x srcH (the window's own size)
            int srcW = 0, srcH = 0;
            int index = 0;
            float bright = 1.f;
            double songTime = 0.0;       // where in the song this frame starts (the game's level time + the song's offset)
            bool free = false;           // after the level's end: the sound just runs on (the level's own time may stop)
        };

        struct Job {
            std::mutex lock;
            std::condition_variable wake;
            std::deque<Frame> frames;
            std::vector<std::vector<uint8_t>> spare;   // frame buffers handed back by the encoder
            std::vector<int16_t> pcm;                  // live sound (mode 2), stereo interleaved
            bool finish = false;
            bool failed = false;
            bool discard = false;
            bool opened = false;                       // the writer is open (info is filled)
            std::string error;
            int width = 1920, height = 1080, fps = 60, bitrate = 40, quality = 0;
            bool hevc = false;
            bool hardware = true;
            int audioMode = 1;
            int sampleRate = 0;                        // 0 = no sound
            std::vector<int16_t> song;                 // the decoded song (mode 1), stereo interleaved at sampleRate
            std::filesystem::path path;
            int written = 0;
#ifdef _WIN32
            enc::Info info;
#endif
        };

        struct Stats {
            std::mutex lock;
            std::deque<float> capture, wait, convert, encode;
            long long rendered = 0, encoded = 0, dropped = 0;
            size_t peakQueue = 0;
            std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

            void add(std::deque<float>& d, float v) {
                d.push_back(v);
                if (d.size() > 600) d.pop_front();
            }

            void reset() {
                capture.clear();
                wait.clear();
                convert.clear();
                encode.clear();
                rendered = encoded = dropped = 0;
                peakQueue = 0;
                started = std::chrono::steady_clock::now();
            }
        };

        // never destroyed: the encoding thread may still be finishing when the game closes
        Stats& stats() {
            static auto* s = new Stats();
            return *s;
        }

        std::shared_ptr<Job> job;
        std::mutex soundLock;              // the live sound tap runs on FMOD's thread
        std::shared_ptr<Job> soundJob;
        bool isActive = false;
        bool isArmed = false;
        int frameIndex = 0;
        int endAt = -1;
        int fadeOutFrom = -1;
        double keepInterval = 0.0;
        bool pacedFast = false;            // the frame limit is lifted (fast mode, not paused)
        bool fastRun = false;              // this render runs fast
        int keepSwap = -1;                 // the swap interval (vsync) before the render; -1 = not changed
        double songOffset = 0.0;
        std::string lastStatus = "Not rendering.";
        std::string lastProbe;
        std::string lastSummary;
        std::string lastLoad;

        std::atomic<int> gpu3d { -1 };
        std::atomic<int> gpuEncode { -1 };
        std::shared_ptr<std::atomic<bool>> gpuRun;

        char const* presetName(int preset) {
            switch (preset) {
                case 1: return "1080p";
                case 2: return "1440p";
                case 3: return "4K";
                case 4: return "8K";
                default: return "window size";
            }
        }

        void windowPixels(int& w, int& h) {
            auto size = CCEGLView::get()->getFrameSize();
            w = static_cast<int>(size.width);
            h = static_cast<int>(size.height);
        }

        void sizeOf(int preset, int& w, int& h) {
            switch (preset) {
                case 1: w = 1920; h = 1080; break;
                case 2: w = 2560; h = 1440; break;
                case 3: w = 3840; h = 2160; break;
                case 4: w = 7680; h = 4320; break;
                default: windowPixels(w, h); break;
            }
            w = std::max(16, w & ~1);   // the encoders want even sizes
            h = std::max(16, h & ~1);
        }

        std::string percentiles(std::deque<float> const& d) {
            if (d.empty()) return "-";
            std::vector<float> v(d.begin(), d.end());
            auto at = [&](double q) {
                size_t i = std::min(v.size() - 1, static_cast<size_t>(q * static_cast<double>(v.size() - 1) + 0.5));
                std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(i), v.end());
                return v[i];
            };
            return fmt::format("{:.1f}/{:.1f}/{:.1f}", at(0.5), at(0.95), at(0.99));
        }

        std::string cleanName(std::string const& name) {
            std::string out;
            for (char c : name) {
                unsigned char u = static_cast<unsigned char>(c);
                if (std::isalnum(u) || c == ' ' || c == '-' || c == '_') out.push_back(c);
            }
            return out.empty() ? std::string("level") : out;
        }

        std::string utf8(std::filesystem::path const& p) {
            auto s = p.u8string();
            return std::string(s.begin(), s.end());
        }

        std::filesystem::path fromUtf8(std::string const& s) {
            return std::filesystem::path(std::u8string(s.begin(), s.end()));
        }

#ifdef _WIN32
        // ---- what this PC has (asked once, on a thread of its own with its own COM)
        enc::Encoders const& encoders() {
            static enc::Encoders e;
            static bool checked = false;
            if (checked) return e;
            checked = true;
            std::thread([] {
                HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                if (SUCCEEDED(MFStartup(MF_VERSION))) {
                    e = enc::scanEncoders();
                    MFShutdown();
                }
                if (SUCCEEDED(co)) CoUninitialize();
            }).join();
            return e;
        }

        bool wantHevc(int w, int h, int fps) {
            if (settings.codec == 1) return false;
            if (settings.codec == 2) return true;
            if (enc::h264Fits(w, h, fps)) return false;
            return encoders().hevc;   // past H.264's limits: HEVC when there is one (else H.264 out of spec; TEST says if it works)
        }

        bool canEncode(int w, int h, bool hevc, std::string& why) {
            auto const& e = encoders();
            if (hevc && !e.hevc) {
                why = "this PC has no HEVC encoder (a GPU driver or Windows' HEVC extension brings one): choose H.264 and 4K or less";
                return false;
            }
            if (!hevc && !e.h264) {
                why = "Windows' H.264 encoder was not found on this PC";
                return false;
            }
            if (!hevc && (w > 4096 || h > 2304)) {
                why = fmt::format("{}x{} is past what H.264 takes (4096 x 2304): it needs HEVC", w, h);
                return false;
            }
            return true;
        }

        // ---- the GPU's pixel buffers (asynchronous read back); the functions come from the driver
        namespace gl {
            using GenBuffers = void(APIENTRY*)(GLsizei, GLuint*);
            using BindBuffer = void(APIENTRY*)(GLenum, GLuint);
            using BufferData = void(APIENTRY*)(GLenum, ptrdiff_t, void const*, GLenum);
            using MapBuffer = void*(APIENTRY*)(GLenum, GLenum);
            using UnmapBuffer = GLboolean(APIENTRY*)(GLenum);
            using DeleteBuffers = void(APIENTRY*)(GLsizei, GLuint const*);
            using BindFramebuffer = void(APIENTRY*)(GLenum, GLuint);
            using SwapIntervalSet = BOOL(WINAPI*)(int);
            using SwapIntervalGet = int(WINAPI*)();
            constexpr GLenum PIXEL_PACK_BUFFER = 0x88EB;
            constexpr GLenum STREAM_READ = 0x88E1;
            constexpr GLenum READ_ONLY = 0x88B8;
            constexpr GLenum BGRA = 0x80E1;
            constexpr GLenum READ_FRAMEBUFFER = 0x8CA8;
            constexpr GLenum READ_FRAMEBUFFER_BINDING = 0x8CAA;

            struct Fns {
                GenBuffers gen = nullptr;
                BindBuffer bind = nullptr;
                BufferData data = nullptr;
                MapBuffer map = nullptr;
                UnmapBuffer unmap = nullptr;
                DeleteBuffers del = nullptr;
                BindFramebuffer bindFb = nullptr;
                SwapIntervalSet swapSet = nullptr;
                SwapIntervalGet swapGet = nullptr;
                bool ok = false;
                bool loaded = false;
            };

            Fns& fns() {
                static Fns f;
                if (!f.loaded) {
                    f.loaded = true;
                    f.gen = reinterpret_cast<GenBuffers>(wglGetProcAddress("glGenBuffers"));
                    f.bind = reinterpret_cast<BindBuffer>(wglGetProcAddress("glBindBuffer"));
                    f.data = reinterpret_cast<BufferData>(wglGetProcAddress("glBufferData"));
                    f.map = reinterpret_cast<MapBuffer>(wglGetProcAddress("glMapBuffer"));
                    f.unmap = reinterpret_cast<UnmapBuffer>(wglGetProcAddress("glUnmapBuffer"));
                    f.del = reinterpret_cast<DeleteBuffers>(wglGetProcAddress("glDeleteBuffers"));
                    f.bindFb = reinterpret_cast<BindFramebuffer>(wglGetProcAddress("glBindFramebuffer"));
                    f.swapSet = reinterpret_cast<SwapIntervalSet>(wglGetProcAddress("wglSwapIntervalEXT"));
                    f.swapGet = reinterpret_cast<SwapIntervalGet>(wglGetProcAddress("wglGetSwapIntervalEXT"));
                    f.ok = f.gen && f.bind && f.data && f.map && f.unmap && f.del;
                }
                return f;
            }
        }

        struct Pbo {
            GLuint id = 0;
            size_t bytes = 0;
            bool pending = false;
            Frame meta;   // the frame's numbers (its pixels are still on the GPU)
        };
        std::array<Pbo, 2> pbos;
        int pboNext = 0;
        bool pboBroken = false;

        void freePbos() {
            auto& f = gl::fns();
            for (auto& p : pbos) {
                if (p.id && f.ok) f.del(1, &p.id);
                p = {};
            }
            pboNext = 0;
        }

        // the finished picture of the window (the back buffer of the default framebuffer) into dst, or into the bound pixel buffer
        void readPixels(int w, int h, void* dst) {
            auto& f = gl::fns();
            GLint fb = 0, rb = 0;
            if (f.bindFb) {
                glGetIntegerv(gl::READ_FRAMEBUFFER_BINDING, &fb);
                if (fb) f.bindFb(gl::READ_FRAMEBUFFER, 0);
            }
            glGetIntegerv(GL_READ_BUFFER, &rb);
            if (rb != GL_BACK) glReadBuffer(GL_BACK);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, gl::BGRA, GL_UNSIGNED_BYTE, dst);
            if (rb != GL_BACK) glReadBuffer(static_cast<GLenum>(rb));
            if (fb && f.bindFb) f.bindFb(gl::READ_FRAMEBUFFER, static_cast<GLuint>(fb));
        }

        // the frame limit lifted (fast) or held to the video's FPS; vsync off while fast
        void pace(bool fast) {
            if (fast == pacedFast) return;
            pacedFast = fast;
            auto& f = gl::fns();
            if (fast) {
                CCDirector::get()->setAnimationInterval(1.0 / 2000.0);
                if (f.swapSet && f.swapGet) {
                    keepSwap = f.swapGet();
                    f.swapSet(0);
                }
            }
            else {
                if (f.swapSet && keepSwap >= 0) f.swapSet(keepSwap);
                keepSwap = -1;
                CCDirector::get()->setAnimationInterval(isActive && job ? 1.0 / job->fps : (keepInterval > 0.0 ? keepInterval : 1.0 / 60.0));
            }
        }

        // ---- the GPU's load for this process (Windows' "GPU Engine" counters), sampled once a second while rendering
        void startGpuMeter() {
            if (gpuRun) gpuRun->store(false);
            gpuRun = std::make_shared<std::atomic<bool>>(true);
            gpu3d = -1;
            gpuEncode = -1;
            std::thread([run = gpuRun] {
                Sleep(1500);   // the encoder's engine shows once it has started
                PDH_HQUERY query = nullptr;
                PDH_HCOUNTER counter = nullptr;
                if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS) return;
                if (PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &counter) != ERROR_SUCCESS) {
                    PdhCloseQuery(query);
                    return;
                }
                PdhCollectQueryData(query);
                std::wstring tag = L"pid_" + std::to_wstring(GetCurrentProcessId()) + L"_";
                int ticks = 0;
                while (run->load()) {
                    Sleep(100);
                    if (++ticks < 10) continue;
                    ticks = 0;
                    if (PdhCollectQueryData(query) != ERROR_SUCCESS) continue;
                    DWORD size = 0, count = 0;
                    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, nullptr) != PDH_MORE_DATA) continue;
                    std::vector<BYTE> buffer(size);
                    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
                    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, items) != ERROR_SUCCESS) continue;
                    double d3 = 0.0, encode = 0.0;
                    for (DWORD i = 0; i < count; ++i) {
                        std::wstring_view name(items[i].szName ? items[i].szName : L"");
                        if (name.find(tag) == std::wstring_view::npos || items[i].FmtValue.CStatus != ERROR_SUCCESS) continue;
                        double v = items[i].FmtValue.doubleValue;
                        if (name.find(L"engtype_3D") != std::wstring_view::npos) d3 += v;
                        else if (name.find(L"engtype_VideoEncode") != std::wstring_view::npos) encode += v;
                    }
                    gpu3d = static_cast<int>(std::lround(std::min(d3, 100.0)));
                    gpuEncode = static_cast<int>(std::lround(std::min(encode, 100.0)));
                }
                PdhCloseQuery(query);
            }).detach();
        }

        void stopGpuMeter() {
            if (gpuRun) gpuRun->store(false);
            gpuRun.reset();
        }

        // ---- the encoding thread: everything Media Foundation does happens here
        void encode(std::shared_ptr<Job> j) {
            HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            MFStartup(MF_VERSION);
            enc::Config cfg;
            cfg.path = j->path.wstring();
            cfg.width = j->width;
            cfg.height = j->height;
            cfg.fps = j->fps;
            cfg.bitrateMbps = j->bitrate;
            cfg.quality = j->quality;
            cfg.hevc = j->hevc;
            cfg.hardware = j->hardware;
            cfg.sampleRate = j->sampleRate;
            IMFSinkWriter* writer = nullptr;
            DWORD video = 0, audio = 0;
            enc::Info info;
            std::string error;
            bool ok = enc::open(cfg, writer, video, audio, info, error);
            {
                std::lock_guard g(j->lock);
                j->info = info;
                j->opened = ok;
                if (!ok) {
                    j->failed = true;
                    j->error = error;
                }
                if (!info.audio) j->sampleRate = 0;
            }
            j->wake.notify_all();
            int sampleRate = info.audio ? cfg.sampleRate : 0;
            enc::Workers pool(std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 2, 0, 11));
            auto buffers = std::make_shared<enc::BufferPool>();
            enc::Fit fit;
            size_t frameBytes = info.nv12 ? static_cast<size_t>(j->width) * static_cast<size_t>(j->height) * 3 / 2
                                          : static_cast<size_t>(j->width) * static_cast<size_t>(j->height) * 4;
            // the sound laid under the frames: exactly as long as the picture
            double samplesPerFrame = sampleRate > 0 ? static_cast<double>(sampleRate) / static_cast<double>(j->fps) : 0.0;
            long long audioWritten = 0;
            double songCursor = -1.0;
            std::deque<int16_t> live;   // live sound waiting (mode 2), at most 2 s
            std::vector<int16_t> chunk;
            auto writeAudio = [&](Frame const& frame) {
                if (!ok || sampleRate <= 0 || j->audioMode == 0) return;
                long long target = std::llround(static_cast<double>(frame.index + 1) * samplesPerFrame);
                long long count = target - audioWritten;
                if (count <= 0) return;
                chunk.assign(static_cast<size_t>(count) * 2, 0);
                float gain = std::clamp(frame.bright, 0.f, 1.f);
                if (j->audioMode == 1 && !j->song.empty()) {
                    // in step with the game's own level time; a death / restart jumps, everything else runs on without a seam
                    double ideal = frame.songTime * static_cast<double>(sampleRate);
                    bool jump = songCursor < 0.0
                        || (!frame.free && (ideal < songCursor - 0.2 * sampleRate || ideal > songCursor + 0.5 * sampleRate));
                    double start = jump ? std::round(ideal) : songCursor;
                    long long s0 = static_cast<long long>(start);
                    long long total = static_cast<long long>(j->song.size() / 2);
                    for (long long i = 0; i < count; ++i) {
                        long long s = s0 + i;
                        if (s < 0 || s >= total) continue;
                        chunk[static_cast<size_t>(i) * 2] = static_cast<int16_t>(j->song[static_cast<size_t>(s) * 2] * gain);
                        chunk[static_cast<size_t>(i) * 2 + 1] = static_cast<int16_t>(j->song[static_cast<size_t>(s) * 2 + 1] * gain);
                    }
                    songCursor = start + static_cast<double>(count);
                }
                else if (j->audioMode == 2) {
                    {
                        std::lock_guard g(j->lock);
                        live.insert(live.end(), j->pcm.begin(), j->pcm.end());
                        j->pcm.clear();
                    }
                    size_t keep = static_cast<size_t>(sampleRate) * 2 * 2;   // never more than 2 s waiting: no pile-up
                    while (live.size() > keep) live.pop_front();
                    for (long long i = 0; i < count * 2 && !live.empty(); ++i) {
                        chunk[static_cast<size_t>(i)] = static_cast<int16_t>(live.front() * gain);
                        live.pop_front();
                    }
                }
                IMFMediaBuffer* buffer = nullptr;
                IMFSample* sample = nullptr;
                DWORD bytes = static_cast<DWORD>(chunk.size() * sizeof(int16_t));
                if (SUCCEEDED(MFCreateMemoryBuffer(bytes, &buffer))) {
                    BYTE* data = nullptr;
                    buffer->Lock(&data, nullptr, nullptr);
                    std::memcpy(data, chunk.data(), bytes);
                    buffer->Unlock();
                    buffer->SetCurrentLength(bytes);
                    MFCreateSample(&sample);
                    sample->AddBuffer(buffer);
                    sample->SetSampleTime(audioWritten * 10000000LL / sampleRate);
                    sample->SetSampleDuration(target * 10000000LL / sampleRate - audioWritten * 10000000LL / sampleRate);
                    writer->WriteSample(audio, sample);
                }
                enc::releaseCom(sample);
                enc::releaseCom(buffer);
                audioWritten = target;
            };
            while (true) {
                Frame frame;
                bool have = false, done = false;
                {
                    std::unique_lock g(j->lock);
                    j->wake.wait(g, [&] { return !j->frames.empty() || j->finish; });
                    if (!j->frames.empty()) {
                        frame = std::move(j->frames.front());
                        j->frames.pop_front();
                        have = true;
                    }
                    done = j->finish && j->frames.empty() && !have;
                }
                j->wake.notify_all();
                if (ok && have) {
                    // room inside Media Foundation first (its own queue does not hold a fast producer back): this wait is the encoder's time
                    double held = buffers->waitBelow(enc::IN_FLIGHT, 3000);
                    auto t0 = std::chrono::steady_clock::now();
                    enc::Picture pic { frame.bgra.data(), frame.srcW, frame.srcH, true };
                    if (fit.sw != pic.w || fit.sh != pic.h || fit.W != j->width || fit.H != j->height) fit = enc::makeFit(j->width, j->height, pic.w, pic.h);
                    int k = static_cast<int>(std::clamp(frame.bright, 0.f, 1.f) * 256.f);
                    auto* buffer = enc::PooledBuffer::create(buffers, frameBytes);
                    if (info.nv12) enc::toNv12(pic, fit, k, buffer->data(), pool);
                    else enc::toRgb32(pic, fit, k, buffer->data(), pool);
                    buffer->SetCurrentLength(static_cast<DWORD>(frameBytes));
                    auto t1 = std::chrono::steady_clock::now();
                    IMFSample* sample = nullptr;
                    MFCreateSample(&sample);
                    sample->AddBuffer(buffer);
                    LONGLONG start = enc::frameTime(frame.index, j->fps);
                    sample->SetSampleTime(start);
                    sample->SetSampleDuration(enc::frameTime(frame.index + 1, j->fps) - start);
                    HRESULT hr = writer->WriteSample(video, sample);
                    auto t2 = std::chrono::steady_clock::now();
                    enc::releaseCom(sample);
                    buffer->Release();
                    if (FAILED(hr)) {
                        std::lock_guard g(j->lock);
                        j->failed = true;
                        j->error = fmt::format("a frame could not be written (0x{:08X})", static_cast<unsigned>(hr));
                        ok = false;
                    }
                    else {
                        std::lock_guard g(j->lock);
                        ++j->written;
                    }
                    {
                        auto& s = stats();
                        std::lock_guard g(s.lock);
                        s.add(s.convert, std::chrono::duration<float, std::milli>(t1 - t0).count());
                        s.add(s.encode, std::chrono::duration<float, std::milli>(t2 - t1).count() + static_cast<float>(held));
                        ++s.encoded;
                    }
                    writeAudio(frame);
                }
                if (have) {
                    // the frame's memory goes back to the game for a next frame
                    std::lock_guard g(j->lock);
                    if (j->spare.size() < 8) j->spare.push_back(std::move(frame.bgra));
                }
                if (done) break;
            }
            bool discard = false;
            {
                std::lock_guard g(j->lock);
                discard = j->discard;
            }
            if (writer) {
                if (ok && !discard) {
                    HRESULT hr = writer->Finalize();
                    if (FAILED(hr)) {
                        std::lock_guard g(j->lock);
                        j->failed = true;
                        j->error = fmt::format("the file could not be finished (0x{:08X})", static_cast<unsigned>(hr));
                    }
                }
                enc::releaseCom(writer);
            }
            MFShutdown();
            if (SUCCEEDED(co)) CoUninitialize();
            auto path = j->path;
            bool failed = false;
            std::string err;
            int written = 0;
            {
                std::lock_guard g(j->lock);
                failed = j->failed;
                err = j->error;
                written = j->written;
            }
            if (discard || (failed && written == 0)) {
                std::error_code ec;
                std::filesystem::remove(path, ec);
            }
            size_t made = 0;
            {
                std::lock_guard g(buffers->lock);
                made = buffers->made;
            }
            geode::queueInMainThread([path, failed, discard, err, written, made] {
                lastStatus = discard ? std::string("Render cancelled (the file was deleted).")
                    : failed ? "Render failed: " + err
                             : fmt::format("Saved {} ({} frames).", utf8(path.filename()), written);
                say("RENDER: {} (frame buffers allocated: {})", lastStatus, made);
                mc::postMessage(lastStatus);
            });
        }

        FMOD::DSP* dsp = nullptr;

        FMOD_RESULT F_CALL readSound(FMOD_DSP_STATE*, float* in, float* out, unsigned int length, int inChannels, int* outChannels) {
            int channels = std::max(1, inChannels);
            if (outChannels) *outChannels = inChannels;
            std::memcpy(out, in, sizeof(float) * length * static_cast<size_t>(channels));
            std::shared_ptr<Job> j;
            {
                std::lock_guard g(soundLock);
                j = soundJob;
            }
            if (!j || j->sampleRate <= 0 || j->audioMode != 2) return FMOD_OK;
            std::lock_guard g(j->lock);
            if (j->pcm.size() > static_cast<size_t>(j->sampleRate) * 4) return FMOD_OK;   // the encoder is far behind: drop, never pile up
            for (unsigned i = 0; i < length; ++i) {
                float l = in[static_cast<size_t>(i) * static_cast<size_t>(channels)];
                float r = channels > 1 ? in[static_cast<size_t>(i) * static_cast<size_t>(channels) + 1] : l;
                j->pcm.push_back(static_cast<int16_t>(std::clamp(l, -1.f, 1.f) * 32767.f));
                j->pcm.push_back(static_cast<int16_t>(std::clamp(r, -1.f, 1.f) * 32767.f));
            }
            return FMOD_OK;
        }

        int mixRate() {
            auto* fmod = FMODAudioEngine::sharedEngine();
            if (!fmod || !fmod->m_system) return 0;
            int rate = 0;
            FMOD_SPEAKERMODE mode;
            int raw = 0;
            if (fmod->m_system->getSoftwareFormat(&rate, &mode, &raw) != FMOD_OK) return 0;
            return rate == 44100 || rate == 48000 ? rate : 0;
        }

        void addSoundTap() {
            auto* fmod = FMODAudioEngine::sharedEngine();
            if (!fmod || !fmod->m_system || dsp) return;
            FMOD_DSP_DESCRIPTION desc {};
            desc.pluginsdkversion = FMOD_PLUGIN_SDK_VERSION;
            std::strncpy(desc.name, "synca render", sizeof(desc.name) - 1);
            desc.numinputbuffers = 1;
            desc.numoutputbuffers = 1;
            desc.read = readSound;
            if (fmod->m_system->createDSP(&desc, &dsp) != FMOD_OK) {
                dsp = nullptr;
                return;
            }
            FMOD::ChannelGroup* master = nullptr;
            if (fmod->m_system->getMasterChannelGroup(&master) == FMOD_OK && master) master->addDSP(FMOD_CHANNELCONTROL_DSP_TAIL, dsp);
        }

        void removeSoundTap() {
            if (!dsp) return;
            auto* fmod = FMODAudioEngine::sharedEngine();
            FMOD::ChannelGroup* master = nullptr;
            if (fmod && fmod->m_system && fmod->m_system->getMasterChannelGroup(&master) == FMOD_OK && master) master->removeDSP(dsp);
            dsp->release();
            dsp = nullptr;
        }

        // the level's song file, decoded by the game's own FMOD into 16-bit stereo at 44.1 or 48 kHz (false + the reason when it cannot)
        bool loadSong(PlayLayer* layer, std::vector<int16_t>& out, int& rate, std::string& why) {
            out.clear();
            rate = 0;
            auto* level = layer ? layer->m_level : nullptr;
            auto* fmod = FMODAudioEngine::sharedEngine();
            if (!level || !fmod || !fmod->m_system) {
                why = "no level / no sound system";
                return false;
            }
            std::string path;
            if (level->m_songID > 0) path = std::string(MusicDownloadManager::sharedState()->pathForSong(level->m_songID));
            else path = std::string(CCFileUtils::sharedFileUtils()->fullPathForFilename(LevelTools::getAudioFileName(level->m_audioTrack).c_str(), false));
            std::error_code ec;
            if (path.empty() || !(std::filesystem::exists(fromUtf8(path), ec) || std::filesystem::exists(std::filesystem::path(path), ec))) {
                why = "the song file is not on this PC (" + path + ")";
                return false;
            }
            FMOD::Sound* sound = nullptr;
            if (fmod->m_system->createSound(path.c_str(), FMOD_OPENONLY | FMOD_ACCURATETIME, nullptr, &sound) != FMOD_OK || !sound) {
                why = "FMOD could not open the song";
                return false;
            }
            FMOD_SOUND_TYPE type;
            FMOD_SOUND_FORMAT format = FMOD_SOUND_FORMAT_NONE;
            int channels = 0, bits = 0;
            float frequency = 44100.f;
            int priority = 0;
            sound->getFormat(&type, &format, &channels, &bits);
            sound->getDefaults(&frequency, &priority);
            channels = std::max(1, channels);
            int bytesPer = 0;
            switch (format) {
                case FMOD_SOUND_FORMAT_PCM8: bytesPer = 1; break;
                case FMOD_SOUND_FORMAT_PCM16: bytesPer = 2; break;
                case FMOD_SOUND_FORMAT_PCM24: bytesPer = 3; break;
                case FMOD_SOUND_FORMAT_PCM32:
                case FMOD_SOUND_FORMAT_PCMFLOAT: bytesPer = 4; break;
                default: break;
            }
            if (bytesPer == 0) {
                sound->release();
                why = "the song's sample format cannot be read";
                return false;
            }
            int src = std::max(8000, static_cast<int>(frequency + 0.5f));
            unsigned int lengthPcm = 0;
            sound->getLength(&lengthPcm, FMOD_TIMEUNIT_PCM);
            size_t cap = static_cast<size_t>(src) * 60 * 15;   // 15 minutes is enough for any level
            std::vector<int16_t> pcm;
            pcm.reserve(std::min<size_t>(lengthPcm, cap) * 2 + 16);
            std::vector<uint8_t> raw(1 << 16);
            size_t frameBytes = static_cast<size_t>(bytesPer) * static_cast<size_t>(channels);
            auto sampleAt = [&](uint8_t const* p) -> float {
                switch (format) {
                    case FMOD_SOUND_FORMAT_PCM8: return static_cast<float>(*reinterpret_cast<int8_t const*>(p)) / 128.f;
                    case FMOD_SOUND_FORMAT_PCM16: return static_cast<float>(*reinterpret_cast<int16_t const*>(p)) / 32768.f;
                    case FMOD_SOUND_FORMAT_PCM24:
                        return static_cast<float>(static_cast<int32_t>(static_cast<uint32_t>(p[0]) << 8 | static_cast<uint32_t>(p[1]) << 16
                                                      | static_cast<uint32_t>(p[2]) << 24) >> 8) / 8388608.f;
                    case FMOD_SOUND_FORMAT_PCM32: return static_cast<float>(*reinterpret_cast<int32_t const*>(p)) / 2147483648.f;
                    case FMOD_SOUND_FORMAT_PCMFLOAT: return *reinterpret_cast<float const*>(p);
                    default: return 0.f;
                }
            };
            while (pcm.size() / 2 < cap) {
                unsigned int got = 0;
                FMOD_RESULT r = sound->readData(raw.data(), static_cast<unsigned>(raw.size() - raw.size() % frameBytes), &got);
                size_t frames = got / frameBytes;
                for (size_t f = 0; f < frames; ++f) {
                    uint8_t const* base = raw.data() + f * frameBytes;
                    float l = sampleAt(base);
                    float rr = channels > 1 ? sampleAt(base + bytesPer) : l;
                    pcm.push_back(static_cast<int16_t>(std::clamp(l, -1.f, 1.f) * 32767.f));
                    pcm.push_back(static_cast<int16_t>(std::clamp(rr, -1.f, 1.f) * 32767.f));
                }
                if (r != FMOD_OK || got == 0) break;
            }
            sound->release();
            if (pcm.empty()) {
                why = "the song decoded to nothing";
                return false;
            }
            if (src == 44100 || src == 48000) {
                rate = src;
                out = std::move(pcm);
                return true;
            }
            // another rate: to 48 kHz (straight lines between samples)
            rate = 48000;
            size_t inFrames = pcm.size() / 2;
            size_t outFrames = static_cast<size_t>(static_cast<double>(inFrames) * rate / src);
            out.resize(outFrames * 2);
            for (size_t f = 0; f < outFrames; ++f) {
                double pos = static_cast<double>(f) * src / rate;
                size_t a = std::min(inFrames - 1, static_cast<size_t>(pos));
                size_t b = std::min(inFrames - 1, a + 1);
                float u = static_cast<float>(pos - static_cast<double>(a));
                for (size_t c = 0; c < 2; ++c) {
                    out[f * 2 + c] = static_cast<int16_t>(static_cast<float>(pcm[a * 2 + c]) * (1.f - u) + static_cast<float>(pcm[b * 2 + c]) * u);
                }
            }
            return true;
        }
#endif

        void pushFrame(Frame&& frame) {
            auto w0 = std::chrono::steady_clock::now();
            bool failed = false;
            size_t queued = 0;
            {
                // the game waits when the encoder is 6 frames behind (the picture stays exact, only slower)
                std::unique_lock g(job->lock);
                job->wake.wait(g, [] { return job->frames.size() < 6 || job->failed; });
                failed = job->failed;
                if (!failed) job->frames.push_back(std::move(frame));
                queued = job->frames.size();
            }
            {
                auto& s = stats();
                std::lock_guard g(s.lock);
                s.add(s.wait, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - w0).count());
                s.peakQueue = std::max(s.peakQueue, queued);
            }
            if (failed) {
                std::string error;
                {
                    std::lock_guard g(job->lock);
                    error = job->error;
                }
                stop("the encoder failed");
                lastStatus = "Render failed: " + error;
                mc::postMessage(lastStatus);
                return;
            }
            job->wake.notify_all();
        }

        std::vector<uint8_t> takeBuffer(size_t bytes) {
            std::vector<uint8_t> v;
            {
                std::lock_guard g(job->lock);
                if (!job->spare.empty()) {
                    v = std::move(job->spare.back());
                    job->spare.pop_back();
                }
            }
            v.resize(bytes);
            return v;
        }

        void countDropped() {
            auto& s = stats();
            std::lock_guard g(s.lock);
            ++s.dropped;
        }

#ifdef _WIN32
        // the pixels of a pixel buffer that was filled a frame ago, to the encoder
        void collect(Pbo& p) {
            if (!p.pending || !job) return;
            auto t0 = std::chrono::steady_clock::now();
            auto& f = gl::fns();
            p.pending = false;
            Frame frame = std::move(p.meta);
            frame.bgra = takeBuffer(p.bytes);
            f.bind(gl::PIXEL_PACK_BUFFER, p.id);
            void* data = f.map(gl::PIXEL_PACK_BUFFER, gl::READ_ONLY);
            if (data) {
                std::memcpy(frame.bgra.data(), data, p.bytes);
                f.unmap(gl::PIXEL_PACK_BUFFER);
            }
            f.bind(gl::PIXEL_PACK_BUFFER, 0);
            {
                auto& s = stats();
                std::lock_guard g(s.lock);
                s.add(s.capture, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count());
                ++s.rendered;
            }
            if (data) pushFrame(std::move(frame));
            else {
                countDropped();
                say("RENDER: frame {} could not be read from the GPU (dropped, counted)", frame.index);
            }
        }
#endif

        void finishIfDone() {
            if (endAt >= 0 && frameIndex >= endAt) {
                stop("done");
                if (settings.leaveWhenDone) {
                    geode::queueInMainThread([] {
                        if (auto* l = GameManager::get()->m_playLayer) l->onQuit();
                    });
                }
            }
        }

        bool begin(PlayLayer* layer) {
#ifdef _WIN32
            if (isActive) return false;
            int w = 1920, h = 1080;
            sizeOf(settings.preset, w, h);
            int fps = std::clamp(settings.fps, 24, 240);
            bool hevc = wantHevc(w, h, fps);
            std::string why;
            if (!canEncode(w, h, hevc, why)) {
                lastStatus = "Not rendered: " + why + ".";
                mc::postMessage(lastStatus);
                return false;
            }
            auto now = std::time(nullptr);
            std::tm local {};
            localtime_s(&local, &now);
            std::string level = layer && layer->m_level ? cleanName(std::string(layer->m_level->m_levelName)) : std::string("level");
            auto path = folder() / fmt::format("{} {:04}-{:02}-{:02} {:02}-{:02}-{:02}.mp4", level, local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                local.tm_hour, local.tm_min, local.tm_sec);
            job = std::make_shared<Job>();
            job->width = w;
            job->height = h;
            job->fps = fps;
            job->bitrate = std::clamp(settings.bitrateMbps, 1, 400);
            job->quality = std::clamp(settings.quality, 0, 100);
            job->hevc = hevc;
            job->hardware = settings.hardware;
            job->audioMode = std::clamp(settings.audio, 0, 2);
            job->path = path;
            std::string soundNote;
            if (job->audioMode == 1) {
                std::string songWhy;
                auto t0 = std::chrono::steady_clock::now();
                if (loadSong(layer, job->song, job->sampleRate, songWhy)) {
                    soundNote = fmt::format("the song ({:.0f} s at {} Hz, read in {:.0f} ms)", job->song.size() / 2.0 / job->sampleRate, job->sampleRate,
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
                }
                else {
                    job->sampleRate = 0;
                    soundNote = "no sound (" + songWhy + ")";
                }
            }
            else if (job->audioMode == 2) {
                job->sampleRate = mixRate();
                soundNote = job->sampleRate ? "live game sound" : "no sound (the mixer's rate is not 44.1 / 48 kHz)";
            }
            else {
                soundNote = "no sound";
            }
            songOffset = layer && layer->m_levelSettings ? layer->m_levelSettings->m_songOffset : 0.0;
            {
                auto& s = stats();
                std::lock_guard g(s.lock);
                s.reset();
            }
            lastSummary.clear();
            lastLoad.clear();
            std::thread(encode, job).detach();
            {
                std::lock_guard g(soundLock);
                soundJob = job;
            }
            if (job->audioMode == 2 && job->sampleRate > 0) addSoundTap();
            keepInterval = CCDirector::get()->getAnimationInterval();
            fastRun = settings.fast && job->audioMode != 2;
            isActive = true;
            pacedFast = true;   // so that pace(false) below sets the video's FPS as the limit
            pace(false);
            if (fastRun) pace(true);
            freePbos();
            pboBroken = false;
            frameIndex = 0;
            endAt = -1;
            fadeOutFrom = -1;
            startGpuMeter();
            lastStatus = fmt::format("Rendering {} ({}x{}, {} FPS, {}, {}{}).", utf8(path.filename()), w, h, fps, hevc ? "HEVC" : "H.264", soundNote,
                fastRun ? ", as fast as the PC goes" : "");
            mc::postMessage(lastStatus);
            say("RENDER: {} | {}", lastStatus, support());
            return true;
#else
            (void)layer;
            lastStatus = "Render works on Windows only.";
            return false;
#endif
        }

        void captureFrame() {
#ifdef _WIN32
            if (!isActive || !job) return;
            auto* layer = GameManager::get()->m_playLayer;
            // a paused level (the pause menu, the editor) is not recorded: no time passes in it either; the frame limit is back meanwhile
            bool paused = layer && (layer->m_isPaused || mc::editorOpen());
            if (fastRun) pace(!paused);
            if (paused) return;
            int w = 0, h = 0;
            windowPixels(w, h);
            if (w < 16 || h < 16) {
                countDropped();   // a minimized window: nothing to read
                ++frameIndex;
                finishIfDone();
                return;
            }
            Frame meta;
            meta.index = frameIndex;
            meta.srcW = w;
            meta.srcH = h;
            meta.songTime = layer ? layer->m_gameState.m_levelTime + songOffset : 0.0;
            meta.free = endAt >= 0;
            float fadeInFrames = settings.fadeIn * static_cast<float>(job->fps);
            float bright = fadeInFrames > 0.5f ? std::min(1.f, static_cast<float>(frameIndex) / fadeInFrames) : 1.f;
            if (endAt >= 0 && fadeOutFrom >= 0 && frameIndex >= fadeOutFrom) {
                bright = std::min(bright, std::max(0.f, static_cast<float>(endAt - frameIndex) / static_cast<float>(std::max(1, endAt - fadeOutFrom))));
            }
            meta.bright = bright;
            size_t bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
            auto& f = gl::fns();
            if (f.ok && !pboBroken) {
                Pbo& cur = pbos[static_cast<size_t>(pboNext)];
                if (cur.pending) collect(cur);
                if (!isActive) return;   // the encoder failed while collecting
                while (glGetError() != GL_NO_ERROR) {}
                if (!cur.id) f.gen(1, &cur.id);
                f.bind(gl::PIXEL_PACK_BUFFER, cur.id);
                if (cur.bytes != bytes) {
                    f.data(gl::PIXEL_PACK_BUFFER, static_cast<ptrdiff_t>(bytes), nullptr, gl::STREAM_READ);
                    cur.bytes = bytes;
                }
                readPixels(w, h, nullptr);
                f.bind(gl::PIXEL_PACK_BUFFER, 0);
                if (glGetError() != GL_NO_ERROR) {
                    pboBroken = true;   // this driver will not: the plain way from now on (this frame too)
                    say("RENDER: the GPU's pixel buffers failed, reading the plain way (slower)");
                }
                else {
                    cur.pending = true;
                    cur.meta = std::move(meta);
                    pboNext ^= 1;
                    Pbo& previous = pbos[static_cast<size_t>(pboNext)];
                    if (previous.pending) collect(previous);
                    if (!isActive) return;
                    ++frameIndex;
                    finishIfDone();
                    return;
                }
            }
            // the plain way: read straight into a frame buffer (the GPU waits for it)
            auto t0 = std::chrono::steady_clock::now();
            Frame frame = std::move(meta);
            frame.bgra = takeBuffer(bytes);
            readPixels(w, h, frame.bgra.data());
            {
                auto& s = stats();
                std::lock_guard g(s.lock);
                s.add(s.capture, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count());
                ++s.rendered;
            }
            pushFrame(std::move(frame));
            if (!isActive) return;
            ++frameIndex;
            finishIfDone();
#endif
        }
    }

    std::filesystem::path folder() {
        std::filesystem::path dir;
        auto custom = Mod::get()->getSavedValue<std::string>("render-folder", "");
        std::error_code ec;
        if (!custom.empty() && std::filesystem::is_directory(fromUtf8(custom), ec)) dir = fromUtf8(custom);
        else dir = synca::compat::saveDir() / "renders";
        std::filesystem::create_directories(dir, ec);
        return dir;
    }

    void openFolder() {
        synca::compat::openFolder(folder());
    }

    void resetFolder() {
        Mod::get()->setSavedValue<std::string>("render-folder", "");
        lastStatus = "Renders go to the default folder again: " + utf8(folder());
        mc::postMessage(lastStatus);
    }

    void pickFolder() {
#ifdef _WIN32
        std::thread([] {
            std::string picked;
            HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            IFileOpenDialog* dialog = nullptr;
            if (SUCCEEDED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))) && dialog) {
                DWORD options = 0;
                dialog->GetOptions(&options);
                dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
                dialog->SetTitle(L"Where renders go");
                if (SUCCEEDED(dialog->Show(nullptr))) {
                    IShellItem* item = nullptr;
                    if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                        PWSTR path = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                            picked = utf8(std::filesystem::path(path));
                            CoTaskMemFree(path);
                        }
                        item->Release();
                    }
                }
                dialog->Release();
            }
            if (SUCCEEDED(co)) CoUninitialize();
            geode::queueInMainThread([picked] {
                if (picked.empty()) return;
                Mod::get()->setSavedValue<std::string>("render-folder", picked);
                lastStatus = "Renders now go to " + picked;
                mc::postMessage(lastStatus);
            });
        }).detach();
#endif
    }

    void load() {
        auto* mod = Mod::get();
        settings.preset = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("render-preset", 1)), 0, 4);
        settings.fps = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("render-fps", 60)), 24, 240);
        settings.bitrateMbps = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("render-bitrate", 40)), 1, 400);
        settings.quality = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("render-quality", 0)), 0, 100);
        settings.codec = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("render-codec", 0)), 0, 2);
        settings.hardware = mod->getSavedValue<bool>("render-hw", true);
        int legacy = mod->getSavedValue<bool>("render-audio", true) ? 1 : 0;   // before v1.62.0: sound on / off
        settings.audio = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("render-audio-mode", legacy)), 0, 2);
        settings.fast = mod->getSavedValue<bool>("render-fast", true);
        settings.afterEnd = static_cast<float>(std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("render-after-end", 3)), 0, 30));
        settings.leaveWhenDone = mod->getSavedValue<bool>("render-leave", false);
        settings.playMacro = mod->getSavedValue<bool>("render-play-macro", true);
    }

    void applyPreset(int size, int fps) {
        Mod::get()->setSavedValue<int64_t>("render-preset", std::clamp(size, 0, 4));
        Mod::get()->setSavedValue<int64_t>("render-fps", std::clamp(fps, 24, 240));
        load();
    }

    bool presetWorks(int size, int fps, std::string* why) {
#ifdef _WIN32
        int w = 1920, h = 1080;
        sizeOf(size, w, h);
        std::string reason;
        bool ok = canEncode(w, h, wantHevc(w, h, fps), reason);
        if (why) *why = reason;
        return ok;
#else
        (void)size;
        (void)fps;
        if (why) *why = "render works on Windows only";
        return false;
#endif
    }

    bool active() {
        return isActive;
    }

    bool armed() {
        return isArmed;
    }

    float frameDt() {
        return 1.f / static_cast<float>(std::clamp(settings.fps, 24, 240));
    }

    std::string support() {
#ifdef _WIN32
        int w = 1920, h = 1080, fw = 0, fh = 0;
        sizeOf(settings.preset, w, h);
        windowPixels(fw, fh);
        int fps = std::clamp(settings.fps, 24, 240);
        auto const& e = encoders();
        bool hevc = wantHevc(w, h, fps);
        std::string why;
        std::string encoder;
        if (!canEncode(w, h, hevc, why)) {
            encoder = "NOT POSSIBLE: " + why;
        }
        else {
            bool gpu = hevc ? e.hevcGpu : e.h264Gpu;
            encoder = fmt::format("{}{}", hevc ? "HEVC" : "H.264",
                !settings.hardware ? " in software (GPU encoder off)" : gpu ? " on the GPU's encoder" : " in software (no GPU encoder for it: slower)");
            if (!hevc && !enc::h264Fits(w, h, fps)) encoder += ", past H.264's usual limit at this FPS (press TEST)";
        }
        std::string picture = fw >= w && fh >= h
            ? fmt::format("real (the game draws {}x{})", fw, fh)
            : fmt::format("scaled up from the game's {}x{}, not a real {} (run the game at {}x{} for that)", fw, fh, presetName(settings.preset), w, h);
        return fmt::format("{} {}x{} at {} FPS: {}; picture {}.", presetName(settings.preset), w, h, fps, encoder, picture);
#else
        return "Render works on Windows only.";
#endif
    }

    std::string testLine() {
        if (lastProbe.empty()) return "TEST runs these exact settings on a 2-second video, times it and reads the file back.";
        return "TEST: " + lastProbe;
    }

    std::string status() {
        if (isArmed) return "READY: the render starts at 0% as soon as the level runs (close the menu, resume). RENDER again cancels.";
        if (isActive && job) {
            auto& s = stats();
            long long rendered = 0, encoded = 0;
            double seconds = 0.0;
            {
                std::lock_guard g(s.lock);
                rendered = s.rendered;
                encoded = s.encoded;
                seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - s.started).count();
            }
            double renderRate = seconds > 0.0 ? static_cast<double>(rendered) / seconds : 0.0;
            double encodeRate = seconds > 0.0 ? static_cast<double>(encoded) / seconds : 0.0;
            std::string eta;
            auto* layer = GameManager::get()->m_playLayer;
            if (endAt >= 0) {
                eta = fmt::format(" | ending: {} frames left", std::max(0, endAt - frameIndex));
            }
            else if (layer && layer->m_player1 && layer->m_levelLength > 0.f) {
                double p = std::clamp(static_cast<double>(layer->m_player1->getPositionX() / layer->m_levelLength), 0.0, 1.0);
                if (p > 0.02 && renderRate > 0.1) {
                    double total = frameIndex / p + settings.afterEnd * job->fps;
                    double remaining = std::max(0.0, total - frameIndex);
                    eta = fmt::format(" | {:.0f}% | about {:.0f} frames left, {:.0f} s", p * 100.0, remaining, remaining / renderRate);
                }
            }
            return fmt::format("RENDERING frame {} ({:.1f} s of {} FPS video){} | made {:.1f} frames/s ({:.0f}% of real time), encoded {:.1f}/s",
                frameIndex, frameIndex / static_cast<double>(job->fps), job->fps, eta, renderRate, renderRate / job->fps * 100.0, encodeRate);
        }
        return lastStatus;
    }

    std::string statsLine() {
        auto& s = stats();
        std::lock_guard g(s.lock);
        if (!isActive && !lastSummary.empty()) return lastSummary;
        if (s.capture.empty()) return "Stage times show here while it renders: capture, wait, convert, encode (p50/p95/p99 ms).";
        return fmt::format("ms p50/p95/p99: capture {}  wait {}  convert {}  encode {} | dropped {}", percentiles(s.capture), percentiles(s.wait),
            percentiles(s.convert), percentiles(s.encode), s.dropped);
    }

    std::string loadLine() {
#ifdef _WIN32
        if (!isActive || !job) return lastLoad.empty() ? std::string("Memory, CPU, GPU and the encoder in use show here while it renders.") : lastLoad;
        size_t queued = 0;
        bool opened = false;
        enc::Info info;
        {
            std::lock_guard g(job->lock);
            queued = job->frames.size();
            opened = job->opened;
            info = job->info;
        }
        size_t peak = 0;
        {
            auto& s = stats();
            std::lock_guard g(s.lock);
            peak = s.peakQueue;
        }
        std::string memory, cpu, gpu;
        PROCESS_MEMORY_COUNTERS pmc {};
        if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) memory = fmt::format(" | RAM {} MB", pmc.WorkingSetSize / (1024 * 1024));
        static ULONGLONG lastCpu = 0;
        static auto lastWall = std::chrono::steady_clock::now();
        static std::string cpuText;
        FILETIME c0, e0, k0, u0;
        if (GetProcessTimes(GetCurrentProcess(), &c0, &e0, &k0, &u0)) {
            ULONGLONG total = (static_cast<ULONGLONG>(k0.dwHighDateTime) << 32 | k0.dwLowDateTime)
                + (static_cast<ULONGLONG>(u0.dwHighDateTime) << 32 | u0.dwLowDateTime);
            auto wall = std::chrono::steady_clock::now();
            double wallS = std::chrono::duration<double>(wall - lastWall).count();
            if (lastCpu == 0 || wallS > 5.0) {
                lastCpu = total;
                lastWall = wall;
            }
            else if (wallS >= 0.5) {
                double cores = static_cast<double>(std::max(1u, std::thread::hardware_concurrency()));
                cpuText = fmt::format(" | CPU {:.0f}% of the PC", (static_cast<double>(total - lastCpu) / 1e7) / wallS / cores * 100.0);
                lastCpu = total;
                lastWall = wall;
            }
            cpu = cpuText;
        }
        int g3 = gpu3d.load(), ge = gpuEncode.load();
        gpu = g3 < 0 ? std::string(" | GPU: measuring") : fmt::format(" | GPU 3D {}%, video encoder {}%", g3, ge);
        std::string encoder = opened ? fmt::format(" | {} ({}{}{})", info.encoder, info.gpu ? "GPU" : "software", info.nv12 ? ", NV12 in" : ", RGB32 in",
                                           info.converter ? ", converter" : "")
                                     : std::string(" | encoder starting");
        if (opened && job->quality > 0) encoder += info.qualityTaken ? ", quality mode" : ", quality mode refused: by bitrate";
        lastLoad = fmt::format("queue {} (peak {}, max 6){}{}{}{}", queued, peak, memory, cpu, gpu, encoder);
        return lastLoad;
#else
        return "Render works on Windows only.";
#endif
    }

    void probe() {
#ifdef _WIN32
        int w = 1920, h = 1080, fw = 1920, fh = 1080;
        sizeOf(settings.preset, w, h);
        windowPixels(fw, fh);
        fw = std::max(16, fw);
        fh = std::max(16, fh);
        int fps = std::clamp(settings.fps, 24, 240);
        bool hevc = wantHevc(w, h, fps);
        std::string why;
        if (!canEncode(w, h, hevc, why)) {
            lastProbe = "NOT POSSIBLE: " + why;
            return;
        }
        if (lastProbe == "testing...") return;
        lastProbe = "testing...";
        enc::Config cfg;
        cfg.path = (std::filesystem::temp_directory_path() / "synca-render-test.mp4").wstring();
        cfg.width = w;
        cfg.height = h;
        cfg.fps = fps;
        cfg.bitrateMbps = std::clamp(settings.bitrateMbps, 1, 400);
        cfg.quality = std::clamp(settings.quality, 0, 100);
        cfg.hevc = hevc;
        cfg.hardware = settings.hardware;
        cfg.sampleRate = settings.audio > 0 ? 48000 : 0;
        std::thread([cfg, fw, fh] {
            HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            MFStartup(MF_VERSION);
            IMFSinkWriter* writer = nullptr;
            DWORD video = 0, audio = 0;
            enc::Info info;
            std::string error;
            bool ok = enc::open(cfg, writer, video, audio, info, error);
            int frames = cfg.fps * 2;
            double convertMs = 0.0, encodeMs = 0.0;
            auto wall0 = std::chrono::steady_clock::now();
            if (ok) {
                // a moving picture of the game window's size (two of them in turn), through the same conversion and encoder as a render
                std::vector<std::vector<uint8_t>> sources(2, std::vector<uint8_t>(static_cast<size_t>(fw) * static_cast<size_t>(fh) * 4));
                for (int s = 0; s < 2; ++s) {
                    for (int y = 0; y < fh; ++y) {
                        uint8_t* row = sources[static_cast<size_t>(s)].data() + static_cast<size_t>(y) * static_cast<size_t>(fw) * 4;
                        for (int x = 0; x < fw; ++x) {
                            row[x * 4 + 0] = static_cast<uint8_t>((x + s * 37) * 255 / fw);
                            row[x * 4 + 1] = static_cast<uint8_t>((y * 3 + x / 7 + s * 91) & 255);
                            row[x * 4 + 2] = static_cast<uint8_t>(((x ^ y) + s * 53) & 255);
                            row[x * 4 + 3] = 255;
                        }
                    }
                }
                enc::Workers pool(std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 2, 0, 11));
                auto buffers = std::make_shared<enc::BufferPool>();
                enc::Fit fit = enc::makeFit(cfg.width, cfg.height, fw, fh);
                size_t bytes = info.nv12 ? static_cast<size_t>(cfg.width) * static_cast<size_t>(cfg.height) * 3 / 2
                                         : static_cast<size_t>(cfg.width) * static_cast<size_t>(cfg.height) * 4;
                std::vector<int16_t> silence;
                long long audioWritten = 0;
                for (int i = 0; i < frames && ok; ++i) {
                    encodeMs += buffers->waitBelow(enc::IN_FLIGHT, 3000);
                    auto t0 = std::chrono::steady_clock::now();
                    enc::Picture pic { sources[static_cast<size_t>(i & 1)].data(), fw, fh, true };
                    auto* buffer = enc::PooledBuffer::create(buffers, bytes);
                    if (info.nv12) enc::toNv12(pic, fit, 256, buffer->data(), pool);
                    else enc::toRgb32(pic, fit, 256, buffer->data(), pool);
                    buffer->SetCurrentLength(static_cast<DWORD>(bytes));
                    auto t1 = std::chrono::steady_clock::now();
                    IMFSample* sample = nullptr;
                    MFCreateSample(&sample);
                    sample->AddBuffer(buffer);
                    LONGLONG start = enc::frameTime(i, cfg.fps);
                    sample->SetSampleTime(start);
                    sample->SetSampleDuration(enc::frameTime(i + 1, cfg.fps) - start);
                    HRESULT hr = writer->WriteSample(video, sample);
                    enc::releaseCom(sample);
                    buffer->Release();
                    auto t2 = std::chrono::steady_clock::now();
                    convertMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
                    encodeMs += std::chrono::duration<double, std::milli>(t2 - t1).count();
                    if (FAILED(hr)) {
                        ok = false;
                        error = fmt::format("frame {} was refused (0x{:08X})", i, static_cast<unsigned>(hr));
                        break;
                    }
                    if (info.audio) {
                        long long target = static_cast<long long>(i + 1) * cfg.sampleRate / cfg.fps;
                        long long count = target - audioWritten;
                        if (count > 0) {
                            silence.assign(static_cast<size_t>(count) * 2, 0);
                            IMFMediaBuffer* ab = nullptr;
                            IMFSample* as = nullptr;
                            DWORD ablen = static_cast<DWORD>(silence.size() * sizeof(int16_t));
                            if (SUCCEEDED(MFCreateMemoryBuffer(ablen, &ab))) {
                                BYTE* data = nullptr;
                                ab->Lock(&data, nullptr, nullptr);
                                std::memcpy(data, silence.data(), ablen);
                                ab->Unlock();
                                ab->SetCurrentLength(ablen);
                                MFCreateSample(&as);
                                as->AddBuffer(ab);
                                as->SetSampleTime(audioWritten * 10000000LL / cfg.sampleRate);
                                as->SetSampleDuration(target * 10000000LL / cfg.sampleRate - audioWritten * 10000000LL / cfg.sampleRate);
                                writer->WriteSample(audio, as);
                            }
                            enc::releaseCom(as);
                            enc::releaseCom(ab);
                            audioWritten = target;
                        }
                    }
                }
                if (ok && FAILED(writer->Finalize())) {
                    ok = false;
                    error = "the test file could not be finished";
                }
            }
            enc::releaseCom(writer);
            double wallS = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall0).count();
            std::string result;
            if (ok) {
                auto check = enc::checkFile(cfg.path);
                bool right = check.ok && check.frames == frames && std::abs(check.fps - cfg.fps) < 0.01 && check.w == cfg.width && check.h == cfg.height;
                double rate = wallS > 0.0 ? frames / wallS : 0.0;
                result = fmt::format("{} {} ({}{}): {} frames in {:.2f} s = {:.0f} frames/s ({:.1f}x real time; convert {:.1f} ms, encode {:.1f} ms a frame)."
                                     " File check: {} frames, {:.2f} FPS, {}x{}, {:.2f} s{}{}",
                    right ? "WORKS" : "WRITTEN BUT WRONG", info.encoder, info.gpu ? "GPU" : "software", info.nv12 ? ", NV12" : ", RGB32", frames, wallS, rate,
                    rate / cfg.fps, convertMs / frames, encodeMs / frames, check.frames, check.fps, check.w, check.h, check.videoSeconds,
                    info.audio ? fmt::format(", sound {:.2f} s", check.audioSeconds) : std::string(", no sound"),
                    cfg.quality > 0 ? (info.qualityTaken ? ", quality mode taken" : ", quality mode refused (bitrate used)") : "");
            }
            else {
                result = "FAILED: " + error;
            }
            MFShutdown();
            if (SUCCEEDED(co)) CoUninitialize();
            std::error_code ec;
            std::filesystem::remove(cfg.path, ec);
            geode::queueInMainThread([result] {
                lastProbe = result;
                say("RENDER TEST: {}", result);
            });
        }).detach();
#endif
    }

    void startNow() {
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer) {
            lastStatus = "Open the level first: the render starts from its 0%.";
            mc::postMessage(lastStatus);
            return;
        }
        if (isActive) {
            stop("you stopped it");
            return;
        }
        if (isArmed) {
            isArmed = false;
            lastStatus = "Render cancelled.";
            mc::postMessage(lastStatus);
            return;
        }
        if (mc::state() == mc::State::Recording) {
            lastStatus = "Stop the macro recording first.";
            mc::postMessage(lastStatus);
            return;
        }
        std::string why;
        if (!presetWorks(settings.preset, settings.fps, &why)) {
            lastStatus = "Not rendered: " + why + ".";
            mc::postMessage(lastStatus);
            return;
        }
        // the loaded macro plays from 0% (its own checks say why if it cannot)
        if (settings.playMacro && mc::state() == mc::State::Idle && !mc::macro().events.empty()) mc::togglePlay();
        isArmed = true;
        lastStatus = status();
        mc::postMessage(lastStatus);
        layer->resetLevelFromStart();
    }

    void stop(char const* why) {
        if (!isActive) return;
#ifdef _WIN32
        // the last frame still on the GPU goes too
        if (gl::fns().ok && !pboBroken) {
            for (int i = 0; i < 2 && isActive; ++i) {
                auto& p = pbos[static_cast<size_t>(pboNext)];
                if (p.pending) collect(p);
                pboNext ^= 1;
            }
        }
        if (!isActive) return;   // collecting ran into a failed encoder, which stopped it already
        freePbos();
        lastLoad = loadLine();
        pace(false);
        removeSoundTap();
        stopGpuMeter();
#endif
        isActive = false;
        {
            std::lock_guard g(soundLock);
            soundJob.reset();
        }
        CCDirector::get()->setAnimationInterval(keepInterval > 0.0 ? keepInterval : 1.0 / 60.0);
        if (job) {
            double seconds = 0.0;
            long long rendered = 0;
            {
                auto& s = stats();
                std::lock_guard g(s.lock);
                seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - s.started).count();
                rendered = s.rendered;
            }
            double rate = seconds > 0.0 ? static_cast<double>(rendered) / seconds : 0.0;
            {
                std::lock_guard g(job->lock);
                job->finish = true;
            }
            job->wake.notify_all();
            lastSummary = fmt::format("LAST RENDER: {} frames in {:.1f} s = {:.1f} frames/s for a {} FPS video ({:.0f}% of real time) | ", frameIndex,
                seconds, rate, job->fps, rate / job->fps * 100.0);
            {
                auto& s = stats();
                std::lock_guard g(s.lock);
                lastSummary += fmt::format("ms p50/p95/p99: capture {}  wait {}  convert {}  encode {} | dropped {}", percentiles(s.capture),
                    percentiles(s.wait), percentiles(s.convert), percentiles(s.encode), s.dropped);
            }
            say("RENDER: {} - {} | {}", why, lastSummary, lastLoad);
            lastStatus = fmt::format("Finishing the file ({}, {} frames, made at {:.1f} frames/s for a {} FPS video).", why, frameIndex, rate, job->fps);
            mc::postMessage(lastStatus);
        }
        job.reset();
    }

    void cancel() {
        if (isArmed) {
            isArmed = false;
            lastStatus = "Render cancelled.";
            mc::postMessage(lastStatus);
            return;
        }
        if (!isActive || !job) return;
        {
            std::lock_guard g(job->lock);
            job->discard = true;
        }
        stop("cancelled");
    }

    void frameTick() {
        if (isArmed) {
            auto* layer = GameManager::get()->m_playLayer;
            if (!layer) {
                isArmed = false;
                return;
            }
            if (layer->m_isPaused || menuIsOpen() || mc::editorOpen()) return;
            if (macro::frameNow(layer) > 4) {
                // it ran while a menu was open: from 0% again, then the first clean frame starts it
                geode::queueInMainThread([] {
                    if (auto* l = GameManager::get()->m_playLayer; l && isArmed) l->resetLevelFromStart();
                });
                return;
            }
            isArmed = false;
            begin(layer);
        }
        if (isActive) captureFrame();
    }

    void onLevelInit(PlayLayer* layer) {
        (void)layer;
        isArmed = false;
        stop("another level opened");
    }

    void onComplete() {
        if (!isActive || !job || endAt >= 0) return;
        endAt = frameIndex + static_cast<int>(std::max(0.f, settings.afterEnd) * static_cast<float>(job->fps));
        fadeOutFrom = std::max(frameIndex, endAt - static_cast<int>(std::max(0.f, settings.fadeOut) * static_cast<float>(job->fps)));
    }

    void onQuit() {
        isArmed = false;
        stop("you left the level");
    }
}

class $modify(RenderView, CCEGLView) {
    void swapBuffers() {
        synca::render::frameTick();
        synca::clip::frameTick();
        CCEGLView::swapBuffers();
    }
};
