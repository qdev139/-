#include "updater.hpp"

#include "synca.hpp"

#include <Geode/utils/web.hpp>
#ifdef SYNCA_GD2091
#include <Geode/utils/crypto.hpp>
#endif

#include <atomic>
#include <fstream>
#include <thread>

using namespace geode::prelude;

namespace synca::updater {
    namespace {
        std::atomic<bool> g_busy { false };
        constexpr size_t MOST = 200u * 1024u * 1024u;

        // (always shown, also with "Hide all messages": it answers a button)
        void tell(std::string const& text, NotificationIcon icon) {
            sayLine(text);
            Notification::create(text, icon, 3.f)->show();
        }

        void browser(std::string const& why) {
            createQuickPopup("Update", why + "\n\nOpen the website instead?", "Cancel", "Open", [](auto*, bool yes) {
                if (yes) web::openLinkInBrowser(site);
            });
        }

        void failed(std::string const& why) {
            queueInMainThread([why] {
                g_busy = false;
                sayLine("update: " + why);
                browser(why);
            });
        }

#if defined(SYNCA_GD2091) && defined(GEODE_IS_WINDOWS)
        bool markHidden(std::filesystem::path const& file, bool on) {
            DWORD now = GetFileAttributesW(file.c_str());
            if (now == INVALID_FILE_ATTRIBUTES) return false;
            DWORD want = on ? now | FILE_ATTRIBUTE_HIDDEN : now & ~static_cast<DWORD>(FILE_ATTRIBUTE_HIDDEN);
            return want == now || SetFileAttributesW(file.c_str(), want ? want : FILE_ATTRIBUTE_NORMAL);
        }

        // next to the old package first, checked there, and only then in its place: a broken download never replaces a working mod
        std::string install(ByteVector const& bytes, std::string const& sha, std::string const& version) {
            if (bytes.empty() || bytes.size() > MOST) return "The download is empty or too big.";
            if (utils::string::toLower(sha256(bytes).toString()) != utils::string::toLower(sha)) return "The download is damaged. Nothing was changed.";
            auto here = std::filesystem::path(Mod::get()->getPackagePath().native());
            auto fresh = here, old = compat::saveDir() / "previous-version.geode";
            fresh += L".new";
            std::error_code ec;
            {
                std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                out.close();
                if (!out) {
                    std::filesystem::remove(fresh, ec);
                    return "The mods folder cannot be written to.";
                }
            }
            auto meta = ModMetadata::createFromGeodeFile(asp::fs::Path::fromWide(fresh.wstring()));
            if (meta.getID() != Mod::get()->getID() || meta.getVersion().toVString() != version || meta.checkTargetVersions().isErr()) {
                std::filesystem::remove(fresh, ec);
                return "The new version does not fit this game.";
            }
            markHidden(here, false);   // (the copy would be hidden as well, and Windows does not write over a hidden file; the next start hides the new one)
            std::filesystem::copy_file(here, old, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                std::filesystem::remove(fresh, ec);
                return "The old version could not be kept. Nothing was changed.";
            }
            std::filesystem::rename(fresh, here, ec);   // (replaces it in one step)
            if (ec) {
                std::filesystem::remove(fresh, ec);
                return "The old version could not be replaced. Nothing was changed.";
            }
            return "";
        }

        void download(std::string const& url, std::string const& sha, std::string const& version) {
            tell(fmt::format("Downloading {}...", version), NotificationIcon::Loading);
            std::thread([=] {
                web::WebRequest req;
                compat::timeoutSecs(req, 600);
                auto res = req.sendSync("GET", url);
                if (!res.ok()) return failed(fmt::format("The download did not work ({}).", res.code()));
                auto wrong = install(res.data(), sha, version);
                if (!wrong.empty()) return failed(wrong);
                queueInMainThread([version] {
                    sayLine(fmt::format("update: {} is installed, it starts with the next start of the game", version));
                    // (busy stays on: this one is replaced already)
                    createQuickPopup("Update", fmt::format("{} is installed. It starts when the game restarts.", version), "Later", "Restart", [](auto*, bool yes) {
                        if (yes) utils::game::restart(true);
                    });
                });
            }).detach();
        }
#endif
    }

    void hideFile() {
#if defined(SYNCA_GD2091) && defined(GEODE_IS_WINDOWS)
        if (!markHidden(std::filesystem::path(Mod::get()->getPackagePath().native()), Mod::get()->getSavedValue<bool>("hide-in-folder", false)))
            sayLine("hide in the mods folder: Windows did not allow it");
#endif
    }

    void check() {
#if defined(SYNCA_GD2091) && defined(GEODE_IS_WINDOWS)
        if (g_busy.exchange(true)) return tell("The update is on its way, or waits for a restart.", NotificationIcon::Info);
        tell("Looking for a new version...", NotificationIcon::Loading);
        std::thread([] {
            web::WebRequest req;
            compat::timeoutSecs(req, 15);
            req.param("t", std::to_string(std::time(nullptr)));   // (not an old copy)
            auto res = req.sendSync("GET", site + "data/release.json");
            if (!res.ok()) return failed(fmt::format("The website does not answer ({}).", res.code()));
            auto json = res.json();
            if (json.isErr()) return failed("The website sent something unreadable.");
            auto data = json.unwrap();
            auto version = data["version"].asString().unwrapOr(""), url = data["download"]["url"].asString().unwrapOr(""), sha = data["download"]["sha256"].asString().unwrapOr("");
            auto bytes = data["download"]["bytes"].asInt().unwrapOr(0);
            auto newest = VersionInfo::parse(version);
            if (newest.isErr() || sha.size() != 64 || !url.starts_with("downloads/")) return failed("The website sent something unreadable.");
            bool newer = newest.unwrap() > Mod::get()->getVersion();
            queueInMainThread([=] {
                if (!newer) {
                    g_busy = false;
                    return tell(fmt::format("{} is the newest version.", Mod::get()->getVersion().toVString()), NotificationIcon::Success);
                }
                createQuickPopup("Update", fmt::format("{} is out, you have {}.\nDownload and install it? ({} MB)", version, Mod::get()->getVersion().toVString(), bytes / 1048576),
                    "Cancel", "Install", [=](auto*, bool yes) {
                        if (yes) download(site + url, sha, version);
                        else g_busy = false;
                    });
            });
        }).detach();
#else
        browser("This version cannot update itself.");
#endif
    }
}

$on_mod(Loaded) { synca::updater::hideFile(); }
