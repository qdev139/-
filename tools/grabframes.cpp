// grabframes: saves one picture every N seconds of a video as PNG files (Media Foundation + WIC, no ffmpeg).
//   build: cl /nologo /EHsc /O2 grabframes.cpp /link mfplat.lib mfreadwrite.lib mfuuid.lib windowscodecs.lib ole32.lib propsys.lib
//   run:   grabframes <video> <outFolder> [everySeconds=4] [width=1280] [from=0] [to=end]
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <propvarutil.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: grabframes <video> <outFolder> [everySeconds] [width] [from] [to]\n");
        return 1;
    }
    double every = argc > 3 ? _wtof(argv[3]) : 4.0;
    UINT outW = argc > 4 ? static_cast<UINT>(_wtoi(argv[4])) : 1280;
    double from = argc > 5 ? _wtof(argv[5]) : 0.0;
    double to = argc > 6 ? _wtof(argv[6]) : 1e9;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MFStartup(MF_VERSION);
    ComPtr<IWICImagingFactory> wic;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    ComPtr<IMFAttributes> attrs;
    MFCreateAttributes(&attrs, 1);
    attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromURL(argv[1], attrs.Get(), &reader))) {
        std::fprintf(stderr, "cannot open\n");
        return 2;
    }
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);
    ComPtr<IMFMediaType> type;
    MFCreateMediaType(&type);
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type.Get());
    ComPtr<IMFMediaType> actual;
    reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &actual);
    UINT32 w = 0, h = 0;
    MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &w, &h);
    LONG stride = static_cast<LONG>(MFGetAttributeUINT32(actual.Get(), MF_MT_DEFAULT_STRIDE, w * 4));
    PROPVARIANT dur;
    PropVariantInit(&dur);
    double length = 0;
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &dur))) length = dur.uhVal.QuadPart / 1e7;
    std::printf("%ux%u, %.1f s\n", w, h, length);
    UINT outH = static_cast<UINT>(static_cast<double>(outW) * h / w) & ~1u;
    std::vector<BYTE> pixels(static_cast<size_t>(w) * h * 4);
    int index = 0;
    for (double t = from; t < std::min(length, to); t += every) {
        PROPVARIANT pos;
        InitPropVariantFromInt64(static_cast<LONGLONG>(t * 1e7), &pos);
        reader->SetCurrentPosition(GUID_NULL, pos);
        // after a seek the reader starts at the key frame before t: read on until t
        ComPtr<IMFSample> sample;
        for (int tries = 0; tries < 600; ++tries) {
            DWORD stream = 0, flags = 0;
            LONGLONG stamp = 0;
            sample.Reset();
            if (FAILED(reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, &stream, &flags, &stamp, &sample))) break;
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
            if (sample && stamp / 1e7 + 0.02 >= t) break;
        }
        if (!sample) continue;
        ComPtr<IMFMediaBuffer> buffer;
        sample->ConvertToContiguousBuffer(&buffer);
        BYTE* data = nullptr;
        DWORD size = 0;
        if (FAILED(buffer->Lock(&data, nullptr, &size))) continue;
        if (size > w * h * 4) stride = static_cast<LONG>(((w + 15) & ~15u) * 4);   // (the decoder pads the rows of odd sizes to 16 pixels)
        for (UINT y = 0; y < h; ++y) {
            BYTE const* row = stride > 0 ? data + static_cast<size_t>(y) * stride : data + static_cast<size_t>(h - 1 - y) * static_cast<size_t>(-stride);
            BYTE* dst = pixels.data() + static_cast<size_t>(y) * w * 4;
            std::copy(row, row + w * 4, dst);
            for (UINT x = 0; x < w; ++x) dst[x * 4 + 3] = 255;
        }
        buffer->Unlock();
        ComPtr<IWICBitmap> bitmap;
        wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppBGRA, w * 4, static_cast<UINT>(pixels.size()), pixels.data(), &bitmap);
        ComPtr<IWICBitmapScaler> scaler;
        wic->CreateBitmapScaler(&scaler);
        scaler->Initialize(bitmap.Get(), outW, outH, WICBitmapInterpolationModeFant);
        wchar_t name[MAX_PATH];
        swprintf_s(name, L"%s\\f%04d_%05.1fs.png", argv[2], index++, t);
        ComPtr<IWICStream> file;
        wic->CreateStream(&file);
        if (FAILED(file->InitializeFromFilename(name, GENERIC_WRITE))) continue;
        ComPtr<IWICBitmapEncoder> encoder;
        wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
        encoder->Initialize(file.Get(), WICBitmapEncoderNoCache);
        ComPtr<IWICBitmapFrameEncode> frame;
        encoder->CreateNewFrame(&frame, nullptr);
        frame->Initialize(nullptr);
        frame->SetSize(outW, outH);
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        frame->SetPixelFormat(&format);
        frame->WriteSource(scaler.Get(), nullptr);
        frame->Commit();
        encoder->Commit();
    }
    std::printf("%d frames\n", index);
    return 0;
}
