// RENDER BENCHMARK (v1.62.0). Runs the mod's own encoder core (src/render_encoder.hpp: NV12 conversion on the thread pool, reused
// frame memory, Media Foundation's writer with the level's sound in step) on this PC, for the presets of the macro window's RENDER tab:
// 3 seconds of a moving picture each, then every file is read back and its frame count, FPS, size and length are checked.
// "long" renders 1080p120 for a long video and prints the speed of every 10% to show whether it slows down over time.
//
// It measures the encoder side only: the game's own drawing and the GPU read-back of the picture are not in it (they need the game).
//
// Build (x64):  cl /std:c++20 /O2 /EHsc /nologo tools\renderbench.cpp /Fe:renderbench.exe
// Run:          renderbench.exe [seconds] [folder]      renderbench.exe long [seconds] [folder]

#include "../src/render_encoder.hpp"

#include <psapi.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

using namespace synca::render::enc;
using Clock = std::chrono::steady_clock;

namespace {
    struct Preset {
        char const* name;
        int w, h, fps;
        int srcW, srcH;   // the game window's size (the same = straight copy; smaller = scaled up)
        int quality = 0;  // 0 = by bitrate
        bool hw = true;
    };

    double ms(Clock::duration d) {
        return std::chrono::duration<double, std::milli>(d).count();
    }

    std::string pcts(std::vector<double> v) {
        if (v.empty()) return "-";
        std::sort(v.begin(), v.end());
        auto at = [&](double q) { return v[std::min(v.size() - 1, static_cast<size_t>(q * static_cast<double>(v.size() - 1) + 0.5))]; };
        return std::format("{:.1f}/{:.1f}/{:.1f}", at(0.5), at(0.95), at(0.99));
    }

    size_t peakMb() {
        PROCESS_MEMORY_COUNTERS pmc {};
        GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
        return pmc.PeakWorkingSetSize / (1024 * 1024);
    }

    size_t nowMb() {
        PROCESS_MEMORY_COUNTERS pmc {};
        GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
        return pmc.WorkingSetSize / (1024 * 1024);
    }

    // a moving picture, different in every frame (like the level scrolling): gradients, bars and fine detail
    std::vector<std::vector<uint8_t>> makeSources(int w, int h, int count) {
        std::vector<std::vector<uint8_t>> out(static_cast<size_t>(count), std::vector<uint8_t>(static_cast<size_t>(w) * static_cast<size_t>(h) * 4));
        for (int s = 0; s < count; ++s) {
            auto& px = out[static_cast<size_t>(s)];
            int shift = s * 23;
            for (int y = 0; y < h; ++y) {
                uint8_t* row = px.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
                for (int x = 0; x < w; ++x) {
                    int xs = x + shift;
                    bool bar = ((xs / 96) & 1) != 0 && y > h / 3 && y < h * 2 / 3;
                    row[x * 4 + 0] = static_cast<uint8_t>(bar ? 240 : (xs * 255 / (w + 200)) & 255);
                    row[x * 4 + 1] = static_cast<uint8_t>(bar ? 60 : ((y * 2 + xs / 5) & 255));
                    row[x * 4 + 2] = static_cast<uint8_t>(bar ? 180 : (((xs ^ y) * 7) & 255));
                    row[x * 4 + 3] = 255;
                }
            }
        }
        return out;
    }

    struct Result {
        bool ok = false;
        std::string error;
        Info info;
        int frames = 0;
        double wall = 0.0;
        std::vector<double> convert, encode;
        Check check;
        size_t peak = 0;
        std::vector<double> chunkRates;   // frames a second in every 10% (long run)
        std::vector<size_t> chunkMb;
        bool hevc = false;
    };

