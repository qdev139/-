#include "theme_view.hpp"
#include "ui_kit.hpp"
#include "sora_scene.hpp"
#include "local_themes.hpp"
#include "video_player.hpp"

#include "synca.hpp"
#include "theme_art.hpp"
#include "ui_motion.hpp"
#include "ui_number.hpp"
#include "geode_compat.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

#ifdef GEODE_IS_WINDOWS
#include <shobjidl.h>
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")
#endif

using namespace geode::prelude;

// THEMES ON SCREEN (v1.64.0): see theme_view.hpp.

namespace synca::theme {

namespace {

    constexpr int ART_VERSION = 1;
    constexpr int SCENE_W = 1600;
    constexpr int SCENE_H = 900;
    constexpr float PI = 3.14159265f;

    ccColor3B popupAccent() { return synca::themeColor({ 232, 42, 158 }); }
    ccColor4B popupAccent4() {
        auto c = popupAccent();
        return ccc4(c.r, c.g, c.b, 255);
    }

    ccColor4B gallerySurface(GLubyte alpha = 246, bool raised = false) {
        // The gallery sits over the active theme's picture/video. Keep its glass tinted and translucent
        // for every theme so the artwork remains visible inside the window instead of falling back to white.
        auto base = synca::themeColor(raised ? ccColor3B { 55, 30, 70 } : ccColor3B { 30, 14, 43 });
        return ccc4(base.r, base.g, base.b, alpha);
    }
    ccColor3B galleryText() { return { 250, 238, 255 }; }
    ccColor3B galleryMutedText() { return { 211, 190, 225 }; }

    std::atomic<int> g_generation { 1 };   // bumps when painted pictures are forgotten: live backdrops paint again

