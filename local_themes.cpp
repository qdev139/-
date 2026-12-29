#include "local_themes.hpp"

#include "theme_art.hpp"
#include "video_player.hpp"

#include <Geode/utils/web.hpp>

#include <atomic>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>

#ifdef GEODE_IS_WINDOWS
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")
#endif

using namespace geode::prelude;

// YOUR THEMES + THE THEME SHOP (v1.67.0): see local_themes.hpp.

namespace synca::lt {

namespace {
    std::vector<Theme> g_list;
    std::atomic<bool> g_downloading { false };
    std::atomic<bool> g_cancel { false };

    constexpr uintmax_t MAX_VIDEO = 400ull * 1024 * 1024;   // 400 MB
    constexpr uintmax_t MAX_PICTURE = 40ull * 1024 * 1024;
    constexpr uintmax_t MAX_PREVIEW = 8ull * 1024 * 1024;

    std::string cleanId(std::string s) {
        std::string out;
        for (char c : s) {
            unsigned char u = static_cast<unsigned char>(c);
            if (std::isalnum(u) || c == '-' || c == '_') out.push_back(c);
            else if (c == ' ' || c == '.') out.push_back('_');
        }
        while (!out.empty() && out.back() == '_') out.pop_back();
        if (out.size() > 48) out.resize(48);
        return out.empty() ? std::string("Theme") : out;
    }

    std::string readText(std::filesystem::path const& p) {
        std::ifstream in(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), {});
    }

    void writeText(std::filesystem::path const& p, std::string const& s) {
        std::ofstream o(p, std::ios::binary | std::ios::trunc);
        o << s;
    }

    // the file's own first bytes say what it is (a renamed file is not trusted)
    bool magicOk(std::filesystem::path const& p, bool video) {
        std::ifstream in(p, std::ios::binary);
        uint8_t b[12] = {};
        in.read(reinterpret_cast<char*>(b), 12);
        if (in.gcount() < 12) return false;
        if (video) return b[4] == 'f' && b[5] == 't' && b[6] == 'y' && b[7] == 'p';
        bool png = b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G';
        bool jpg = b[0] == 0xFF && b[1] == 0xD8;
        bool webp = b[0] == 'R' && b[1] == 'I' && b[2] == 'F' && b[3] == 'F' && b[8] == 'W' && b[9] == 'E' && b[10] == 'B' && b[11] == 'P';
        return png || jpg || webp;
    }

    void writeMeta(Theme const& t) {
        auto j = matjson::Value::object();
        j["name"] = t.name;
        j["creator"] = t.creator;
        j["description"] = t.description;
        j["video"] = t.video;
        j["media"] = t.media.filename().string();
        j["preview"] = "preview.png";
        j["resolution"] = t.resolution;
        j["version"] = t.version;
        writeText(t.dir / "theme.json", j.dump());
    }

    // a picture made small and saved as PNG (WIC)
    bool savePng(std::filesystem::path const& out, int w, int h, std::vector<uint8_t> const& rgba) {
#ifdef GEODE_IS_WINDOWS
        std::vector<uint8_t> bgra(rgba.size());
        for (size_t i = 0; i < rgba.size(); i += 4) {
            bgra[i] = rgba[i + 2];
            bgra[i + 1] = rgba[i + 1];
            bgra[i + 2] = rgba[i];
            bgra[i + 3] = rgba[i + 3];
        }
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool ok = false;
        IWICImagingFactory* wic = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && wic) {
            IWICStream* s = nullptr;
            IWICBitmapEncoder* e = nullptr;
            IWICBitmapFrameEncode* f = nullptr;
            if (SUCCEEDED(wic->CreateStream(&s)) && SUCCEEDED(s->InitializeFromFilename(out.wstring().c_str(), GENERIC_WRITE)) &&
                SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) && SUCCEEDED(e->Initialize(s, WICBitmapEncoderNoCache)) &&
                SUCCEEDED(e->CreateNewFrame(&f, nullptr)) && SUCCEEDED(f->Initialize(nullptr)) && SUCCEEDED(f->SetSize(w, h))) {
                WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
                f->SetPixelFormat(&fmt);
                ok = SUCCEEDED(f->WritePixels(h, w * 4, static_cast<UINT>(bgra.size()), bgra.data())) && SUCCEEDED(f->Commit()) && SUCCEEDED(e->Commit());
            }
            if (f) f->Release();
            if (e) e->Release();
            if (s) s->Release();
            wic->Release();
        }
        if (SUCCEEDED(co)) CoUninitialize();
        return ok;
#else
        (void)out; (void)w; (void)h; (void)rgba;
        return false;
