// Paints a sample of the path editor with its own canvas code (src/editor_canvas.hpp) into a BMP, so the look can be checked without the
// game. Build (x64): cl /std:c++20 /O2 /EHsc /nologo tools\canvaspreview.cpp /Fe:canvaspreview.exe     Run: canvaspreview.exe out.bmp

#include "../src/editor_canvas.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>

using namespace synca::edcanvas;

int main(int argc, char** argv) {
    char const* out = argc > 1 ? argv[1] : "canvaspreview.bmp";
    float k = 3.f;
    int W = static_cast<int>(420 * k), H = static_cast<int>(220 * k);
    Raster R;
    R.resize(W, H);
    R.clear();
    Color path = rgb(244, 242, 252), press = rgb(178, 124, 255), release = rgb(96, 202, 255), sel = rgb(255, 214, 92);
    // the floor
    R.polyline({ { 0.f, 180 * k }, { static_cast<float>(W), 180 * k } }, 1.f * k, rgb(170, 150, 255, 0.4f));
    // a cube path: three jumps (one hold makes two of them), then a wave zigzag
    std::vector<Vec2> released, held;
    std::vector<std::vector<Vec2>> runs;
    std::vector<int> cls;
    auto add = [&](int c, Vec2 p) {
        if (cls.empty() || cls.back() != c) {
            std::vector<Vec2> run;
            if (!runs.empty()) run.push_back(runs.back().back());
            runs.push_back(run);
            cls.push_back(c);
        }
        runs.back().push_back(p);
    };
    for (int i = 0; i <= 600; ++i) {
        float x = 10.f + i * 0.4f;
        float y = 165.f;
        int c = 0;
        float t = x - 40.f;
        if (t > 0.f && t < 150.f) {
            float local = std::fmod(t, 50.f);
            y = 165.f - (local * (50.f - local)) * 0.045f;
            c = t < 100.f ? 1 : 0;
        }
        if (x > 220.f) {
            float u = std::fmod(x - 220.f, 40.f);
            y = 150.f - (u < 20.f ? u : 40.f - u) * 3.f;
            c = u < 20.f ? 1 : 0;
        }
        add(c, { x * k, y * k });
    }
    for (size_t i = 0; i < runs.size(); ++i) R.polyline(runs[i], (cls[i] == 1 ? 2.8f : 1.5f) * k, path);
    // the clicks
    Vec2 presses[] = { { 40 * k, 165 * k }, { 190 * k, 165 * k }, { 220 * k, 150 * k }, { 260 * k, 150 * k }, { 300 * k, 150 * k } };
    Vec2 releases[] = { { 140 * k, 165 * k }, { 200 * k, 165 * k }, { 240 * k, 90 * k }, { 280 * k, 90 * k }, { 320 * k, 90 * k } };
    for (auto r : releases) R.ring(r, 4.4f * k, 1.7f * k, release);
    R.ring(presses[0], 8.5f * k, 1.8f * k, sel);
    for (auto p : presses) {
        R.disc(p, 5.2f * k, press);
        R.ring(p, 5.2f * k, 1.3f * k, rgb(255, 255, 255, 0.95f));
    }
    // the playhead
    R.polyline({ { 330 * k, 0.f }, { 330 * k, static_cast<float>(H) } }, 1.f * k, rgb(255, 255, 255, 0.38f));
    R.ring({ 330 * k, 102 * k }, 11.f * k, 2.2f * k, rgb(255, 255, 255, 0.9f));
    R.disc({ 330 * k, 102 * k }, 2.2f * k, rgb(255, 255, 255));
    // the death
    Vec2 d { 380 * k, 140 * k };
    float s = 7.f * k;
    R.segments({ { { d.x - s, d.y - s }, { d.x + s, d.y + s } }, { { d.x - s, d.y + s }, { d.x + s, d.y - s } } }, 2.6f * k, rgb(255, 64, 72));
    R.ring(d, 12.f * k, 1.2f * k, rgb(255, 64, 72, 0.6f));

    // the picture over the editor's background colour, written as a 24-bit BMP (bottom-up rows)
    auto const& px = R.bytes();
    int rowBytes = (W * 3 + 3) & ~3;
    std::vector<uint8_t> img(static_cast<size_t>(rowBytes) * H, 0);
    for (int y = 0; y < H; ++y) {
        float t = static_cast<float>(y) / H;
        float bgR = 24 + (6 - 24) * t, bgG = 11 + (3 - 11) * t, bgB = 38 + (12 - 38) * t;
        for (int x = 0; x < W; ++x) {
            uint8_t const* p = &px[(static_cast<size_t>(y) * W + x) * 4];
            float a = p[3] / 255.f;
            uint8_t* q = &img[static_cast<size_t>(H - 1 - y) * rowBytes + x * 3];
            q[2] = static_cast<uint8_t>(std::min(255.f, p[0] + bgR * (1.f - a)));
            q[1] = static_cast<uint8_t>(std::min(255.f, p[1] + bgG * (1.f - a)));
            q[0] = static_cast<uint8_t>(std::min(255.f, p[2] + bgB * (1.f - a)));
        }
    }
    std::ofstream f(out, std::ios::binary);
    uint32_t size = 54 + static_cast<uint32_t>(img.size());
    uint8_t header[54] = { 'B', 'M' };
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; ++i) header[at + i] = static_cast<uint8_t>(v >> (8 * i)); };
    put32(2, size);
    put32(10, 54);
    put32(14, 40);
    put32(18, static_cast<uint32_t>(W));
    put32(22, static_cast<uint32_t>(H));
    header[26] = 1;
    header[28] = 24;
    put32(34, static_cast<uint32_t>(img.size()));
    f.write(reinterpret_cast<char const*>(header), 54);
    f.write(reinterpret_cast<char const*>(img.data()), static_cast<std::streamsize>(img.size()));
    std::printf("wrote %s (%dx%d)\n", out, W, H);
    return 0;
}