    int sceneOf(int theme) {
        return STUDIO_THEMES[std::clamp(theme, 0, THEME_COUNT - 1)].scene;
    }

#ifdef GEODE_IS_WINDOWS
    std::wstring wide(std::string const& s) {
        if (s.empty()) return {};
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
        return out;
    }
    std::string narrow(std::wstring const& s) {
        if (s.empty()) return {};
        int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
        std::string out(static_cast<size_t>(n), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
        return out;
    }
#endif

    // ------------------------------------------------------------ painted textures (worker thread, then kept)

    struct Pixels {
        int w = 0, h = 0;
        std::vector<uint8_t> px;   // straight RGBA8, row 0 at the top
    };

    std::unordered_map<std::string, CCTexture2D*>& textures() {
        static std::unordered_map<std::string, CCTexture2D*> map;
        return map;
    }
    std::unordered_map<std::string, std::vector<std::function<void(CCTexture2D*)>>>& waiting() {
        static std::unordered_map<std::string, std::vector<std::function<void(CCTexture2D*)>>> map;
        return map;
    }

    CCTexture2D* upload(Pixels const& p) {
        if (p.w <= 0 || p.h <= 0 || p.px.size() < static_cast<size_t>(p.w) * p.h * 4) return nullptr;
        auto* t = new CCTexture2D();
        if (!t->initWithData(p.px.data(), kCCTexture2DPixelFormat_RGBA8888, p.w, p.h, CCSize(static_cast<float>(p.w), static_cast<float>(p.h)))) {
            t->release();
            return nullptr;
        }
        t->setAntiAliasTexParameters();
        return t;
    }

    // the texture for `key` now (if painted), or later: `paint` runs on a worker, `ready` on the main thread with the texture (nullptr = failed)
    CCTexture2D* request(std::string const& key, std::function<Pixels()> paint, std::function<void(CCTexture2D*)> ready) {
        if (auto it = textures().find(key); it != textures().end()) return it->second;
        auto& list = waiting()[key];
        bool started = !list.empty();
        if (ready) list.push_back(std::move(ready));
        if (started) return nullptr;
        if (list.empty()) list.push_back([](CCTexture2D*) {});
        std::thread([key, paint = std::move(paint)] {
            auto result = std::make_shared<Pixels>(paint());
            geode::queueInMainThread([key, result] {
                CCTexture2D* t = upload(*result);
                if (t) textures()[key] = t;   // kept (one reference)
                auto callbacks = std::move(waiting()[key]);
                waiting().erase(key);
                for (auto& cb : callbacks) cb(t);
            });
        }).detach();
        return nullptr;
    }

    std::filesystem::path cacheDir() {
        return synca::compat::saveDir() / "theme-art";
    }

    Pixels paintSceneCached(int scene, std::string const& id, int blur) {
        Pixels out;
        auto file = cacheDir() / fmt::format("{}-{}x{}-b{}-v{}.raw", id, SCENE_W, SCENE_H, blur, ART_VERSION);
        std::error_code ec;
        if (std::filesystem::exists(file, ec) && std::filesystem::file_size(file, ec) == static_cast<uintmax_t>(SCENE_W) * SCENE_H * 4) {
            std::ifstream in(file, std::ios::binary);
            out.px.resize(static_cast<size_t>(SCENE_W) * SCENE_H * 4);
            if (in.read(reinterpret_cast<char*>(out.px.data()), static_cast<std::streamsize>(out.px.size()))) {
                out.w = SCENE_W;
                out.h = SCENE_H;
                return out;
            }
        }
        art::Canvas c(SCENE_W, SCENE_H);
        art::paintScene(c, scene);
        if (blur > 0) c.blur(blur * SCENE_W / 640);
        out.px = c.rgba8();
        out.w = SCENE_W;
        out.h = SCENE_H;
        std::filesystem::create_directories(cacheDir(), ec);
        std::ofstream o(file, std::ios::binary);
        if (o) o.write(reinterpret_cast<char const*>(out.px.data()), static_cast<std::streamsize>(out.px.size()));
        return out;
    }

    // the user's image: decoded (Windows Imaging Component), made at most 2048 a side, blurred if asked
    Pixels paintPicture(std::string const& path, int blur) {
        Pixels out;
#ifdef GEODE_IS_WINDOWS
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            IWICImagingFactory* wic = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && wic) {
                IWICBitmapDecoder* dec = nullptr;
                if (SUCCEEDED(wic->CreateDecoderFromFilename(wide(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) && dec) {
                    IWICBitmapFrameDecode* frame = nullptr;
                    if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
                        UINT w = 0, h = 0;
                        frame->GetSize(&w, &h);
                        float k = std::min(1.f, 2048.f / static_cast<float>(std::max(w, h)));
                        UINT ow = std::max(1u, static_cast<UINT>(w * k)), oh = std::max(1u, static_cast<UINT>(h * k));
                        IWICBitmapScaler* scaler = nullptr;
                        IWICFormatConverter* conv = nullptr;
                        if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && SUCCEEDED(scaler->Initialize(frame, ow, oh, WICBitmapInterpolationModeHighQualityCubic)) &&
                            SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
                            SUCCEEDED(conv->Initialize(scaler, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                            out.px.resize(static_cast<size_t>(ow) * oh * 4);
                            if (SUCCEEDED(conv->CopyPixels(nullptr, ow * 4, static_cast<UINT>(out.px.size()), out.px.data()))) {
                                out.w = static_cast<int>(ow);
                                out.h = static_cast<int>(oh);
                            }
                            else out.px.clear();
                        }
                        if (conv) conv->Release();
                        if (scaler) scaler->Release();
                        frame->Release();
                    }
                    dec->Release();
                }
                wic->Release();
            }
        }
        if (SUCCEEDED(co)) CoUninitialize();
#else
        (void)path;
#endif
        if (blur > 0 && out.w > 0) {
            art::Canvas c(out.w, out.h);
            for (int y = 0; y < out.h; ++y)
                for (int x = 0; x < out.w; ++x) {
                    uint8_t const* p = &out.px[(static_cast<size_t>(y) * out.w + x) * 4];
                    float* q = c.at(x, y);
                    float a = p[3] / 255.f;
                    q[0] = p[0] / 255.f * a;
                    q[1] = p[1] / 255.f * a;
                    q[2] = p[2] / 255.f * a;
                    q[3] = a;
                }
            c.blur(std::max(1, blur * out.w / 640));
            out.px = c.rgba8();
        }
        return out;
    }

    // a theme's picture file: a sprite of the mod (png), or a file of the mod's resources (jpg: SAKURA DREAM, made by the owner)
    CCTexture2D* backdropFileTexture(char const* file) {
        std::string name = file;
        std::string path = name.size() > 4 && name.substr(name.size() - 4) == ".jpg"
            ? (synca::compat::resourcesDir() / name).generic_string()
            : std::string(Mod::get()->getID()) + "/" + name;
        return CCTextureCache::get()->addImage(path.c_str(), false);
    }

    std::string sceneKey(int theme) {
        return fmt::format("scene:{}:{}:{}", STUDIO_THEMES[theme].id, view.blur, g_generation.load());
    }
    std::string pictureKey() {
        return fmt::format("pic:{}:{}:{}", view.picture, view.blur, g_generation.load());
    }

    // the background picture of a theme (scene or the user's image), now or later
    CCTexture2D* backgroundTexture(int theme, std::function<void(CCTexture2D*)> ready) {
        if (theme == THEME_PICTURE) {
            if (view.picture.empty()) return nullptr;
            std::string path = view.picture;
            int blur = view.blur;
            return request(pictureKey(), [path, blur] { return paintPicture(path, blur); }, std::move(ready));
        }
        int scene = sceneOf(theme);
        if (scene < 0) return nullptr;
        std::string id = STUDIO_THEMES[theme].id;
        int blur = view.blur;
        return request(sceneKey(theme), [scene, id, blur] { return paintSceneCached(scene, id, blur); }, std::move(ready));
    }

    // small sprites of the moving layers (painted once, white: tinted per theme)
    CCTexture2D* spriteTexture(int sprite) {
        static std::unordered_map<int, CCTexture2D*> map;
        if (auto it = map.find(sprite); it != map.end()) return it->second;
        if (sprite == art::SPR_PETAL) {   // v1.69.0: the illustrated petal (white, tinted per theme)
            if (auto* t = synca::kit::fxArt("fxart-petal-white.png")) {
                map[sprite] = t;
                return t;
            }
        }
        int w = 0, h = 0;
        art::spriteSize(sprite, w, h);
        art::Canvas c(w, h);
        art::paintSprite(c, sprite);
        Pixels p { w, h, c.rgba8() };
        auto* t = upload(p);
        map[sprite] = t;
        return t;
    }

    // ------------------------------------------------------------ the moving layers

    enum Motion { M_FALL, M_RISE, M_DRIFT, M_TWINKLE, M_SHOOT, M_RAIN, M_SPIN, M_BURST, M_SWIM };

    struct LayerSpec {
        int sprite;
        int motion;
        int count;
        std::vector<ccColor3B> colors;
        GLubyte alpha;
        float sizeMin, sizeMax;   // points (the sprite's width)
        float speed;              // points per second (the main movement)
        bool additive;
    };

    int liveOf(int theme) { return STUDIO_THEMES[std::clamp(theme, 0, THEME_COUNT - 1)].live; }

    std::vector<LayerSpec> ambientFor(int theme) {
        using namespace art;
        ccColor3B W { 255, 255, 255 };
        if (liveOf(theme) >= 0 && synca::live::supported()) {
            // the 3D scenes move by themselves: only a little dust and a few sparks in front of them, in the theme's own colours
            auto a = synca::themeColor({ 255, 130, 220 }), b = synca::themeColor({ 190, 130, 255 });
            return { { SPR_SPARK, M_TWINKLE, 14, { a, W }, 200, 6.f, 15.f, 1.f, true }, { SPR_DUST, M_RISE, 14, { a, b }, 170, 5.f, 13.f, 16.f, true } };
        }
        switch (sceneOf(theme)) {
            case SC_SYNCA: return { { SPR_SPARK, M_TWINKLE, 26, { { 255, 150, 230 }, W }, 220, 8.f, 20.f, 1.f, true },
                                    { SPR_DUST, M_RISE, 22, { { 255, 110, 210 }, { 190, 120, 255 } }, 200, 6.f, 16.f, 18.f, true } };
            case SC_NEON_TOKYO: return { { SPR_RAIN, M_RAIN, 56, { { 200, 160, 255 }, { 255, 140, 220 } }, 110, 3.f, 4.f, 820.f, false },
                                         { SPR_DUST, M_RISE, 16, { { 255, 70, 200 }, { 80, 220, 255 } }, 200, 6.f, 14.f, 16.f, true } };
            case SC_SKY_CASTLE: return { { SPR_BIRD, M_SWIM, 6, { { 60, 70, 110 } }, 210, 14.f, 24.f, 55.f, false },
                                         { SPR_BLOB, M_DRIFT, 5, { W }, 70, 120.f, 220.f, 8.f, false },
                                         { SPR_DUST, M_DRIFT, 16, { W }, 170, 5.f, 12.f, 12.f, true } };
            case SC_MOON_SHRINE: return { { SPR_FIREFLY, M_DRIFT, 24, { { 255, 190, 120 } }, 230, 10.f, 20.f, 14.f, true },
                                          { SPR_PETAL, M_FALL, 12, { { 255, 170, 205 }, { 255, 215, 230 } }, 230, 8.f, 13.f, 34.f, false } };
            case SC_STARFALL: return { { SPR_SHOOT, M_SHOOT, 3, { W, { 255, 210, 250 } }, 255, 90.f, 160.f, 760.f, true },
                                       { SPR_SPARK, M_TWINKLE, 30, { W, { 255, 200, 240 } }, 230, 6.f, 16.f, 1.f, true } };
            case SC_SPIRIT_FOREST: return { { SPR_FIREFLY, M_DRIFT, 42, { { 150, 255, 200 }, { 210, 255, 170 } }, 240, 8.f, 22.f, 16.f, true },
                                            { SPR_ORB, M_RISE, 6, { { 110, 255, 210 } }, 70, 40.f, 90.f, 10.f, true } };
            case SC_SAKURA_PROMISE: return { { SPR_PETAL, M_FALL, 46, { { 255, 185, 212 }, { 255, 225, 236 }, { 255, 160, 200 } }, 240, 8.f, 15.f, 40.f, false },
                                             { SPR_DUST, M_DRIFT, 12, { { 255, 250, 230 } }, 170, 6.f, 14.f, 10.f, true } };
            case SC_FIRST_SNOW: return { { SPR_SNOW, M_FALL, 90, { W, { 220, 230, 255 } }, 230, 3.f, 10.f, 34.f, true } };
            case SC_FESTIVAL: return { { SPR_FIREWORK, M_BURST, 3, { { 255, 120, 170 }, { 255, 210, 110 }, { 140, 200, 255 } }, 255, 110.f, 200.f, 0.f, true },
                                       { SPR_DUST, M_RISE, 22, { { 255, 190, 110 }, { 255, 120, 90 } }, 210, 5.f, 12.f, 22.f, true } };
            case SC_LOVE_LETTER: return { { SPR_HEART, M_RISE, 24, { { 255, 110, 160 }, { 255, 160, 195 }, W }, 220, 8.f, 20.f, 26.f, false },
                                          { SPR_SPARK, M_TWINKLE, 14, { W }, 230, 8.f, 16.f, 1.f, true } };
            case SC_RAINY_DAY: return { { SPR_RAIN, M_RAIN, 90, { { 210, 222, 245 } }, 120, 3.f, 4.5f, 900.f, false },
                                        { SPR_ORB, M_DRIFT, 6, { { 255, 200, 140 }, { 140, 190, 255 } }, 50, 40.f, 90.f, 6.f, true } };
            case SC_MINIMAL: return { { SPR_DUST, M_DRIFT, 18, { W }, 90, 5.f, 10.f, 8.f, true } };
            case SC_MIDNIGHT: return { { SPR_SPARK, M_TWINKLE, 30, { { 180, 200, 255 }, W }, 230, 6.f, 15.f, 1.f, true },
                                       { SPR_SHOOT, M_SHOOT, 1, { W }, 255, 80.f, 130.f, 700.f, true } };
            case SC_AURORA: return { { SPR_RIBBON, M_DRIFT, 5, { { 90, 255, 180 }, { 150, 110, 255 } }, 70, 260.f, 420.f, 10.f, true },
                                     { SPR_SPARK, M_TWINKLE, 24, { { 200, 255, 240 }, W }, 220, 6.f, 14.f, 1.f, true } };
            case SC_CYBER: return { { SPR_SQUARE, M_RISE, 18, { { 0, 230, 255 }, { 255, 60, 190 } }, 150, 3.f, 7.f, 30.f, true },
                                    { SPR_GRIDLINE, M_FALL, 3, { { 0, 230, 255 } }, 70, 500.f, 900.f, 60.f, true },
                                    { SPR_SPARK, M_TWINKLE, 12, { { 255, 80, 200 } }, 220, 8.f, 14.f, 1.f, true } };
            case SC_NEON: return { { SPR_ORB, M_DRIFT, 8, { { 255, 40, 190 }, { 40, 220, 255 }, { 180, 90, 255 } }, 60, 60.f, 130.f, 14.f, true },
                                   { SPR_SPARK, M_TWINKLE, 14, { W }, 220, 6.f, 14.f, 1.f, true } };
            case SC_SAKURA: return { { SPR_PETAL, M_FALL, 52, { { 255, 175, 212 }, { 255, 215, 232 } }, 240, 8.f, 15.f, 42.f, false } };
            case SC_GLASS: return { { SPR_BUBBLE, M_RISE, 18, { W, { 200, 230, 255 } }, 150, 10.f, 30.f, 22.f, false },
                                    { SPR_BLOB, M_DRIFT, 5, { { 160, 180, 255 }, { 255, 160, 230 } }, 55, 160.f, 260.f, 10.f, true } };
            case SC_SPACE: return { { SPR_SPARK, M_TWINKLE, 30, { W, { 200, 220, 255 } }, 230, 6.f, 16.f, 1.f, true },
                                    { SPR_SHOOT, M_SHOOT, 2, { W }, 255, 90.f, 150.f, 800.f, true },
                                    { SPR_DUST, M_DRIFT, 18, { { 200, 150, 255 } }, 170, 6.f, 14.f, 8.f, true } };
            case SC_DREAM: return { { SPR_BUBBLE, M_RISE, 14, { W }, 140, 12.f, 28.f, 18.f, false },
                                    { SPR_SPARK, M_TWINKLE, 18, { W }, 230, 8.f, 16.f, 1.f, true },
                                    { SPR_ORB, M_DRIFT, 5, { { 255, 220, 255 } }, 60, 60.f, 130.f, 8.f, true } };
            case SC_FLORAL: return { { SPR_STARFISH, M_SPIN, 5, { { 255, 140, 200 } }, 45, 90.f, 160.f, 8.f, false },
                                     { SPR_LOTUS, M_SPIN, 11, { { 255, 165, 210 }, { 255, 190, 225 } }, 235, 30.f, 70.f, 12.f, false },
                                     { SPR_SQUARE, M_DRIFT, 28, { { 255, 150, 200 }, { 255, 200, 225 } }, 170, 3.f, 6.f, 12.f, false } };
            case SC_FLORAL_DAWN: return { { SPR_STARFISH, M_SPIN, 5, { { 255, 120, 170 } }, 40, 90.f, 160.f, 8.f, false },
                                          { SPR_LOTUS, M_SPIN, 11, { { 255, 110, 160 }, { 240, 90, 150 } }, 225, 30.f, 70.f, 12.f, false },
                                          { SPR_SQUARE, M_DRIFT, 28, { { 255, 120, 170 } }, 170, 3.f, 6.f, 12.f, false } };
            case SC_PASTEL: return { { SPR_BUBBLE, M_RISE, 16, { W }, 160, 10.f, 26.f, 18.f, false },
                                     { SPR_ORB, M_DRIFT, 6, { { 255, 200, 230 }, { 200, 230, 255 }, { 220, 255, 220 } }, 70, 70.f, 140.f, 8.f, true } };
            case SC_SAKURA_DREAM: return { { SPR_PETAL, M_FALL, 40, { { 255, 180, 230 }, { 255, 220, 245 }, { 230, 140, 230 } }, 235, 8.f, 15.f, 36.f, false },
                                            { SPR_SPARK, M_TWINKLE, 18, { W, { 255, 200, 250 } }, 220, 6.f, 14.f, 1.f, true },
                                            { SPR_FIREFLY, M_DRIFT, 12, { { 255, 160, 240 } }, 200, 8.f, 16.f, 10.f, true } };
            case SC_MONO: return { { SPR_DUST, M_DRIFT, 22, { W }, 110, 5.f, 12.f, 8.f, true },
                                   { SPR_SQUARE, M_DRIFT, 10, { W }, 60, 2.f, 4.f, 10.f, false } };
            default: return { { SPR_DUST, M_DRIFT, 16, { W }, 110, 5.f, 12.f, 8.f, true } };
        }
    }

    float rnd(float a, float b) {
        static uint32_t s = 0x1234567u;
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return a + (b - a) * (static_cast<float>(s >> 8) / 16777216.f);
    }

    bool mouseIn(CCNode* node, CCPoint& out) {
#ifdef GEODE_IS_WINDOWS
        if (!node || !node->isRunning()) return false;
        out = node->convertToNodeSpace(geode::cocos::getMousePos());
        return true;
#else
        (void)node;
        (void)out;
        return false;
#endif
    }

    class Ambient : public CCNode {
        struct P {
            CCSprite* s = nullptr;
            int layer = 0;
            float x = 0, y = 0, vx = 0, vy = 0, rot = 0, vr = 0, phase = 0, size = 10, life = 0, maxLife = 1, wait = 0, pushX = 0, pushY = 0;
            GLubyte alpha = 255;
        };
        std::vector<LayerSpec> m_specs;
        std::vector<P> m_p;
        float m_w = 0, m_h = 0, m_t = 0, m_density = 1.f;
        int m_theme = 0;
        int m_builtDensity = -1;
        int m_builtMotion = -1;
        static int motionKey() { return motion::settings.quality * 4 + (motion::settings.particles ? 2 : 0) + (motion::settings.reduced ? 1 : 0); }

    public:
        float m_mul = 1.f;   // the whole layer's opacity (the backdrop fading in / out)

        static Ambient* create(float w, float h, int theme, float densityMul) {
            auto* a = new Ambient();
            if (!a->init()) {
                delete a;
                return nullptr;
            }
            a->autorelease();
            a->m_w = w;
            a->m_h = h;
            a->m_theme = theme;
            a->m_density = densityMul;
            a->setContentSize({ w, h });
            a->ignoreAnchorPointForPosition(false);
            a->setAnchorPoint({ 0.5f, 0.5f });
            a->build();
            a->scheduleUpdate();
            return a;
        }

        void build() {
            this->removeAllChildrenWithCleanup(true);
            m_p.clear();
            m_builtDensity = view.density;
            m_builtMotion = motionKey();
            if (!motion::settings.particles || motion::settings.quality == 0) return;
            m_specs = ambientFor(m_theme);
            float k = std::clamp(view.density / 100.f, 0.f, 3.f) * m_density * (motion::settings.quality == 1 ? 0.5f : 1.f);
            for (size_t li = 0; li < m_specs.size(); ++li) {
                auto const& spec = m_specs[li];
                if (motion::settings.reduced && (spec.motion == M_SHOOT || spec.motion == M_BURST || spec.motion == M_RAIN)) continue;
                auto* tex = spriteTexture(spec.sprite);
                if (!tex) continue;
                auto* batch = CCSpriteBatchNode::createWithTexture(tex, 64);
                batch->setBlendFunc(spec.additive ? ccBlendFunc { GL_SRC_ALPHA, GL_ONE } : ccBlendFunc { GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
                this->addChild(batch, static_cast<int>(li));
                int n = std::max(spec.count > 0 ? 1 : 0, static_cast<int>(std::round(spec.count * k)));
                if (spec.motion == M_SHOOT || spec.motion == M_BURST) n = std::max(1, std::min(n, spec.count + 1));
                for (int i = 0; i < n; ++i) {
                    P p;
                    p.layer = static_cast<int>(li);
                    p.s = CCSprite::createWithTexture(tex);
                    p.s->setColor(spec.colors[static_cast<size_t>(rnd(0.f, static_cast<float>(spec.colors.size()) - 0.001f))]);
                    batch->addChild(p.s);
                    spawn(p, true);
                    m_p.push_back(p);
                }
            }
        }

        void spawn(P& p, bool first) {
            auto const& spec = m_specs[static_cast<size_t>(p.layer)];
            p.size = rnd(spec.sizeMin, spec.sizeMax);
            p.phase = rnd(0.f, 6.28f);
            p.alpha = static_cast<GLubyte>(spec.alpha * rnd(0.6f, 1.f));
            p.pushX = p.pushY = 0.f;
            float sp = spec.speed * rnd(0.6f, 1.4f) * (motion::settings.reduced ? 0.4f : 1.f);
            switch (spec.motion) {
                case M_FALL:
                    p.x = rnd(-0.1f * m_w, 1.1f * m_w);
                    p.y = first ? rnd(0.f, m_h) : m_h + p.size;
                    p.vy = -sp;
                    p.vx = -sp * 0.35f;
                    p.vr = rnd(-90.f, 90.f);
                    p.rot = rnd(0.f, 360.f);
                    break;
                case M_RISE:
                    p.x = rnd(0.f, m_w);
                    p.y = first ? rnd(0.f, m_h) : -p.size;
                    p.vy = sp;
                    p.vx = rnd(-6.f, 6.f);
                    p.vr = rnd(-30.f, 30.f);
                    break;
                case M_DRIFT: case M_TWINKLE:
                    p.x = rnd(0.f, m_w);
                    p.y = rnd(0.f, m_h);
                    p.vx = rnd(-1.f, 1.f) * sp;
                    p.vy = rnd(-1.f, 1.f) * sp;
                    p.vr = rnd(-12.f, 12.f);
                    p.rot = rnd(0.f, 360.f);
                    break;
                case M_SHOOT:
                    p.wait = rnd(first ? 0.5f : 2.f, 7.f);
                    p.life = 0.f;
                    p.maxLife = rnd(0.7f, 1.1f);
                    p.x = rnd(0.3f * m_w, 1.1f * m_w);
                    p.y = rnd(0.55f * m_h, 1.05f * m_h);
                    p.vx = -sp;
                    p.vy = -sp * rnd(0.25f, 0.45f);
                    break;
                case M_RAIN:
                    p.x = rnd(-0.1f * m_w, 1.2f * m_w);
                    p.y = first ? rnd(0.f, m_h) : m_h + 30.f + rnd(0.f, 80.f);
                    p.vy = -sp;
                    p.vx = -sp * 0.18f;
                    break;
                case M_SPIN:
                    p.x = rnd(0.f, m_w);
                    p.y = rnd(0.f, m_h);
                    p.vx = rnd(-1.f, 1.f) * sp;
                    p.vy = rnd(-1.f, 1.f) * sp;
                    p.vr = rnd(-18.f, 18.f);
                    p.rot = rnd(0.f, 360.f);
                    p.maxLife = rnd(9.f, 16.f);
                    p.life = first ? rnd(0.f, p.maxLife) : 0.f;
                    break;
                case M_BURST:
                    p.wait = rnd(first ? 0.2f : 0.8f, 3.5f);
                    p.life = 0.f;
                    p.maxLife = rnd(1.5f, 2.2f);
                    p.x = rnd(0.1f * m_w, 0.9f * m_w);
                    p.y = rnd(0.5f * m_h, 0.92f * m_h);
                    p.s->setColor(spec.colors[static_cast<size_t>(rnd(0.f, static_cast<float>(spec.colors.size()) - 0.001f))]);
                    break;
                case M_SWIM:
                    p.x = first ? rnd(0.f, m_w) : -p.size - rnd(0.f, 200.f);
                    p.y = rnd(0.55f * m_h, 0.92f * m_h);
                    p.vx = sp;
                    break;
            }
            float tw = p.s->getContentSize().width;
            p.s->setScale(p.size / std::max(1.f, tw));
            p.s->setPosition({ p.x, p.y });
            p.s->setRotation(p.rot);
            p.s->setOpacity(spec.motion == M_SHOOT || spec.motion == M_BURST || spec.motion == M_SPIN ? 0 : p.alpha);
        }

        void update(float dt) override {
            if (m_builtDensity != view.density || m_builtMotion != motionKey()) build();
            if (m_p.empty() || !this->isVisible()) return;
            dt = std::min(dt, 0.05f) * std::max(0.25f, motion::settings.speed);
            m_t += dt;
            CCPoint mouse;
            bool hasMouse = view.interact && mouseIn(this, mouse);
            for (auto& p : m_p) {
                auto const& spec = m_specs[static_cast<size_t>(p.layer)];
                float base = p.size / std::max(1.f, p.s->getContentSize().width);
                GLubyte opacity = p.alpha;
                switch (spec.motion) {
                    case M_FALL: {
                        p.x += (p.vx + std::sin(m_t * 1.3f + p.phase) * 22.f) * dt;
                        p.y += p.vy * dt;
                        p.rot += p.vr * dt;
                        // petals turn over in the air: their width breathes
                        if (spec.sprite == art::SPR_PETAL) p.s->setScaleX(base * (0.3f + 0.7f * std::abs(std::cos(p.phase + m_t * 1.7f))));
                        if (p.y < -p.size * 2.f || p.x < -p.size * 3.f) spawn(p, false);
                        break;
                    }
                    case M_RISE: {
                        p.x += (p.vx + std::sin(m_t * 0.9f + p.phase) * 10.f) * dt;
                        p.y += p.vy * dt;
                        p.rot += p.vr * dt;
                        float top = std::clamp((m_h - p.y) / (0.25f * m_h), 0.f, 1.f), bottom = std::clamp((p.y + p.size) / (0.15f * m_h), 0.f, 1.f);
                        opacity = static_cast<GLubyte>(p.alpha * top * bottom);
                        if (p.y > m_h + p.size) spawn(p, false);
                        break;
                    }
                    case M_DRIFT: {
                        float ang = p.phase + std::sin(m_t * 0.21f + p.phase * 3.f) * 2.f;
                        float sp = std::hypot(p.vx, p.vy);
                        p.x += std::cos(ang) * sp * dt;
                        p.y += std::sin(ang) * sp * dt;
                        p.rot += p.vr * dt;
                        float pad = p.size;
                        if (p.x < -pad) p.x += m_w + 2.f * pad;
                        if (p.x > m_w + pad) p.x -= m_w + 2.f * pad;
                        if (p.y < -pad) p.y += m_h + 2.f * pad;
                        if (p.y > m_h + pad) p.y -= m_h + 2.f * pad;
                        opacity = static_cast<GLubyte>(p.alpha * (0.55f + 0.45f * std::sin(m_t * 1.1f + p.phase)));
                        break;
                    }
                    case M_TWINKLE: {
                        float s = std::sin(m_t * 1.4f + p.phase);
                        float a = s * s;
                        opacity = static_cast<GLubyte>(p.alpha * a);
                        p.s->setScale(base * (0.6f + 0.5f * a));
                        p.rot += 20.f * dt;
                        if (a < 0.01f && rnd(0.f, 1.f) < 0.05f) {
                            p.x = rnd(0.f, m_w);
                            p.y = rnd(0.f, m_h);
                        }
                        break;
                    }
                    case M_SHOOT: {
                        if (p.wait > 0.f) {
                            p.wait -= dt;
                            opacity = 0;
                            break;
                        }
                        p.life += dt;
                        p.x += p.vx * dt;
                        p.y += p.vy * dt;
                        p.rot = -std::atan2(p.vy, p.vx) * 180.f / PI;
                        float u = p.life / p.maxLife;
                        opacity = static_cast<GLubyte>(p.alpha * std::sin(std::clamp(u, 0.f, 1.f) * PI));
                        if (u >= 1.f) spawn(p, false);
                        break;
                    }
                    case M_RAIN: {
                        p.x += p.vx * dt;
                        p.y += p.vy * dt;
                        p.rot = std::atan2(-p.vx, -p.vy) * 180.f / PI;
                        p.s->setScaleY(base * 3.2f);
                        if (p.y < -60.f) spawn(p, false);
                        break;
                    }
                    case M_SPIN: {
                        p.life += dt;
                        p.x += (p.vx + std::sin(m_t * 0.4f + p.phase) * 6.f) * dt;
                        p.y += (p.vy + std::cos(m_t * 0.33f + p.phase) * 6.f) * dt;
                        p.rot += p.vr * dt;
                        float fade = std::min({ 1.f, p.life / 1.8f, (p.maxLife - p.life) / 2.2f });
                        opacity = static_cast<GLubyte>(p.alpha * std::clamp(fade, 0.f, 1.f));
                        p.s->setScale(base * (0.92f + 0.08f * std::sin(m_t * 0.8f + p.phase)) * (0.7f + 0.3f * std::clamp(fade, 0.f, 1.f)));
                        if (p.life >= p.maxLife) spawn(p, false);
                        break;
                    }
                    case M_BURST: {
                        if (p.wait > 0.f) {
                            p.wait -= dt;
                            opacity = 0;
                            break;
                        }
                        p.life += dt;
                        float u = std::clamp(p.life / p.maxLife, 0.f, 1.f);
                        float grow = 1.f - std::pow(1.f - std::min(1.f, u / 0.35f), 3.f);
                        p.s->setScale(base * (0.15f + 0.85f * grow));
                        p.y -= 12.f * dt * u;
                        opacity = static_cast<GLubyte>(p.alpha * (u < 0.45f ? 1.f : 1.f - (u - 0.45f) / 0.55f));
                        if (u >= 1.f) spawn(p, false);
                        break;
                    }
                    case M_SWIM: {
                        p.x += p.vx * dt;
                        p.y += std::sin(m_t * 0.8f + p.phase) * 8.f * dt;
                        p.s->setScaleY(base * (0.55f + 0.45f * std::abs(std::sin(m_t * 5.f + p.phase))));
                        if (p.x > m_w + p.size * 2.f) spawn(p, false);
                        break;
                    }
                }
                // the mouse pushes particles away (they drift back on their own)
                if (hasMouse && spec.motion != M_SHOOT && spec.motion != M_RAIN && spec.motion != M_BURST && p.size < 100.f) {
                    float dx = p.x - mouse.x, dy = p.y - mouse.y, d = std::hypot(dx, dy);
                    constexpr float R = 90.f;
                    if (d < R && d > 0.5f) {
                        float f = (1.f - d / R) * 900.f * dt;
                        p.pushX += dx / d * f;
                        p.pushY += dy / d * f;
                    }
                }
                if (p.pushX != 0.f || p.pushY != 0.f) {
                    p.x += p.pushX * dt;
                    p.y += p.pushY * dt;
                    float decay = std::exp(-2.6f * dt);
                    p.pushX *= decay;
                    p.pushY *= decay;
                    if (std::abs(p.pushX) + std::abs(p.pushY) < 0.5f) p.pushX = p.pushY = 0.f;
                }
                p.s->setPosition({ p.x, p.y });
                p.s->setRotation(p.rot);
                p.s->setOpacity(static_cast<GLubyte>(opacity * m_mul));
            }
        }
    };

    // ------------------------------------------------------------ the backdrop behind the menu

    class Backdrop : public CCNode {
        float m_w = 0, m_h = 0, m_t = 0;
        int m_theme = 0;
        int m_generation = 0;
        CCSprite* m_picture = nullptr;
        CCLayerColor* m_veil = nullptr;
        Ambient* m_ambient = nullptr;
        CCSprite* m_char = nullptr;
        CCSprite* m_charGlow = nullptr;
        std::string m_charShown;
        CCPoint m_par { 0.f, 0.f };
        float m_wander = 0.f;
        bool m_noVideo = false;   // the theme's video cannot be played on this computer: its picture instead
    public:
        float m_shown = 0.f;    // 0..1, eased towards m_want
        float m_want = 1.f;
    private:
        std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

    public:
        static Backdrop* create(float w, float h, int theme, bool instant) {
            auto* b = new Backdrop();
            if (!b->init()) {
                delete b;
                return nullptr;
            }
            b->autorelease();
            b->m_w = w;
            b->m_h = h;
            b->m_theme = theme;
            b->m_shown = instant || motion::settings.quality == 0 ? 1.f : 0.f;
            b->setID("synca-theme-backdrop");
            b->setContentSize({ w, h });
            b->ignoreAnchorPointForPosition(false);
            b->setAnchorPoint({ 0.5f, 0.5f });
            b->m_veil = CCLayerColor::create(ccc4(0, 0, 0, 0), w, h);
            b->addChild(b->m_veil, 5);
            if (auto* amb = Ambient::create(w, h, theme, 1.f)) {
                amb->m_mul = b->m_shown;
                amb->setPosition({ w / 2.f, h / 2.f });
                b->addChild(amb, 8);
                b->m_ambient = amb;
            }
            b->loadPicture();
            b->loadCharacter();
            b->scheduleUpdate();
            return b;
        }

        ~Backdrop() override { *m_alive = false; }

        // CHARACTER: your own picture standing in the scene, between the far picture and the particles
        void loadCharacter() {
            m_charShown = view.character;
            if (m_char) {
                m_char->removeFromParent();
                m_char = nullptr;
            }
            if (m_charGlow) {
                m_charGlow->removeFromParent();
                m_charGlow = nullptr;
            }
            if (view.character.empty()) return;
            auto alive = m_alive;
            Ref<Backdrop> self = this;
            std::string path = view.character;
            auto show = [this, alive, self, path](CCTexture2D* t) {
                if (!*alive || !t || path != view.character || m_char) return;
                m_char = CCSprite::createWithTexture(t);
                m_char->setAnchorPoint({ 0.5f, 0.f });
                m_char->setOpacity(0);
                this->addChild(m_char, 7);
                // a soft light of the theme's colour behind it
                if (auto* glowTex = spriteTexture(art::SPR_ORB)) {
                    m_charGlow = CCSprite::createWithTexture(glowTex);
                    m_charGlow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                    m_charGlow->setColor(themeColor({ 255, 110, 210 }));
                    m_charGlow->setOpacity(0);
                    this->addChild(m_charGlow, 6);
                }
            };
            if (auto* tex = request(fmt::format("char:{}", path), [path] { return paintPicture(path, 0); }, show)) show(tex);
        }

        void placeCharacter() {
            if (!m_char) return;
            auto size = m_char->getContentSize();
            float h = m_h * view.charSize / 100.f;
            float s = h / std::max(1.f, size.height);
            float bob = view.charFloat && !motion::settings.reduced ? std::sin(m_t * 0.9f) * 5.f : 0.f;
            float breathe = view.charFloat && !motion::settings.reduced ? 1.f + 0.008f * std::sin(m_t * 1.7f) : 1.f;
            m_char->setScaleX(s * (view.charFlip ? -1.f : 1.f));
            m_char->setScaleY(s * breathe);
            CCPoint at { m_w * view.charX + m_par.x * 20.f, m_h * 0.5f * view.charY + bob + m_par.y * 10.f };
            m_char->setPosition(at);
            GLubyte a = static_cast<GLubyte>(255.f * view.charOpacity / 100.f * m_shown);
            m_char->setOpacity(a);
            if (m_charGlow) {
                m_charGlow->setScale(h * 1.1f / std::max(1.f, m_charGlow->getContentSize().width));
                m_charGlow->setPosition(at + CCPoint(0.f, h * 0.45f));
                m_charGlow->setOpacity(static_cast<GLubyte>(a * 0.35f * (0.85f + 0.15f * std::sin(m_t * 1.3f))));
            }
        }

        void loadPicture() {
            m_generation = g_generation.load();
            auto alive = m_alive;
            Ref<Backdrop> self = this;
            auto show = [this, alive, self](CCTexture2D* t, bool fade) {
                if (!*alive || !t) return;
                auto* sprite = m_theme == THEME_PICTURE || m_theme == THEME_LOCAL ? CCSprite::createWithTexture(t) : synca::live::movingPicture(t);
                if (!sprite) return;
                // THORFINN's picture is printed in ink: the menu shows it as before, faded
                if (m_picture) {
                    auto* old = m_picture;
                    old->runAction(CCSequence::create(CCFadeOut::create(0.35f), CCRemoveSelf::create(), nullptr));
                }
                m_picture = sprite;
                sprite->setOpacity(fade ? 0 : shownOpacity());
                this->addChild(sprite, 0);
                place(0.f);
                if (fade) sprite->runAction(CCFadeTo::create(motion::dur(0.6f), shownOpacity()));
            };
            if (int which = liveOf(m_theme); which >= 0 && view.blur == 0) {
                // the graphics card draws this one, again for every frame
                float k = std::min(1.f, 960.f / std::max(1.f, m_w));
                if (auto* scene = synca::live::makeScene(which, static_cast<int>(m_w * k), static_cast<int>(m_h * k))) {
                    if (m_picture) m_picture->removeFromParent();
                    m_picture = scene;
                    scene->setOpacity(shownOpacity());
                    this->addChild(scene, 0);
                    place(0.f);
                    return;
                }
            }
#ifdef GEODE_IS_WINDOWS
            if (auto const* file = STUDIO_THEMES[m_theme].video; file && !m_noVideo && motion::settings.live && view.blur == 0) {
                if (m_picture) m_picture->removeFromParent();
                m_picture = video::Player::create(synca::compat::resourcesDir() / file, 854);
                if (m_picture) {
                    this->addChild(m_picture, 0);
                    place(0.f);
                    return;
                }
            }
#endif
            if (auto const* file = STUDIO_THEMES[m_theme].backdrop) {
                if (auto* tex = backdropFileTexture(file)) {
                    show(tex, true);
                    return;
                }
            }
            if (m_theme == THEME_LOCAL) {
                // v1.67.0 YOUR THEME: a video plays (silent, looping); a picture is shown like MY PICTURE
                if (lt::list().empty()) lt::rescan();
                auto const* local = lt::find(Mod::get()->getSavedValue<std::string>("theme-local-id", ""));
                if (!local || !local->problem.empty()) return;
                if (local->video) {
                    if (m_picture) m_picture->removeFromParent();
                    m_picture = video::Player::create(local->media, view.blur > 8 ? 640 : 960);
                    if (m_picture) {
                        this->addChild(m_picture, 0);
                        place(0.f);
                    }
                    return;
                }
                std::string key = "local:" + local->id;
                auto path = local->media;
                if (auto* tex = request(key, [path] {
#ifdef GEODE_IS_WINDOWS
                    return paintPicture(narrow(path.wstring()), view.blur);
#else
                    return paintPicture(path.string(), view.blur);
#endif
                }, [show](CCTexture2D* t) { show(t, true); })) show(tex, false);
                return;
            }
            if (auto* tex = backgroundTexture(m_theme, [show](CCTexture2D* t) { show(t, true); })) show(tex, false);
        }

        GLubyte shownOpacity() const { return static_cast<GLubyte>(targetOpacity() * m_shown); }

        GLubyte targetOpacity() const {
            // THORFINN's ink page is shown faded; a picture theme in full
            float base = std::string(STUDIO_THEMES[m_theme].id) == "thorfinn" ? 120.f : 255.f;
            return static_cast<GLubyte>(std::clamp(base * view.opacity / 100.f, 0.f, 255.f));
        }

        // cover the box (with room for the parallax), or for MY PICTURE: the fit, zoom and position the user set
        void place(float dt) {
            if (!m_picture) return;
            auto size = m_picture->getContentSize();
            float tw = std::max(1.f, size.width), th = std::max(1.f, size.height);
            float breathe = motion::settings.reduced ? 0.f : 0.015f * std::sin(m_t * 0.25f);
            float scale;
            CCPoint at { m_w / 2.f, m_h / 2.f };
            if (m_theme == THEME_PICTURE) {
                scale = (view.picFit == 1 ? std::min(m_w / tw, m_h / th) : std::max(m_w / tw, m_h / th)) * std::clamp(view.picZoom, 0.5f, 4.f);
                if (view.parallax) scale *= 1.04f;
                float ox = std::max(0.f, tw * scale - m_w) / 2.f, oy = std::max(0.f, th * scale - m_h) / 2.f;
                at.x -= std::clamp(view.picX, -1.f, 1.f) * ox;
                at.y -= std::clamp(view.picY, -1.f, 1.f) * oy;
            }
            else {
                scale = std::max(m_w / tw, m_h / th) * (view.parallax ? 1.05f : 1.f) * (1.f + breathe);
                // a painted picture: the camera wanders over it all the time (the live scenes move by themselves)
                bool wander = liveOf(m_theme) < 0 && m_theme != THEME_LOCAL && (!STUDIO_THEMES[m_theme].video || m_noVideo) && motion::settings.live && !motion::settings.reduced && motion::settings.quality > 0;
                m_wander += ((wander ? 1.f : 0.f) - m_wander) * std::min(1.f, dt * 2.f);
                float t = m_t * std::max(0.25f, motion::settings.speed);
                scale *= 1.f + 0.10f * m_wander + 0.02f * m_wander * std::sin(t * 0.31f);
                at.x += std::sin(t * 0.37f) * m_w * 0.036f * m_wander;
                at.y += std::sin(t * 0.29f + 1.f) * m_h * 0.034f * m_wander;
            }
            (void)dt;
            m_picture->setScale(scale);
            m_picture->setPosition(at + m_par * 14.f);
        }

        void update(float dt) override {
            m_t += dt;
            if (m_shown != m_want) {
                float step = dt / std::max(0.05f, motion::dur(m_want > m_shown ? 0.45f : 0.3f));
                m_shown = m_want > m_shown ? std::min(m_want, m_shown + step) : std::max(m_want, m_shown - step);
            }
            if (m_ambient) m_ambient->m_mul = m_shown;
            if (m_generation != g_generation.load()) loadPicture();
            if (STUDIO_THEMES[m_theme].video && !m_noVideo) {
                if (auto* vp = typeinfo_cast<video::Player*>(m_picture); vp && vp->failed()) {
                    m_noVideo = true;
                    loadPicture();
                }
            }
            // the mouse moves the far picture a little and the particles more (depth)
            CCPoint target { 0.f, 0.f };
            CCPoint mouse;
            if (view.parallax && !motion::settings.reduced && mouseIn(this, mouse)) {
                target = CCPoint(std::clamp((mouse.x / std::max(1.f, m_w)) * 2.f - 1.f, -1.f, 1.f) * -1.f,
                           std::clamp((mouse.y / std::max(1.f, m_h)) * 2.f - 1.f, -1.f, 1.f) * -1.f);
            }
            float k = std::min(1.f, dt * 3.f);
            m_par = m_par + (target - m_par) * k;
            place(dt);
            if (m_ambient) m_ambient->setPosition({ m_w / 2.f + m_par.x * 26.f, m_h / 2.f + m_par.y * 26.f });
            if (m_charShown != view.character) loadCharacter();
            placeCharacter();
            if (m_picture && m_picture->numberOfRunningActions() == 0) {
                auto* vp = typeinfo_cast<video::Player*>(m_picture);
                if (!vp || vp->ready()) m_picture->setOpacity(shownOpacity());
            }
            float veil = STUDIO_THEMES[m_theme].veil * std::clamp(view.dim / 100.f, 0.f, 2.f);
            m_veil->setOpacity(static_cast<GLubyte>(std::clamp(veil, 0.f, 0.9f) * 255.f * m_shown));
        }
    };

    // rounded corners painted into a thumbnail
    float roundMask(float x, float y, float w, float h, float r) {
        float qx = std::abs(x - w / 2.f) - (w / 2.f - r), qy = std::abs(y - h / 2.f) - (h / 2.f - r);
        float d = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
        return std::clamp(0.5f - d, 0.f, 1.f);
    }

    CCClippingNode* roundClip(float w, float h, float radius) {
        auto* stencil = CCDrawNode::create();
        float c = std::min(std::max(radius, 5.f), std::min(w, h) * 0.35f);
        std::vector<CCPoint> shape = { { 0.f, 0.f }, { w - c, 0.f }, { w, c }, { w, h }, { c, h }, { 0.f, h - c } };
        stencil->drawPolygon(shape.data(), static_cast<unsigned>(shape.size()), { 1.f, 1.f, 1.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f });
        auto* clip = CCClippingNode::create(stencil);
        clip->setContentSize({ w, h });
        return clip;
    }
}

void load() {
    auto* mod = Mod::get();
    view.opacity = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("theme-bg-opacity", 100)), 0, 100);
    view.dim = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("theme-bg-dim", 100)), 0, 200);
    view.blur = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("theme-bg-blur", 0)), 0, 24);
    view.density = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("theme-density", 100)), 0, 300);
    view.parallax = mod->getSavedValue<bool>("theme-parallax", true);
    view.interact = mod->getSavedValue<bool>("theme-interact", true);
    view.picture = mod->getSavedValue<std::string>("theme-picture", "");
    view.picFit = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("theme-pic-fit", 0)), 0, 1);
    view.picZoom = std::clamp(static_cast<float>(mod->getSavedValue<double>("theme-pic-zoom", 1.0)), 0.5f, 4.f);
    view.picX = std::clamp(static_cast<float>(mod->getSavedValue<double>("theme-pic-x", 0.0)), -1.f, 1.f);
    view.picY = std::clamp(static_cast<float>(mod->getSavedValue<double>("theme-pic-y", 0.0)), -1.f, 1.f);
    view.character = mod->getSavedValue<std::string>("theme-char", "");
    view.charSize = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("theme-char-size", 85)), 20, 160);
    view.charX = std::clamp(static_cast<float>(mod->getSavedValue<double>("theme-char-x", 0.72)), 0.f, 1.f);
    view.charY = std::clamp(static_cast<float>(mod->getSavedValue<double>("theme-char-y", 0.0)), -1.f, 1.f);
    view.charFlip = mod->getSavedValue<bool>("theme-char-flip", false);
    view.charOpacity = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("theme-char-opacity", 100)), 0, 100);
    view.charFloat = mod->getSavedValue<bool>("theme-char-float", true);
}

