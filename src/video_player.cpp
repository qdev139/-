#include "video_player.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#ifdef GEODE_IS_WINDOWS
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "propsys.lib")
#endif

using namespace geode::prelude;

// VIDEO BACKGROUNDS (v1.67.0): see video_player.hpp.

namespace synca::video {

#ifdef GEODE_IS_WINDOWS
namespace {
    template <typename T>
    void release(T*& p) {
        if (p) p->Release();
        p = nullptr;
    }

    // an open reader that gives RGB32 frames of the first video stream only (audio never selected: no sound)
    struct Reader {
        IMFSourceReader* reader = nullptr;
        UINT32 w = 0, h = 0;          // the picture you see (the decoder's frame may be padded bigger: fullW x fullH)
        UINT32 fullW = 0, fullH = 0, cropX = 0, cropY = 0;
        LONG stride = 0;

        void readType(IMFMediaType* cur) {
            MFGetAttributeSize(cur, MF_MT_FRAME_SIZE, &fullW, &fullH);
            UINT32 s = 0;
            if (SUCCEEDED(cur->GetUINT32(MF_MT_DEFAULT_STRIDE, &s))) stride = static_cast<LONG>(static_cast<INT32>(s));
            else stride = 0;   // unknown: the buffer tells
            w = fullW;
            h = fullH;
            cropX = cropY = 0;
            MFVideoArea area {};
            UINT32 size = 0;
            if (SUCCEEDED(cur->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area), &size)) && size == sizeof(area)) {
                UINT32 ax = static_cast<UINT32>(std::max<LONG>(0, area.OffsetX.value)), ay = static_cast<UINT32>(std::max<LONG>(0, area.OffsetY.value));
                if (area.Area.cx > 0 && area.Area.cy > 0 && ax + area.Area.cx <= fullW && ay + area.Area.cy <= fullH) {
                    cropX = ax;
                    cropY = ay;
                    w = static_cast<UINT32>(area.Area.cx);
                    h = static_cast<UINT32>(area.Area.cy);
                }
            }
        }
        bool comOk = false, mfOk = false;

        bool open(std::filesystem::path const& file, std::string& error) {
            comOk = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            mfOk = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
            if (!mfOk) {
                error = "Media Foundation is not available";
                return false;
            }
            IMFAttributes* attr = nullptr;
            MFCreateAttributes(&attr, 2);
            if (attr) attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
            HRESULT hr = MFCreateSourceReaderFromURL(file.wstring().c_str(), attr, &reader);
            release(attr);
            if (FAILED(hr) || !reader) {
                error = "the video cannot be opened (missing file or an unsupported format)";
                return false;
            }
            reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
            reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);
            IMFMediaType* type = nullptr;
            MFCreateMediaType(&type);
            type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type);
            release(type);
            if (FAILED(hr)) {
                error = "this video's codec cannot be decoded by Windows";
                return false;
            }
            IMFMediaType* cur = nullptr;
            if (FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &cur)) || !cur) {
                error = "the video has no picture";
                return false;
            }
            readType(cur);
            release(cur);
            if (w == 0 || h == 0 || w > 8192 || h > 8192) {
                error = "the video's size is not usable";
                return false;
            }
            return true;
        }

        // the next frame converted to RGBA at out->w x out->h (nearest of 2x2 averages); false at the end of the stream; ts in 100 ns
        bool next(Frame& out, LONGLONG& ts, bool& end, std::string& error, double from = 0.0, double until = 0.0) {
            end = false;
            DWORD index = 0, flags = 0;
            IMFSample* sample = nullptr;
            HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, &index, &flags, &ts, &sample);
            if (FAILED(hr)) {
                error = "decoding failed";
                return false;
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                end = true;
                release(sample);
                return false;
            }
            if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {   // the decoder changed its frame size (padding found late)
                IMFMediaType* cur = nullptr;
                if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &cur)) && cur) readType(cur);
                release(cur);
            }
            if (!sample) return false;
            if (until > 0.0 && ts / 1e7 >= until) end = true;
            if (end || ts / 1e7 < from) {   // (only passed on the way to where it goes on: not converted)
                release(sample);
                return false;
            }
            IMFMediaBuffer* buffer = nullptr;
            sample->ConvertToContiguousBuffer(&buffer);
            release(sample);
            if (!buffer) return false;
            // the real row pitch: a 2D buffer says it; otherwise the stride of the type, otherwise the buffer's length / rows
            BYTE* data = nullptr;
            DWORD len = 0;
            LONG pitch = 0;
            IMF2DBuffer* twoD = nullptr;
            buffer->QueryInterface(IID_PPV_ARGS(&twoD));
            bool locked2D = false;
            if (twoD && SUCCEEDED(twoD->Lock2D(&data, &pitch)) && data) locked2D = true;
            else {
                data = nullptr;
                if (FAILED(buffer->Lock(&data, nullptr, &len)) || !data) {
                    release(twoD);
                    release(buffer);
                    return false;
                }
                pitch = stride != 0 ? stride : static_cast<LONG>(len / std::max<UINT32>(1, fullH));
                if (static_cast<DWORD>(std::abs(pitch)) * fullH > len) pitch = static_cast<LONG>(len / std::max<UINT32>(1, fullH));
                if (pitch < 0) data += static_cast<size_t>(-pitch) * (fullH - 1);   // bottom-up: the first row is at the end
            }
            if (std::abs(pitch) < static_cast<LONG>(fullW * 4)) {   // makes no sense: do not read past the rows
                if (locked2D) twoD->Unlock2D();
                else buffer->Unlock();
                release(twoD);
                release(buffer);
                return false;
            }
            out.rgba.resize(static_cast<size_t>(out.w) * out.h * 4);
            float sx = static_cast<float>(w) / out.w, sy = static_cast<float>(h) / out.h;
            for (int y = 0; y < out.h; ++y) {
                int srcY = static_cast<int>(cropY) + std::min<int>(static_cast<int>(h) - 1, static_cast<int>((y + 0.5f) * sy));
                BYTE const* row = data + static_cast<ptrdiff_t>(srcY) * pitch;
                uint8_t* dst = &out.rgba[static_cast<size_t>(y) * out.w * 4];
                for (int x = 0; x < out.w; ++x) {
                    int srcX = static_cast<int>(cropX) + std::min<int>(static_cast<int>(w) - 1, static_cast<int>((x + 0.5f) * sx));
                    BYTE const* p = row + srcX * 4;   // B G R X
                    dst[x * 4] = p[2];
                    dst[x * 4 + 1] = p[1];
                    dst[x * 4 + 2] = p[0];
                    dst[x * 4 + 3] = 255;
                }
            }
            if (locked2D) twoD->Unlock2D();
            else buffer->Unlock();
            release(twoD);
            release(buffer);
            return true;
        }

        void rewind(double seconds = 0.0) {
            PROPVARIANT var;
            PropVariantInit(&var);
            var.vt = VT_I8;
            var.hVal.QuadPart = static_cast<LONGLONG>(seconds * 1e7);
            reader->SetCurrentPosition(GUID_NULL, var);
            PropVariantClear(&var);
        }

        ~Reader() {
            release(reader);
            if (mfOk) MFShutdown();
            if (comOk) CoUninitialize();
        }
    };
}