#endif
    }

    // a picture decoded and made at most maxW wide (WIC: png, jpg, webp with Windows' codec)
    bool loadPicture(std::filesystem::path const& in, int maxW, int& w, int& h, std::vector<uint8_t>& rgba) {
#ifdef GEODE_IS_WINDOWS
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool ok = false;
        IWICImagingFactory* wic = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && wic) {
            IWICBitmapDecoder* dec = nullptr;
            if (SUCCEEDED(wic->CreateDecoderFromFilename(in.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) && dec) {
                IWICBitmapFrameDecode* frame = nullptr;
                if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
                    UINT sw = 0, sh = 0;
                    frame->GetSize(&sw, &sh);
                    float k = std::min(1.f, static_cast<float>(maxW) / std::max(1u, sw));
                    w = std::max(1, static_cast<int>(sw * k));
                    h = std::max(1, static_cast<int>(sh * k));
                    IWICBitmapScaler* scaler = nullptr;
                    IWICFormatConverter* conv = nullptr;
                    if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && SUCCEEDED(scaler->Initialize(frame, w, h, WICBitmapInterpolationModeFant)) &&
                        SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
                        SUCCEEDED(conv->Initialize(scaler, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                        rgba.resize(static_cast<size_t>(w) * h * 4);
                        ok = SUCCEEDED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(rgba.size()), rgba.data()));
                    }
                    if (conv) conv->Release();
                    if (scaler) scaler->Release();
                    frame->Release();
                }
                dec->Release();
            }
            wic->Release();
        }
        if (SUCCEEDED(co)) CoUninitialize();
        return ok;
#else
        (void)in; (void)maxW; (void)w; (void)h; (void)rgba;
        return false;
#endif
    }

    Theme readTheme(std::filesystem::path const& dir) {
        Theme t;
        t.id = dir.filename().string();
        t.dir = dir;
        t.name = t.id;
        std::error_code ec;
        auto meta = dir / "theme.json";
        if (std::filesystem::exists(meta, ec)) {
            auto parsed = matjson::parse(readText(meta));
            if (parsed.isOk()) {
                auto j = parsed.unwrap();
                if (j["name"].isString()) t.name = j["name"].asString().unwrapOr(t.name);
                if (j["creator"].isString()) t.creator = j["creator"].asString().unwrapOr("");
                if (j["description"].isString()) t.description = j["description"].asString().unwrapOr("");
                if (j["resolution"].isString()) t.resolution = j["resolution"].asString().unwrapOr("");
                if (j["version"].isString()) t.version = j["version"].asString().unwrapOr("");
                if (j["media"].isString()) t.media = dir / j["media"].asString().unwrapOr("");
            }
            else {
                t.problem = "theme.json could not be read";
            }
        }
        // the media: the one named in theme.json, else the first video / picture found in the folder
        if (t.media.empty() || !std::filesystem::exists(t.media, ec)) {
            t.media.clear();
            for (auto const& e : std::filesystem::directory_iterator(dir, ec)) {
                bool video = false;
                if (!e.is_regular_file() || e.path().filename() == "preview.png") continue;
                if (supportedMedia(e.path(), video) && (t.media.empty() || video)) t.media = e.path();
            }
        }
        if (t.media.empty()) {
            if (t.problem.empty()) t.problem = "no video or picture in the folder";
            return t;
        }
        supportedMedia(t.media, t.video);
        t.bytes = std::filesystem::file_size(t.media, ec);
        if (!magicOk(t.media, t.video)) t.problem = t.video ? "not a real MP4 file" : "not a real PNG / JPG / WEBP picture";
        if (std::filesystem::exists(dir / "preview.png", ec)) t.preview = dir / "preview.png";
        if (std::filesystem::exists(dir / "accent.txt", ec)) {
            std::istringstream in(readText(dir / "accent.txt"));
            float h = -1.f, s = 1.f;
            if (in >> h >> s) {
                t.accentHue = h;
                t.accentSat = s;
            }
        }
        return t;
    }

    // the main colour of a picture: the strongest bin of a hue histogram weighted by how colourful and bright each pixel is
    void measureAccent(std::vector<uint8_t> const& px, float& hue, float& sat) {
        float bins[36] = {}, binHue[36] = {};
        float colourful = 0.f, total = 0.f, satSum = 0.f;
        for (size_t i = 0; i + 3 < px.size(); i += 16) {   // every 4th pixel is plenty
            float r = px[i] / 255.f, g = px[i + 1] / 255.f, b = px[i + 2] / 255.f;
            float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
            total += 1.f;
            float s = mx > 1e-4f ? d / mx : 0.f;
            if (s < 0.22f || mx < 0.18f) continue;
            float h;
            if (mx == r) h = std::fmod((g - b) / d, 6.f);
            else if (mx == g) h = (b - r) / d + 2.f;
            else h = (r - g) / d + 4.f;
            h *= 60.f;
            if (h < 0.f) h += 360.f;
            float wgt = s * mx;
            int bin = std::clamp(static_cast<int>(h / 10.f), 0, 35);
            bins[bin] += wgt;
            binHue[bin] += h * wgt;
            colourful += 1.f;
            satSum += s;
        }
        int best = 0;
        float bestW = -1.f;
        for (int b = 0; b < 36; ++b) {   // a bin with its neighbours (a colour spread over two bins still wins)
            float wsum = bins[b] + 0.5f * (bins[(b + 35) % 36] + bins[(b + 1) % 36]);
            if (wsum > bestW) {
                bestW = wsum;
                best = b;
            }
        }
        if (colourful < total * 0.04f || bins[best] <= 0.f) {   // black and white, grey: pale menu colours
            hue = 320.f;
            sat = 0.25f;
            return;
        }
        hue = binHue[best] / bins[best];
        sat = std::clamp(0.55f + satSum / colourful, 0.6f, 1.15f);
    }
}

