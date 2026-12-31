// Looks into a finished click sync video: how long the picture and the sound are, a few pictures, and where the clicks are heard against where the
// game took them (the list the test tool writes: press|release,raw,taken in seconds of the video).
//   clipcheck.exe video.mp4 clicks.csv outfolder
#include "../../src/render_encoder.hpp"
#include "../../src/clip_audio.hpp"
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace synca::clip::audio;

static bool decode(wchar_t const* file, Tape& out) {
    IMFSourceReader* reader = nullptr;
    if (FAILED(MFCreateSourceReaderFromURL(file, nullptr, &reader))) return false;
    constexpr auto AUDIO = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    IMFMediaType* want = nullptr;
    MFCreateMediaType(&want);
    want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    if (FAILED(reader->SetCurrentMediaType(AUDIO, nullptr, want))) return false;
    IMFMediaType* now = nullptr;
    reader->GetCurrentMediaType(AUDIO, &now);
    UINT32 rate = 0, channels = 0;
    now->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    now->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
    out.start(1, static_cast<int>(rate));
    long long at = 0;
    LONGLONG first = -1;
    std::vector<float> mono;
    while (true) {
        DWORD flags = 0;
        LONGLONG time = 0;
        IMFSample* sample = nullptr;
        if (FAILED(reader->ReadSample(AUDIO, 0, nullptr, &flags, &time, &sample)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
        if (!sample) continue;
        if (first < 0) first = time;
        IMFMediaBuffer* buffer = nullptr;
        sample->ConvertToContiguousBuffer(&buffer);
        BYTE* data = nullptr;
        DWORD bytes = 0;
        buffer->Lock(&data, nullptr, &bytes);
        auto const* f = reinterpret_cast<float const*>(data);
        size_t n = bytes / 4 / channels;
        mono.resize(n);
        for (size_t i = 0; i < n; ++i) mono[i] = 0.5f * (f[i * channels] + f[i * channels + channels - 1]);
        at += static_cast<long long>(n);
        out.add(mono.data(), n, static_cast<double>(first) / 1e7 + static_cast<double>(at) / rate);
        buffer->Unlock();
        buffer->Release();
        sample->Release();
    }
    std::printf("sound: %u Hz, %u channels, %.3f s, first piece at %.4f s\n", rate, channels, static_cast<double>(at) / rate, static_cast<double>(first) / 1e7);
    return true;
}

static void pictures(wchar_t const* file, std::wstring const& folder, double seconds) {
    IMFAttributes* attrs = nullptr;
    MFCreateAttributes(&attrs, 1);
    attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    IMFSourceReader* reader = nullptr;
    if (FAILED(MFCreateSourceReaderFromURL(file, attrs, &reader))) return;
    constexpr auto VIDEO = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    IMFMediaType* want = nullptr;
    MFCreateMediaType(&want);
    want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    want->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (FAILED(reader->SetCurrentMediaType(VIDEO, nullptr, want))) return;
    IMFMediaType* now = nullptr;
    reader->GetCurrentMediaType(VIDEO, &now);
    UINT32 w = 0, h = 0;
    MFGetAttributeSize(now, MF_MT_FRAME_SIZE, &w, &h);
    int shot = 0;
    double next = 0.0;
    while (shot < 4) {
        DWORD flags = 0;
        LONGLONG time = 0;
        IMFSample* sample = nullptr;
        if (FAILED(reader->ReadSample(VIDEO, 0, nullptr, &flags, &time, &sample)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
        if (!sample) continue;
        if (static_cast<double>(time) / 1e7 >= next) {
            IMFMediaBuffer* buffer = nullptr;
            sample->ConvertToContiguousBuffer(&buffer);
            BYTE* data = nullptr;
            DWORD bytes = 0;
            buffer->Lock(&data, nullptr, &bytes);
            BITMAPFILEHEADER head {};
            BITMAPINFOHEADER info {};
            info.biSize = sizeof(info);
            info.biWidth = static_cast<LONG>(w);
            info.biHeight = -static_cast<LONG>(h);
            info.biPlanes = 1;
            info.biBitCount = 32;
            head.bfType = 0x4D42;
            head.bfOffBits = sizeof(head) + sizeof(info);
            head.bfSize = head.bfOffBits + w * h * 4;
            std::ofstream out(folder + L"\\video" + std::to_wstring(shot) + L".bmp", std::ios::binary);
            out.write(reinterpret_cast<char const*>(&head), sizeof(head));
            out.write(reinterpret_cast<char const*>(&info), sizeof(info));
            out.write(reinterpret_cast<char const*>(data), static_cast<std::streamsize>(std::min<DWORD>(bytes, w * h * 4)));
            buffer->Unlock();
            buffer->Release();
            std::printf("picture %d is from second %.3f\n", shot, static_cast<double>(time) / 1e7);
            ++shot;
            next = seconds * shot / 4.0;
        }
        sample->Release();
    }
}

int wmain(int n, wchar_t** arg) {
    if (n < 4) return 2;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION);
    auto c = synca::render::enc::checkFile(arg[1]);
    std::printf("picture: %dx%d at %.2f, %lld frames, %.3f s | sound %.3f s | %s\n", c.w, c.h, c.fps, c.frames, c.videoSeconds, c.audioSeconds, c.ok ? "ok" : c.error.c_str());
    Tape sound;
    if (!decode(arg[1], sound)) std::printf("no sound could be read\n");
    float loud = 0.f;
    double sum = 0.0;
    for (size_t i = 0; i < sound.size(); ++i) {
        float x = sound.at(static_cast<long long>(i), 0);
        loud = std::max(loud, std::abs(x));
        sum += x * x;
    }
    std::printf("loudest %.3f, average %.4f\n", loud, std::sqrt(sum / std::max<size_t>(1, sound.size())));
    pictures(arg[1], arg[3], c.videoSeconds);
    std::ifstream in(arg[2]);
    auto heard = onsets(sound);
    int count = 0, moved = 0, left = 0;
    double worst = 0.0, all = 0.0, most = 0.0;
    std::vector<Click> clicks;
    for (std::string line; std::getline(in, line);) {
        std::stringstream s(line);
        std::string kind, raw, del;
        if (!std::getline(s, kind, ',') || !std::getline(s, raw, ',') || !std::getline(s, del, ',')) continue;
        clicks.push_back({ kind == "press", std::stod(raw), std::stod(del) });
    }
    auto nearest = [&](double t) {
        double best = 9.0;
        for (double o : heard) if (double d = o / sound.rate - t; std::abs(d) < std::abs(best)) best = d;
        return best;
    };
    for (auto const& k : clicks) {
        if (k.del < 0.0) continue;
        double off = nearest(k.del);
        ++count;
        worst = std::max(worst, std::abs(off));
        all += off;
        double held = k.del - k.raw;
        most = std::max(most, held);
        if (held > 0.0015) ++moved;
        std::printf("%s  finger %.4f  game %.4f  held %5.1f ms  heard %+.2f ms from it\n", k.down ? "press  " : "release", k.raw, k.del, held * 1000.0, off * 1000.0);
        if (held > 0.02 && std::abs(nearest(k.raw)) < 0.004) ++left;
    }
    std::printf("%d clicks, %d held back (%.1f ms at most) | heard %.2f ms off at most, %+.2f on average | %d left where the finger was | %zu sounds heard\n", count, moved, most * 1000.0,
        worst * 1000.0, count ? all / count * 1000.0 : 0.0, left, heard.size());
    MFShutdown();
    return 0;
}