    Result run(Preset const& p, int seconds, std::filesystem::path const& folder, bool keepFile, bool chunks) {
        Result r;
        Config c;
        c.path = (folder / std::format("bench-{}.mp4", p.name)).wstring();
        c.width = p.w;
        c.height = p.h;
        c.fps = p.fps;
        double load = static_cast<double>(p.w) * p.h * p.fps / (1920.0 * 1080.0 * 60.0);
        c.bitrateMbps = std::clamp(static_cast<int>(40.0 * load), 40, 400);
        Encoders const e = scanEncoders();
        c.hevc = !h264Fits(p.w, p.h, p.fps) && e.hevc;
        c.hardware = p.hw;
        c.quality = p.quality;
        c.sampleRate = 48000;
        r.hevc = c.hevc;
        IMFSinkWriter* writer = nullptr;
        DWORD video = 0, audio = 0;
        if (!open(c, writer, video, audio, r.info, r.error)) {
            releaseCom(writer);
            return r;
        }
        auto sources = makeSources(p.srcW, p.srcH, 4);
        Workers pool(std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 2, 0, 11));
        auto buffers = std::make_shared<BufferPool>();
        Fit fit = makeFit(p.w, p.h, p.srcW, p.srcH);
        size_t bytes = r.info.nv12 ? static_cast<size_t>(p.w) * p.h * 3 / 2 : static_cast<size_t>(p.w) * p.h * 4;
        r.frames = p.fps * seconds;
        long long audioWritten = 0;
        std::vector<int16_t> chunk;
        double phase = 0.0;
        auto t0 = Clock::now();
        auto chunkStart = t0;
        int chunkFrames = std::max(1, r.frames / 10);
        r.ok = true;
        for (int i = 0; i < r.frames; ++i) {
            double held = buffers->waitBelow(IN_FLIGHT, 3000);
            auto a = Clock::now();
            Picture pic { sources[static_cast<size_t>(i & 3)].data(), p.srcW, p.srcH, true };
            auto* buffer = PooledBuffer::create(buffers, bytes);
            if (r.info.nv12) toNv12(pic, fit, 256, buffer->data(), pool);
            else toRgb32(pic, fit, 256, buffer->data(), pool);
            buffer->SetCurrentLength(static_cast<DWORD>(bytes));
            auto b = Clock::now();
            IMFSample* sample = nullptr;
            MFCreateSample(&sample);
            sample->AddBuffer(buffer);
            LONGLONG start = frameTime(i, p.fps);
            sample->SetSampleTime(start);
            sample->SetSampleDuration(frameTime(i + 1, p.fps) - start);
            HRESULT hr = writer->WriteSample(video, sample);
            releaseCom(sample);
            buffer->Release();
            auto d = Clock::now();
            r.convert.push_back(ms(b - a));
            r.encode.push_back(ms(d - b) + held);
            if (FAILED(hr)) {
                r.ok = false;
                r.error = std::format("frame {} refused (0x{:08X})", i, static_cast<unsigned>(hr));
                break;
            }
            // the sound for this frame, written right after it (as the mod does): a 440 Hz tone
            if (r.info.audio) {
                long long target = static_cast<long long>(i + 1) * c.sampleRate / p.fps;
                long long count = target - audioWritten;
                if (count > 0) {
                    chunk.resize(static_cast<size_t>(count) * 2);
                    for (long long k = 0; k < count; ++k) {
                        auto v = static_cast<int16_t>(std::sin(phase) * 6000.0);
                        phase += 2.0 * 3.14159265358979 * 440.0 / c.sampleRate;
                        chunk[static_cast<size_t>(k) * 2] = v;
                        chunk[static_cast<size_t>(k) * 2 + 1] = v;
                    }
                    IMFMediaBuffer* ab = nullptr;
                    IMFSample* as = nullptr;
                    DWORD len = static_cast<DWORD>(chunk.size() * sizeof(int16_t));
                    if (SUCCEEDED(MFCreateMemoryBuffer(len, &ab))) {
                        BYTE* data = nullptr;
                        ab->Lock(&data, nullptr, nullptr);
                        std::memcpy(data, chunk.data(), len);
                        ab->Unlock();
                        ab->SetCurrentLength(len);
                        MFCreateSample(&as);
                        as->AddBuffer(ab);
                        as->SetSampleTime(audioWritten * 10000000LL / c.sampleRate);
                        as->SetSampleDuration(target * 10000000LL / c.sampleRate - audioWritten * 10000000LL / c.sampleRate);
                        writer->WriteSample(audio, as);
                    }
                    releaseCom(as);
                    releaseCom(ab);
                    audioWritten = target;
                }
            }
            if (chunks && (i + 1) % chunkFrames == 0) {
                auto now = Clock::now();
                r.chunkRates.push_back(chunkFrames / std::chrono::duration<double>(now - chunkStart).count());
                r.chunkMb.push_back(nowMb());
                chunkStart = now;
            }
        }
        if (r.ok && FAILED(writer->Finalize())) {
            r.ok = false;
            r.error = "Finalize failed";
        }
        releaseCom(writer);
        r.wall = std::chrono::duration<double>(Clock::now() - t0).count();
        r.peak = peakMb();
        if (r.ok) r.check = checkFile(c.path);
        if (!keepFile) {
            std::error_code ec;
            std::filesystem::remove(c.path, ec);
        }
        {
            std::lock_guard g(buffers->lock);
            std::printf("    (frame buffers allocated for %d frames: %zu, most inside the encoder at once: %zu)\n", r.frames, buffers->made, buffers->peakLive);
        }
        return r;
    }

    void print(Preset const& p, Result const& r) {
        if (p.quality > 0) std::printf("    quality mode %d: %s\n", p.quality, r.info.qualityTaken ? "TAKEN by the encoder" : "REFUSED (bitrate used)");
        if (!r.ok) {
            std::printf("%-22s FAILED: %s\n", p.name, r.error.c_str());
            return;
        }
        double rate = r.frames / r.wall;
        bool right = r.check.ok && r.check.frames == r.frames && std::abs(r.check.fps - p.fps) < 0.01 && r.check.w == p.w && r.check.h == p.h
            && std::abs(r.check.videoSeconds - static_cast<double>(r.frames) / p.fps) < 0.02;
        std::printf("%-22s %-5s %-34s %-3s %-5s %5d fr %6.2f s %6.0f fr/s %5.1fx  conv %-15s enc %-16s peak %4zu MB | file: %s %lld fr %.2f FPS %dx%d (stored %dx%d%s) %.3f s, sound %.3f s\n",
            p.name, r.hevc ? "HEVC" : "H.264",
            r.info.encoder.substr(0, 34).c_str(), r.info.gpu ? "GPU" : "SW", r.info.nv12 ? "NV12" : "RGB", r.frames, r.wall, rate, rate / p.fps,
            pcts(r.convert).c_str(), pcts(r.encode).c_str(), r.peak, right ? "OK" : "WRONG", r.check.frames, r.check.fps, r.check.w, r.check.h,
            r.check.codedW, r.check.codedH, r.check.aperture ? ", crop in file" : "", r.check.videoSeconds, r.check.audioSeconds);
    }
}