void save() {
    auto* mod = Mod::get();
    mod->setSavedValue("theme-bg-opacity", static_cast<int64_t>(view.opacity));
    mod->setSavedValue("theme-bg-dim", static_cast<int64_t>(view.dim));
    mod->setSavedValue("theme-bg-blur", static_cast<int64_t>(view.blur));
    mod->setSavedValue("theme-density", static_cast<int64_t>(view.density));
    mod->setSavedValue("theme-parallax", view.parallax);
    mod->setSavedValue("theme-interact", view.interact);
    mod->setSavedValue("theme-picture", view.picture);
    mod->setSavedValue("theme-pic-fit", static_cast<int64_t>(view.picFit));
    mod->setSavedValue("theme-pic-zoom", static_cast<double>(view.picZoom));
    mod->setSavedValue("theme-pic-x", static_cast<double>(view.picX));
    mod->setSavedValue("theme-pic-y", static_cast<double>(view.picY));
    mod->setSavedValue("theme-char", view.character);
    mod->setSavedValue("theme-char-size", static_cast<int64_t>(view.charSize));
    mod->setSavedValue("theme-char-x", static_cast<double>(view.charX));
    mod->setSavedValue("theme-char-y", static_cast<double>(view.charY));
    mod->setSavedValue("theme-char-flip", view.charFlip);
    mod->setSavedValue("theme-char-opacity", static_cast<int64_t>(view.charOpacity));
    mod->setSavedValue("theme-char-float", view.charFloat);
    mod->setSavedValue("theme-accent-hue", static_cast<double>(g_accentHue));
    mod->setSavedValue("theme-accent-sat", static_cast<double>(g_accentSat));
}

void setBackdropShown(CCNode* node, bool shown) {
    if (auto* b = typeinfo_cast<Backdrop*>(node)) b->m_want = shown ? 1.f : 0.f;
}

