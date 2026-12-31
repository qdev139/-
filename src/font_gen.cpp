#include "font_gen.hpp"

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdio>
#include <fstream>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace synca::fontgen {

namespace {
    uint16_t be16(uint8_t const* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
    uint32_t be32(uint8_t const* p) { return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3]; }

    std::string utf8(std::wstring const& w) {
        if (w.empty()) return {};
        int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
        std::string s(static_cast<size_t>(n), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
        return s;
    }

    bool writePng(std::filesystem::path const& path, int w, int h, std::vector<uint8_t> const& alpha) {
        // white glyphs, the coverage in the alpha channel (BGRA)
        std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
        for (size_t i = 0; i < alpha.size(); ++i) {
            px[i * 4] = 255;
            px[i * 4 + 1] = 255;
            px[i * 4 + 2] = 255;
            px[i * 4 + 3] = alpha[i];
        }
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool ok = false;
        IWICImagingFactory* wic = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && wic) {
            IWICStream* stream = nullptr;
            IWICBitmapEncoder* enc = nullptr;
            IWICBitmapFrameEncode* frame = nullptr;
            if (SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.wstring().c_str(), GENERIC_WRITE)) &&
                SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
                SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h))) {
                WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
                frame->SetPixelFormat(&fmt);
                ok = SUCCEEDED(frame->WritePixels(h, w * 4, static_cast<UINT>(px.size()), px.data())) && SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
            }
            if (frame) frame->Release();
            if (enc) enc->Release();
            if (stream) stream->Release();
            wic->Release();
        }
        if (SUCCEEDED(co)) CoUninitialize();
        return ok;
    }
}

std::wstring familyName(std::filesystem::path const& file) {
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), {});
    if (data.size() < 12) return {};
    uint16_t tables = be16(&data[4]);
    for (uint16_t i = 0; i < tables && 12 + 16 * (i + 1) <= data.size(); ++i) {
        uint8_t const* rec = &data[12 + 16 * i];
        if (std::memcmp(rec, "name", 4) != 0) continue;
        uint32_t off = be32(rec + 8), len = be32(rec + 12);
        if (off + 6 > data.size() || off + len > data.size()) return {};
        uint8_t const* t = &data[off];
        uint16_t count = be16(t + 2), strings = be16(t + 4);
        std::wstring best;
        int bestRank = -1;
        for (uint16_t k = 0; k < count && off + 6 + 12 * (k + 1) <= data.size(); ++k) {
            uint8_t const* r = t + 6 + 12 * k;
            uint16_t platform = be16(r), encoding = be16(r + 2), nameId = be16(r + 6), length = be16(r + 8), sOff = be16(r + 10);
            // the Windows family name (1), or the typographic family (16)
            if (nameId != 1 && nameId != 16) continue;
            if (platform != 3 && platform != 0) continue;
            size_t at = off + strings + sOff;
            if (at + length > data.size()) continue;
            std::wstring name;
            for (uint16_t c = 0; c + 1 < length; c += 2) name.push_back(static_cast<wchar_t>(be16(&data[at + c])));
            int rank = (nameId == 1 ? 2 : 1) + (platform == 3 && encoding == 1 ? 2 : 0);
            if (rank > bestRank && !name.empty()) {
                best = name;
                bestRank = rank;
            }
        }
        return best;
    }
    return {};
}

