#pragma once

// THE RENDER ENCODER CORE (v1.62.0). Media Foundation's writer, the picture conversion, reused frame memory and a small thread pool.
// Nothing from Geode in here: the mod (render.cpp) and the benchmark tool (tools/renderbench.cpp) run exactly this code.
//
// The picture goes to the encoder as NV12 (the encoders' own format: 12 bits a pixel instead of 32, and no colour converter of Windows'
// in between), converted here on several threads, BT.709 limited range. If an encoder will not take NV12 it gets RGB32 as before.
// Frame memory is reused: each frame's buffer is our own IMFMediaBuffer that goes back to the pool when the encoder lets go of it.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mftransform.h>
#include <strmif.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace synca::render::enc {

    template <class T>
    void releaseCom(T*& p) {
        if (p) {
            p->Release();
            p = nullptr;
        }
    }

    inline std::string narrow(wchar_t const* w) {
        if (!w) return {};
        int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
        if (n <= 1) return {};
        std::string s(static_cast<size_t>(n - 1), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
        return s;
    }

    // a frame's start in 100 ns units, exact for any FPS (no rounding that adds up over a long video)
    inline LONGLONG frameTime(long long index, int fps) {
        return index * 10000000LL / std::max(1, fps);
    }

    // ---------------------------------------------------------------- a small pool of threads for the per-pixel work

    class Workers {
    public:
        explicit Workers(int threads) {
            for (int i = 0; i < threads; ++i) m_threads.emplace_back([this] { loop(); });
        }

        ~Workers() {
            {
                std::lock_guard g(m_lock);
                m_quit = true;
            }
            m_wake.notify_all();
            for (auto& t : m_threads) t.join();
        }

        Workers(Workers const&) = delete;
        Workers& operator=(Workers const&) = delete;

        int size() const { return static_cast<int>(m_threads.size()) + 1; }

        // fn(0 .. parts - 1) on the pool and the calling thread; returns when every part is done
        void run(int parts, std::function<void(int)> const& fn) {
            if (parts <= 1 || m_threads.empty()) {
                for (int i = 0; i < parts; ++i) fn(i);
                return;
            }
            {
                std::lock_guard g(m_lock);
                m_fn = &fn;
                m_parts = parts;
                m_next = 0;
                m_done = 0;
                ++m_gen;
            }
            m_wake.notify_all();
            help();
            std::unique_lock g(m_lock);
            m_finished.wait(g, [this] { return m_done == m_parts; });
            m_fn = nullptr;
        }

    private:
        void help() {
            while (true) {
                std::function<void(int)> const* fn = nullptr;
                int part = 0;
                {
                    std::lock_guard g(m_lock);
                    if (!m_fn || m_next >= m_parts) return;
                    fn = m_fn;
                    part = m_next++;
                }
                (*fn)(part);
                std::lock_guard g(m_lock);
                if (++m_done == m_parts) m_finished.notify_all();
            }
        }

        void loop() {
            uint64_t seen = 0;
            while (true) {
                {
                    std::unique_lock g(m_lock);
                    m_wake.wait(g, [&] { return m_quit || m_gen != seen; });
                    if (m_quit) return;
                    seen = m_gen;
                }
                help();
            }
        }

        std::vector<std::thread> m_threads;
        std::mutex m_lock;
        std::condition_variable m_wake, m_finished;
        std::function<void(int)> const* m_fn = nullptr;
        int m_parts = 0, m_next = 0, m_done = 0;
        uint64_t m_gen = 0;
        bool m_quit = false;
    };

    // ---------------------------------------------------------------- reused frame memory

    // Media Foundation's writer does not hold back a fast producer when the encoder is a GPU one (WriteSample returns at once and queues
    // the raw frame: measured 180 of 360 frames queued at 1080p120, memory climbing). So the frames still inside Media Foundation are
    // counted here, and the encoding thread waits while there are too many: the memory stays flat and the game is held back instead.
    struct BufferPool {
        std::mutex lock;
        std::condition_variable freed;
        std::vector<std::vector<uint8_t>> spare;
        size_t made = 0;       // buffers ever allocated (stays small when reuse works)
        size_t live = 0;       // buffers Media Foundation still holds
        size_t peakLive = 0;

        std::vector<uint8_t> take(size_t bytes) {
            {
                std::lock_guard g(lock);
                ++live;
                peakLive = std::max(peakLive, live);
                while (!spare.empty()) {
                    auto v = std::move(spare.back());
                    spare.pop_back();
                    if (v.size() == bytes) return v;
                }
                ++made;
            }
            return std::vector<uint8_t>(bytes);
        }

        void give(std::vector<uint8_t>&& v) {
            {
                std::lock_guard g(lock);
                if (live > 0) --live;
                if (spare.size() < 16) spare.push_back(std::move(v));
            }
            freed.notify_all();
        }

        // waits (at most timeoutMs) until fewer than `limit` frames are inside Media Foundation; the time waited in ms
        double waitBelow(size_t limit, int timeoutMs) {
            auto t0 = std::chrono::steady_clock::now();
            std::unique_lock g(lock);
            freed.wait_for(g, std::chrono::milliseconds(timeoutMs), [&] { return live < limit; });
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        }
    };

    // frames allowed inside Media Foundation at once (the GPU encoders keep a few for themselves)
    constexpr size_t IN_FLIGHT = 8;

    // a frame's memory as Media Foundation's buffer type; back to the pool when the last reference goes
    class PooledBuffer final : public IMFMediaBuffer {
    public:
        static PooledBuffer* create(std::shared_ptr<BufferPool> pool, size_t bytes) { return new PooledBuffer(std::move(pool), bytes); }

        BYTE* data() { return m_data.data(); }

        STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
            if (!out) return E_POINTER;
            if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaBuffer)) {
                *out = static_cast<IMFMediaBuffer*>(this);
                AddRef();
                return S_OK;
            }
            *out = nullptr;
            return E_NOINTERFACE;
        }

        STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }

        STDMETHODIMP_(ULONG) Release() override {
            LONG n = InterlockedDecrement(&m_refs);
            if (n == 0) {
                m_pool->give(std::move(m_data));
                delete this;
            }
            return static_cast<ULONG>(n);
        }

        STDMETHODIMP Lock(BYTE** buffer, DWORD* max, DWORD* current) override {
            if (!buffer) return E_POINTER;
            *buffer = m_data.data();
            if (max) *max = static_cast<DWORD>(m_data.size());
            if (current) *current = m_length;
            return S_OK;
        }

        STDMETHODIMP Unlock() override { return S_OK; }

        STDMETHODIMP GetCurrentLength(DWORD* length) override {
            if (!length) return E_POINTER;
            *length = m_length;
            return S_OK;
        }

        STDMETHODIMP SetCurrentLength(DWORD length) override {
            if (length > m_data.size()) return E_INVALIDARG;
            m_length = length;
            return S_OK;
        }

        STDMETHODIMP GetMaxLength(DWORD* length) override {
            if (!length) return E_POINTER;
            *length = static_cast<DWORD>(m_data.size());
            return S_OK;
        }

    private:
        PooledBuffer(std::shared_ptr<BufferPool> pool, size_t bytes) : m_pool(std::move(pool)), m_data(m_pool->take(bytes)) {}
        ~PooledBuffer() = default;

        LONG volatile m_refs = 1;
        std::shared_ptr<BufferPool> m_pool;
        std::vector<uint8_t> m_data;
        DWORD m_length = 0;
    };

    // ---------------------------------------------------------------- the picture

    struct Picture {
        uint8_t const* bgra = nullptr;   // BGRA rows, w * 4 bytes each
        int w = 0, h = 0;
        bool bottomUp = true;            // OpenGL's order
    };

    // where the source goes in the output: the same size = straight copy; otherwise fitted (bilinear) with black bars
    struct Fit {
        int W = 0, H = 0, sw = 0, sh = 0;
        int ox = 0, oy = 0, outW = 0, outH = 0;
        bool same = false;
        std::vector<int> x0, x1, wx;
    };

    inline Fit makeFit(int W, int H, int sw, int sh) {
        Fit f;
        f.W = W;
        f.H = H;
        f.sw = std::max(1, sw);
        f.sh = std::max(1, sh);
        f.same = sw == W && sh == H;
        if (f.same) {
            f.outW = W;
            f.outH = H;
            return f;
        }
        double s = std::min(static_cast<double>(W) / f.sw, static_cast<double>(H) / f.sh);
        f.outW = std::clamp(static_cast<int>(f.sw * s + 0.5), 1, W);
        f.outH = std::clamp(static_cast<int>(f.sh * s + 0.5), 1, H);
        f.ox = (W - f.outW) / 2;
        f.oy = (H - f.outH) / 2;
        f.x0.resize(static_cast<size_t>(f.outW));
        f.x1.resize(static_cast<size_t>(f.outW));
        f.wx.resize(static_cast<size_t>(f.outW));
        for (int x = 0; x < f.outW; ++x) {
            double fx = std::clamp((x + 0.5) * f.sw / f.outW - 0.5, 0.0, f.sw - 1.0);
            auto i = static_cast<size_t>(x);
            f.x0[i] = static_cast<int>(fx);
            f.x1[i] = std::min(f.sw - 1, f.x0[i] + 1);
            f.wx[i] = static_cast<int>((fx - f.x0[i]) * 256.0);
        }
        return f;
    }

    // output row y (BGRA, W pixels): the source row itself when the sizes match, else filled into scratch
    inline uint8_t const* rowOf(Picture const& p, Fit const& f, int y, uint8_t* scratch) {
        size_t srcRow = static_cast<size_t>(p.w) * 4;
        auto src = [&](int sy) { return p.bgra + srcRow * static_cast<size_t>(p.bottomUp ? p.h - 1 - sy : sy); };
        if (f.same) return src(y);
        std::memset(scratch, 0, static_cast<size_t>(f.W) * 4);
        int ly = y - f.oy;
        if (ly < 0 || ly >= f.outH) return scratch;
        double fy = std::clamp((ly + 0.5) * f.sh / f.outH - 0.5, 0.0, f.sh - 1.0);
        int ya = static_cast<int>(fy), yb = std::min(f.sh - 1, ya + 1);
        int wy = static_cast<int>((fy - ya) * 256.0);
        uint8_t const* ra = src(ya);
        uint8_t const* rb = src(yb);
        uint8_t* dst = scratch + static_cast<size_t>(f.ox) * 4;
        for (int x = 0; x < f.outW; ++x) {
            auto i = static_cast<size_t>(x);
            int a = f.x0[i] * 4, b = f.x1[i] * 4, u = f.wx[i];
            for (int c = 0; c < 3; ++c) {
                int top = ra[a + c] * (256 - u) + ra[b + c] * u;
                int bottom = rb[a + c] * (256 - u) + rb[b + c] * u;
                dst[x * 4 + c] = static_cast<uint8_t>((top * (256 - wy) + bottom * wy) >> 16);
            }
            dst[x * 4 + 3] = 255;
        }
        return scratch;
    }

    // BGRA to NV12 (BT.709, 16..235); k = brightness out of 256 (the fades)
    inline void toNv12(Picture const& p, Fit const& f, int k, uint8_t* out, Workers& pool) {
        int W = f.W, H = f.H, pairs = H / 2;
        int parts = W * H < 400000 ? 1 : std::min(pairs, pool.size() * 4);
        pool.run(parts, [&](int part) {
            int from = static_cast<int>(static_cast<long long>(pairs) * part / parts);
            int to = static_cast<int>(static_cast<long long>(pairs) * (part + 1) / parts);
            std::vector<uint8_t> s0(static_cast<size_t>(W) * 4), s1(static_cast<size_t>(W) * 4);
            for (int pr = from; pr < to; ++pr) {
                int y = pr * 2;
                uint8_t const* a = rowOf(p, f, y, s0.data());
                uint8_t const* b = rowOf(p, f, y + 1, s1.data());
                uint8_t* ya = out + static_cast<size_t>(y) * static_cast<size_t>(W);
                uint8_t* yb = ya + W;
                uint8_t* uv = out + static_cast<size_t>(W) * static_cast<size_t>(H) + static_cast<size_t>(pr) * static_cast<size_t>(W);
                for (int x = 0; x < W; x += 2) {
                    uint8_t const* p0 = a + x * 4;
                    uint8_t const* p1 = p0 + 4;
                    uint8_t const* p2 = b + x * 4;
                    uint8_t const* p3 = p2 + 4;
                    int r0 = p0[2] * k >> 8, g0 = p0[1] * k >> 8, b0 = p0[0] * k >> 8;
                    int r1 = p1[2] * k >> 8, g1 = p1[1] * k >> 8, b1 = p1[0] * k >> 8;
                    int r2 = p2[2] * k >> 8, g2 = p2[1] * k >> 8, b2 = p2[0] * k >> 8;
                    int r3 = p3[2] * k >> 8, g3 = p3[1] * k >> 8, b3 = p3[0] * k >> 8;
                    ya[x] = static_cast<uint8_t>(((47 * r0 + 157 * g0 + 16 * b0 + 128) >> 8) + 16);
                    ya[x + 1] = static_cast<uint8_t>(((47 * r1 + 157 * g1 + 16 * b1 + 128) >> 8) + 16);
                    yb[x] = static_cast<uint8_t>(((47 * r2 + 157 * g2 + 16 * b2 + 128) >> 8) + 16);
                    yb[x + 1] = static_cast<uint8_t>(((47 * r3 + 157 * g3 + 16 * b3 + 128) >> 8) + 16);
                    int r = (r0 + r1 + r2 + r3 + 2) >> 2, g = (g0 + g1 + g2 + g3 + 2) >> 2, bl = (b0 + b1 + b2 + b3 + 2) >> 2;
                    uv[x] = static_cast<uint8_t>(((-26 * r - 87 * g + 112 * bl + 128) >> 8) + 128);
                    uv[x + 1] = static_cast<uint8_t>(((112 * r - 102 * g - 10 * bl + 128) >> 8) + 128);
                }
            }
        });
    }

    // BGRA to top-down RGB32 (when an encoder will not take NV12)
    inline void toRgb32(Picture const& p, Fit const& f, int k, uint8_t* out, Workers& pool) {
        int W = f.W, H = f.H;
        int parts = W * H < 400000 ? 1 : std::min(H, pool.size() * 4);
        pool.run(parts, [&](int part) {
            int from = static_cast<int>(static_cast<long long>(H) * part / parts);
            int to = static_cast<int>(static_cast<long long>(H) * (part + 1) / parts);
            std::vector<uint8_t> s(static_cast<size_t>(W) * 4);
            for (int y = from; y < to; ++y) {
                uint8_t const* src = rowOf(p, f, y, s.data());
                uint8_t* dst = out + static_cast<size_t>(y) * static_cast<size_t>(W) * 4;
                if (k >= 256) {
                    std::memcpy(dst, src, static_cast<size_t>(W) * 4);
                    continue;
                }
                for (int x = 0; x < W * 4; x += 4) {
                    dst[x] = static_cast<uint8_t>(src[x] * k >> 8);
                    dst[x + 1] = static_cast<uint8_t>(src[x + 1] * k >> 8);
                    dst[x + 2] = static_cast<uint8_t>(src[x + 2] * k >> 8);
                    dst[x + 3] = 255;
                }
            }
        });
    }

    // ---------------------------------------------------------------- the writer

    struct Config {
        std::wstring path;
        int width = 1920, height = 1080, fps = 60;
        int bitrateMbps = 40;
        int quality = 0;        // 0 = by bitrate; 1..100 = the encoder's quality mode (when it has one)
        bool hevc = false;
        bool hardware = true;
        int sampleRate = 0;     // 0 = no sound; 44100 / 48000 = 16-bit stereo PCM in, AAC out
    };

    struct Info {
        std::string encoder;          // the encoder Windows really chose
        bool gpu = false;             // a hardware (GPU) encoder
        bool nv12 = true;             // NV12 straight in (else RGB32 through Windows' converter)
        bool converter = false;       // Windows put a colour converter in front of the encoder
        bool qualityTaken = false;    // the encoder took the quality mode
        bool audio = false;           // the sound stream is there
    };

    // the encoder's quality mode (rate control "quality" + a 1..100 value): true when the encoder took it
    inline bool applyQuality(IMFSinkWriter* writer, DWORD stream, int quality) {
        ICodecAPI* api = nullptr;
        if (FAILED(writer->GetServiceForStream(stream, GUID_NULL, IID_PPV_ARGS(&api))) || !api) return false;
        static GUID const RATE_CONTROL = { 0x1c0608e9, 0x370c, 0x4710, { 0x8a, 0x58, 0xcb, 0x61, 0x81, 0xc4, 0x24, 0x23 } };
        static GUID const QUALITY = { 0xfcbf57a3, 0x7ea5, 0x4b0c, { 0x96, 0x44, 0x69, 0xb4, 0x0c, 0x39, 0xc3, 0x91 } };
        VARIANT v {};
        v.vt = VT_UI4;
        v.ulVal = 3;   // eAVEncCommonRateControlMode_Quality
        bool ok = SUCCEEDED(api->SetValue(&RATE_CONTROL, &v));
        v.ulVal = static_cast<ULONG>(std::clamp(quality, 1, 100));
        ok = SUCCEEDED(api->SetValue(&QUALITY, &v)) && ok;
        api->Release();
        return ok;
    }

    // which encoder (and converter) Windows put in the chain
    inline void describe(IMFSinkWriter* writer, DWORD video, Info& info) {
        IMFSinkWriterEx* ex = nullptr;
        if (FAILED(writer->QueryInterface(IID_PPV_ARGS(&ex))) || !ex) {
            info.encoder = "unknown encoder";
            return;
        }
        for (DWORD i = 0; i < 8; ++i) {
            GUID category = GUID_NULL;
            IMFTransform* t = nullptr;
            if (FAILED(ex->GetTransformForStream(video, i, &category, &t)) || !t) break;
            if (category == MFT_CATEGORY_VIDEO_ENCODER) {
                IMFAttributes* a = nullptr;
                if (SUCCEEDED(t->GetAttributes(&a)) && a) {
                    UINT32 len = 0;
                    info.gpu = SUCCEEDED(a->GetStringLength(MFT_ENUM_HARDWARE_URL_Attribute, &len));
                    WCHAR* name = nullptr;
                    if (SUCCEEDED(a->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &name, &len)) && name) {
                        info.encoder = narrow(name);
                        CoTaskMemFree(name);
                    }
                    a->Release();
                }
                if (info.encoder.empty()) info.encoder = info.gpu ? "GPU encoder" : "Windows software encoder";
            }
            else if (category == MFT_CATEGORY_VIDEO_PROCESSOR) {
                info.converter = true;
            }
            t->Release();
        }
        ex->Release();
        if (info.encoder.empty()) info.encoder = "unknown encoder";
    }

    // a writer for the config (COM and MFStartup on this thread first); false + the reason when it cannot
    inline bool open(Config const& c, IMFSinkWriter*& writer, DWORD& video, DWORD& audio, Info& info, std::string& error) {
        writer = nullptr;
        info = {};
        IMFAttributes* attrs = nullptr;
        MFCreateAttributes(&attrs, 2);
        attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, c.hardware ? TRUE : FALSE);
        HRESULT hr = MFCreateSinkWriterFromURL(c.path.c_str(), nullptr, attrs, &writer);
        releaseCom(attrs);
        if (FAILED(hr)) {
            error = std::format("could not create the video file (0x{:08X})", static_cast<unsigned>(hr));
            return false;
        }
        IMFMediaType* out = nullptr;
        MFCreateMediaType(&out);
        out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        out->SetGUID(MF_MT_SUBTYPE, c.hevc ? MFVideoFormat_HEVC : MFVideoFormat_H264);
        out->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(std::clamp(c.bitrateMbps, 1, 400)) * 1000000u);
        out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(out, MF_MT_FRAME_SIZE, static_cast<UINT32>(c.width), static_cast<UINT32>(c.height));
        MFSetAttributeRatio(out, MF_MT_FRAME_RATE, static_cast<UINT32>(c.fps), 1);
        MFSetAttributeRatio(out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        hr = writer->AddStream(out, &video);
        releaseCom(out);
        if (FAILED(hr)) {
            error = std::format("the {} encoder refused {}x{} at {} FPS (0x{:08X})", c.hevc ? "HEVC" : "H.264", c.width, c.height, c.fps,
                static_cast<unsigned>(hr));
            return false;
        }
        // NV12 straight in; RGB32 (through Windows' converter) only when the encoder will not take NV12
        for (int attempt = 0; attempt < 2; ++attempt) {
            bool nv12 = attempt == 0;
            IMFMediaType* in = nullptr;
            MFCreateMediaType(&in);
            in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            in->SetGUID(MF_MT_SUBTYPE, nv12 ? MFVideoFormat_NV12 : MFVideoFormat_RGB32);
            in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            in->SetUINT32(MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(nv12 ? c.width : c.width * 4));
            MFSetAttributeSize(in, MF_MT_FRAME_SIZE, static_cast<UINT32>(c.width), static_cast<UINT32>(c.height));
            MFSetAttributeRatio(in, MF_MT_FRAME_RATE, static_cast<UINT32>(c.fps), 1);
            MFSetAttributeRatio(in, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            if (nv12) {
                in->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
                in->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
            }
            hr = writer->SetInputMediaType(video, in, nullptr);
            releaseCom(in);
            if (SUCCEEDED(hr)) {
                info.nv12 = nv12;
                break;
            }
        }
        if (FAILED(hr)) {
            error = std::format("the encoder does not take the picture at {}x{} (0x{:08X})", c.width, c.height, static_cast<unsigned>(hr));
            return false;
        }
        info.qualityTaken = c.quality > 0 && applyQuality(writer, video, c.quality);
        if (c.sampleRate > 0) {
            IMFMediaType* aout = nullptr;
            IMFMediaType* ain = nullptr;
            MFCreateMediaType(&aout);
            aout->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            aout->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
            aout->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            aout->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32>(c.sampleRate));
            aout->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            aout->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);   // 192 kbit/s
            MFCreateMediaType(&ain);
            ain->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            ain->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            ain->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            ain->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32>(c.sampleRate));
            ain->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            ain->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
            ain->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32>(c.sampleRate * 4));
            info.audio = SUCCEEDED(writer->AddStream(aout, &audio)) && SUCCEEDED(writer->SetInputMediaType(audio, ain, nullptr));
            releaseCom(aout);
            releaseCom(ain);
        }
        hr = writer->BeginWriting();
        if (FAILED(hr)) {
            error = std::format("could not start: the encoder may not do {}x{} at {} FPS (0x{:08X})", c.width, c.height, c.fps,
                static_cast<unsigned>(hr));
            return false;
        }
        describe(writer, video, info);
        return true;
    }

    // ---------------------------------------------------------------- what this PC has (COM and MFStartup on this thread first)

    struct Encoders {
        bool h264 = false, h264Gpu = false;
        bool hevc = false, hevcGpu = false;
        std::string names;
    };

    inline Encoders scanEncoders() {
        Encoders e;
        auto scan = [&e](GUID subtype, UINT32 flags, bool keepNames) -> UINT32 {
            MFT_REGISTER_TYPE_INFO outType { MFMediaType_Video, subtype };
            IMFActivate** list = nullptr;
            UINT32 n = 0;
            if (FAILED(MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, flags, nullptr, &outType, &list, &n))) return 0;
            for (UINT32 i = 0; i < n; ++i) {
                if (keepNames) {
                    WCHAR* name = nullptr;
                    UINT32 len = 0;
                    if (SUCCEEDED(list[i]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &name, &len)) && name) {
                        if (!e.names.empty()) e.names += ", ";
                        e.names += narrow(name);
                        CoTaskMemFree(name);
                    }
                }
                list[i]->Release();
            }
            CoTaskMemFree(list);
            return n;
        };
        UINT32 all = MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER;
        UINT32 hw = MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER;
        e.h264 = scan(MFVideoFormat_H264, all, true) > 0;
        e.h264Gpu = scan(MFVideoFormat_H264, hw, false) > 0;
        e.hevc = scan(MFVideoFormat_HEVC, all, true) > 0;
        e.hevcGpu = scan(MFVideoFormat_HEVC, hw, false) > 0;
        return e;
    }

    // H.264 stops at level 5.2 in most encoders: 4096 x 2304 and 2,073,600 macroblocks a second (4K above ~64 FPS needs HEVC)
    inline bool h264Fits(int w, int h, int fps) {
        long long mbs = static_cast<long long>((w + 15) / 16) * ((h + 15) / 16);
        return w <= 4096 && h <= 2304 && mbs * fps <= 2073600;
    }

    // ---------------------------------------------------------------- reading a finished file back (no decoding: the stored frames)

    struct Check {
        bool ok = false;
        long long frames = 0;
        double fps = 0.0;
        int w = 0, h = 0;             // the picture shown (the display area when the file has one)
        int codedW = 0, codedH = 0;   // the stored size (encoders round it up to 16 / 32 lines; the display area crops it back)
        bool aperture = false;
        double videoSeconds = 0.0, audioSeconds = 0.0;
        std::string error;
    };

    inline Check checkFile(std::wstring const& path) {
        Check c;
        IMFSourceReader* reader = nullptr;
        if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader)) || !reader) {
            c.error = "the file could not be opened";
            return c;
        }
        IMFMediaType* type = nullptr;
        if (SUCCEEDED(reader->GetNativeMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, &type)) && type) {
            UINT32 num = 0, den = 1, w = 0, h = 0;
            MFGetAttributeRatio(type, MF_MT_FRAME_RATE, &num, &den);
            MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &w, &h);
            c.fps = den ? static_cast<double>(num) / den : 0.0;
            c.codedW = c.w = static_cast<int>(w);
            c.codedH = c.h = static_cast<int>(h);
            MFVideoArea area {};
            UINT32 got = 0;
            if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area), &got)) && got == sizeof(area)) {
                c.aperture = true;
                c.w = static_cast<int>(area.Area.cx);
                c.h = static_cast<int>(area.Area.cy);
            }
            type->Release();
        }
        auto readAll = [&](DWORD stream, long long* count) -> double {
            reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
            if (FAILED(reader->SetStreamSelection(stream, TRUE))) return 0.0;
            PROPVARIANT start;
            PropVariantInit(&start);
            start.vt = VT_I8;
            start.hVal.QuadPart = 0;
            reader->SetCurrentPosition(GUID_NULL, start);
            LONGLONG end = 0;
            while (true) {
                DWORD flags = 0;
                LONGLONG ts = 0;
                IMFSample* sample = nullptr;
                if (FAILED(reader->ReadSample(stream, 0, nullptr, &flags, &ts, &sample))) break;
                if (sample) {
                    if (count) ++*count;
                    LONGLONG d = 0;
                    sample->GetSampleDuration(&d);
                    end = std::max(end, ts + d);
                    sample->Release();
                }
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
            }
            return static_cast<double>(end) / 1e7;
        };
        c.videoSeconds = readAll(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &c.frames);
        c.audioSeconds = readAll(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr);
        reader->Release();
        c.ok = c.frames > 0;
        if (!c.ok) c.error = "no video frames in the file";
        return c;
    }
}
