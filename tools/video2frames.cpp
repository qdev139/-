// video2frames: turns a video into the files of Synca's secret button, with the Media Foundation that comes with Windows (no ffmpeg).
//
//   build (x64 Native Tools prompt, or after vcvars64.bat):
//     cl /nologo /EHsc /O2 video2frames.cpp /link mfplat.lib mfreadwrite.lib mfuuid.lib windowscodecs.lib ole32.lib shlwapi.lib
//   run:
//     video2frames <video.mov|mp4> <outFolder> [fps=30] [width=400] [jpegQuality=72]
//   writes into <outFolder>:
//     synca-secret.bin         the picture: JPEG frames in one file (header SYV1, see src/secret_video.cpp)
//     synca-secret.wav         the sound (16 bit, 44.1 kHz, stereo)
//     synca-secret-thumb.png   a small square picture for the topbar button (the frame at 1 s)
//   copy the three files into the mod's resources folder.

#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wincodec.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

static bool check(HRESULT hr, char const* what) {
    if (FAILED(hr)) {
        std::fprintf(stderr, "FAILED (0x%08lX): %s\n", static_cast<unsigned long>(hr), what);
        return false;
    }
    return true;
}

static std::vector<uint8_t> encode(IWICImagingFactory* factory, IWICBitmapSource* source, GUID container, float quality, UINT outW, UINT outH) {
    std::vector<uint8_t> result;
    ComPtr<IWICBitmapScaler> scaler;
    if (!check(factory->CreateBitmapScaler(&scaler), "scaler")) return result;
    if (!check(scaler->Initialize(source, outW, outH, WICBitmapInterpolationModeFant), "scaler init")) return result;
    ComPtr<IWICFormatConverter> convert;
    if (!check(factory->CreateFormatConverter(&convert), "converter")) return result;
    GUID wanted = container == GUID_ContainerFormatJpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    if (!check(convert->Initialize(scaler.Get(), wanted, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom), "converter init")) return result;
    ComPtr<IStream> stream;
    if (!check(CreateStreamOnHGlobal(nullptr, TRUE, &stream), "stream")) return result;
    ComPtr<IWICBitmapEncoder> encoder;
    if (!check(factory->CreateEncoder(container, nullptr, &encoder), "encoder")) return result;
    if (!check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "encoder init")) return result;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;
    if (!check(encoder->CreateNewFrame(&frame, &props), "frame")) return result;
    if (container == GUID_ContainerFormatJpeg) {
        PROPBAG2 option = {};
        option.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT value;
        VariantInit(&value);
        value.vt = VT_R4;
        value.fltVal = quality;
        props->Write(1, &option, &value);
    }
    if (!check(frame->Initialize(props.Get()), "frame init")) return result;
    frame->SetSize(outW, outH);
    WICPixelFormatGUID format = wanted;
    frame->SetPixelFormat(&format);
    if (!check(frame->WriteSource(convert.Get(), nullptr), "write")) return result;
    if (!check(frame->Commit(), "frame commit")) return result;
    if (!check(encoder->Commit(), "encoder commit")) return result;
    STATSTG stat = {};
    stream->Stat(&stat, STATFLAG_NONAME);
    HGLOBAL global = nullptr;
    GetHGlobalFromStream(stream.Get(), &global);
    if (global) {
        auto* bytes = static_cast<uint8_t*>(GlobalLock(global));
        result.assign(bytes, bytes + stat.cbSize.QuadPart);
        GlobalUnlock(global);
    }
    return result;
}

static void put32(std::vector<uint8_t>& out, uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i))); }
static void put16(std::vector<uint8_t>& out, uint16_t v) { for (int i = 0; i < 2; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i))); }

