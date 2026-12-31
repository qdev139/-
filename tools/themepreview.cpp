// THEME PREVIEW: paints every theme scene (src/theme_art.cpp) and every particle sprite into PNG contact sheets, so the pictures can be
// checked without the game. Build (vcvars64): cl /O2 /EHsc /std:c++20 tools\themepreview.cpp src\theme_art.cpp /Fe:themepreview.exe
//   themepreview.exe <outdir> [sceneW]

#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <chrono>
#include <cstdio>
#include <string>

#include "../src/theme_art.hpp"

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;
using namespace synca::art;

static void save(std::wstring const& path, int w, int h, std::vector<uint8_t> px) {
    for (size_t i = 0; i < px.size(); i += 4) std::swap(px[i], px[i + 2]);
    ComPtr<IWICImagingFactory> wic;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    ComPtr<IWICStream> file;
    wic->CreateStream(&file);
    file->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
    ComPtr<IWICBitmapEncoder> enc;
    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    enc->Initialize(file.Get(), WICBitmapEncoderNoCache);
    ComPtr<IWICBitmapFrameEncode> frame;
    enc->CreateNewFrame(&frame, nullptr);
    frame->Initialize(nullptr);
    frame->SetSize(w, h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&fmt);
    frame->WritePixels(h, w * 4, static_cast<UINT>(px.size()), px.data());
    frame->Commit();
    enc->Commit();
}

int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::wstring dir = argc > 1 ? argv[1] : L".";
    int sw = argc > 2 ? _wtoi(argv[2]) : 640;
    int sh = sw * 9 / 16;
    if (argc > 3) {   // one scene alone
        Canvas c(sw, sh);
        paintScene(c, _wtoi(argv[3]));
        save(dir + L"\\scene.png", sw, sh, c.rgba8());
        return 0;
    }
    // every scene on its own, and a 4-wide sheet
    int cols = 4, rows = (SC_COUNT + cols - 1) / cols;
    std::vector<uint8_t> sheet(static_cast<size_t>(cols * sw) * rows * sh * 4, 0);
    double total = 0.0;
    for (int s = 0; s < SC_COUNT; ++s) {
        Canvas c(sw, sh);
        auto t0 = std::chrono::steady_clock::now();
        paintScene(c, s);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        total += ms;
        std::printf("scene %2d  %.1f ms\n", s, ms);
        auto px = c.rgba8();
        int ox = (s % cols) * sw, oy = (s / cols) * sh;
        for (int y = 0; y < sh; ++y) std::memcpy(&sheet[((static_cast<size_t>(oy + y)) * cols * sw + ox) * 4], &px[static_cast<size_t>(y) * sw * 4], sw * 4);
    }
    std::printf("all scenes %.0f ms\n", total);
    save(dir + L"\\scenes.png", cols * sw, rows * sh, sheet);
    // sprites on a dark plum ground, each in a 140 x 140 cell
    int cell = 140;
    std::vector<uint8_t> sp(static_cast<size_t>(cell * SPR_COUNT) * cell * 4);
    for (size_t i = 0; i < sp.size(); i += 4) { sp[i] = 40; sp[i + 1] = 14; sp[i + 2] = 36; sp[i + 3] = 255; }
    for (int s = 0; s < SPR_COUNT; ++s) {
        int w, h;
        spriteSize(s, w, h);
        Canvas c(w, h);
        paintSprite(c, s);
        auto px = c.rgba8();
        int ox = s * cell + (cell - std::min(w, cell)) / 2, oy = (cell - std::min(h, cell)) / 2;
        for (int y = 0; y < std::min(h, cell); ++y)
            for (int x = 0; x < std::min(w, cell); ++x) {
                uint8_t* q = &sp[(static_cast<size_t>(oy + y) * cell * SPR_COUNT + ox + x) * 4];
                uint8_t const* p = &px[(static_cast<size_t>(y) * w + x) * 4];
                float a = p[3] / 255.f;
                for (int k = 0; k < 3; ++k) q[k] = static_cast<uint8_t>(p[k] * a + q[k] * (1.f - a));
            }
    }
    save(dir + L"\\sprites.png", cell * SPR_COUNT, cell, sp);
    return 0;
}