bool firstFrame(std::filesystem::path const& file, int maxWidth, Frame& out, std::string& error) {
    Reader r;
    if (!r.open(file, error)) return false;
    out.w = std::min<int>(maxWidth, static_cast<int>(r.w));
    out.h = std::max(1, static_cast<int>(r.h * (static_cast<float>(out.w) / r.w)));
    LONGLONG ts = 0;
    bool end = false;
    for (int tries = 0; tries < 30; ++tries) {
        if (r.next(out, ts, end, error)) return true;
        if (end || !error.empty()) break;
    }
    if (error.empty()) error = "no frame could be read";
    return false;
}

#else
bool firstFrame(std::filesystem::path const&, int, Frame&, std::string& error) {
    error = "videos are only played on Windows";
    return false;
}
#endif

struct Player::Shared {
    std::mutex mutex;
    std::deque<std::pair<double, Frame>> ready;   // (seconds, frame), oldest first
    std::vector<Frame> spare;                     // reused buffers
    std::atomic<bool> stop { false };
    std::atomic<bool> failed { false };
    std::string error;
    int w = 0, h = 0;
    double seek = -1.0;                           // go on from here (-1: nothing asked)
    std::thread worker;
};

Player* Player::create(std::filesystem::path const& file, int maxWidth, double loopAt) {
    auto* p = new Player();
    if (!p->init()) {
        delete p;
        return nullptr;
    }
    p->autorelease();
    p->setOpacity(0);
    auto shared = std::make_shared<Shared>();
    p->m_shared = shared;
    p->m_loop = loopAt;
#ifdef GEODE_IS_WINDOWS
    shared->worker = std::thread([shared, file, maxWidth, loopAt] {
        Reader r;
        std::string error;
        if (!r.open(file, error)) {
            std::lock_guard lock(shared->mutex);
            shared->error = error;
            shared->failed = true;
            return;
        }
        int w = std::min<int>(maxWidth, static_cast<int>(r.w));
        int h = std::max(1, static_cast<int>(r.h * (static_cast<float>(w) / r.w)));
        {
            std::lock_guard lock(shared->mutex);
            shared->w = w;
            shared->h = h;
        }
        double base = 0.0, last = 0.0, from = 0.0;
        int emptyLoops = 0;
        while (!shared->stop) {
            {
                std::unique_lock lock(shared->mutex);
                if (shared->seek >= 0.0) {
                    from = shared->seek;
                    shared->seek = -1.0;
                    base = 0.0;
                    r.rewind(from);
                }
                if (shared->ready.size() >= 4) {   // enough decoded ahead: wait (bounded queue)
                    lock.unlock();
                    std::this_thread::sleep_for(std::chrono::milliseconds(4));
                    continue;
                }
            }
            Frame f;
            {
                std::lock_guard lock(shared->mutex);
                if (!shared->spare.empty()) {
                    f = std::move(shared->spare.back());
                    shared->spare.pop_back();
                }
            }
            f.w = w;
            f.h = h;
            LONGLONG ts = 0;
            bool end = false;
            if (r.next(f, ts, end, error, from, loopAt)) {
                emptyLoops = 0;
                from = 0.0;
                double t = base + ts / 1e7;
                last = t;
                std::lock_guard lock(shared->mutex);
                if (shared->seek < 0.0) shared->ready.emplace_back(t, std::move(f));
            }
            else if (end) {
                // loop: the next pass continues the time line (no gap, no jump back)
                if (++emptyLoops > 3) {
                    std::lock_guard lock(shared->mutex);
                    shared->error = "the video has no frames";
                    shared->failed = true;
                    return;
                }
                base = loopAt > 0.0 ? base + loopAt : last + 1.0 / 30.0;
                from = 0.0;
                r.rewind();
            }
            else if (!error.empty()) {
                std::lock_guard lock(shared->mutex);
                shared->error = error;
                shared->failed = true;
                return;
            }
        }
    });
#else
    shared->failed = true;
    shared->error = "videos are only played on Windows";
#endif
    p->scheduleUpdate();
    return p;
}