CCNode* makeBackdrop(float w, float h, int themeIndex, bool instant) {
    themeIndex = std::clamp(themeIndex, 0, THEME_COUNT - 1);
    if (sceneOf(themeIndex) < 0 && !STUDIO_THEMES[themeIndex].backdrop && themeIndex != THEME_PICTURE && themeIndex != THEME_LOCAL) return nullptr;
    return Backdrop::create(w, h, themeIndex, instant);
}

CCNode* makeAmbient(float w, float h, int themeIndex, float densityMul) {
    return Ambient::create(w, h, std::clamp(themeIndex, 0, THEME_COUNT - 1), densityMul);
}

CCNode* makeThumbnail(int themeIndex, float w, float h, float radius) {
    themeIndex = std::clamp(themeIndex, 0, THEME_COUNT - 1);
    auto* holder = CCNode::create();
    holder->setContentSize({ w, h });
    holder->ignoreAnchorPointForPosition(false);
    holder->setAnchorPoint({ 0.5f, 0.5f });
    int scene = sceneOf(themeIndex);
    if (int which = liveOf(themeIndex); which >= 0 && synca::live::supported()) {
        auto* clip = roundClip(w, h, radius);
        holder->addChild(clip);
        auto* back = CCLayerGradient::create(ccc4(46, 18, 70, 255), ccc4(14, 6, 24, 255));
        back->setContentSize({ w, h });
        clip->addChild(back);
        if (auto* still = synca::live::makeStill(which, 320, static_cast<int>(320.f * h / std::max(1.f, w)))) {
            still->setScaleX(w / std::max(1.f, still->getContentSize().width));
            still->setScaleY(h / std::max(1.f, still->getContentSize().height));
            still->setPosition({ w / 2.f, h / 2.f });
            clip->addChild(still, 1);
        }
        return holder;
    }
    if (scene >= 0 && !STUDIO_THEMES[themeIndex].backdrop) {
        // painted small, corners rounded into the picture (no clipping needed)
        constexpr int TW = 384, TH = 216;
        std::string key = fmt::format("thumb:{}:{:.0f}", STUDIO_THEMES[themeIndex].id, radius / w * 1000.f);
        auto& map = textures();
        CCTexture2D* tex = nullptr;
        if (auto it = map.find(key); it != map.end()) tex = it->second;
        if (!tex) {
            // the small scene: painted once, kept in the save folder (the gallery opens without painting 26 pictures)
            art::Canvas c(TW, TH);
            auto file = cacheDir() / fmt::format("thumb-{}-{}x{}-v{}.raw", STUDIO_THEMES[themeIndex].id, TW, TH, ART_VERSION);
            std::error_code ec;
            bool loaded = false;
            if (std::filesystem::exists(file, ec) && std::filesystem::file_size(file, ec) == static_cast<uintmax_t>(TW) * TH * 4) {
                std::vector<uint8_t> raw(static_cast<size_t>(TW) * TH * 4);
                std::ifstream in(file, std::ios::binary);
                if (in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
                    for (size_t i = 0; i < raw.size(); i += 4) {
                        float a = raw[i + 3] / 255.f;
                        float* p = c.at(static_cast<int>((i / 4) % TW), static_cast<int>((i / 4) / TW));
                        p[0] = raw[i] / 255.f * a;
                        p[1] = raw[i + 1] / 255.f * a;
                        p[2] = raw[i + 2] / 255.f * a;
                        p[3] = a;
                    }
                    loaded = true;
                }
            }
            if (!loaded) {
                art::paintScene(c, scene);
                auto raw = c.rgba8();
                std::filesystem::create_directories(cacheDir(), ec);
                std::ofstream o(file, std::ios::binary);
                if (o) o.write(reinterpret_cast<char const*>(raw.data()), static_cast<std::streamsize>(raw.size()));
            }
            float r = radius / w * TW;
            for (int y = 0; y < TH; ++y)
                for (int x = 0; x < TW; ++x) {
                    float m = roundMask(x + 0.5f, y + 0.5f, static_cast<float>(TW), static_cast<float>(TH), r);
                    if (m >= 1.f) continue;
                    float* p = c.at(x, y);
                    for (int i = 0; i < 4; ++i) p[i] *= m;
                }
            tex = upload({ TW, TH, c.rgba8() });
            if (tex) map[key] = tex;
        }
        if (tex) {
            auto* sprite = CCSprite::createWithTexture(tex);
            sprite->setScaleX(w / std::max(1.f, sprite->getContentSize().width));
            sprite->setScaleY(h / std::max(1.f, sprite->getContentSize().height));
            sprite->setPosition({ w / 2.f, h / 2.f });
            holder->addChild(sprite);
        }
        return holder;
    }
    // THORFINN and MY PICTURE: the picture clipped to the rounded card
    auto* clip = roundClip(w, h, radius);
    holder->addChild(clip);
    // v1.84.5: no picture yet = a soft pink-violet glow with a flower, not a black box
    auto* back = CCLayerGradient::create(ccc4(150, 52, 130, 255), ccc4(46, 18, 70, 255));
    back->setContentSize({ w, h });
    clip->addChild(back);
    if (auto* fl = synca::kit::artSprite("fxart-flower.png", std::min(w, h) * 0.45f)) {
        fl->setPosition({ w / 2.f, h / 2.f });
        fl->setOpacity(150);
        clip->addChild(fl, 0);
    }
    auto fill = [w, h](CCNode* parent, CCTexture2D* t) {
        auto* s = CCSprite::createWithTexture(t);
        if (!s) return;
        auto size = s->getContentSize();
        s->setScale(std::max(w / std::max(1.f, size.width), h / std::max(1.f, size.height)));
        s->setPosition({ w / 2.f, h / 2.f });
        parent->addChild(s, 1);
    };
    if (auto const* file = STUDIO_THEMES[themeIndex].backdrop) {
        if (auto* tex = backdropFileTexture(file)) fill(clip, tex);
    }
    else if (themeIndex == THEME_LOCAL) {
        if (auto const* local = lt::find(Mod::get()->getSavedValue<std::string>("theme-local-id", "")); local && !local->preview.empty()) {
            Ref<CCNode> keep = clip;
#ifdef GEODE_IS_WINDOWS
            std::string path = narrow(local->preview.wstring());
#else
            std::string path = local->preview.string();
#endif
            if (auto* tex = request("prev:" + path, [path] { return paintPicture(path, 0); }, [keep, fill](CCTexture2D* t) {
                if (t && keep->getParent()) fill(keep.data(), t);
            })) fill(clip, tex);
        }
    }
    else if (themeIndex == THEME_PICTURE) {
        Ref<CCNode> keep = clip;
        auto* tex = backgroundTexture(themeIndex, [keep, fill](CCTexture2D* t) {
            if (t && keep->getParent()) fill(keep.data(), t);
        });
        if (tex) fill(clip, tex);
        if (view.picture.empty()) {
            auto* plus = synca::trLabel("+", synca::fontDisplay());
            plus->setScale(h / 60.f);
            plus->setColor({ 255, 190, 235 });
            plus->setPosition({ w / 2.f, h / 2.f });
            clip->addChild(plus, 2);
        }
    }
    return holder;
}

void prewarm() {
    int theme = std::clamp(studio.themeIndex, 0, THEME_COUNT - 1);
    if (liveOf(theme) >= 0) return;   // nothing to paint ahead
    backgroundTexture(theme, nullptr);
}

void forgetPainted() {
    for (auto& [key, t] : textures()) {
        if (key.rfind("thumb:", 0) == 0) continue;
        if (t) t->release();
    }
    std::erase_if(textures(), [](auto const& kv) { return kv.first.rfind("thumb:", 0) != 0; });
    ++g_generation;
}

// ================================================================ MOTION

namespace {
    void fadeTree(CCNode* node, float delay, float d) {
        if (!node || !node->isVisible()) return;
        if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(node)) {
            GLubyte keep = rgba->getOpacity();
            if (keep > 0) {
                rgba->setOpacity(0);
                node->runAction(CCSequence::create(CCDelayTime::create(delay), CCFadeTo::create(d, keep), nullptr));
            }
        }
        // a label fades its letters itself; a batch of particles and a number field look after their own
        if (typeinfo_cast<CCLabelBMFont*>(node) || typeinfo_cast<CCSpriteBatchNode*>(node) || typeinfo_cast<synca::ui::NumberField*>(node)) return;
        if (auto* kids = node->getChildren()) {
            for (auto* child : CCArrayExt<CCNode*>(kids)) fadeTree(child, delay, d);
        }
    }

    void cascadeNode(CCNode* node, CCNode* page, float top, float visibleHeight, float maxDelay, bool move, int depth) {
        if (!node || !node->isVisible()) return;
        bool container = typeinfo_cast<CCMenu*>(node) || (node->getContentSize().height > 160.f && depth < 3 && node->getChildrenCount() > 1);
        if (container) {
            if (auto* kids = node->getChildren()) {
                for (auto* child : CCArrayExt<CCNode*>(kids)) cascadeNode(child, page, top, visibleHeight, maxDelay, move, depth + 1);
            }
            return;
        }
        CCPoint inPage = node->getParent() == page ? node->getPosition() : page->convertToNodeSpace(node->getParent()->convertToWorldSpace(node->getPosition()));
        float fromTop = top - inPage.y;
        if (fromTop > visibleHeight + 60.f || fromTop < -60.f) return;   // out of view: nothing to animate
        if (node->numberOfRunningActions() > 0) return;   // it moves by itself already: two moves would leave it off its place
        float delay = std::clamp(fromTop / std::max(1.f, visibleHeight), 0.f, 1.f) * motion::dur(maxDelay);
        float d = motion::dur(0.26f);
        fadeTree(node, delay, d);
        if (move) {
            CCPoint home = node->getPosition();
            node->setPosition(home + CCPoint(0.f, -14.f));
            node->runAction(CCSequence::create(CCDelayTime::create(delay), CCEaseExponentialOut::create(CCMoveTo::create(motion::dur(0.42f), home)), nullptr));
        }
    }
}

void cascadeIn(CCNode* page, float visibleHeight, float maxDelay) {
    if (!page || motion::settings.quality == 0 || studio.fxLevel < 1) return;
    bool move = !motion::settings.reduced && motion::settings.quality >= 2;
    float top = page->getContentSize().height;
    if (auto* kids = page->getChildren()) {
        for (auto* child : CCArrayExt<CCNode*>(kids)) cascadeNode(child, page, top, visibleHeight, maxDelay, move, 0);
    }
}

namespace {
    CCTexture2D* rippleTexture() {
        static CCTexture2D* tex = nullptr;
        if (tex) return tex;
        constexpr int S = 128;
        art::Canvas c(S, S);
        c.glow(S / 2.f, S / 2.f, 60.f, art::rgb(255, 255, 255), 0.0f);
        // a bright thin ring with a soft glow inside and out
        for (int y = 0; y < S; ++y)
            for (int x = 0; x < S; ++x) {
                float d = std::hypot(x + 0.5f - S / 2.f, y + 0.5f - S / 2.f);
                float ring = std::exp(-std::pow((d - 54.f) / 2.2f, 2.f)) + 0.35f * std::exp(-std::pow((d - 54.f) / 7.f, 2.f));
                c.add(x, y, art::rgb(255, 255, 255), std::min(1.f, ring));
            }
        tex = upload({ S, S, c.rgba8() });
        if (tex) tex->retain();
        return tex;
    }

    class RippleLayer : public CCLayer {
    public:
        static RippleLayer* create() {
            auto* r = new RippleLayer();
            if (!r->init()) {
                delete r;
                return nullptr;
            }
            r->autorelease();
            r->setTouchEnabled(true);
            return r;
        }
        void registerWithTouchDispatcher() override {
            // before every menu, never swallowing: the click goes on to the button under it
            CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority - 600, false);
        }
        bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
            if (!this->isVisible() || motion::settings.quality == 0 || studio.fxLevel < 1) return false;
            spawn(this->convertToNodeSpace(touch->getLocation()));
            return false;
        }
        void spawn(CCPoint at) {
            auto* tex = rippleTexture();
            if (!tex) return;
            ccColor3B tint = themeColor({ 255, 150, 225 });
            auto* ring = CCSprite::createWithTexture(tex);
            ring->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            ring->setColor(tint);
            ring->setPosition(at);
            ring->setScale(0.08f);
            ring->setOpacity(230);
            this->addChild(ring);
            float d = motion::dur(0.5f);
            ring->runAction(CCSequence::create(CCSpawn::create(CCEaseExponentialOut::create(CCScaleTo::create(d, 0.55f)),
                CCEaseIn::create(CCFadeOut::create(d), 1.6f), nullptr), CCRemoveSelf::create(), nullptr));
            if (motion::settings.reduced || motion::settings.quality < 2 || !motion::settings.particles) return;
            // a few sparks thrown out of the click
            auto* spark = spriteTexture(art::SPR_SPARK);
            for (int i = 0; i < 6; ++i) {
                if (!spark) break;
                auto* s = CCSprite::createWithTexture(spark);
                s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                s->setColor(i % 2 ? tint : ccColor3B { 255, 240, 252 });
                s->setPosition(at);
                s->setScale(rnd(0.18f, 0.32f));
                s->setRotation(rnd(0.f, 90.f));
                this->addChild(s);
                float a = 2.f * PI * i / 6.f + rnd(-0.3f, 0.3f), dist = rnd(22.f, 40.f);
                float t = motion::dur(rnd(0.35f, 0.55f));
                s->runAction(CCSequence::create(CCSpawn::create(CCEaseExponentialOut::create(CCMoveBy::create(t, { std::cos(a) * dist, std::sin(a) * dist })),
                    CCFadeOut::create(t), CCRotateBy::create(t, 120.f), CCScaleTo::create(t, 0.05f), nullptr), CCRemoveSelf::create(), nullptr));
            }
        }
    };
}

CCNode* makeRippleLayer() {
    return RippleLayer::create();
}

// ---------------------------------------------------------------- MORPH
// v1.65.0: the BUTTON itself flies: a picture of the pressed button (taken from the screen) rides on the card, at its own size first,
// while the card unfolds to the panel; the real button is hidden meanwhile. Closing plays it backwards: the panel folds back into the
// button, which appears again. Tabs have no morph.

namespace {
    struct Press {
        CCRect rect;
        Ref<CCNode> button;
        std::chrono::steady_clock::time_point at {};
        bool valid = false;
    };
    Press g_press;

    // the panel a morph opened -> the button it came from (for the way back)
    struct Origin {
        Ref<CCNode> button;
    };
    std::unordered_map<CCNode*, Origin> g_origins;

