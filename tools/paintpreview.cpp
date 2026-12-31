// paintpreview: draws Synca's canvas panels (src/canvas_core.hpp) into one PNG, so the look can be checked without the game.
//   build: cl /nologo /EHsc /O2 /std:c++20 paintpreview.cpp /link windowscodecs.lib ole32.lib
//   run:   paintpreview out.png
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include "../src/canvas_core.hpp"
#include <cstdio>

using Microsoft::WRL::ComPtr;
using namespace canvas_core;

int wmain(int argc, wchar_t** argv) {
    constexpr int OUT_W = 1400, OUT_H = 760;
    constexpr float S = 2.f;   // pixels per point in the preview
    std::vector<uint8_t> canvas(static_cast<size_t>(OUT_W) * OUT_H * 4);
    // a GD-like purple background with stripes, so see-through panels show
    for (int y = 0; y < OUT_H; ++y) {
        for (int x = 0; x < OUT_W; ++x) {
            uint8_t* p = &canvas[(static_cast<size_t>(y) * OUT_W + x) * 4];
            bool stripe = (y / 6) % 2 == 0;
            p[0] = static_cast<uint8_t>(110 + (stripe ? 10 : 0)); p[1] = 30; p[2] = static_cast<uint8_t>(120 + (stripe ? 10 : 0)); p[3] = 255;
        }
    }
    auto identity = [](C3 c) { return c; };
    auto blit = [&](float px, float py, float w, float h, float r, Kind kind, uint8_t r8, uint8_t g8, uint8_t b8) {
        int W = static_cast<int>(std::ceil((w + 2 * PAD) * S)), H = static_cast<int>(std::ceil((h + 2 * PAD) * S));
        std::vector<uint8_t> pix;
        uint8_t base[4] = { r8, g8, b8, 255 };
        paint(pix, W, H, S, w, h, r, kind, base, 1.f, identity);
        int ox = static_cast<int>(px * S), oy = static_cast<int>(py * S);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                int cx = ox + x, cy = oy + y;
                if (cx < 0 || cy < 0 || cx >= OUT_W || cy >= OUT_H) continue;
                uint8_t* s = &pix[(static_cast<size_t>(y) * W + x) * 4];
                uint8_t* d = &canvas[(static_cast<size_t>(cy) * OUT_W + cx) * 4];
                float a = s[3] / 255.f;
                for (int k = 0; k < 3; ++k) d[k] = static_cast<uint8_t>(s[k] * a + d[k] * (1.f - a));
            }
        }
    };
    // a window, a card, rows, buttons, switches
    blit(10, 10, 300, 200, 14, DARK, 24, 3, 20);
    blit(24, 40, 120, 60, 9, DARK, 30, 8, 28);
    blit(24, 110, 270, 18, 6, PINK, 150, 40, 120);
    blit(24, 134, 270, 18, 6, DARK, 44, 18, 44);
    blit(160, 40, 64, 20, 7, BUTTON, 255, 46, 166);
    blit(232, 40, 64, 20, 7, BUTTON, 50, 190, 120);
    blit(160, 70, 64, 20, 7, BUTTON, 140, 80, 240);
    blit(232, 70, 34, 16, 8, BUTTON, 255, 46, 166);
    blit(272, 70, 34, 16, 8, DARK, 40, 18, 44);
    blit(30, 160, 90, 24, 9, BUTTON, 255, 46, 166);
    blit(130, 160, 68, 34, 17, BUTTON, 255, 46, 166);
    blit(210, 160, 68, 34, 17, DARK, 38, 26, 52);
    blit(330, 10, 330, 340, 14, DARK, 24, 3, 20);
    for (int i = 0; i < 6; ++i) blit(345, 30 + i * 40, 300, 32, 10, DARK, 52, 24, 53);

    ComPtr<IWICImagingFactory> wic;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    // RGBA -> BGRA
    for (size_t i = 0; i < canvas.size(); i += 4) std::swap(canvas[i], canvas[i + 2]);
    ComPtr<IWICStream> file;
    wic->CreateStream(&file);
    file->InitializeFromFilename(argc > 1 ? argv[1] : L"preview.png", GENERIC_WRITE);
    ComPtr<IWICBitmapEncoder> enc;
    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    enc->Initialize(file.Get(), WICBitmapEncoderNoCache);
    ComPtr<IWICBitmapFrameEncode> frame;
    enc->CreateNewFrame(&frame, nullptr);
    frame->Initialize(nullptr);
    frame->SetSize(OUT_W, OUT_H);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&fmt);
    frame->WritePixels(OUT_H, OUT_W * 4, static_cast<UINT>(canvas.size()), canvas.data());
    frame->Commit();
    enc->Commit();
    std::printf("ok\n");
    return 0;
}
