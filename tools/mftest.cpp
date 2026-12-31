// mftest: the same Media Foundation writer setup as src/render.cpp (RGB32 in -> H.264, PCM in -> AAC), writing 2 s of a moving gradient and a
// tone, to check the encoder path on this PC without the game.
//   build: cl /nologo /EHsc /O2 mftest.cpp /link mfplat.lib mfreadwrite.lib mfuuid.lib ole32.lib
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#define CHECK(x, what) do { HRESULT hr_ = (x); if (FAILED(hr_)) { std::printf("FAILED %s 0x%08lX\n", what, (unsigned long)hr_); return 1; } } while (0)

int wmain(int argc, wchar_t** argv) {
    const UINT32 W = 1920, H = 1080, FPS = 60, RATE = 48000;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION);
    IMFAttributes* attrs = nullptr;
    MFCreateAttributes(&attrs, 1);
    attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    IMFSinkWriter* w = nullptr;
    CHECK(MFCreateSinkWriterFromURL(argc > 1 ? argv[1] : L"test.mp4", nullptr, attrs, &w), "create");
    IMFMediaType* out = nullptr; IMFMediaType* in = nullptr; DWORD vs = 0, as = 0;
    MFCreateMediaType(&out);
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    out->SetUINT32(MF_MT_AVG_BITRATE, 30000000); out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(out, MF_MT_FRAME_SIZE, W, H); MFSetAttributeRatio(out, MF_MT_FRAME_RATE, FPS, 1); MFSetAttributeRatio(out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    CHECK(w->AddStream(out, &vs), "video stream");
    MFCreateMediaType(&in);
    in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive); in->SetUINT32(MF_MT_DEFAULT_STRIDE, W * 4);
    MFSetAttributeSize(in, MF_MT_FRAME_SIZE, W, H); MFSetAttributeRatio(in, MF_MT_FRAME_RATE, FPS, 1); MFSetAttributeRatio(in, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    CHECK(w->SetInputMediaType(vs, in, nullptr), "video input");
    IMFMediaType* aout = nullptr; IMFMediaType* ain = nullptr;
    MFCreateMediaType(&aout);
    aout->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); aout->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
    aout->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); aout->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, RATE);
    aout->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2); aout->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
    CHECK(w->AddStream(aout, &as), "audio stream");
    MFCreateMediaType(&ain);
    ain->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); ain->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    ain->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); ain->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, RATE);
    ain->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2); ain->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4); ain->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, RATE * 4);
    CHECK(w->SetInputMediaType(as, ain, nullptr), "audio input");
    CHECK(w->BeginWriting(), "begin");
    LONGLONG ft = 10000000LL / FPS;
    std::vector<BYTE> px(W * H * 4);
    for (UINT32 f = 0; f < FPS * 2; ++f) {
        for (UINT32 y = 0; y < H; ++y) for (UINT32 x = 0; x < W; ++x) {
            BYTE* p = &px[(y * W + x) * 4];
            p[0] = (BYTE)((x + f * 8) & 255); p[1] = (BYTE)(y * 255 / H); p[2] = (BYTE)(200); p[3] = 255;
        }
        IMFMediaBuffer* b = nullptr; IMFSample* s = nullptr; BYTE* d = nullptr;
        MFCreateMemoryBuffer((DWORD)px.size(), &b); b->Lock(&d, nullptr, nullptr); std::memcpy(d, px.data(), px.size()); b->Unlock();
        b->SetCurrentLength((DWORD)px.size()); MFCreateSample(&s); s->AddBuffer(b); s->SetSampleTime(f * ft); s->SetSampleDuration(ft);
        CHECK(w->WriteSample(vs, s), "frame");
        s->Release(); b->Release();
        // the sound of this frame
        UINT32 n = RATE / FPS;
        std::vector<short> pcm(n * 2);
        for (UINT32 i = 0; i < n; ++i) { short v = (short)(8000 * std::sin(2 * 3.14159 * 440 * (f * n + i) / RATE)); pcm[i * 2] = pcm[i * 2 + 1] = v; }
        MFCreateMemoryBuffer((DWORD)(pcm.size() * 2), &b); b->Lock(&d, nullptr, nullptr); std::memcpy(d, pcm.data(), pcm.size() * 2); b->Unlock();
        b->SetCurrentLength((DWORD)(pcm.size() * 2)); MFCreateSample(&s); s->AddBuffer(b);
        s->SetSampleTime((LONGLONG)f * n * 10000000LL / RATE); s->SetSampleDuration((LONGLONG)n * 10000000LL / RATE);
        CHECK(w->WriteSample(as, s), "audio");
        s->Release(); b->Release();
    }
    CHECK(w->Finalize(), "finalize");
    std::printf("ok\n");
    return 0;
}