    bool takePress(Press& out) {
        if (!g_press.valid) return false;
        g_press.valid = false;
        double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_press.at).count();
        if (age > 0.8) return false;
        out = g_press;
        return true;
    }

    // the plate: a painted rounded card (gradient, a light rim) that stretches without bending its corners (nine slices)
    CCSpriteFrame* plateFrame() {
        static CCSpriteFrame* frame = nullptr;
        if (frame) return frame;
        float csf = CCDirector::get()->getContentScaleFactor();
        int P = std::max(16, static_cast<int>(std::round(48.f * csf)));
        float R = 16.f * csf;
        art::Canvas c(P, P);
        for (int y = 0; y < P; ++y)
            for (int x = 0; x < P; ++x) {
                float m = roundMask(x + 0.5f, y + 0.5f, static_cast<float>(P), static_cast<float>(P), R);
                if (m <= 0.f) continue;
                float t = (y + 0.5f) / P;
                float v = 1.f - 0.28f * t;
                float qx = std::abs(x + 0.5f - P / 2.f) - (P / 2.f - R), qy = std::abs(y + 0.5f - P / 2.f) - (P / 2.f - R);
                float d = -(std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - R);
                float rim = std::exp(-d / (1.2f * csf)) * 0.6f;
                float lum = std::min(1.f, v + rim);
                c.put(x, y, art::rgb(static_cast<int>(lum * 255), static_cast<int>(lum * 255), static_cast<int>(lum * 255)), m);
            }
        auto* tex = upload({ P, P, c.rgba8() });
        if (!tex) return nullptr;
        tex->retain();
        auto size = tex->getContentSize();
        frame = CCSpriteFrame::createWithTexture(tex, CCRect(0.f, 0.f, size.width, size.height));
        frame->retain();
        return frame;
    }

    // a picture of what is on screen inside `rect` (the button as it looks now)
    CCSprite* pictureOf(CCRect rect) {
        auto* scene = CCDirector::get()->getRunningScene();
        auto win = CCDirector::get()->getWinSize();
        if (!scene || rect.size.width < 2.f || rect.size.height < 2.f) return nullptr;
        auto* rt = CCRenderTexture::create(static_cast<int>(win.width), static_cast<int>(win.height));
        if (!rt) return nullptr;
        rt->begin();
        scene->visit();
        rt->end();
        auto* tex = rt->getSprite()->getTexture();
        float k = tex->getContentSize().width / std::max(1.f, win.width);
        // the render texture is upside down: the rect is taken from the top
        CCRect r(rect.origin.x * k, (win.height - rect.origin.y - rect.size.height) * k, rect.size.width * k, rect.size.height * k);
        auto* sprite = CCSprite::createWithTexture(tex, r);
        if (!sprite) return nullptr;
        sprite->setFlipY(true);
        sprite->setScale(1.f / k);
        return sprite;
    }

    // after a panel faded out on its way back into its button: its pieces at full opacity again (hidden, ready for the next open)
    // the opacity each piece had before it was faded on its way back (v1.66.2: put back exactly; setting everything to full turned see-through
    // layers, like the changelog's scroll area, solid black)
    std::unordered_map<CCNode*, GLubyte>& savedOpacity() {
        static std::unordered_map<CCNode*, GLubyte> map;
        return map;
    }

    void restoreTree(CCNode* node) {
        if (!node) return;
        node->stopAllActions();
        auto& saved = savedOpacity();
        if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(node)) {
            if (auto it = saved.find(node); it != saved.end()) {
                rgba->setOpacity(it->second);
                saved.erase(it);
            }
        }
        if (typeinfo_cast<CCLabelBMFont*>(node)) return;
        if (auto* kids = node->getChildren()) for (auto* c : CCArrayExt<CCNode*>(kids)) restoreTree(c);
    }

    class Morph : public CCLayer {
        extension::CCScale9Sprite* m_plate = nullptr;
        CCSprite* m_picture = nullptr;     // the button riding on the card
        CCRect m_from, m_to;
        float m_t = 0.f, m_d = 0.4f, m_alpha = 1.f;
        bool m_back = false;               // closing: the panel folds into the button
        std::vector<Ref<CCNode>> m_reveal;
        Ref<CCNode> m_button;
        bool m_revealed = false;
        float m_pictureScale = 1.f;
        Ref<CCNode> m_fadeFirst;   // closing: the panel whose content fades before it folds

    public:
        // no click reaches anything while a button turns into its panel (or back): one transformation at a time
        void registerWithTouchDispatcher() override {
            CCTouchDispatcher::get()->addTargetedDelegate(this, -1000, true);
        }
        bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }
        void setFadeFirst(CCNode* n) { m_fadeFirst = n; }

        static Morph* create(CCRect from, CCRect to, std::vector<CCNode*> const& reveal, float alpha, float d, CCNode* button, bool back) {
            auto* frame = plateFrame();
            auto* scene = CCDirector::get()->getRunningScene();
            if (!frame || !scene) return nullptr;
            auto* m = new Morph();
            if (!m->init()) {
                delete m;
                return nullptr;
            }
            m->autorelease();
            m->m_from = from;
            m->m_to = to;
            m->m_alpha = alpha;
            m->m_d = d;
            m->m_back = back;
            m->m_button = button;
            auto size = frame->getRect().size;
            float cap = size.width * 0.36f;
            m->m_plate = extension::CCScale9Sprite::createWithSpriteFrame(frame, CCRect(cap, cap, size.width - 2.f * cap, size.height - 2.f * cap));
            if (!m->m_plate) return nullptr;
            m->m_plate->setOpacity(static_cast<GLubyte>(255.f * alpha));
            m->addChild(m->m_plate, 0);
            CCRect buttonRect = back ? to : from;
            if (button) {
                m->m_picture = pictureOf(buttonRect);
                if (m->m_picture) {
                    m->m_pictureScale = m->m_picture->getScale();
                    m->addChild(m->m_picture, 1);
                }
                button->setVisible(false);
            }
            for (auto* node : reveal) {
                if (!node) continue;
                node->setVisible(false);
                m->m_reveal.push_back(node);
            }
            m->setID("synca-morph");
            m->setTouchEnabled(true);
            scene->addChild(m, 30500);
            m->apply(0.f);
            m->scheduleUpdate();
            return m;
        }

        void apply(float u) {
            // opening: the button first gives a little under the press (the first 15 %), then flies; closing: the panel's content fades first
            float press = 1.f;
            if (!m_back) {
                if (u < 0.15f) {
                    press = 1.f - 0.08f * std::sin(PI * u / 0.15f);
                    u = 0.f;
                }
                else {
                    u = (u - 0.15f) / 0.85f;
                }
            }
            else {
                if (u < 0.2f) {
                    m_plate->setOpacity(static_cast<GLubyte>(255.f * m_alpha * u / 0.2f));
                    u = 0.f;
                }
                else {
                    if (m_fadeFirst) {
                        m_fadeFirst->setVisible(false);
                        restoreTree(m_fadeFirst.data());   // shown again the next time it opens
                        m_fadeFirst = nullptr;
                    }
                    m_plate->setOpacity(static_cast<GLubyte>(255.f * m_alpha));
                    u = (u - 0.2f) / 0.8f;
                }
            }
            // the place glides; the size opens with a little overshoot (opening) or folds smoothly (closing)
            float move = m_back ? u * u * (3.f - 2.f * u) : 1.f - std::pow(1.f - u, 3.f);
            float grow = move;
            if (!m_back) {
                float s = 1.70158f * 0.8f, w = u - 1.f;
                grow = w * w * ((s + 1.f) * w + s) + 1.f;
            }
            CCPoint c0 { m_from.getMidX(), m_from.getMidY() }, c1 { m_to.getMidX(), m_to.getMidY() };
            CCPoint c = c0 + (c1 - c0) * move;
            float wNow = m_from.size.width + (m_to.size.width - m_from.size.width) * grow;
            float hNow = m_from.size.height + (m_to.size.height - m_from.size.height) * grow;
            wNow *= press;
            hNow *= press;
            m_plate->setContentSize({ std::max(8.f, wNow), std::max(8.f, hNow) });
            m_plate->setPosition(c);
            // the colour: the button's pink near the button, the panel's dark glass near the panel
            float nearPanel = m_back ? 1.f - u : u;
            ccColor3B a = themeColor({ 255, 70, 190 }), b = themeColor({ 60, 22, 64 });
            auto lerp = [&](GLubyte x, GLubyte y) { return static_cast<GLubyte>(x + (y - x) * std::clamp(nearPanel * 1.3f, 0.f, 1.f)); };
            m_plate->setColor({ lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b) });
            if (m_picture) {
                // the button grows with the card (keeping its shape), then melts into it
                CCRect btn = m_back ? m_to : m_from;
                float k = std::min(wNow / std::max(1.f, btn.size.width), hNow / std::max(1.f, btn.size.height));
                m_picture->setScale(m_pictureScale * std::min(k, 2.2f));
                m_picture->setPosition(c);
                float show = m_back ? std::clamp((u - 0.55f) / 0.45f, 0.f, 1.f) : 1.f - std::clamp(u / 0.55f, 0.f, 1.f);
                m_picture->setOpacity(static_cast<GLubyte>(255.f * show));
            }
        }

        void update(float dt) override {
            m_t += dt;
            float u = std::clamp(m_t / m_d, 0.f, 1.f);
            apply(u);
            if (!m_back && !m_revealed && u >= 0.78f) {
                m_revealed = true;
                for (auto& node : m_reveal) {
                    if (!node || !node->getParent()) continue;
                    node->setVisible(true);
                    fadeTree(node.data(), 0.f, motion::dur(0.2f));
                }
            }
            if (u >= 1.f) {
                if (m_back && m_button && m_button->getParent()) m_button->setVisible(true);
                float fade = std::clamp((m_t - m_d) / motion::dur(m_back ? 0.08f : 0.18f), 0.f, 1.f);
                m_plate->setOpacity(static_cast<GLubyte>(255.f * m_alpha * (1.f - fade)));
                if (m_picture) m_picture->setOpacity(m_back ? static_cast<GLubyte>(255.f * (1.f - fade)) : 0);
                if (fade >= 1.f) {
                    if (!m_back && m_button && m_button->getParent()) {
                        // the button comes back to its place under the open panel
                        m_button->setVisible(true);
                        fadeTree(m_button.data(), 0.f, motion::dur(0.25f));
                    }
                    this->removeFromParent();
                }
            }
        }
    };

    void fadeOutTree(CCNode* node, float d) {
        if (!node) return;
        if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(node)) {
            savedOpacity().try_emplace(node, rgba->getOpacity());
            if (rgba->getOpacity() > 0) node->runAction(CCFadeOut::create(d));
        }
        if (typeinfo_cast<CCLabelBMFont*>(node)) return;
        if (auto* kids = node->getChildren()) for (auto* c : CCArrayExt<CCNode*>(kids)) fadeOutTree(c, d);
    }

    bool morphOn() {
        return motion::settings.quality > 0 && studio.fxLevel >= 1;
    }
}

void notePress(CCNode* button) {
    if (!button) return;
    g_press.rect = screenRect(button);
    g_press.button = button;
    g_press.at = std::chrono::steady_clock::now();
    g_press.valid = g_press.rect.size.width > 1.f;
}

bool pressedAt(CCPoint& at) {
    Press press;
    if (!takePress(press)) return false;
    at = CCPoint(press.rect.getMidX(), press.rect.getMidY());
    return true;
}

CCRect screenRect(CCNode* node, float scale) {
    if (!node || !node->getParent()) return {};
    auto* parent = node->getParent();
    CCSize size = node->getContentSize();
    float sx = scale > 0.f ? scale : node->getScaleX(), sy = scale > 0.f ? scale : node->getScaleY();
    CCPoint anchor = node->isIgnoreAnchorPointForPosition() ? CCPoint(0.f, 0.f) : node->getAnchorPoint();
    CCPoint pos = node->getPosition();
    CCPoint a = parent->convertToWorldSpace({ pos.x - anchor.x * size.width * sx, pos.y - anchor.y * size.height * sy });
    CCPoint b = parent->convertToWorldSpace({ pos.x + (1.f - anchor.x) * size.width * sx, pos.y + (1.f - anchor.y) * size.height * sy });
    return CCRect(std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y));
}

bool morphInto(std::vector<CCNode*> const& reveal, CCRect target) {
    Press press;
    if (!takePress(press) || !morphOn() || target.size.width < 2.f) return false;
    // the button must still be on screen (a menu that closed under it: the card starts from where it was, without its picture)
    CCNode* button = press.button && press.button->getParent() && press.button->isRunning() ? press.button.data() : nullptr;
    if (!Morph::create(press.rect, target, reveal, 1.f, motion::dur(motion::settings.reduced ? 0.22f : 0.44f), button, false)) return false;
    if (button && !reveal.empty() && reveal.front()) g_origins[reveal.front()] = { button };
    return true;
}

bool morphBack(CCNode* panel) {
    auto it = g_origins.find(panel);
    if (it == g_origins.end()) return false;
    Ref<CCNode> button = it->second.button;
    g_origins.erase(it);
    if (!morphOn() || !panel || !panel->getParent() || !button || !button->getParent() || !button->isRunning()) return false;
    CCRect from = screenRect(panel), to = screenRect(button);
    if (from.size.width < 2.f || to.size.width < 1.f) return false;
    // the panel's content fades out first, then the card folds back into the button
    fadeOutTree(panel, motion::dur(0.1f));
    auto* m = Morph::create(from, to, {}, 1.f, motion::dur(motion::settings.reduced ? 0.22f : 0.42f), button.data(), true);
    if (!m) {
        panel->setVisible(false);
        return false;
    }
    m->setFadeFirst(panel);
    return true;
}

void forgetOrigin(CCNode* panel) {
    g_origins.erase(panel);
}

bool morphFlash(CCRect target, float alpha) {
    Press press;
    if (!takePress(press)) return false;
    return morphFlashFrom(press.rect, target, alpha);
}

bool morphFlashFrom(CCRect from, CCRect target, float alpha) {
    if (!morphOn() || target.size.width < 2.f || from.size.width < 1.f) return false;
    return Morph::create(from, target, {}, alpha, motion::dur(0.3f), nullptr, false) != nullptr;
}// ================================================================ THE GALLERY

namespace {

    constexpr float GW = 1060.f;
    constexpr float GH = 610.f;
    constexpr float GRID_X0 = 24.f;
    constexpr float CARD_W = 216.f;
    constexpr float CARD_H = 148.f;
    constexpr float THUMB_H = 118.f;
    constexpr int COLS = 3;
    constexpr int ROWS = 3;
    constexpr float SIDE_X = 740.f;   // the preview column
    constexpr float SIDE_W = 300.f;

    static constexpr char const* CATEGORY_NAMES[8] = { "ALL", "CLASSIC", "ANIME", "ROMANCE", "SCENERY", "YOURS", "LOCAL", "ONLINE" };

    void pickPicture(std::function<void(std::string)> done) {
#ifdef GEODE_IS_WINDOWS
        std::thread([done] {
            std::string picked;
            HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            IFileOpenDialog* dialog = nullptr;
            if (SUCCEEDED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))) && dialog) {
                COMDLG_FILTERSPEC types[] = { { L"Images", L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.tif;*.tiff" }, { L"All files", L"*.*" } };
                dialog->SetFileTypes(2, types);
                DWORD options = 0;
                dialog->GetOptions(&options);
                dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
                dialog->SetTitle(L"A picture for the menu");
                if (SUCCEEDED(dialog->Show(nullptr))) {
                    IShellItem* item = nullptr;
                    if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                        PWSTR path = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                            picked = narrow(path);
                            CoTaskMemFree(path);
                        }
                        item->Release();
                    }
                }
                dialog->Release();
            }
            if (SUCCEEDED(co)) CoUninitialize();
            geode::queueInMainThread([done, picked] { done(picked); });
        }).detach();
#else
        done({});
#endif
    }

    void pickMedia(std::function<void(std::string)> done) {
#ifdef GEODE_IS_WINDOWS
        std::thread([done] {
            std::string picked;
            HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            IFileOpenDialog* dialog = nullptr;
            if (SUCCEEDED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))) && dialog) {
                COMDLG_FILTERSPEC types[] = { { L"Videos and pictures", L"*.mp4;*.png;*.jpg;*.jpeg;*.webp" }, { L"MP4 videos", L"*.mp4" } };
                dialog->SetFileTypes(2, types);
                DWORD options = 0;
                dialog->GetOptions(&options);
                dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
                dialog->SetTitle(L"Import a custom theme");
                if (SUCCEEDED(dialog->Show(nullptr))) {
                    IShellItem* item = nullptr;
                    if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                        PWSTR path = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                            picked = narrow(path);
                            CoTaskMemFree(path);
                        }
                        item->Release();
                    }
                }
                dialog->Release();
            }
            if (SUCCEEDED(co)) CoUninitialize();
            geode::queueInMainThread([done, picked] { done(picked); });
        }).detach();
#else
        done({});
