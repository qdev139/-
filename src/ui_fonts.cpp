#include "synca.hpp"
#include "font_gen.hpp"

#include <atomic>
#include <mutex>
#include <thread>

using namespace geode::prelude;

// YOUR OWN FONTS (v1.66.0): the fonts in Synca's save folder (fonts/) are turned into bitmap fonts on this PC (font_gen.cpp) and used for
// the menus: the UI font for buttons, rows and text, the title font for the logo, the tab titles and the section names. Nothing of them
// is in the mod itself (their licences may forbid passing them on). Without them the built-in fonts are used, as before.

namespace synca {

namespace {
    constexpr int GEN_VERSION = 1;
    std::mutex g_fontMutex;
    std::string g_ui, g_uiBody, g_title;   // generated .fnt paths (forward slashes), empty = not ready
    std::string g_status = "fonts: not checked yet";
    std::atomic<bool> g_busy { false };

    std::filesystem::path fontsDir() {
        return synca::compat::saveDir() / "fonts";
    }

    std::vector<std::pair<uint32_t, uint32_t>> ranges() {
        return { { 32, 126 }, { 160, 382 }, { 536, 539 }, { 8211, 8212 }, { 8216, 8222 }, { 8226, 8226 }, { 8230, 8230 }, { 8364, 8364 } };
    }

    // the generated font for (file, size): made once per file version, kept in fonts/gen
    std::string ensure(std::filesystem::path const& file, int size, std::string const& tag, std::string& error) {
        std::error_code ec;
        if (!std::filesystem::exists(file, ec)) return {};
        auto stamp = std::filesystem::file_size(file, ec);
        std::string name = fmt::format("{}-{}-{}-v{}", tag, size, stamp, GEN_VERSION);
        auto dir = fontsDir() / "gen";
        auto fnt = dir / (name + ".fnt");
        if (!std::filesystem::exists(fnt, ec) || !std::filesystem::exists(dir / (name + ".png"), ec)) {
            if (!fontgen::makeBitmapFont(file, dir, name, size, ranges(), error)) return {};
        }
        return fnt.generic_string();
    }

    std::filesystem::path chosen(char const* key, char const* fallback) {
        auto name = Mod::get()->getSavedValue<std::string>(key, fallback);
        if (name.empty()) return {};
        return fontsDir() / name;
    }
}

// (re)make the fonts on a worker; the menu uses them from its next build on
void fontsRefresh() {
    return;   // v1.75.2: the menu uses the built-in League Gothic only
    if (g_busy.exchange(true)) return;
    // v1.75.1: no own font by default any more (Monstar / Bizantheum in the fonts folder made the menu hard to read): the kit's Poppins
    auto ui = chosen("font-ui", "");
    auto title = chosen("font-title", "");
    std::thread([ui, title] {
        std::string e1, e2, e3;
        std::string a = ui.empty() ? std::string() : ensure(ui, 140, "ui", e1);
        std::string b = ui.empty() ? std::string() : ensure(ui, 56, "ui-body", e2);
        std::string c = title.empty() ? std::string() : ensure(title, 140, "title", e3);
        std::string status = fmt::format("UI font: {} | title font: {}", a.empty() ? (ui.empty() ? std::string("built-in") : "built-in (" + (e1.empty() ? std::string("file not found") : e1) + ")") : ui.filename().string(),
            c.empty() ? (title.empty() ? std::string("built-in") : "built-in (" + (e3.empty() ? std::string("file not found") : e3) + ")") : title.filename().string());
        geode::queueInMainThread([a, b, c, status] {
            {
                std::lock_guard lock(g_fontMutex);
                g_ui = a;
                g_uiBody = b;
                g_title = c;
                g_status = status;
            }
            g_busy = false;
            say("FONTS: {}", status);
        });
    }).detach();
}

std::string fontsStatus() {
    std::lock_guard lock(g_fontMutex);
    return g_status;
}

std::filesystem::path fontsFolder() {
    return fontsDir();
}

// Russian and Romanian need letters the fonts may not have (Cyrillic, ș ț): those two use Exo 2 (v1.45.0)
char const* fontDisplay() {
    static char const* zhinsk = geode::cocos::fileExistsInSearchPaths("zhinsk-display.fnt"_spr) ? "zhinsk-display.fnt"_spr : "bigFont.fnt";
    static char const* exo = geode::cocos::fileExistsInSearchPaths("exo-display.fnt"_spr) ? "exo-display.fnt"_spr : zhinsk;
    if (languageNeedsExo()) return exo;
    // v1.75.2 the owner's font (League Gothic) for every label, tab and config name. The own fonts of the fonts folder are not used
    // any more: a saved choice from an old version (Monstar / Bizantheum) kept covering every built-in font
    static char const* league = geode::cocos::fileExistsInSearchPaths("league-display.fnt"_spr) ? "league-display.fnt"_spr : zhinsk;
    return league;
}

char const* fontBody() {
    static char const* zhinsk = geode::cocos::fileExistsInSearchPaths("zhinsk-body.fnt"_spr) ? "zhinsk-body.fnt"_spr : "chatFont.fnt";
    static char const* exo = geode::cocos::fileExistsInSearchPaths("exo-body.fnt"_spr) ? "exo-body.fnt"_spr : zhinsk;
    if (languageNeedsExo()) return exo;
    static char const* league = geode::cocos::fileExistsInSearchPaths("league-body.fnt"_spr) ? "league-body.fnt"_spr : zhinsk;
    return league;
}

// the logo, tab titles, section names (capitals look best)
char const* fontTitle() {
    return fontDisplay();
}

}

$on_mod(Loaded) {
    std::error_code ec;
    std::filesystem::create_directories(synca::fontsFolder(), ec);
    synca::fontsRefresh();
}
