// UI PREVIEW: paints the menu's icons, the logo (with the title font) and the swoosh (src/ui_art.cpp) into one PNG.
// cl /O2 /EHsc /std:c++20 tools\uipreview.cpp src\ui_art.cpp src\theme_art.cpp src\font_gen.cpp /Fe:uipreview.exe
//   uipreview.exe <title font> <out.png>

#include "../src/ui_art.hpp"

#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <cstdio>

using namespace synca;

static void save(std::wstring const& path, int w, int h, std::vector<uint8_t> px) {
    for (size_t i = 0; i < px.size(); i += 4) std::swap(px[i], px[i + 2]);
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
    f->WritePixels(h, w * 4, static_cast<UINT>(px.size()), px.data());
    f->Commit();
    e->Commit();
}

static void blit(std::vector<uint8_t>& out, int OW, int OH, art::Canvas& c, int ox, int oy, art::RGB tint) {
    auto px = c.rgba8();
    for (int y = 0; y < c.h(); ++y)
        for (int x = 0; x < c.w(); ++x) {
            int X = ox + x, Y = oy + y;
            if (X < 0 || Y < 0 || X >= OW || Y >= OH) continue;
            uint8_t const* s = &px[(static_cast<size_t>(y) * c.w() + x) * 4];
            uint8_t* d = &out[(static_cast<size_t>(Y) * OW + X) * 4];
            float a = s[3] / 255.f;
            d[0] = static_cast<uint8_t>(std::min(255.f, s[0] * tint.r) * a + d[0] * (1 - a));
            d[1] = static_cast<uint8_t>(std::min(255.f, s[1] * tint.g) * a + d[1] * (1 - a));
            d[2] = static_cast<uint8_t>(std::min(255.f, s[2] * tint.b) * a + d[2] * (1 - a));
        }
}

int wmain(int argc, wchar_t** argv) {
    int OW = 1400, OH = 900;
    std::vector<uint8_t> out(static_cast<size_t>(OW) * OH * 4);
    for (int y = 0; y < OH; ++y)
        for (int x = 0; x < OW; ++x) {
            uint8_t* d = &out[(static_cast<size_t>(y) * OW + x) * 4];
            d[0] = static_cast<uint8_t>(30 + y * 20 / OH);
            d[1] = 10;
            d[2] = static_cast<uint8_t>(50 + y * 30 / OH);
            d[3] = 255;
        }
    for (int i = 0; i < uiart::IC_COUNT; ++i) {
        art::Canvas c(64, 64);
        uiart::paintIcon(c, i);
        blit(out, OW, OH, c, 20 + (i % 16) * 84, 20 + (i / 16) * 84, art::rgb(255, 200, 245));
    }
    if (argc > 1) {
        fontgen::Result font;
        std::string err;
        std::vector<std::pair<uint32_t, uint32_t>> r = { { 65, 90 } };
        if (fontgen::render(argv[1], 220, r, font, err)) {
            art::Canvas sw(1100, 420);
            uiart::paintSwoosh(sw);
            blit(out, OW, OH, sw, 150, 260, art::rgb(255, 255, 255));
            art::Canvas logo(1100, 420);
            uiart::paintLogo(logo, font, "SYNCA", true);
            blit(out, OW, OH, logo, 150, 260, art::rgb(255, 255, 255));
        }
        else std::printf("font: %s\n", err.c_str());
    }
    art::Canvas ol(320, 120);
    uiart::paintOutline(ol, 300, 100, 14, 1.f, 10);
    blit(out, OW, OH, ol, 40, 720, art::rgb(210, 120, 255));
    art::Canvas br(320, 200);
    uiart::paintBranch(br);
    blit(out, OW, OH, br, 520, 680, art::rgb(255, 255, 255));
    art::Canvas ls(500, 80);
    uiart::paintLightStreak(ls);
    blit(out, OW, OH, ls, 860, 720, art::rgb(255, 255, 255));
    art::Canvas em(260, 260);
    uiart::paintMark(em);
    blit(out, OW, OH, em, 1120, 180, art::rgb(255, 255, 255));
    art::Canvas sh(64, 128);
    uiart::paintShine(sh);
    blit(out, OW, OH, sh, 420, 720, art::rgb(255, 255, 255));
    save(argc > 2 ? argv[2] : L"ui.png", OW, OH, out);
    return 0;
}