Player::~Player() {
    if (m_shared) {
        m_shared->stop = true;
        if (m_shared->worker.joinable()) m_shared->worker.join();
    }
}

bool Player::failed() const {
    return m_shared && m_shared->failed;
}

std::string Player::error() const {
    if (!m_shared) return {};
    std::lock_guard lock(m_shared->mutex);
    return m_shared->error;
}

void Player::follow(double seconds) {
    if (!m_shared || m_loop <= 0.0) return;
    m_follows = true;
    double off = std::remainder(seconds - m_clock, m_loop);
    if (std::abs(off) < 0.4) {
        m_clock += off * 0.1;   // (the sound tells its place in small steps: taken over softly)
        return;
    }
    std::lock_guard lock(m_shared->mutex);
    for (auto& f : m_shared->ready) m_shared->spare.push_back(std::move(f.second));
    m_shared->ready.clear();
    m_shared->seek = m_clock = std::clamp(seconds, 0.0, m_loop - 0.1);
}

void Player::update(float dt) {
    if (!m_shared) return;
    m_clock += std::min(dt, 0.1f);
    Frame frame;
    bool have = false;
    {
        std::lock_guard lock(m_shared->mutex);
        // the newest frame that is due (older ones go back to the pool)
        while (!m_shared->ready.empty() && (m_shared->ready.front().first <= m_clock || !m_ready)) {
            if (have) m_shared->spare.push_back(std::move(frame));
            if (!m_ready && !m_follows) m_clock = m_shared->ready.front().first;   // the clock starts at the first frame
            frame = std::move(m_shared->ready.front().second);
            m_shared->ready.pop_front();
            have = true;
            if (!m_ready) break;
        }
        // far behind (a long pause): catch up to the decoder
        if (!m_shared->ready.empty() && m_clock - m_shared->ready.front().first > 1.0) m_clock = m_shared->ready.front().first;
        if (m_ready && m_shared->ready.empty() == false && m_shared->ready.front().first > m_clock + 2.0) m_clock = m_shared->ready.front().first;
    }
    if (!have) return;
    if (!getTexture() || m_texW != frame.w || m_texH != frame.h) {
        auto* tex = new CCTexture2D();
        if (tex->initWithData(frame.rgba.data(), kCCTexture2DPixelFormat_RGBA8888, frame.w, frame.h,
                CCSize(static_cast<float>(frame.w), static_cast<float>(frame.h)))) {
            tex->setAntiAliasTexParameters();
            setTexture(tex);
            setTextureRect(CCRect(0.f, 0.f, tex->getContentSize().width, tex->getContentSize().height));
            m_texW = frame.w;
            m_texH = frame.h;
        }
        tex->release();
    }
    else {
        ccGLBindTexture2D(getTexture()->getName());
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, frame.w, frame.h, GL_RGBA, GL_UNSIGNED_BYTE, frame.rgba.data());
    }
    if (!m_ready) {
        m_ready = true;
        runAction(CCFadeIn::create(0.5f));
    }
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->spare.push_back(std::move(frame));
    }
}

}