static bool writeFile(std::wstring const& path, std::vector<uint8_t> const& data) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) return false;
    std::fwrite(data.data(), 1, data.size(), file);
    std::fclose(file);
    return true;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: video2frames <video> <outFolder> [fps=30] [width=400] [jpegQuality=72]\n");
        return 1;
    }
    std::wstring input = argv[1];
    std::wstring outDir = argv[2];
    double fps = argc > 3 ? _wtof(argv[3]) : 30.0;
    int outW = argc > 4 ? _wtoi(argv[4]) : 400;
    float quality = (argc > 5 ? _wtoi(argv[5]) : 72) / 100.f;
    if (fps < 1.0) fps = 30.0;

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (!check(MFStartup(MF_VERSION), "MFStartup")) return 2;
    ComPtr<IWICImagingFactory> wic;
    if (!check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)), "WIC")) return 2;

    ComPtr<IMFAttributes> attrs;
    MFCreateAttributes(&attrs, 1);
    attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    ComPtr<IMFSourceReader> reader;
    if (!check(MFCreateSourceReaderFromURL(input.c_str(), attrs.Get(), &reader), "open the video")) return 2;

    ComPtr<IMFMediaType> videoType;
    MFCreateMediaType(&videoType);
    videoType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    videoType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (!check(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, videoType.Get()), "video as RGB32")) return 2;
    ComPtr<IMFMediaType> actual;
    reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &actual);
    UINT32 width = 0, height = 0;
    MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &width, &height);
    if (!width || !height) return 2;
    UINT outH = static_cast<UINT>(std::lround(static_cast<double>(outW) * height / width));
    outH &= ~1u;
    // the reader says which way the rows run: a positive default stride is a top-down picture, a negative one is bottom-up
    LONG defaultStride = static_cast<LONG>(MFGetAttributeUINT32(actual.Get(), MF_MT_DEFAULT_STRIDE, 0));
    if (defaultStride == 0) defaultStride = static_cast<LONG>(width) * 4;
    std::printf("video %ux%u -> %dx%u at %.1f fps, stride %ld\n", width, height, outW, outH, fps, defaultStride);

    ComPtr<IMFMediaType> audioType;
    MFCreateMediaType(&audioType);
    audioType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    audioType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    audioType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    audioType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
    audioType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    audioType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    audioType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 44100 * 4);
    bool hasAudio = SUCCEEDED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, audioType.Get()));
    if (hasAudio) reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
    std::printf("audio: %s\n", hasAudio ? "yes" : "none found");

    std::vector<std::vector<uint8_t>> frames;
    std::vector<uint8_t> pcm;
    std::vector<uint8_t> thumb;
    double nextTime = 0.0;
    bool videoDone = false, audioDone = !hasAudio;
    std::vector<uint8_t> topDown(static_cast<size_t>(width) * height * 4);

    while (!videoDone || !audioDone) {
        DWORD stream = 0, flags = 0;
        LONGLONG stamp = 0;
        ComPtr<IMFSample> sample;
        HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_ANY_STREAM), 0, &stream, &flags, &stamp, &sample);
        if (FAILED(hr)) { check(hr, "ReadSample"); break; }
        ComPtr<IMFMediaType> now;
        GUID major = GUID_NULL;
        if (SUCCEEDED(reader->GetCurrentMediaType(stream, &now))) now->GetGUID(MF_MT_MAJOR_TYPE, &major);
        bool isVideo = major == MFMediaType_Video;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            (isVideo ? videoDone : audioDone) = true;
        }
        if (!sample) continue;
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
        if (!isVideo) {
            BYTE* data = nullptr;
            DWORD length = 0;
            if (SUCCEEDED(buffer->Lock(&data, nullptr, &length))) {
                pcm.insert(pcm.end(), data, data + length);
                buffer->Unlock();
            }
            continue;
        }
        double seconds = static_cast<double>(stamp) / 1e7;
        if (seconds + 1e-4 < nextTime) continue;
        nextTime = std::max(nextTime + 1.0 / fps, seconds + 0.5 / fps);

        BYTE* scan0 = nullptr;
        LONG pitch = 0;
        ComPtr<IMF2DBuffer> flat;
        bool locked2D = SUCCEEDED(buffer.As(&flat)) && SUCCEEDED(flat->Lock2D(&scan0, &pitch));
        BYTE* linear = nullptr;
        if (!locked2D) {
            DWORD length = 0;
            if (FAILED(buffer->Lock(&linear, nullptr, &length))) continue;
            if (defaultStride < 0) {
                pitch = defaultStride;   // bottom-up: the top row is the last one in memory
                scan0 = linear + static_cast<size_t>(height - 1) * static_cast<size_t>(-defaultStride);
            }
            else {
                pitch = defaultStride;
                scan0 = linear;
            }
        }
        for (UINT y = 0; y < height; ++y) {
            std::memcpy(&topDown[static_cast<size_t>(y) * width * 4], scan0 + static_cast<ptrdiff_t>(y) * pitch, static_cast<size_t>(width) * 4);
            // the X byte of RGB32 is not always 255: the converter to BGRA below would make it see-through, so it is set here
            for (UINT x = 0; x < width; ++x) topDown[(static_cast<size_t>(y) * width + x) * 4 + 3] = 255;
        }
        if (locked2D) flat->Unlock2D(); else buffer->Unlock();

        ComPtr<IWICBitmap> bitmap;
        if (FAILED(wic->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppBGRA, width * 4, static_cast<UINT>(topDown.size()), topDown.data(), &bitmap))) continue;
        auto jpeg = encode(wic.Get(), bitmap.Get(), GUID_ContainerFormatJpeg, quality, static_cast<UINT>(outW), outH);
        if (jpeg.empty()) continue;
        frames.push_back(std::move(jpeg));
        if (thumb.empty() && seconds >= 1.0) {
            UINT side = std::min(width, height);
            ComPtr<IWICBitmapClipper> clip;
            wic->CreateBitmapClipper(&clip);
            WICRect rect = { static_cast<INT>((width - side) / 2), static_cast<INT>((height - side) / 2), static_cast<INT>(side), static_cast<INT>(side) };
            if (SUCCEEDED(clip->Initialize(bitmap.Get(), &rect))) {
                thumb = encode(wic.Get(), clip.Get(), GUID_ContainerFormatPng, 1.f, 96, 96);
            }
        }
    }
    std::printf("%zu frames, %zu bytes of sound\n", frames.size(), pcm.size());
    if (frames.empty()) return 3;

    // the picture file: SYV1, frame count, fps * 1000, width, height, then count + 1 absolute offsets, then the JPEGs
    std::vector<uint8_t> blob = { 'S', 'Y', 'V', '1' };
    put32(blob, static_cast<uint32_t>(frames.size()));
    put32(blob, static_cast<uint32_t>(std::lround(fps * 1000.0)));
    put16(blob, static_cast<uint16_t>(outW));
    put16(blob, static_cast<uint16_t>(outH));
    size_t table = blob.size();
    blob.resize(table + (frames.size() + 1) * 4);
    for (size_t i = 0; i < frames.size(); ++i) {
        uint32_t offset = static_cast<uint32_t>(blob.size());
        std::memcpy(&blob[table + i * 4], &offset, 4);
        blob.insert(blob.end(), frames[i].begin(), frames[i].end());
    }
    uint32_t end = static_cast<uint32_t>(blob.size());
    std::memcpy(&blob[table + frames.size() * 4], &end, 4);

    std::vector<uint8_t> wav = { 'R', 'I', 'F', 'F' };
    put32(wav, static_cast<uint32_t>(36 + pcm.size()));
    wav.insert(wav.end(), { 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ' });
    put32(wav, 16); put16(wav, 1); put16(wav, 2); put32(wav, 44100); put32(wav, 44100 * 4); put16(wav, 4); put16(wav, 16);
    wav.insert(wav.end(), { 'd', 'a', 't', 'a' });
    put32(wav, static_cast<uint32_t>(pcm.size()));
    wav.insert(wav.end(), pcm.begin(), pcm.end());

    CreateDirectoryW(outDir.c_str(), nullptr);
    bool ok = writeFile(outDir + L"\\synca-secret.bin", blob);
    if (hasAudio && !pcm.empty()) ok = writeFile(outDir + L"\\synca-secret.wav", wav) && ok;
    if (!thumb.empty()) ok = writeFile(outDir + L"\\synca-secret-thumb.png", thumb) && ok;
    std::printf("picture file %zu bytes, sound file %zu bytes, thumbnail %zu bytes\n", blob.size(), wav.size(), thumb.size());
    MFShutdown();
    return ok ? 0 : 4;
}