bool render(std::filesystem::path const& file, int pixelSize, std::vector<std::pair<uint32_t, uint32_t>> const& ranges, Result& out, std::string& error) {
    std::wstring face = familyName(file);
    if (face.empty()) {
        error = "no font name in the file";
        return false;
    }
    if (AddFontResourceExW(file.wstring().c_str(), FR_PRIVATE, nullptr) == 0) {
        error = "Windows could not open the font";
        return false;
    }
    struct Unload {
        std::wstring path;
        ~Unload() { RemoveFontResourceExW(path.c_str(), FR_PRIVATE, nullptr); }
    } unload { file.wstring() };
    HDC dc = CreateCompatibleDC(nullptr);
    HFONT font = CreateFontW(-pixelSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
        DEFAULT_PITCH, face.c_str());
    if (!dc || !font) {
        if (dc) DeleteDC(dc);
        error = "the font could not be made";
        return false;
    }
    HGDIOBJ old = SelectObject(dc, font);
    wchar_t used[LF_FACESIZE] {};
    GetTextFaceW(dc, LF_FACESIZE, used);
    if (_wcsicmp(used, face.c_str()) != 0) {
        SelectObject(dc, old);
        DeleteObject(font);
        DeleteDC(dc);
        error = "Windows used another font instead (" + utf8(used) + ")";
        return false;
    }
    TEXTMETRICW tm {};
    GetTextMetricsW(dc, &tm);
    out = {};
    out.face = utf8(face);
    out.lineHeight = tm.tmHeight + tm.tmExternalLeading;
    out.base = tm.tmAscent;

    struct Bitmap {
        Glyph g;
        std::vector<uint8_t> a;
    };
    std::vector<Bitmap> bitmaps;
    MAT2 identity { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    for (auto const& [lo, hi] : ranges) {
        for (uint32_t code = lo; code <= hi && code < 0x10000; ++code) {
            wchar_t ch = static_cast<wchar_t>(code);
            WORD index = 0;
            if (GetGlyphIndicesW(dc, &ch, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR || index == 0xFFFF) {
                ++out.missing;
                continue;
            }
            GLYPHMETRICS gm {};
            DWORD size = GetGlyphOutlineW(dc, code, GGO_GRAY8_BITMAP, &gm, 0, nullptr, &identity);
            Bitmap b;
            b.g.code = code;
            b.g.advance = gm.gmCellIncX;
            if (size == GDI_ERROR) {
                ++out.missing;
                continue;
            }
            if (size > 0 && code != 32) {
                std::vector<uint8_t> raw(size);
                GetGlyphOutlineW(dc, code, GGO_GRAY8_BITMAP, &gm, size, raw.data(), &identity);
                int w = static_cast<int>(gm.gmBlackBoxX), h = static_cast<int>(gm.gmBlackBoxY);
                int pitch = (w + 3) & ~3;   // rows are DWORD aligned
                b.a.assign(static_cast<size_t>(w) * h, 0);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) b.a[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(std::min(255, raw[static_cast<size_t>(y) * pitch + x] * 255 / 64));
                b.g.w = w;
                b.g.h = h;
                b.g.xoff = gm.gmptGlyphOrigin.x;
                b.g.yoff = tm.tmAscent - gm.gmptGlyphOrigin.y;
            }
            bitmaps.push_back(std::move(b));
        }
    }
    // kerning pairs of the glyphs kept
    DWORD pairs = GetKerningPairsW(dc, 0, nullptr);
    if (pairs > 0 && pairs < 200000) {
        std::vector<KERNINGPAIR> kp(pairs);
        GetKerningPairsW(dc, pairs, kp.data());
        for (auto const& k : kp) {
            if (k.iKernAmount != 0) out.kerning.push_back({ { k.wFirst, k.wSecond }, k.iKernAmount });
        }
    }
    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);
    if (bitmaps.empty()) {
        error = "the font has none of the letters asked for";
        return false;
    }
    // pack into shelves 2048 wide (tallest first), 2 px apart
    std::vector<size_t> order(bitmaps.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return bitmaps[a].g.h > bitmaps[b].g.h; });
    constexpr int W = 2048, PAD = 2;
    int x = PAD, y = PAD, shelf = 0;
    for (size_t i : order) {
        auto& g = bitmaps[i].g;
        if (x + g.w + PAD > W) {
            x = PAD;
            y += shelf + PAD;
            shelf = 0;
        }
        g.x = x;
        g.y = y;
        x += g.w + PAD;
        shelf = std::max(shelf, g.h);
    }
    int H = y + shelf + PAD;
    out.atlasW = W;
    out.atlasH = std::max(4, H);
    out.alpha.assign(static_cast<size_t>(out.atlasW) * out.atlasH, 0);
    for (auto const& b : bitmaps) {
        for (int yy = 0; yy < b.g.h; ++yy)
            std::memcpy(&out.alpha[static_cast<size_t>(b.g.y + yy) * out.atlasW + b.g.x], &b.a[static_cast<size_t>(yy) * b.g.w], static_cast<size_t>(b.g.w));
        out.glyphs.push_back(b.g);
    }
    std::sort(out.glyphs.begin(), out.glyphs.end(), [](Glyph const& a, Glyph const& b) { return a.code < b.code; });
    return true;
}

bool makeBitmapFont(std::filesystem::path const& file, std::filesystem::path const& outDir, std::string const& name, int pixelSize,
    std::vector<std::pair<uint32_t, uint32_t>> const& ranges, std::string& error) {
    Result r;
    if (!render(file, pixelSize, ranges, r, error)) return false;
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);
    if (!writePng(outDir / (name + ".png"), r.atlasW, r.atlasH, r.alpha)) {
        error = "the glyph picture could not be written";
        return false;
    }
    std::string fnt;
    fnt += "info face=\"" + r.face + "\" size=" + std::to_string(pixelSize) + " bold=0 italic=0 charset=\"\" unicode=1 stretchH=100 smooth=1 aa=1 padding=0,0,0,0 spacing=2,2\n";
    fnt += "common lineHeight=" + std::to_string(r.lineHeight) + " base=" + std::to_string(r.base) + " scaleW=" + std::to_string(r.atlasW) + " scaleH=" +
        std::to_string(r.atlasH) + " pages=1 packed=0\n";
    fnt += "page id=0 file=\"" + name + ".png\"\n";
    fnt += "chars count=" + std::to_string(r.glyphs.size()) + "\n";
    char line[256];
    for (auto const& g : r.glyphs) {
        std::snprintf(line, sizeof line, "char id=%u x=%d y=%d width=%d height=%d xoffset=%d yoffset=%d xadvance=%d page=0 chnl=15\n", g.code, g.x, g.y, g.w, g.h, g.xoff,
            g.yoff, g.advance);
        fnt += line;
    }
    if (!r.kerning.empty()) {
        fnt += "kernings count=" + std::to_string(r.kerning.size()) + "\n";
        for (auto const& [pair, amount] : r.kerning) {
            std::snprintf(line, sizeof line, "kerning first=%u second=%u amount=%d\n", pair.first, pair.second, amount);
            fnt += line;
        }
    }
    auto tmp = outDir / (name + ".fnt.tmp");
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        o << fnt;
        if (!o.good()) {
            error = "the font description could not be written";
            return false;
        }
    }
    std::filesystem::rename(tmp, outDir / (name + ".fnt"), ec);
    return !ec;
}

}

#else

namespace synca::fontgen {
std::wstring familyName(std::filesystem::path const&) { return {}; }
bool render(std::filesystem::path const&, int, std::vector<std::pair<uint32_t, uint32_t>> const&, Result&, std::string& error) {
    error = "only on Windows";
    return false;
}
bool makeBitmapFont(std::filesystem::path const&, std::filesystem::path const&, std::string const&, int, std::vector<std::pair<uint32_t, uint32_t>> const&,
    std::string& error) {
    error = "only on Windows";
    return false;
}
}

#endif