#endif
    }

    class Gallery : public CCLayerColor {
        live::Tilt* m_panel = nullptr;
        CCNode* m_static = nullptr;    // frame, title, tabs (built again with the colours)
        CCNode* m_grid = nullptr;
        CCNode* m_side = nullptr;
        CCMenu* m_gridMenu = nullptr;
        std::vector<std::pair<CCNode*, int>> m_cards;   // card item, theme
        int m_category = 0;
        int m_page = 0;
        std::string m_query;                       // v1.75.0 the search box: only the themes whose name has it
        geode::TextInput* m_search = nullptr;
        int m_preview = 0;       // the theme shown in the preview column (hovered, else the one in use)
        int m_pinned = -1;       // clicked last (keeps the preview when the mouse leaves)
        int m_shownPreview = -1;
        int m_sideMode = 0;      // 0 background, 1 character
        float m_accentWait = -1.f;   // the accent changed: the menu is built again in it shortly
        float m_blurWait = -1.f;
        std::vector<synca::ui::NumberField*> m_fields;

    public:
        static Gallery* s_open;

        static void show() {
            auto* scene = CCDirector::get()->getRunningScene();
            if (!scene || scene->getChildByID("synca-themes")) return;
            auto* layer = new Gallery();
            if (!layer->initWithColor(ccc4(0, 0, 0, 0))) {
                delete layer;
                return;
            }
            layer->autorelease();
            layer->setID("synca-themes");
            scene->addChild(layer, 10000);
            s_open = layer;
            layer->build(true);
            synca::menuBlockInput(true);
        }

        void registerWithTouchDispatcher() override {
            CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 1, true);
        }
        bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }
        void keyBackClicked() override { close(); }

        void onExit() override {
            if (s_open == this) s_open = nullptr;
            synca::menuBlockInput(false);
            CCLayerColor::onExit();
        }

        int currentPreview() const { return m_pinned >= 0 ? m_pinned : studio.themeIndex; }

        std::vector<int> themesOf(int category) const {
            std::vector<int> out;
            for (int t = 0; t < THEME_COUNT; ++t) {
                if (STUDIO_THEMES[t].category == 5) continue;   // YOUR THEME: the LOCAL tab lists them
                if (!(category == 0 || STUDIO_THEMES[t].category == category - 1)) continue;
                if (!m_query.empty()) {
                    auto low = [](std::string s) {
                        for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                        return s;
                    };
                    if (low(STUDIO_THEMES[t].name).find(low(m_query)) == std::string::npos) continue;
                }
                out.push_back(t);
            }
            return out;
        }

        void build(bool intro) {
            auto win = CCDirector::get()->getWinSize();
            this->setTouchEnabled(true);
            this->setKeypadEnabled(true);
            if (intro) this->runAction(CCFadeTo::create(motion::dur(0.25f), 105));
            else this->setOpacity(105);
            if (m_panel) m_panel->removeFromParentAndCleanup(true);
            // everything below was inside the old panel and is gone with it: never touch those pointers again
            m_grid = nullptr;
            m_gridMenu = nullptr;
            m_side = nullptr;
            m_urlInput = nullptr;
            m_search = nullptr;
            m_livePlayer = nullptr;
            m_fields.clear();
            m_cards.clear();
            m_shownPreview = -1;
            m_panel = live::Tilt::create(GW, GH, 2.4f);
            m_panel->setPosition({ win.width / 2.f, win.height / 2.f });
            float fit = std::min(1.f, std::min((win.width - 20.f) / GW, (win.height - 20.f) / GH));
            m_panel->setScale(fit);
            this->addChild(m_panel, 1);
            if (intro) live::windowIn(m_panel);

            if (auto* back = synca::gelPanel(GW, GH, ccc4(30, 12, 42, 252), 20.f)) {
                back->setPosition({ GW / 2.f, GH / 2.f });
                m_panel->addChild(back, 0);
            }
            // the current theme's moving layer, faint, behind everything in the window
            if (auto* amb = makeAmbient(GW - 20.f, GH - 20.f, studio.themeIndex, 0.4f)) {
                amb->setPosition({ GW / 2.f, GH / 2.f });
                m_panel->addChild(amb, 0);
            }
            // v1.72.0 THE NEW THEMES WINDOW (the owner's design): the SYNCA wordmark | Themes, a sakura frame round the window, flowers
            // on its corners and on every card
            float titleX = 24.f;
            if (auto* word = synca::kit::fxArt("fxart-logo.png")) {
                auto* s = CCSprite::createWithTexture(word);
                float k = 30.f / std::max(1.f, s->getContentSize().height);
                s->setScale(k);
                s->setAnchorPoint({ 0.f, 0.5f });
                s->setPosition({ titleX - 6.f, GH - 32.f });
                m_panel->addChild(s, 3);
                titleX += s->getContentSize().width * k + 8.f;
                auto accent = popupAccent();
                auto* bar = CCLayerColor::create(ccc4(accent.r, accent.g, accent.b, 120), 1.5f, 26.f);
                bar->setPosition({ titleX, GH - 45.f });
                m_panel->addChild(bar, 3);
                titleX += 8.f;
            }
            if (auto* t = synca::trLabel("Themes", synca::fontTitle())) {
                synca::fitLabel(t, 110.f, 30.f, 0.75f, 0.3f, false);
                t->setAnchorPoint({ 0.f, 0.5f });
                t->setColor(synca::themeColor({ 255, 150, 226 }));
                t->setPosition({ titleX, GH - 32.f });
                m_panel->addChild(t, 3);
            }
            // v1.72.1: no corner frame and no corner flowers
            auto* menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_panel->addChild(menu, 6);
            menu->addChild(button("X", 34.f, 28.f, false, menu_selector(Gallery::onClose), 0, { GW - 34.f, GH - 32.f }));
            // v1.75.0 (the owner's design): the categories after the title, then the search box, then X
            float catX0 = std::max(titleX + 130.f, 244.f);
            for (int c = 0; c < 8; ++c) {
                menu->addChild(button(CATEGORY_NAMES[c], 72.f, 26.f, c == m_category, menu_selector(Gallery::onCategory), c, { catX0 + 76.f * c, GH - 32.f }));
            }
            {
                float sx = catX0 + 76.f * 7.f + 36.f + 8.f;   // the left edge of the search box
                float sw = std::max(90.f, GW - 60.f - sx);
                m_search = geode::TextInput::create(sw, synca::trText("Search themes...").c_str(), synca::fontBody());
                synca::compat::inputTextScale(m_search, 0.95f);
                m_search->getBGSprite()->setVisible(false);
                auto inputSize = m_search->getContentSize();
                if (auto* plate = synca::gelPanel(inputSize.width, std::max(24.f, inputSize.height - 2.f), gallerySurface(250, true), 8.f, false)) {
                    plate->setPosition({ inputSize.width / 2.f, inputSize.height / 2.f });
                    m_search->addChild(plate, -1);
                }
                synca::compat::inputColors(m_search, galleryText(), galleryMutedText());
                m_search->setCommonFilter(geode::CommonFilter::Any);
                m_search->setMaxCharCount(30);
                m_search->setString(m_query, false);
                m_search->setPosition({ sx + sw / 2.f, GH - 32.f });
                m_search->setCallback([this](std::string const& q) {
                    m_query = q;
                    m_page = 0;
                    if (m_category < 6) buildGrid(0);
                });
                m_panel->addChild(m_search, 6);
            }
            buildGrid(intro ? 1 : 0);
            buildSide();
            this->scheduleUpdate();
        }

        // ---- small helpers ----
        static CCLabelBMFont* text(CCNode* parent, std::string const& value, float x, float y, float scale, ccColor3B color, float maxWidth,
            CCPoint anchor = { 0.f, 0.5f }, bool body = false) {
            auto* label = synca::trLabel(value, body ? synca::fontBody() : synca::fontDisplay());
            label->setAnchorPoint(anchor);
            label->setColor(color);
            label->setPosition({ x, y });
            synca::fitLabel(label, maxWidth, 40.f, scale, scale * 0.55f, anchor.x == 0.5f);
            label->setAnchorPoint(anchor);
            label->setPosition({ x, y });
            parent->addChild(label, 3);
            return label;
        }

        CCMenuItemSpriteExtra* button(char const* label, float w, float h, bool primary, SEL_MenuHandler handler, int tag, CCPoint at) {
            auto* body = CCNode::create();
            body->setContentSize({ w, h });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            if (auto* panel = synca::gelPanel(w, h, primary ? popupAccent4() : gallerySurface(255, true), h * 0.36f, false)) {
                panel->setPosition({ w / 2.f, h / 2.f });
                body->addChild(panel);
            }
            auto* title = synca::trLabel(label, synca::fontDisplay());
            synca::fitLabel(title, w - 12.f, h - 6.f, std::min(0.5f, h / 46.f), 0.2f);
            title->setColor(primary ? ccColor3B { 255, 255, 255 } : galleryText());
            title->setPosition({ w / 2.f, h / 2.f + 1.f });
            body->addChild(title, 2);
            auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, handler);
            item->setTag(tag);
            item->setPosition(at);
            item->setUserFlag("synca-fx", true);
            motion::Hover::attach(item, 1.06f);
            return item;
        }

        // ---- the grid of cards: 3 x 3 a page, sliding between pages ----
        void buildGrid(int enter) {   // enter: 0 none, 1 the cards rise in one after another, 2 slide from the right, -2 from the left
            if (m_category >= 6) {
                buildLibraryGrid();
                return;
            }
            if (m_grid) {
                if (enter == 2 || enter == -2) {
                    auto* old = m_grid;
                    old->runAction(CCSequence::create(CCSpawn::create(CCEaseExponentialOut::create(CCMoveBy::create(motion::dur(0.35f), { -enter * 140.f, 0.f })),
                        CCFadeOut::create(motion::dur(0.25f)), nullptr), CCRemoveSelf::create(), nullptr));
                    fadeChildren(old, motion::dur(0.2f));
                }
                else m_grid->removeFromParentAndCleanup(true);
            }
            m_cards.clear();
            m_grid = CCNode::create();
            m_panel->addChild(m_grid, 3);
            m_gridMenu = CCMenu::create();
            m_gridMenu->setPosition({ 0.f, 0.f });
            m_grid->addChild(m_gridMenu, 2);
            auto list = themesOf(m_category);
            int perPage = COLS * ROWS;
            int pages = std::max(1, (static_cast<int>(list.size()) + perPage - 1) / perPage);
            m_page = std::clamp(m_page, 0, pages - 1);
            float top = GH - 78.f;
            for (int i = 0; i < perPage; ++i) {
                int index = m_page * perPage + i;
                if (index >= static_cast<int>(list.size())) break;
                int theme = list[static_cast<size_t>(index)];
                float cx = GRID_X0 + CARD_W / 2.f + (i % COLS) * (CARD_W + 14.f);
                float cy = top - CARD_H / 2.f - (i / COLS) * (CARD_H + 10.f);
                auto* item = card(theme);
                item->setPosition({ cx, cy });
                m_gridMenu->addChild(item);
                m_cards.push_back({ item, theme });
                if (enter == 1 && !motion::settings.reduced && motion::settings.quality > 0) {
                    // the cards rise in one after another
                    item->setPosition({ cx, cy - 26.f });
                    item->setScale(0.86f);
                    float delay = motion::dur(0.06f + 0.045f * i);
                    item->runAction(CCSequence::create(CCDelayTime::create(delay),
                        CCSpawn::create(CCEaseBackOut::create(CCMoveTo::create(motion::dur(0.45f), { cx, cy })),
                            CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.45f), 1.f)), nullptr), nullptr));
                    fadeInChildren(item, delay, motion::dur(0.3f));
                }
            }
            if (enter == 2 || enter == -2) {
                m_grid->setPosition({ enter * 140.f, 0.f });
                m_grid->runAction(CCEaseExponentialOut::create(CCMoveTo::create(motion::dur(0.4f), { 0.f, 0.f })));
                fadeInChildren(m_grid, 0.f, motion::dur(0.3f));
            }
            // pages: arrows and dots
            auto* nav = CCMenu::create();
            nav->setPosition({ 0.f, 0.f });
            m_grid->addChild(nav, 3);
            float navY = 26.f;
            float mid = GRID_X0 + (COLS * CARD_W + (COLS - 1) * 14.f) / 2.f;
            if (pages > 1) {
                nav->addChild(button("<", 40.f, 26.f, false, menu_selector(Gallery::onPage), -1, { mid - 110.f, navY }));
                nav->addChild(button(">", 40.f, 26.f, false, menu_selector(Gallery::onPage), 1, { mid + 110.f, navY }));
                for (int p = 0; p < pages; ++p) {
                    auto* dot = synca::paintedCapsule(p == m_page ? 22.f : 8.f, 8.f, synca::themeColor(p == m_page ? ccColor3B { 255, 150, 225 } : ccColor3B { 120, 70, 120 }),
                        synca::themeColor(p == m_page ? ccColor3B { 200, 80, 255 } : ccColor3B { 90, 50, 90 }), 1.f, p == m_page ? 5.f : 0.f);
                    dot->setRotation(90.f);
                    dot->setPosition({ mid + (p - (pages - 1) / 2.f) * 26.f, navY });
                    m_grid->addChild(dot, 3);
                }
            }
            else {
                text(m_grid, fmt::format("{} themes", list.size()), mid, navY, 0.4f, { 189, 150, 179 }, 200.f, { 0.5f, 0.5f });
            }
        }

        static void fadeChildren(CCNode* node, float d) {
            if (!node) return;
            if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(node)) {
                (void)rgba;
                node->runAction(CCFadeOut::create(d));
            }
            if (auto* kids = node->getChildren()) {
                for (auto* child : CCArrayExt<CCNode*>(kids)) fadeChildren(child, d);
            }
        }

        static void fadeInChildren(CCNode* node, float delay, float d) {
            if (!node) return;
            if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(node)) {
                GLubyte keep = rgba->getOpacity();
                rgba->setOpacity(0);
                node->runAction(CCSequence::create(CCDelayTime::create(delay), CCFadeTo::create(d, keep), nullptr));
            }
            if (auto* kids = node->getChildren()) {
                for (auto* child : CCArrayExt<CCNode*>(kids)) fadeInChildren(child, delay, d);
            }
        }

        CCMenuItemSpriteExtra* card(int theme) {
            auto* body = CCNode::create();
            body->setContentSize({ CARD_W, CARD_H });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            bool inUse = theme == studio.themeIndex;
            if (inUse) {
                // a bright glowing frame around the theme in use
                if (auto* ring = synca::gelPanel(CARD_W + 8.f, CARD_H + 8.f, popupAccent4(), 16.f, false)) {
                    ring->setPosition({ CARD_W / 2.f, CARD_H / 2.f });
                    body->addChild(ring, 0);
                }
            }
            if (auto* plate = synca::gelPanel(CARD_W, CARD_H, gallerySurface(242, true), 13.f, false)) {
                plate->setPosition({ CARD_W / 2.f, CARD_H / 2.f });
                body->addChild(plate, 1);
            }
            // v1.73.1 (the owner's Themes design): the picture fills the card, its name on a dark glass strip at the bottom
            if (auto* thumb = makeThumbnail(theme, CARD_W - 8.f, CARD_H - 8.f, 11.f)) {
                thumb->setPosition({ CARD_W / 2.f, CARD_H / 2.f });
                body->addChild(thumb, 2);
            }
            if (auto* strip = synca::gelPanel(CARD_W - 12.f, 26.f, gallerySurface(232), 9.f, false)) {
                strip->setPosition({ CARD_W / 2.f, 19.f });
                body->addChild(strip, 3);
            }
            auto* name = synca::trLabel(STUDIO_THEMES[theme].name, synca::fontBody());
            synca::fitLabel(name, CARD_W - 28.f, 20.f, 1.05f, 0.5f);
            name->setColor(inUse ? ccColor3B { 255, 255, 255 } : galleryText());
            name->setPosition({ CARD_W / 2.f, 20.f });
            body->addChild(name, 4);
            if (inUse) {
                auto* tag = synca::trLabel("IN USE", synca::fontDisplay());
                synca::fitLabel(tag, 60.f, 14.f, 0.3f, 0.2f);
                tag->setColor({ 255, 255, 255 });
                if (auto* pill = synca::gelPanel(66.f, 18.f, popupAccent4(), 9.f, false)) {
                    pill->setPosition({ CARD_W - 42.f, CARD_H - 18.f });
                    body->addChild(pill, 4);
                    tag->setPosition({ 33.f, 9.5f });
                    pill->addChild(tag, 1);
                }
            }
            auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(Gallery::onCard));
            item->setTag(theme);
            motion::Hover::attach(item, 1.045f);
            return item;
        }

        // ---- the preview column: the picture big with its particles moving, the name, apply, and the settings ----
        void buildSide() {
            if (m_category >= 6) {
                buildLibrarySide();
                return;
            }
            if (m_side) m_side->removeFromParentAndCleanup(true);
            for (auto* f : m_fields) (void)f;
            m_fields.clear();
            m_side = CCNode::create();
            m_panel->addChild(m_side, 4);
            int theme = currentPreview();
            m_preview = theme;
            m_shownPreview = theme;
            float x0 = SIDE_X, cx = SIDE_X + SIDE_W / 2.f;
            float top = GH - 64.f;
            constexpr float PW = SIDE_W, PH = 168.f;
            if (auto* plate = synca::gelPanel(PW + 10.f, PH + 10.f, gallerySurface(242, true), 14.f, false)) {
                plate->setPosition({ cx, top - PH / 2.f });
                m_side->addChild(plate, 0);
            }
            if (auto* thumb = makeThumbnail(theme, PW, PH, 11.f)) {
                thumb->setPosition({ cx, top - PH / 2.f });
                m_side->addChild(thumb, 1);
            }
            // the live particles over the preview, clipped to it
            auto* clip = roundClip(PW, PH, 11.f);
            clip->setPosition({ x0, top - PH });
            m_side->addChild(clip, 2);
            if (auto* amb = makeAmbient(PW, PH, theme, 0.55f)) {
                amb->setPosition({ PW / 2.f, PH / 2.f });
                amb->setScale(1.f);
                clip->addChild(amb);
            }
            float y = top - PH - 22.f;
            text(m_side, STUDIO_THEMES[theme].name, x0 + 2.f, y, 0.62f, galleryText(), 190.f);
            static constexpr char const* CAT[5] = { "CLASSIC", "ANIME", "ROMANCE", "SCENERY", "YOURS" };
            text(m_side, CAT[std::clamp(STUDIO_THEMES[theme].category, 0, 4)], x0 + PW, y, 0.34f, synca::themeColor({ 255, 150, 225 }), 90.f, { 1.f, 0.5f });
            y -= 22.f;
            auto* blurb = synca::trLabel(STUDIO_THEMES[theme].blurb, synca::fontBody());
            blurb->setColor(galleryMutedText());
            synca::wrapLabel(blurb, PW - 4.f, 0.98f);
            blurb->setAnchorPoint({ 0.f, 0.5f });
            blurb->setPosition({ x0 + 2.f, y });
            m_side->addChild(blurb, 3);
            y -= 30.f;
            auto* menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_side->addChild(menu, 5);
            bool inUse = theme == studio.themeIndex;
            if (theme == THEME_PICTURE) {
                menu->addChild(button(view.picture.empty() ? "CHOOSE IMAGE" : "CHANGE IMAGE", 140.f, 28.f, view.picture.empty(), menu_selector(Gallery::onChoose), 0,
                    { x0 + 70.f, y }));
                menu->addChild(button(inUse ? "IN USE" : "APPLY", 148.f, 28.f, !inUse && !view.picture.empty(), menu_selector(Gallery::onApply), theme, { x0 + PW - 74.f, y }));
            }
            else {
                menu->addChild(button(inUse ? "IN USE" : "Apply Theme", PW, 30.f, !inUse, menu_selector(Gallery::onApply), theme, { cx, y }));
            }
            y -= 32.f;

            // settings rows
            int priority = kCCMenuHandlerPriority - 2;
            auto row = [&](char const* label, synca::ui::NumberSpec spec, std::function<double()> get, std::function<void(double)> set) {
                if (auto* plate = synca::gelPanel(PW, 24.f, gallerySurface(250, true), 8.f, false)) {
                    plate->setPosition({ cx, y });
                    m_side->addChild(plate, 0);
                }
                text(m_side, label, x0 + 10.f, y, 0.36f, galleryText(), 160.f);
                if (auto* f = synca::ui::NumberField::create(std::move(spec), std::move(get), std::move(set), 92.f, 20.f, priority, { 255, 238, 249 })) {
                    f->setFont(synca::fontBody(), 1.f);
                    f->setPosition({ x0 + PW - 52.f, y });
                    m_side->addChild(f, 4);
                    m_fields.push_back(f);
                }
                y -= 27.f;
            };
            auto toggle = [&](char const* label, bool on, int tag) {
                if (auto* plate = synca::gelPanel(PW, 24.f, gallerySurface(250, true), 8.f, false)) {
                    plate->setPosition({ cx, y });
                    m_side->addChild(plate, 0);
                }
                text(m_side, label, x0 + 10.f, y, 0.36f, galleryText(), 190.f);
                menu->addChild(button(on ? "ON" : "OFF", 56.f, 20.f, on, menu_selector(Gallery::onToggle), tag, { x0 + PW - 36.f, y }));
                y -= 27.f;
            };
            using synca::ui::NumberSpec;
            auto pct = [](double lo, double hi) { return NumberSpec { lo, hi, 1.0, 10.0, 0, "%", {} }; };
            // two pages of settings: the background, or your CHARACTER standing in every theme
            menu->addChild(button("BACKGROUND", PW / 2.f - 3.f, 22.f, m_sideMode == 0, menu_selector(Gallery::onSideMode), 0, { x0 + PW / 4.f, y }));
            menu->addChild(button("CHARACTER", PW / 2.f - 3.f, 22.f, m_sideMode == 1, menu_selector(Gallery::onSideMode), 1, { x0 + PW * 0.75f, y }));
            y -= 28.f;
            if (m_sideMode == 1) {
                menu->addChild(button(view.character.empty() ? "CHOOSE CHARACTER IMAGE" : "CHANGE", view.character.empty() ? PW : PW * 0.62f, 24.f, true,
                    menu_selector(Gallery::onChooseCharacter), 0, { view.character.empty() ? cx : x0 + PW * 0.31f, y }));
                if (!view.character.empty()) menu->addChild(button("REMOVE", PW * 0.34f, 24.f, false, menu_selector(Gallery::onRemoveCharacter), 0, { x0 + PW * 0.83f, y }));
                y -= 28.f;
                if (view.character.empty()) {
                    auto* hint = synca::trLabel("Any picture of yours (a PNG with a see-through background looks best): it stands in every theme, floats and follows the mouse.", synca::fontBody());
                    hint->setColor({ 200, 176, 200 });
                    synca::wrapLabel(hint, PW - 6.f, 0.95f);
                    hint->setAnchorPoint({ 0.f, 1.f });
                    hint->setPosition({ x0 + 3.f, y + 8.f });
                    m_side->addChild(hint, 3);
                }
                else {
                    row("Size", pct(20, 160), [] { return view.charSize; }, [](double v) { view.charSize = static_cast<int>(v); save(); });
                    row("Position X", pct(0, 100), [] { return view.charX * 100.0; }, [](double v) { view.charX = static_cast<float>(v / 100.0); save(); });
                    row("Position Y", NumberSpec { -100, 100, 1, 10, 0, "", {} }, [] { return view.charY * 100.0; }, [](double v) { view.charY = static_cast<float>(v / 100.0); save(); });
                    row("Opacity", pct(0, 100), [] { return view.charOpacity; }, [](double v) { view.charOpacity = static_cast<int>(v); save(); });
                    toggle("Mirror", view.charFlip, 4);
                    toggle("Float and breathe", view.charFloat, 5);
                }
                if (!motion::settings.reduced && motion::settings.quality > 0) fadeInChildren(m_side, 0.f, motion::dur(0.22f));
                return;
            }
            row("Background", pct(0, 100), [] { return view.opacity; }, [](double v) { view.opacity = static_cast<int>(v); save(); });
            row("Dimming", pct(0, 200), [] { return view.dim; }, [](double v) { view.dim = static_cast<int>(v); save(); });
            row("Blur", NumberSpec { 0, 24, 1, 4, 0, "", [](double v) { return v <= 0 ? std::string("off") : fmt::format("{}", static_cast<int>(v)); } },
                [] { return view.blur; }, [this](double v) {
                    view.blur = static_cast<int>(v);
                    save();
                    m_blurWait = 0.5f;
                });
            row("Particles", pct(0, 300), [] { return view.density; }, [](double v) { view.density = static_cast<int>(v); save(); });
            if (theme == THEME_PICTURE) {
                toggle(view.picFit == 1 ? "Fit: whole image" : "Fit: cover the menu", view.picFit == 1, 3);
                row("Zoom", NumberSpec { 0.5, 4, 0.05, 0.25, 2, "x", {} }, [] { return view.picZoom; }, [](double v) { view.picZoom = static_cast<float>(v); save(); });
                row("Position X", NumberSpec { -100, 100, 1, 10, 0, "", {} }, [] { return view.picX * 100.0; }, [](double v) { view.picX = static_cast<float>(v / 100.0); save(); });
                row("Position Y", NumberSpec { -100, 100, 1, 10, 0, "", {} }, [] { return view.picY * 100.0; }, [](double v) { view.picY = static_cast<float>(v / 100.0); save(); });
            }
            else {
                row("Accent hue", NumberSpec { -180, 180, 1, 15, 0, "deg", [](double v) { return v == 0 ? std::string("theme") : fmt::format("{:+}", static_cast<int>(v)); } },
                    [] { return g_accentHue; }, [this](double v) {
                        g_accentHue = static_cast<float>(v);
                        save();
                        m_accentWait = 0.6f;
                    });
                row("Accent strength", pct(0, 160), [] { return g_accentSat * 100.0; }, [this](double v) {
                    g_accentSat = static_cast<float>(v / 100.0);
                    save();
                    m_accentWait = 0.6f;
                });
                toggle("Particle Effects", motion::settings.particles, 6);
                toggle("Parallax (follows the mouse)", view.parallax, 1);
                toggle("Particles avoid the mouse", view.interact, 2);
            }
            if (!motion::settings.reduced && motion::settings.quality > 0) fadeInChildren(m_side, 0.f, motion::dur(0.22f));
        }

        // ================================================================ v1.67.0 LOCAL (your themes folder) and SHOP
        static constexpr int LIB_PER_PAGE = 6;
        std::string m_libSel;                  // the local theme shown on the right
        std::vector<lt::ShopItem> m_shop;
        bool m_shopLoaded = false, m_shopLoading = false;
        std::string m_shopStatus;
        int m_shopSel = -1;
        float m_dlProgress = -1.f;
        std::string m_dlMessage;
        bool m_removeArmed = false;
        geode::TextInput* m_urlInput = nullptr;
        std::shared_ptr<bool> m_libAlive = std::make_shared<bool>(true);

        ~Gallery() override { *m_libAlive = false; }

        static std::string utf8Path(std::filesystem::path const& p) {
#ifdef GEODE_IS_WINDOWS
            return narrow(p.wstring());
#else
            return p.string();
#endif
        }

        // a preview picture into `holder` (w x h, rounded), loaded on a worker the first time
        void previewInto(CCNode* holder, std::filesystem::path const& file, float w, float h, float r) {
            auto* clip = roundClip(w, h, r);
            holder->addChild(clip, 1);
            clip->addChild(CCLayerColor::create(gallerySurface(255, true), w, h), 0);
            if (file.empty()) {
                auto* none = synca::trLabel("no preview", synca::fontBody());
                none->setColor(galleryMutedText());
                synca::fitLabel(none, w - 10.f, 20.f, 1.f, 0.5f);
                none->setPosition({ w / 2.f, h / 2.f });
                clip->addChild(none, 1);
                return;
            }
            Ref<CCNode> keep = clip;
            auto fill = [keep, w, h](CCTexture2D* t) {
                if (!t || !keep->getParent()) return;
                auto* s = CCSprite::createWithTexture(t);
                auto size = s->getContentSize();
                s->setScale(std::max(w / std::max(1.f, size.width), h / std::max(1.f, size.height)));
                s->setPosition({ w / 2.f, h / 2.f });
                keep->addChild(s, 1);
            };
            std::string path = utf8Path(file);
            if (auto* tex = request("prev:" + path, [path] { return paintPicture(path, 0); }, fill)) fill(tex);
        }

        CCMenuItemSpriteExtra* libraryCard(int tag, std::string const& name, std::filesystem::path const& preview, std::string const& kind, bool active) {
            auto* body = CCNode::create();
            body->setContentSize({ CARD_W, CARD_H });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            if (active) {
                if (auto* ring = synca::gelPanel(CARD_W + 8.f, CARD_H + 8.f, popupAccent4(), 16.f, false)) {
                    ring->setPosition({ CARD_W / 2.f, CARD_H / 2.f });
                    body->addChild(ring, 0);
                }
            }
            if (auto* plate = synca::gelPanel(CARD_W, CARD_H, gallerySurface(242, true), 13.f, false)) {
                plate->setPosition({ CARD_W / 2.f, CARD_H / 2.f });
                body->addChild(plate, 1);
            }
            auto* pic = CCNode::create();
            pic->setPosition({ 5.f, CARD_H - THUMB_H + 4.f });
            body->addChild(pic, 2);
            previewInto(pic, preview, CARD_W - 10.f, THUMB_H - 6.f, 10.f);
            auto* label = synca::trLabel(name, synca::fontDisplay());
            synca::fitLabel(label, CARD_W - 70.f, 22.f, 0.46f, 0.26f);
            label->setPosition({ CARD_W / 2.f - 22.f, (CARD_H - THUMB_H) / 2.f + 1.f });
            body->addChild(label, 3);
            if (auto* pill = synca::gelPanel(52.f, 16.f, popupAccent4(), 8.f, false)) {
                pill->setPosition({ CARD_W - 32.f, (CARD_H - THUMB_H) / 2.f + 1.f });
                body->addChild(pill, 3);
                auto* k = synca::trLabel(kind, synca::fontDisplay());
                synca::fitLabel(k, 46.f, 13.f, 0.32f, 0.16f);
                k->setPosition({ 26.f, 8.5f });
                pill->addChild(k, 1);
            }
            auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(Gallery::onLibraryCard));
            item->setTag(tag);
            item->setUserFlag("synca-fx", true);
            motion::Hover::attach(item, 1.045f);
            return item;
        }

        void buildLibraryGrid() {
            if (m_grid) m_grid->removeFromParentAndCleanup(true);
            m_cards.clear();
            m_urlInput = nullptr;
            m_grid = CCNode::create();
            m_panel->addChild(m_grid, 3);
            m_gridMenu = CCMenu::create();
            m_gridMenu->setPosition({ 0.f, 0.f });
            m_grid->addChild(m_gridMenu, 2);
            float rowY = GH - 74.f;
            int count = 0;
            float top = GH - 104.f;
            if (m_category == 6) {
                m_gridMenu->addChild(button("IMPORT CUSTOM THEME", 200.f, 26.f, true, menu_selector(Gallery::onImport), 0, { GRID_X0 + 100.f, rowY }));
                m_gridMenu->addChild(button("OPEN FOLDER", 130.f, 26.f, false, menu_selector(Gallery::onOpenThemes), 0, { GRID_X0 + 272.f, rowY }));
                m_gridMenu->addChild(button("REFRESH", 110.f, 26.f, false, menu_selector(Gallery::onRefreshLibrary), 0, { GRID_X0 + 400.f, rowY }));
                auto const& list = lt::list();
                count = static_cast<int>(list.size());
                if (list.empty()) {
                    text(m_grid, "No themes yet. Press IMPORT CUSTOM THEME (an MP4 video or a PNG / JPG / WEBP picture), or drop files into the themes folder (OPEN FOLDER) and press REFRESH.",
                        GRID_X0, top - 40.f, 1.f, { 220, 200, 235 }, COLS * (CARD_W + 14.f), { 0.f, 0.5f }, true);
                }
                std::string active = studio.themeIndex == THEME_LOCAL ? Mod::get()->getSavedValue<std::string>("theme-local-id", "") : std::string();
                for (int i = 0; i < LIB_PER_PAGE; ++i) {
                    int index = m_page * LIB_PER_PAGE + i;
                    if (index >= count) break;
                    auto const& th = list[static_cast<size_t>(index)];
                    if ((th.preview.empty() || th.accentHue < 0.f) && th.problem.empty()) {
                        Ref<Gallery> self = this;
                        auto alive = m_libAlive;
                        lt::ensurePreview(th.id, [self, alive] {
                            if (*alive && self->getParent() && self->m_category == 6) self->buildLibraryGrid();
                        });
                    }
                    auto* item = libraryCard(index, th.name, th.preview, th.problem.empty() ? (th.video ? "VIDEO" : "PICTURE") : "BROKEN", th.id == active);
                    item->setPosition({ GRID_X0 + CARD_W / 2.f + (i % COLS) * (CARD_W + 14.f), top - CARD_H / 2.f - (i / COLS) * (CARD_H + 10.f) });
                    m_gridMenu->addChild(item);
                }
            }
            else {
                // the catalogue link and LOAD
                m_urlInput = geode::TextInput::create(470.f, "https://.../catalogue.json", synca::fontBody());
                m_urlInput->setMaxCharCount(400);
                m_urlInput->setCommonFilter(geode::CommonFilter::Any);
                m_urlInput->setString(lt::catalogueUrl(), false);
                m_urlInput->setPosition({ GRID_X0 + 235.f, rowY });
                m_grid->addChild(m_urlInput, 4);
                m_gridMenu->addChild(button("LOAD", 90.f, 26.f, true, menu_selector(Gallery::onLoadShop), 0, { GRID_X0 + 530.f, rowY }));
                if (!m_shopLoaded && !m_shopLoading && !lt::catalogueUrl().empty()) loadShop();
                if (!m_shopStatus.empty() || m_shop.empty()) {
                    std::string s = m_shopLoading ? "Loading the catalogue..." : (m_shopStatus.empty() ? "Paste the link of a theme catalogue (a .json file) and press LOAD." : m_shopStatus);
                    text(m_grid, s, GRID_X0, top - 30.f, 1.f, { 220, 200, 235 }, COLS * (CARD_W + 14.f), { 0.f, 0.5f }, true);
                }
                count = static_cast<int>(m_shop.size());
                auto cache = lt::folder() / ".shop-cache";
                for (int i = 0; i < LIB_PER_PAGE; ++i) {
                    int index = m_page * LIB_PER_PAGE + i;
                    if (index >= count) break;
                    auto const& it = m_shop[static_cast<size_t>(index)];
                    std::error_code ec;
                    auto cached = cache / (it.id + ".img");
                    bool have = std::filesystem::exists(cached, ec);
                    if (!have) {
                        Ref<Gallery> self = this;
                        auto alive = m_libAlive;
                        lt::fetchPreview(it, [self, alive](std::filesystem::path p) {
                            if (*alive && !p.empty() && self->getParent() && self->m_category == 7) self->buildLibraryGrid();
                        });
                    }
                    auto* item = libraryCard(index, it.name, have ? cached : std::filesystem::path(), it.video ? "VIDEO" : "PICTURE", false);
                    item->setPosition({ GRID_X0 + CARD_W / 2.f + (i % COLS) * (CARD_W + 14.f), top - CARD_H / 2.f - (i / COLS) * (CARD_H + 10.f) });
                    m_gridMenu->addChild(item);
                }
            }
            // pages
            int pages = std::max(1, (count + LIB_PER_PAGE - 1) / LIB_PER_PAGE);
            if (pages > 1) {
                float mid = GRID_X0 + (COLS * CARD_W + (COLS - 1) * 14.f) / 2.f;
                m_gridMenu->addChild(button("<", 40.f, 26.f, false, menu_selector(Gallery::onPage), -1, { mid - 60.f, 26.f }));
                m_gridMenu->addChild(button(">", 40.f, 26.f, false, menu_selector(Gallery::onPage), 1, { mid + 60.f, 26.f }));
                text(m_grid, fmt::format("{} / {}", m_page + 1, pages), mid, 26.f, 0.45f, galleryMutedText(), 60.f, { 0.5f, 0.5f });
            }
        }

        void buildLibrarySide() {
            if (m_side) m_side->removeFromParentAndCleanup(true);
            m_fields.clear();
            m_side = CCNode::create();
            m_panel->addChild(m_side, 4);
            float x0 = SIDE_X, cx = SIDE_X + SIDE_W / 2.f;
            float top = GH - 64.f;
            constexpr float PW = SIDE_W, PH = 168.f;
            auto* menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_side->addChild(menu, 5);
            auto* pic = CCNode::create();
            pic->setPosition({ x0, top - PH });
            m_side->addChild(pic, 1);
            float y = top - PH - 22.f;
            auto line = [&](std::string const& s, ccColor3B c, float scale = 0.98f) {
                auto* l = synca::trLabel(s, synca::fontBody());
                l->setColor(c);
                synca::wrapLabel(l, PW - 4.f, scale);
                l->setAnchorPoint({ 0.f, 1.f });
                l->setPosition({ x0 + 2.f, y + 8.f });
                m_side->addChild(l, 3);
                y -= std::max(18.f, l->getScaledContentSize().height + 8.f);
            };
            if (m_category == 6) {
                auto const& list = lt::list();
                auto const* th = lt::find(m_libSel);
                if (!th && !list.empty()) th = &list.front();
                if (!th) {
                    previewInto(pic, {}, PW, PH, 11.f);
                    line("Your themes live in the mod's themes folder: one folder each with its video or picture, a preview and theme.json.", galleryText());
                    return;
                }
                m_libSel = th->id;
                previewInto(pic, th->preview, PW, PH, 11.f);
                text(m_side, th->name, x0 + 2.f, y, 0.62f, galleryText(), PW - 10.f);
                y -= 24.f;
                line(fmt::format("{}{}  |  {:.1f} MB{}", th->video ? "Video" : "Picture", th->resolution.empty() ? std::string() : "  " + th->resolution,
                    th->bytes / (1024.0 * 1024.0), th->creator.empty() ? std::string() : "  |  by " + th->creator), galleryMutedText());
                if (!th->description.empty()) line(th->description, galleryText());
                if (!th->problem.empty()) line("Not usable: " + th->problem, { 255, 140, 150 });
                y -= 6.f;
                bool inUse = studio.themeIndex == THEME_LOCAL && Mod::get()->getSavedValue<std::string>("theme-local-id", "") == th->id;
                if (th->problem.empty()) {
                    menu->addChild(button(inUse ? "IN USE" : "APPLY", 140.f, 28.f, !inUse, menu_selector(Gallery::onApplyLocal), 0, { x0 + 70.f, y }));
                    if (th->video) menu->addChild(button("LIVE PREVIEW", 148.f, 28.f, false, menu_selector(Gallery::onLivePreview), 0, { x0 + PW - 74.f, y }));
                    y -= 34.f;
                }
                menu->addChild(button(m_removeArmed ? "SURE? REMOVE" : "REMOVE", 140.f, 26.f, false, menu_selector(Gallery::onRemoveLocal), 0, { x0 + 70.f, y }));
                y -= 34.f;
                line("Only the selected theme's video plays (when you apply it, or LIVE PREVIEW); the others show their preview picture.", galleryMutedText(), 0.92f);
            }
            else {
                if (m_shopSel < 0 || m_shopSel >= static_cast<int>(m_shop.size())) {
                    previewInto(pic, {}, PW, PH, 11.f);
                    line("Pick a theme on the left to see it here. DOWNLOAD installs it in your themes folder; it is then in LOCAL too.", galleryText());
                    line("A catalogue is a JSON file: { \"themes\": [ { \"id\", \"name\", \"creator\", \"description\", \"resolution\", \"size\", \"preview\", \"video\" } ] }.", galleryMutedText(), 0.88f);
                    return;
                }
                auto const& it = m_shop[static_cast<size_t>(m_shopSel)];
                std::error_code ec;
                auto cached = lt::folder() / ".shop-cache" / (it.id + ".img");
                previewInto(pic, std::filesystem::exists(cached, ec) ? cached : std::filesystem::path(), PW, PH, 11.f);
                text(m_side, it.name, x0 + 2.f, y, 0.62f, galleryText(), PW - 10.f);
                y -= 24.f;
                line(fmt::format("{}{}{}{}", it.video ? "Video" : "Picture", it.resolution.empty() ? std::string() : "  " + it.resolution,
                    it.bytes ? fmt::format("  |  {:.1f} MB", it.bytes / (1024.0 * 1024.0)) : std::string(), it.creator.empty() ? std::string() : "  |  by " + it.creator), galleryMutedText());
                if (!it.description.empty()) line(it.description, galleryText());
                y -= 6.f;
                lt::Theme const* installed = nullptr;
                for (auto const& th : lt::list())
                    if (th.name == it.name) installed = &th;
                if (lt::downloading()) {
                    line(m_dlProgress >= 0.f ? fmt::format("Downloading... {:.0f}%", m_dlProgress * 100.f) : std::string("Downloading..."), { 255, 220, 150 });
                    menu->addChild(button("CANCEL", 120.f, 26.f, false, menu_selector(Gallery::onCancelDownload), 0, { x0 + 60.f, y - 6.f }));
                }
                else if (installed) {
                    m_libSel = installed->id;
                    menu->addChild(button("APPLY", 140.f, 28.f, true, menu_selector(Gallery::onApplyLocal), 0, { x0 + 70.f, y }));
                    line("Installed.", { 150, 255, 180 });
                }
                else {
                    menu->addChild(button("DOWNLOAD", 140.f, 28.f, true, menu_selector(Gallery::onDownload), 0, { x0 + 70.f, y }));
                    y -= 34.f;
                }
                if (!m_dlMessage.empty()) line(m_dlMessage, { 230, 214, 240 }, 0.92f);
            }
        }

        void onLibraryCard(CCObject* sender) {
            int i = sender->getTag();
            m_removeArmed = false;
            if (m_category == 6) {
                auto const& list = lt::list();
                if (i >= 0 && i < static_cast<int>(list.size())) m_libSel = list[static_cast<size_t>(i)].id;
            }
            else m_shopSel = i;
            buildSide();
        }

        void onImport(CCObject*) {
            Ref<Gallery> self = this;
            auto alive = m_libAlive;
            pickMedia([self, alive](std::string path) {
                if (path.empty() || !*alive) return;
                std::string id, error;
#ifdef GEODE_IS_WINDOWS
                std::filesystem::path src(wide(path));
#else
                std::filesystem::path src(path);
#endif
                if (!lt::importFile(src, "", id, error)) {
                    synca::notify("Import: " + error, geode::NotificationIcon::Error, 3.f);
                    return;
                }
                self->m_libSel = id;
                lt::ensurePreview(id, [self, alive] {
                    if (*alive && self->getParent()) {
                        self->buildLibraryGrid();
                        self->buildSide();
                    }
                });
                self->buildLibraryGrid();
                self->buildSide();
            });
        }

        void onOpenThemes(CCObject*) {
            synca::compat::openFolder(lt::folder());
        }

        void onRefreshLibrary(CCObject*) {
            lt::rescan();
            buildLibraryGrid();
            buildSide();
        }

        void onApplyLocal(CCObject* sender) {
            auto const* th = lt::find(m_libSel);
            if (!th || !th->problem.empty()) return;
            Mod::get()->setSavedValue("theme-local-id", th->id);
            lt::refreshAccent();   // the menu's colours follow the picture
            forgetPainted();   // a picture theme is painted again
            CCPoint from = CCDirector::get()->getWinSize() / 2.f;
            if (auto* node = typeinfo_cast<CCNode*>(sender)) from = node->convertToWorldSpace(node->getContentSize() / 2.f);
            synca::menuApplyTheme(THEME_LOCAL, from);
        }

        void onLivePreview(CCObject*) {
            auto const* th = lt::find(m_libSel);
            if (!th || !th->video || !m_side) return;
            // the video plays in the preview box (only this one: the others are pictures)
            constexpr float PW = SIDE_W, PH = 168.f;
            auto* clip = roundClip(PW, PH, 11.f);
            clip->setPosition({ SIDE_X, GH - 64.f - PH });
            m_side->addChild(clip, 2);
            if (auto* p = video::Player::create(th->media, 640)) {
                p->setPosition({ PW / 2.f, PH / 2.f });
                clip->addChild(p);
                m_livePlayer = p;   // sized in update() once its first frame is there
            }
        }

        Ref<video::Player> m_livePlayer;

        void onRemoveLocal(CCObject*) {
            if (!m_removeArmed) {
                m_removeArmed = true;
                buildSide();
                return;
            }
            m_removeArmed = false;
            std::string error;
            if (studio.themeIndex == THEME_LOCAL && Mod::get()->getSavedValue<std::string>("theme-local-id", "") == m_libSel) {
                synca::notify("That theme is in use: apply another one first.", geode::NotificationIcon::Warning, 2.5f);
                buildSide();
                return;
            }
            if (!lt::remove(m_libSel, error)) synca::notify("Remove: " + error, geode::NotificationIcon::Error, 3.f);
            m_libSel.clear();
            buildLibraryGrid();
            buildSide();
        }

        void loadShop() {
            m_shopLoading = true;
            m_shopStatus.clear();
            Ref<Gallery> self = this;
            auto alive = m_libAlive;
            lt::fetchCatalogue([self, alive](std::vector<lt::ShopItem> items, std::string error) {
                if (!*alive) return;
                self->m_shopLoading = false;
                self->m_shopLoaded = true;
                self->m_shop = std::move(items);
                self->m_shopStatus = error.empty() && self->m_shop.empty() ? "The catalogue has no themes." : error;
                if (self->getParent() && self->m_category == 7) {
                    self->buildLibraryGrid();
                    self->buildSide();
                }
            });
        }

        void onLoadShop(CCObject*) {
            if (m_urlInput) lt::setCatalogueUrl(m_urlInput->getString());
            m_shop.clear();
            m_shopSel = -1;
            m_page = 0;
            loadShop();
            buildLibraryGrid();
        }

        void onDownload(CCObject*) {
            if (m_shopSel < 0 || m_shopSel >= static_cast<int>(m_shop.size())) return;
            m_dlProgress = 0.f;
            m_dlMessage.clear();
            Ref<Gallery> self = this;
            auto alive = m_libAlive;
            lt::download(m_shop[static_cast<size_t>(m_shopSel)], [self, alive](float p) {
                if (!*alive) return;
                bool redraw = static_cast<int>(p * 20.f) != static_cast<int>(self->m_dlProgress * 20.f);
                self->m_dlProgress = p;
                if (redraw && self->getParent() && self->m_category == 7) self->buildSide();
            }, [self, alive](bool ok, std::string msg) {
                if (!*alive) return;
                self->m_dlProgress = -1.f;
                self->m_dlMessage = msg;
                if (self->getParent() && self->m_category == 7) self->buildSide();
                synca::notify(msg, ok ? geode::NotificationIcon::Success : geode::NotificationIcon::Error, 2.5f);
            });
            buildSide();
        }

        void onCancelDownload(CCObject*) {
            lt::cancelDownload();
        }

        // ---- live work: hover changes the preview, delayed rebuilds ----
        void update(float dt) override {
            if (m_category >= 6) {   // LOCAL / SHOP: the preview follows the selection, not the mouse
                if (m_livePlayer) {
                    if (!m_livePlayer->getParent() || !m_livePlayer->getParent()->getParent()) m_livePlayer = nullptr;
                    else {
                        auto size = m_livePlayer->getContentSize();
                        if (size.width >= 1.f) m_livePlayer->setScale(std::max(SIDE_W / size.width, 168.f / std::max(1.f, size.height)));
                    }
                }
                return;
            }
            int hovered = -1;
            for (auto const& [node, theme] : m_cards) {
                if (motion::mouseOver(node)) hovered = theme;
            }
            int want = hovered >= 0 ? hovered : currentPreview();
            bool editing = synca::ui::numberBusy();
            if (want != m_shownPreview && !editing) {
                m_previewWant = want;
                m_previewWait += dt;
                if (m_previewWait > 0.12f) {   // a short rest on a card before the preview changes (no flicker while passing over cards)
                    m_previewWait = 0.f;
                    int keep = m_pinned;
                    m_pinned = want;
                    buildSide();
                    m_pinned = keep;
                    m_shownPreview = want;
                }
            }
            else m_previewWait = 0.f;
            if (m_blurWait > 0.f && !editing) {
                m_blurWait -= dt;
                if (m_blurWait <= 0.f) {
                    forgetPainted();   // the live backdrop paints again with the new blur
                }
            }
            if (m_accentWait > 0.f && !editing) {
                m_accentWait -= dt;
                if (m_accentWait <= 0.f) {
                    auto win = CCDirector::get()->getWinSize();
                    synca::menuApplyTheme(studio.themeIndex, { win.width / 2.f, win.height / 2.f });
                }
            }
        }
        int m_previewWant = -1;
        float m_previewWait = 0.f;

        void close() {
            if (!m_panel || m_panel->leaving()) return;
            this->unscheduleUpdate();
            if (s_open == this) s_open = nullptr;
            synca::menuBlockInput(false);
            this->runAction(CCFadeTo::create(motion::dur(0.3f), 0));
            Ref<CCNode> self = this;
            live::windowOut(m_panel, [self] { geode::queueInMainThread([self] { self->removeFromParentAndCleanup(true); }); });
        }

        void onClose(CCObject*) { close(); }

        void onCategory(CCObject* sender) {
            int c = sender->getTag();
            if (c == m_category) return;
            int dir = c > m_category ? 2 : -2;
            m_category = c;
            m_page = 0;
            m_removeArmed = false;
            if (c == 6) lt::rescan();
            synca::playUiSound("synca-ui-tick.wav"_spr);
            // the tabs show the new one lit
            build(false);
            (void)dir;
        }

        void onPage(CCObject* sender) {
            int dir = sender->getTag();
            auto list = themesOf(m_category);
            int count = m_category == 6 ? static_cast<int>(lt::list().size()) : m_category == 7 ? static_cast<int>(m_shop.size()) : static_cast<int>(list.size());
            int per = m_category >= 6 ? LIB_PER_PAGE : COLS * ROWS;
            int pages = std::max(1, (count + per - 1) / per);
            int next = (m_page + dir + pages) % pages;
            if (next == m_page) return;
            m_page = next;
            buildGrid(dir > 0 ? 2 : -2);
        }

        void onCard(CCObject* sender) {
            int theme = sender->getTag();
            m_pinned = theme;
            if (theme == THEME_PICTURE && view.picture.empty()) {
                onChoose(nullptr);
                return;
            }
            CCPoint from = CCDirector::get()->getWinSize() / 2.f;
            if (auto* node = typeinfo_cast<CCNode*>(sender)) from = node->convertToWorldSpace(node->getContentSize() / 2.f);
            if (theme != studio.themeIndex) synca::menuApplyTheme(theme, from);
            else buildSide();
        }

        void onApply(CCObject* sender) {
            int theme = sender->getTag();
            if (theme == studio.themeIndex) return;
            if (theme == THEME_PICTURE && view.picture.empty()) {
                onChoose(nullptr);
                return;
            }
            CCPoint from = CCDirector::get()->getWinSize() / 2.f;
            if (auto* node = typeinfo_cast<CCNode*>(sender)) from = node->convertToWorldSpace(node->getContentSize() / 2.f);
            synca::menuApplyTheme(theme, from);
        }

        void onChoose(CCObject*) {
            Ref<Gallery> self = this;
            pickPicture([self](std::string path) {
                if (path.empty()) return;
                view.picture = path;
                view.picZoom = 1.f;
                view.picX = view.picY = 0.f;
                save();
                forgetPainted();
                if (!self->getParent()) return;
                self->m_pinned = THEME_PICTURE;
                auto win = CCDirector::get()->getWinSize();
                if (studio.themeIndex != THEME_PICTURE) synca::menuApplyTheme(THEME_PICTURE, { win.width / 2.f, win.height / 2.f });
                else self->build(false);
            });
        }

        void onSideMode(CCObject* sender) {
            m_sideMode = std::clamp(sender->getTag(), 0, 1);
            synca::playUiSound("synca-ui-tick.wav"_spr);
            buildSide();
        }

        void onChooseCharacter(CCObject*) {
            Ref<Gallery> self = this;
            pickPicture([self](std::string path) {
                if (path.empty()) return;
                view.character = path;
                save();
                if (self->getParent()) self->buildSide();
            });
        }

        void onRemoveCharacter(CCObject*) {
            view.character.clear();
            save();
            buildSide();
        }

        void onToggle(CCObject* sender) {
            switch (sender->getTag()) {
                case 1: view.parallax = !view.parallax; break;
                case 2: view.interact = !view.interact; break;
                case 3: view.picFit = view.picFit == 1 ? 0 : 1; break;
                case 4: view.charFlip = !view.charFlip; break;
                case 5: view.charFloat = !view.charFloat; break;
                case 6:   // v1.75.0 Particle Effects (the same switch as Themes & Interface > Theme particles)
                    Mod::get()->setSavedValue("motion-particles", !motion::settings.particles);
                    motion::load();
                    break;
                default: break;
            }
            save();
            synca::playUiSound("synca-ui-tick.wav"_spr);
            buildSide();
        }
    };

    Gallery* Gallery::s_open = nullptr;
}

CCSprite* screenPicture(CCRect rect) {
    return pictureOf(rect);
}

CCTexture2D* particleTexture(int sprite) {
    return spriteTexture(sprite);
}

CCNode* glowPlate(float w, float h) {
    auto* frame = plateFrame();
    if (!frame) return CCNode::create();
    auto size = frame->getRect().size;
    float cap = size.width * 0.36f;
    auto* s = extension::CCScale9Sprite::createWithSpriteFrame(frame, CCRect(cap, cap, size.width - 2.f * cap, size.height - 2.f * cap));
    s->setContentSize({ std::max(8.f, w), std::max(8.f, h) });
    return s;
}

void openGallery() {
    Gallery::show();
}

void refreshGallery() {
    if (Gallery::s_open && Gallery::s_open->getParent()) Gallery::s_open->build(false);
}

bool galleryOpen() {
    return Gallery::s_open != nullptr;
}

}

$on_mod(Loaded) {
    synca::motion::load();
    synca::theme::load();
    // the theme in use is painted on a worker while the game loads: the first menu open shows it at once
    geode::queueInMainThread([] { synca::theme::prewarm(); });
}