std::filesystem::path folder() {
    auto dir = synca::compat::saveDir() / "themes";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

bool supportedMedia(std::filesystem::path const& file, bool& video) {
    auto ext = file.extension().string();
    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    video = ext == ".mp4";
    return video || ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp";
}

void rescan() {
    auto root = folder();
    std::error_code ec;
    // loose files dropped into themes/: each gets its own folder
    for (auto const& e : std::filesystem::directory_iterator(root, ec)) {
        bool video = false;
        if (!e.is_regular_file() || !supportedMedia(e.path(), video)) continue;
        std::string id = cleanId(e.path().stem().string());
        auto dir = root / id;
        for (int n = 2; std::filesystem::exists(dir, ec); ++n) dir = root / (id + "_" + std::to_string(n));
        std::filesystem::create_directories(dir, ec);
        auto media = dir / ((video ? std::string("background") : std::string("background")) + e.path().extension().string());
        std::filesystem::rename(e.path(), media, ec);
        if (ec) continue;
        Theme t;
        t.id = dir.filename().string();
        t.dir = dir;
        t.media = media;
        t.video = video;
        t.name = e.path().stem().string();
        t.creator = "you";
        t.description = video ? "A video added to the themes folder." : "A picture added to the themes folder.";
        writeMeta(t);
    }
    g_list.clear();
    for (auto const& e : std::filesystem::directory_iterator(root, ec)) {
        if (!e.is_directory()) continue;
        auto name = e.path().filename().string();
        if (name.empty() || name[0] == '.') continue;   // .shop-cache and the like
        g_list.push_back(readTheme(e.path()));
    }
    std::sort(g_list.begin(), g_list.end(), [](Theme const& a, Theme const& b) { return a.name < b.name; });
    refreshAccent();
}

void refreshAccent() {
    auto const* t = find(Mod::get()->getSavedValue<std::string>("theme-local-id", ""));
    if (t && t->accentHue >= 0.f) {
        g_localHue = t->accentHue;
        g_localSat = t->accentSat;
    }
    else {
        g_localHue = 320.f;
        g_localSat = 1.f;
    }
}

$on_mod(Loaded) {
    rescan();   // the menu's colours of a local theme are right from the start
}

std::vector<Theme> const& list() {
    return g_list;
}

Theme const* find(std::string const& id) {
    for (auto const& t : g_list)
        if (t.id == id) return &t;
    return nullptr;
}

bool importFile(std::filesystem::path const& src, std::string const& name, std::string& id, std::string& error) {
    std::error_code ec;
    bool video = false;
    if (!supportedMedia(src, video)) {
        error = "only MP4 videos and PNG / JPG / WEBP pictures";
        return false;
    }
    auto size = std::filesystem::file_size(src, ec);
    if (ec || size == 0) {
        error = "the file cannot be read";
        return false;
    }
    if (size > (video ? MAX_VIDEO : MAX_PICTURE)) {
        error = video ? "the video is bigger than 400 MB" : "the picture is bigger than 40 MB";
        return false;
    }
    if (!magicOk(src, video)) {
        error = video ? "it is not a real MP4 file" : "it is not a real PNG / JPG / WEBP picture";
        return false;
    }
    auto root = folder();
    std::string base = cleanId(name.empty() ? src.stem().string() : name);
    auto dir = root / base;
    for (int n = 2; std::filesystem::exists(dir, ec); ++n) dir = root / (base + "_" + std::to_string(n));
    std::filesystem::create_directories(dir, ec);
    auto media = dir / ("background" + src.extension().string());
    std::filesystem::copy_file(src, media, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        error = "the file could not be copied";
        std::filesystem::remove_all(dir, ec);
        return false;
    }
    Theme t;
    t.id = dir.filename().string();
    t.dir = dir;
    t.media = media;
    t.video = video;
    t.name = name.empty() ? src.stem().string() : name;
    t.creator = "you";
    t.description = video ? "Your own video." : "Your own picture.";
    writeMeta(t);
    id = t.id;
    rescan();
    return true;
}

bool remove(std::string const& id, std::string& error) {
    auto const* t = find(id);
    if (!t) {
        error = "no such theme";
        return false;
    }
    std::error_code ec;
    // only folders inside themes/ (never anything else)
    auto root = std::filesystem::weakly_canonical(folder(), ec), dir = std::filesystem::weakly_canonical(t->dir, ec);
    if (dir.parent_path() != root) {
        error = "that folder is not a theme folder";
        return false;
    }
    std::filesystem::remove_all(dir, ec);
    if (ec) {
        error = "it could not be removed (a file is in use?)";
        return false;
    }
    rescan();
    return true;
}

void ensurePreview(std::string const& id, std::function<void()> done) {
    auto const* t = find(id);
    if (!t || (!t->preview.empty() && t->accentHue >= 0.f) || !t->problem.empty()) return;
    static std::set<std::string> s_busy;   // one worker per theme
    if (!s_busy.insert(id).second) return;
    auto media = t->media;
    auto out = t->dir / "preview.png";
    auto accentFile = t->dir / "accent.txt";
    auto havePreview = t->preview;
    bool isVideo = t->video;
    std::thread([id, media, out, accentFile, havePreview, isVideo, done] {
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        if (!havePreview.empty()) {
            loadPicture(havePreview, 240, w, h, px);   // only the colour is missing
        }
        else if (isVideo) {
            video::Frame f;
            std::string error;
            if (video::firstFrame(media, 480, f, error)) {
                w = f.w;
                h = f.h;
                px = std::move(f.rgba);
            }
        }
        else {
            loadPicture(media, 480, w, h, px);
        }
        bool ok = w > 0 && (!havePreview.empty() || savePng(out, w, h, px));
        if (w > 0) {
            float hue = 320.f, sat = 1.f;
            measureAccent(px, hue, sat);
            writeText(accentFile, fmt::format("{:.1f} {:.3f}", hue, sat));
        }
        geode::queueInMainThread([id, ok, done] {
            s_busy.erase(id);
            if (ok) rescan();
            if (done) done();
        });
    }).detach();
}

// ================================================================ the shop

std::string catalogueUrl() {
    return Mod::get()->getSavedValue<std::string>("theme-shop-url", "");
}

void setCatalogueUrl(std::string const& url) {
    Mod::get()->setSavedValue("theme-shop-url", url);
}

void fetchCatalogue(std::function<void(std::vector<ShopItem>, std::string)> done) {
    std::string url = catalogueUrl();
    if (url.empty()) {
        done({}, "No catalogue link is set yet: paste the link of a theme catalogue (a .json file) above and press LOAD.");
        return;
    }
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) {
        done({}, "The catalogue link must start with https://");
        return;
    }
    std::thread([url, done] {
        web::WebRequest req;
        synca::compat::timeoutSecs(req, 15);
        auto res = req.sendSync("GET", url);
        std::vector<ShopItem> items;
        std::string error;
        if (!res.ok()) error = fmt::format("The catalogue could not be loaded (HTTP {}).", res.code());
        else {
            auto parsed = res.json();
            if (parsed.isErr()) error = "The catalogue is not valid JSON.";
            else {
                auto j = parsed.unwrap();
                auto arr = j["themes"];
                if (!arr.isArray()) error = "The catalogue has no \"themes\" list.";
                else {
                    for (auto const& e : arr) {
                        ShopItem it;
                        it.id = cleanId(e["id"].asString().unwrapOr(e["name"].asString().unwrapOr("")));
                        it.name = e["name"].asString().unwrapOr(it.id);
                        it.creator = e["creator"].asString().unwrapOr("");
                        it.description = e["description"].asString().unwrapOr("");
                        it.resolution = e["resolution"].asString().unwrapOr("");
                        it.version = e["version"].asString().unwrapOr("");
                        it.previewUrl = e["preview"].asString().unwrapOr("");
                        it.mediaUrl = e["video"].asString().unwrapOr(e["media"].asString().unwrapOr(""));
                        it.bytes = static_cast<uintmax_t>(e["size"].asInt().unwrapOr(0));
                        it.video = it.mediaUrl.find(".mp4") != std::string::npos;
                        if (!it.id.empty() && !it.mediaUrl.empty()) items.push_back(it);
                        if (items.size() >= 500) break;
                    }
                }
            }
        }
        geode::queueInMainThread([items, error, done] { done(items, error); });
    }).detach();
}