int main(int argc, char** argv) {
    bool longRun = argc > 1 && std::string(argv[1]) == "long";
    int argBase = longRun ? 2 : 1;
    int seconds = argc > argBase ? std::max(1, std::atoi(argv[argBase])) : (longRun ? 60 : 3);
    std::filesystem::path folder = argc > argBase + 1 ? std::filesystem::path(argv[argBase + 1]) : std::filesystem::temp_directory_path();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION);
    Encoders e = scanEncoders();
    std::printf("Encoders: H.264 %s (GPU %s), HEVC %s (GPU %s)\n  %s\nThreads: %u\n\n", e.h264 ? "yes" : "no", e.h264Gpu ? "yes" : "no",
        e.hevc ? "yes" : "no", e.hevcGpu ? "yes" : "no", e.names.c_str(), std::thread::hardware_concurrency());
    if (longRun) {
        Preset p { "1080p120-long", 1920, 1080, 120, 1920, 1080 };
        std::printf("LONG RUN: %s, %d s of video (%d frames)\n", p.name, seconds, p.fps * seconds);
        Result r = run(p, seconds, folder, false, true);
        print(p, r);
        std::printf("frames/s per 10%%:");
        for (double v : r.chunkRates) std::printf(" %.0f", v);
        std::printf("\nRAM MB per 10%%:  ");
        for (size_t v : r.chunkMb) std::printf(" %zu", v);
        std::printf("\n");
    }
    else {
        Preset presets[] = {
            { "1080p60", 1920, 1080, 60, 1920, 1080 },
            { "1080p120", 1920, 1080, 120, 1920, 1080 },
            { "1080p144", 1920, 1080, 144, 1920, 1080 },
            { "1440p60", 2560, 1440, 60, 2560, 1440 },
            { "1440p120", 2560, 1440, 120, 2560, 1440 },
            { "1440p144", 2560, 1440, 144, 2560, 1440 },
            { "4K60", 3840, 2160, 60, 3840, 2160 },
            { "4K120", 3840, 2160, 120, 3840, 2160 },
            { "4K60-from-1080p", 3840, 2160, 60, 1920, 1080 },
            { "8K60-from-4K", 7680, 4320, 60, 3840, 2160 },
            { "1080p60-quality70", 1920, 1080, 60, 1920, 1080, 70 },
            { "1080p60-software", 1920, 1080, 60, 1920, 1080, 0, false },
            { "1080p120-software", 1920, 1080, 120, 1920, 1080, 0, false },
        };
        for (auto const& p : presets) {
            Result r = run(p, seconds, folder, false, false);
            print(p, r);
        }
    }
    MFShutdown();
    CoUninitialize();
    return 0;
}
