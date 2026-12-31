// FONT PREVIEW: makes the bitmap fonts with src/font_gen.cpp (the same code the mod runs) and draws a few lines with them into a PNG.
// cl /O2 /EHsc /std:c++20 tools\fontpreview.cpp src\font_gen.cpp /Fe:fontpreview.exe
//   fontpreview.exe <font file> <out dir> <size> [second font file]

#include "../src/font_gen.hpp"

#include <cstdio>
#include <string>

using namespace synca::fontgen;

static void drawText(std::vector<uint8_t>& img, int W, int H, Result const& f, float scale, int x0, int y0, std::string const& text, uint8_t r, uint8_t g, uint8_t b) {
    float x = static_cast<float>(x0);
    for (unsigned char c : text) {
        Glyph const* gl = nullptr;
        for (auto const& q : f.glyphs) if (q.code == c) gl = &q;
        if (!gl) continue;
        for (int yy = 0; yy < static_cast<int>(gl->h * scale); ++yy)
            for (int xx = 0; xx < static_cast<int>(gl->w * scale); ++xx) {
                int sx = gl->x + static_cast<int>(xx / scale), sy = gl->y + static_cast<int>(yy / scale);
                float a = f.alpha[static_cast<size_t>(sy) * f.atlasW + sx] / 255.f;
                int px = static_cast<int>(x + gl->xoff * scale) + xx, py = y0 + static_cast<int>(gl->yoff * scale) + yy;
                if (px < 0 || py < 0 || px >= W || py >= H) continue;
                uint8_t* p = &img[(static_cast<size_t>(py) * W + px) * 4];
                p[0] = static_cast<uint8_t>(b * a + p[0] * (1 - a));
                p[1] = static_cast<uint8_t>(g * a + p[1] * (1 - a));
                p[2] = static_cast<uint8_t>(r * a + p[2] * (1 - a));
            }
        x += gl->advance * scale;
    }
}

#include <windows.h>
#include <wincodec.h>
static void save(std::wstring const& path, int w, int h, std::vector<uint8_t> const& px) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* wic = nullptr;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    IWICStream* s = nullptr;
    wic->CreateStream(&s);
    s->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
    IWICBitmapEncoder* e = nullptr;
    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e);
    e->Initialize(s, WICBitmapEncoderNoCache);
    IWICBitmapFrameEncode* f = nullptr;
    e->CreateNewFrame(&f, nullptr);
    f->Initialize(nullptr);
    f->SetSize(w, h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    f->SetPixelFormat(&fmt);
    f->WritePixels(h, w * 4, static_cast<UINT>(px.size()), const_cast<uint8_t*>(px.data()));
    f->Commit();
    e->Commit();
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) return 2;
    std::vector<std::pair<uint32_t, uint32_t>> ranges = { { 32, 126 }, { 160, 382 }, { 8211, 8212 }, { 8216, 8222 }, { 8226, 8226 }, { 8230, 8230 } };
    int size = _wtoi(argv[3]);
    Result a, b;
    std::string err;
    if (!render(argv[1], size, ranges, a, err)) { std::printf("font 1: %s\n", err.c_str()); return 1; }
    std::printf("font 1: %s  %zu glyphs, %d missing, atlas %dx%d, line %d\n", a.face.c_str(), a.glyphs.size(), a.missing, a.atlasW, a.atlasH, a.lineHeight);
    bool two = argc > 4 && render(argv[4], size, ranges, b, err);
    if (two) std::printf("font 2: %s  %zu glyphs, %d missing, atlas %dx%d\n", b.face.c_str(), b.glyphs.size(), b.missing, b.atlasW, b.atlasH);
    else if (argc > 4) std::printf("font 2: %s\n", err.c_str());
    int W = 1400, H = 520;
    std::vector<uint8_t> img(static_cast<size_t>(W) * H * 4);
    for (size_t i = 0; i < img.size(); i += 4) { img[i] = 40; img[i + 1] = 10; img[i + 2] = 30; img[i + 3] = 255; }
    if (two) drawText(img, W, H, b, 0.9f, 30, 10, "SYNCA", 255, 190, 240);
    drawText(img, W, H, a, 0.35f, 30, 170, "Home  Basic  Smart  Visuals  Gamemodes  Orbs  Keybinds  Macro", 245, 230, 255);
    drawText(img, W, H, a, 0.3f, 30, 240, "Input buffer 2 ticks   TPS 240   Game speed 1.00x   ON  OFF", 220, 200, 240);
    drawText(img, W, H, a, 0.22f, 30, 300, "The quick brown fox jumps over the lazy dog 0123456789 (%) - + / ? !", 200, 180, 220);
    if (two) drawText(img, W, H, b, 0.3f, 30, 360, "QUICK SETTINGS  Macro Editor  Themes", 255, 160, 225);
    std::wstring out = std::wstring(argv[2]) + L"\\fontpreview.png";
    save(out, W, H, img);
    return 0;
}