void fetchPreview(ShopItem const& item, std::function<void(std::filesystem::path)> done) {
    auto cache = folder() / ".shop-cache";
    std::error_code ec;
    std::filesystem::create_directories(cache, ec);
    auto out = cache / (item.id + ".img");
    if (std::filesystem::exists(out, ec) && std::filesystem::file_size(out, ec) > 0) {
        done(out);
        return;
    }
    if (item.previewUrl.empty()) {
        done({});
        return;
    }
    std::string url = item.previewUrl;
    std::thread([url, out, done] {
        web::WebRequest req;
        synca::compat::timeoutSecs(req, 15);
        auto res = req.sendSync("GET", url);
        bool ok = false;
        if (res.ok()) {
            auto bytes = res.data();
            if (!bytes.empty() && bytes.size() <= MAX_PREVIEW) {
                std::ofstream o(out, std::ios::binary | std::ios::trunc);
                o.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                o.close();
                ok = magicOk(out, false);
                if (!ok) {
                    std::error_code e2;
                    std::filesystem::remove(out, e2);
                }
            }
        }
        geode::queueInMainThread([ok, out, done] { done(ok ? out : std::filesystem::path()); });
    }).detach();
}

void download(ShopItem const& item, std::function<void(float)> progress, std::function<void(bool, std::string)> done) {
    if (g_downloading.exchange(true)) {
        done(false, "Another theme is downloading.");
        return;
    }
    g_cancel = false;
    ShopItem it = item;
    std::thread([it, progress, done] {
        auto finish = [done](bool ok, std::string msg) {
            g_downloading = false;
            geode::queueInMainThread([done, ok, msg] { done(ok, msg); });
        };
        web::WebRequest req;
        synca::compat::timeoutSecs(req, 600);
        req.onProgress([progress](web::WebProgress const& p) {
            if (auto f = p.downloadProgress()) {
                float v = *f / 100.f;
                geode::queueInMainThread([progress, v] { progress(v); });
            }
            return !g_cancel.load();
        });
        auto res = req.sendSync("GET", it.mediaUrl);
        if (g_cancel) return finish(false, "Download cancelled.");
        if (!res.ok()) return finish(false, fmt::format("The download failed (HTTP {}).", res.code()));
        auto bytes = res.data();
        bool video = it.video;
        if (bytes.empty() || bytes.size() > (video ? MAX_VIDEO : MAX_PICTURE)) return finish(false, "The file is empty or too big.");
        // to a temporary file, checked, then installed like an import (its own folder, its metadata)
        auto tmp = folder() / ".shop-cache" / (it.id + (video ? ".mp4" : ".png"));
        std::error_code ec;
        std::filesystem::create_directories(tmp.parent_path(), ec);
        {
            std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
            o.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        if (!magicOk(tmp, video)) {
            std::filesystem::remove(tmp, ec);
            return finish(false, "The downloaded file is not a real video / picture: it was not installed.");
        }
        geode::queueInMainThread([it, tmp, finish] {
            std::string id, error;
            bool ok = importFile(tmp, it.name, id, error);
            std::error_code e2;
            std::filesystem::remove(tmp, e2);
            if (ok) {
                // the shop's own metadata and preview
                if (auto const* t = find(id)) {
                    Theme copy = *t;
                    copy.creator = it.creator;
                    copy.description = it.description;
                    copy.resolution = it.resolution;
                    copy.version = it.version;
                    writeMeta(copy);
                    auto cached = folder() / ".shop-cache" / (it.id + ".img");
                    if (std::filesystem::exists(cached, e2)) {
                        int w = 0, h = 0;
                        std::vector<uint8_t> px;
                        if (loadPicture(cached, 480, w, h, px)) savePng(copy.dir / "preview.png", w, h, px);
                    }
                    rescan();
                }
            }
            finish(ok, ok ? fmt::format("{} installed.", it.name) : error);
        });
    }).detach();
}

void cancelDownload() {
    g_cancel = true;
}

bool downloading() {
    return g_downloading;
}

}
