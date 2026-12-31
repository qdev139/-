#pragma once

// YOUR THEMES (v1.67.0): themes that live on this PC, outside the mod, as many as you want.
//   <Synca's save folder>/themes/<Theme_Name>/background.mp4 (or .png / .jpg / .webp), preview.png, theme.json
// The folder is scanned whenever the gallery opens (and on REFRESH): a theme folder added by hand is found, and an .mp4 or a picture
// dropped straight into themes/ gets its own folder, its metadata and a preview made for it. Nothing of it is in the mod's file.
// THEME SHOP: a catalogue (a small JSON file at a link you set) lists themes with their preview pictures; DOWNLOAD fetches the
// files, checks them (size, type, the file's own first bytes) and installs them here. Media only: never anything that runs.

#include <Geode/Geode.hpp>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace synca::lt {

    // v1.67.2 YOUR THEME: the main colour of the applied local theme's picture (degrees) and how colourful it is; the menu turns to it
    inline float g_localHue = 320.f;
    inline float g_localSat = 1.f;

    struct Theme {
        std::string id;              // its folder's name
        std::string name, creator, description, version, resolution;
        std::filesystem::path dir, media, preview;
        bool video = false;
        uintmax_t bytes = 0;
        std::string problem;         // empty = usable
        float accentHue = -1.f;      // v1.67.2: the main colour of its picture (degrees; -1 not measured yet), and how colourful it is
        float accentSat = 1.f;
    };

    std::filesystem::path folder();
    void rescan();                                   // find every theme (and settle loose files dropped in)
    std::vector<Theme> const& list();
    Theme const* find(std::string const& id);
    bool importFile(std::filesystem::path const& src, std::string const& name, std::string& id, std::string& error);
    bool remove(std::string const& id, std::string& error);
    // make the preview of a theme that has none (a video's first frame, a picture made small) on a worker; `done` on the main thread
    void ensurePreview(std::string const& id, std::function<void()> done);
    bool supportedMedia(std::filesystem::path const& file, bool& video);
    // the menu's colours follow the applied local theme (g_localHue / g_localSat in synca_state.hpp)
    void refreshAccent();

    // ---- the shop
    struct ShopItem {
        std::string id, name, creator, description, resolution, version;
        std::string previewUrl, mediaUrl;
        uintmax_t bytes = 0;
        bool video = true;
    };
    std::string catalogueUrl();
    void setCatalogueUrl(std::string const& url);
    // the catalogue (a worker); `done(items, error)` on the main thread
    void fetchCatalogue(std::function<void(std::vector<ShopItem>, std::string)> done);
    // a preview picture of the shop (kept in themes/.shop-cache); `done(path or empty)`
    void fetchPreview(ShopItem const& item, std::function<void(std::filesystem::path)> done);
    // download and install; `progress(0..1)` and `done(ok, message)` on the main thread; cancel() stops it
    void download(ShopItem const& item, std::function<void(float)> progress, std::function<void(bool, std::string)> done);
    void cancelDownload();
    bool downloading();
}
