#include "theme_view.hpp"
#include "ui_motion.hpp"
#include "ui_kit.hpp"
#include "synca.hpp"
#include "macro.hpp"
#include "macro_session.hpp"
#include "online_core.hpp"

#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/web.hpp>
#include <atomic>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <random>
#include <set>
#include <thread>

using namespace geode::prelude;

// CONFIGS: a window with two tabs.
//   LOCAL   save the current setup under a name, load it again later, copy its code, paste a code from a friend, share it online
//   EXPLORE configs other people shared: search, TOP / NEW, download (applies it), like, delete your own
// The online part talks to a small server you run yourself (server/worker.js, one Cloudflare Worker and one D1 database, both free; see
// server/README.md). Its address is a setting (mod setting "online-configs-url", also editable at the bottom of EXPLORE). A config is the same
// "synca1;key=value;..." text as Studio's SETUP CODE, so Copy / Paste there and here are the same thing.
namespace {

constexpr float WIN_W = 600.f;
constexpr float WIN_H = 400.f;
constexpr int LOCAL_ROWS = 5;
constexpr int REMOTE_ROWS = 6;
constexpr float BODY_SCALE = 2.3f;

struct LocalConfig {
    std::string name;
    std::string desc;
    std::string code;
    std::string id;      // set after the config was shared online
    std::string token;   // the secret that lets you edit or delete it there (never shown)
};

struct RemoteConfig {
    std::string id, name, desc, author, mod;
    int likes = 0;
    int downloads = 0;
    int size = 0;
    bool liked = false;
};

struct Reply {
    bool ok = false;
    int code = 0;
    matjson::Value json;
    std::string error;
};

std::string serverUrl() {
    std::string url = Mod::get()->getSettingValue<std::string>("online-configs-url");
    if (url.find_first_not_of(' ') == std::string::npos) url = "https://sora-configs.manguste066.workers.dev";   // v1.85.6: the official Sora server
    while (!url.empty() && (url.back() == '/' || url.back() == ' ')) url.pop_back();
    size_t start = 0;
    while (start < url.size() && url[start] == ' ') ++start;
    url = url.substr(start);
    if (!url.empty() && url.rfind("http", 0) != 0) url = "https://" + url;
    return url;
}

std::string voterId() {
    auto* mod = Mod::get();
    std::string id = mod->getSavedValue<std::string>("configs-voter", "");
    if (id.size() < 16) {
        static constexpr char HEX[] = "0123456789abcdef";
        std::random_device device;
        id.clear();
        for (int i = 0; i < 24; ++i) id.push_back(HEX[device() % 16]);
        mod->setSavedValue("configs-voter", id);
    }
    return id;
}

std::string authorName() {
    std::string name = GJAccountManager::get()->m_username;
    if (name.empty()) name = GameManager::get()->m_playerName;
    return name.empty() ? "player" : name;
}

std::string urlEncode(std::string const& text) {
    static constexpr char HEX[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out.push_back(static_cast<char>(c));
        else {
            out.push_back('%');
            out.push_back(HEX[c >> 4]);
            out.push_back(HEX[c & 15]);
        }
    }
    return out;
}

std::vector<LocalConfig> loadLocal() {
    std::vector<LocalConfig> out;
    auto parsed = matjson::parse(Mod::get()->getSavedValue<std::string>("configs-local-json", "[]"));
    if (!parsed || !parsed.unwrap().isArray()) return out;
    auto const& list = parsed.unwrap();
    for (size_t i = 0; i < list.size(); ++i) {
        auto const& item = list[i];
        if (!item.isObject()) continue;
        LocalConfig config;
        config.name = item["name"].asString().unwrapOr("");
        config.desc = item["desc"].asString().unwrapOr("");
        config.code = item["code"].asString().unwrapOr("");
        config.id = item["id"].asString().unwrapOr("");
        config.token = item["token"].asString().unwrapOr("");
        if (!config.name.empty() && config.code.rfind("synca1;", 0) == 0) out.push_back(std::move(config));
    }
    return out;
}

void saveLocal(std::vector<LocalConfig> const& list) {
    auto array = matjson::Value::array();
    for (auto const& config : list) {
        auto item = matjson::Value::object();
        item["name"] = config.name;
        item["desc"] = config.desc;
        item["code"] = config.code;
        item["id"] = config.id;
        item["token"] = config.token;
        array.push(item);
    }
    Mod::get()->setSavedValue("configs-local-json", array.dump(matjson::NO_INDENTATION));
}

// A config from the list or from a friend never switches "Allow assists in normal runs" on: what the mod is allowed to do in a normal run is
// your own choice (Studio > Auto assists), so that key is dropped from the text before it is applied.
std::string withoutSensitive(std::string const& text) {
    static constexpr char const* DROP[] = { "auto-release-normal-runs" };
    std::string out;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(';', pos);
        if (end == std::string::npos) end = text.size();
        std::string item = text.substr(pos, end - pos);
        pos = end + 1;
        if (item.empty()) continue;
        size_t eq = item.find('=');
        std::string key = eq == std::string::npos ? item : item.substr(0, eq);
        bool drop = false;
        for (auto const* blocked : DROP) drop = drop || key == blocked;
        if (!drop) out += item + ";";
    }
    return out;
}

// applies a "synca1;..." text exactly like Studio's SETUP CODE > PASTE (UNDO LAST PRESET in the Studio tab takes it back)
bool applyCode(std::string const& code) {
    if (code.rfind("synca1;", 0) != 0) return false;
    synca::studioPresetApply(withoutSensitive(code.substr(7)));
    synca::studioReadSettings();
    synca::applyStage();
    synca::readSettings();
    synca::resetAlternateRhythm();
    synca::refreshWatermark();
    synca::applyHudLayout();
    synca::buf.lastPathUpdate = {};
    synca::refreshMenuPages();
    return true;
}

void toast(std::string const& text, NotificationIcon icon = NotificationIcon::Success) {
    ::synca::notify(text, icon, 2.f);
}

class ConfigsWindow : public CCLayerColor {
    enum class Tab { Local, Explore };

    Tab m_tab = Tab::Local;
    CCNode* m_panel = nullptr;
    CCNode* m_content = nullptr;
    TextInput* m_nameInput = nullptr;
    TextInput* m_descInput = nullptr;
    TextInput* m_searchInput = nullptr;
    TextInput* m_serverInput = nullptr;
    std::string m_nameText;
    std::string m_descText;
    std::string m_queryText;
    std::string m_message;
    std::vector<LocalConfig> m_local;
    std::vector<RemoteConfig> m_remote;
    int m_localPage = 0;
    int m_page = 0;
    int m_pages = 1;
    int m_total = 0;
    int m_selected = -1;
    bool m_sortTop = true;
    bool m_busy = false;
    bool m_listed = false;
    // false once the window is gone: an answer that arrives later is dropped instead of touching a closed window
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

public:
    static void show(bool explore = false) {
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene || scene->getChildByID("synca-configs")) return;
        auto* layer = new ConfigsWindow();
        if (layer->initWithColor(ccc4(0, 0, 0, 0))) {
            layer->autorelease();
            layer->setID("synca-configs");
            if (explore) layer->m_tab = Tab::Explore;   // v1.74.0 the ONLINE card of HOME opens the online list
            scene->addChild(layer, 10000);
            layer->build();
            if (explore && !layer->m_listed && !serverUrl().empty()) layer->fetchList();
            synca::menuBlockInput(true);
        }
        else {
            delete layer;
        }
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 1, true);
    }
    bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }
    void keyBackClicked() override { onClose(nullptr); }

    void onExit() override {
        *m_alive = false;
        synca::menuBlockInput(false);
        CCLayerColor::onExit();
    }

    void build() {
        auto win = CCDirector::get()->getWinSize();
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);
        this->runAction(CCFadeTo::create(0.2f, 170));
        m_local = loadLocal();

        m_panel = CCNode::create();
        m_panel->setContentSize({ WIN_W, WIN_H });
        m_panel->ignoreAnchorPointForPosition(false);
        m_panel->setAnchorPoint({ 0.5f, 0.5f });
        m_panel->setPosition({ win.width / 2.f, win.height / 2.f });
        float fit = std::min(1.f, std::min((win.width - 24.f) / WIN_W, (win.height - 24.f) / WIN_H));
        m_panel->setScale(fit);
        this->addChild(m_panel, 1);
        // v1.65.0: the CONFIGS button flies and grows into the window (it must be on screen first: its place is the target; v1.64.1 asked
        // before it was, so the morph never ran); without a noted press it pops in
        if (synca::theme::morphInto({ m_panel }, synca::theme::screenRect(m_panel, fit))) {
        }
        else if (synca::motion::settings.quality > 0 && !synca::motion::settings.reduced) {
            m_panel->setScale(fit * 0.88f);
            m_panel->runAction(CCEaseBackOut::create(CCScaleTo::create(synca::motion::dur(0.36f), fit)));
        }
        if (auto* back = synca::gelPanel(WIN_W, WIN_H, ccc4(30, 12, 42, 252), 18.f)) {
            back->setPosition({ WIN_W / 2.f, WIN_H / 2.f });
            m_panel->addChild(back);
        }
        // v1.79.0 SAKURA GLASS: drifting light in the glass, blossom sprays on two corners (under the header and the rows), stars
        synca::kit::liquidSheen(m_panel, WIN_W, WIN_H, 18.f);
        synca::kit::sakuraCorners(m_panel, WIN_W, WIN_H, 112.f, synca::kit::CORNER_TL | synca::kit::CORNER_BR, 0.3f, 0);
        synca::kit::sparkleStar(m_panel, { WIN_W - 8.f, WIN_H - 6.f }, 26.f, 0.8f, 6);
        synca::kit::kitFrame(m_panel, WIN_W, WIN_H, 2, 4, 4.f, true);   // v1.80.0 the kit's hand-drawn neon frame
        if (auto* band = synca::gelPanel(WIN_W - 24.f, 30.f, ccc4(204, 56, 172, 255), 10.f, false)) {
            band->setPosition({ WIN_W / 2.f, WIN_H - 26.f });
            m_panel->addChild(band, 1);
        }
        text(m_panel, "CONFIGS", 28.f, WIN_H - 26.f, 0.62f, { 255, 255, 255 });

        auto* menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_panel->addChild(menu, 5);
        menu->addChild(button("X", 30.f, 24.f, false, menu_selector(ConfigsWindow::onClose), 0, { WIN_W - 36.f, WIN_H - 26.f }));
        menu->addChild(button("LOCAL", 96.f, 24.f, true, menu_selector(ConfigsWindow::onTab), 0, { 66.f, WIN_H - 62.f }));
        menu->addChild(button("EXPLORE", 96.f, 24.f, true, menu_selector(ConfigsWindow::onTab), 1, { 170.f, WIN_H - 62.f }));
        rebuild();
    }

    // ---- small helpers ----
    static CCLabelBMFont* text(CCNode* parent, std::string const& value, float x, float y, float scale, ccColor3B color, float maxWidth = 0.f,
        bool body = false, CCPoint anchor = { 0.f, 0.5f }) {
        // the body font is drawn much smaller than the display font: the same number would be unreadable (v1.43.1)
        if (body) scale *= BODY_SCALE;
        auto* label = synca::trLabel(value, body ? synca::fontBody() : synca::fontDisplay());
        label->setAnchorPoint(anchor);
        label->setScale(scale);
        if (maxWidth > 0.f) label->limitLabelWidth(maxWidth, scale, scale * 0.55f);
        label->setColor(color);
        label->setPosition({ x, y });
        parent->addChild(label, 3);
        return label;
    }

    CCMenuItemSpriteExtra* button(char const* label, float w, float h, bool primary, SEL_MenuHandler handler, int tag, CCPoint at) {
        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        body->ignoreAnchorPointForPosition(false);
        body->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* panel = synca::gelPanel(w, h, primary ? ccc4(204, 56, 172, 255) : ccc4(86, 32, 80, 255), h * 0.36f, false)) {
            panel->setPosition({ w / 2.f, h / 2.f });
            body->addChild(panel);
        }
        auto* title = synca::trLabel(label, synca::fontDisplay());
        title->limitLabelWidth(w - 10.f, std::min(0.46f, h / 50.f), 0.16f);
        title->setPosition({ w / 2.f, h / 2.f + 1.f });
        body->addChild(title, 2);
        auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, handler);
        item->setTag(tag);
        item->setPosition(at);
        return item;
    }

    TextInput* input(float width, char const* placeholder, size_t maxChars, std::string const& value, CCPoint at, CCNode* parent) {
        auto* box = TextInput::create(width, placeholder, "chatFont.fnt");
        box->setMaxCharCount(maxChars);
        box->setFilter(" abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_+.!?()#&'/:,");
        box->setString(value, false);
        box->setPosition(at);
        parent->addChild(box, 4);
        return box;
    }

    void keepTexts() {
        if (m_nameInput) m_nameText = m_nameInput->getString();
        if (m_descInput) m_descText = m_descInput->getString();
        if (m_searchInput) m_queryText = m_searchInput->getString();
    }

    void rebuild() {
        keepTexts();
        if (m_content) m_content->removeFromParentAndCleanup(true);
        m_nameInput = m_descInput = m_searchInput = m_serverInput = nullptr;
        m_content = CCNode::create();
        m_content->setContentSize({ WIN_W, WIN_H });
        m_panel->addChild(m_content, 2);
        if (m_tab == Tab::Local) buildLocal(); else buildExplore();
    }

    // ---- LOCAL ----
    void buildLocal() {
        auto* menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_content->addChild(menu, 5);
        float y = WIN_H - 104.f;
        text(m_content, "SAVE YOUR CURRENT SETUP", 24.f, y, 0.42f, { 255, 190, 235 });
        // name 24..194, description 204..374, SAVE 390..454, PASTE CODE 466..576: no overlaps (v1.43.1)
        m_nameInput = input(170.f, "name", 40, m_nameText, { 109.f, y - 30.f }, m_content);
        m_descInput = input(170.f, "description (optional)", 120, m_descText, { 289.f, y - 30.f }, m_content);
        menu->addChild(button("SAVE", 64.f, 28.f, true, menu_selector(ConfigsWindow::onSaveLocal), 0, { 422.f, y - 30.f }));
        menu->addChild(button("PASTE CODE", 110.f, 28.f, false, menu_selector(ConfigsWindow::onPasteCode), 0, { 521.f, y - 30.f }));

        float top = y - 66.f;
        int total = static_cast<int>(m_local.size());
        int pages = std::max(1, (total + LOCAL_ROWS - 1) / LOCAL_ROWS);
        m_localPage = std::clamp(m_localPage, 0, pages - 1);
        if (total == 0) {
            text(m_content, "Nothing saved yet. Type a name and press SAVE, or paste a code from a friend.", 24.f, top - 18.f, 0.26f, { 215, 190, 215 }, WIN_W - 48.f, true);
        }
        for (int row = 0; row < LOCAL_ROWS; ++row) {
            int index = m_localPage * LOCAL_ROWS + row;
            if (index >= total) break;
            auto const& config = m_local[static_cast<size_t>(index)];
            float cy = top - 22.f - row * 40.f;
            if (auto* plate = synca::gelPanel(WIN_W - 36.f, 34.f, ccc4(58, 24, 62, 255), 9.f, false)) {
                plate->setPosition({ WIN_W / 2.f, cy });
                m_content->addChild(plate, 1);
            }
            text(m_content, config.name, 28.f, cy + 7.f, 0.4f, { 255, 255, 255 }, 230.f);
            std::string info = config.desc.empty() ? (config.id.empty() ? "only on this PC" : "shared online") : config.desc;
            text(m_content, info, 28.f, cy - 8.f, 0.19f, { 215, 190, 215 }, 230.f, true);
            menu->addChild(button("LOAD", 58.f, 24.f, true, menu_selector(ConfigsWindow::onLoadLocal), index, { 330.f, cy }));
            menu->addChild(button(config.id.empty() ? "SHARE" : "UNSHARE", 66.f, 24.f, false, menu_selector(ConfigsWindow::onShare), index, { 400.f, cy }));
            menu->addChild(button("COPY", 52.f, 24.f, false, menu_selector(ConfigsWindow::onCopyLocal), index, { 462.f, cy }));
            menu->addChild(button("DEL", 46.f, 24.f, false, menu_selector(ConfigsWindow::onDeleteLocal), index, { 520.f, cy }));
        }
        if (pages > 1) {
            menu->addChild(button("<", 30.f, 22.f, false, menu_selector(ConfigsWindow::onLocalPage), -1, { WIN_W / 2.f - 50.f, 24.f }));
            menu->addChild(button(">", 30.f, 22.f, false, menu_selector(ConfigsWindow::onLocalPage), 1, { WIN_W / 2.f + 50.f, 24.f }));
            text(m_content, fmt::format("page {}/{}", m_localPage + 1, pages), WIN_W / 2.f, 24.f, 0.3f, { 255, 255, 255 }, 80.f, true, { 0.5f, 0.5f });
        }
        if (!m_message.empty()) text(m_content, m_message, 24.f, 24.f, 0.24f, { 255, 214, 150 }, 190.f, true);
    }

    void onSaveLocal(CCObject*) {
        keepTexts();
        std::string name = m_nameText;
        while (!name.empty() && name.back() == ' ') name.pop_back();
        if (name.empty()) name = fmt::format("Config {}", m_local.size() + 1);
        LocalConfig config;
        config.name = name;
        config.desc = m_descText;
        config.code = "synca1;" + synca::studioPresetSnapshot();
        for (auto& old : m_local) {
            if (old.name == config.name) {
                config.id = old.id;
                config.token = old.token;
                old = config;
                saveLocal(m_local);
                m_message = "Updated " + config.name;
                rebuild();
                return;
            }
        }
        m_local.push_back(std::move(config));
        saveLocal(m_local);
        m_nameText.clear();
        m_descText.clear();
        m_message = "Saved " + name;
        rebuild();
    }

    void onPasteCode(CCObject*) {
        keepTexts();
        std::string code = geode::utils::clipboard::read();
        if (code.rfind("synca1;", 0) != 0) {
            toast("The clipboard has no Sora setup", NotificationIcon::Warning);
            return;
        }
        LocalConfig config;
        config.name = m_nameText.empty() ? fmt::format("Pasted {}", m_local.size() + 1) : m_nameText;
        config.desc = m_descText;
        config.code = code;
        m_local.push_back(std::move(config));
        saveLocal(m_local);
        m_nameText.clear();
        m_descText.clear();
        m_message = "Pasted into the list";
        rebuild();
    }

    LocalConfig* localAt(int index) {
        return index >= 0 && index < static_cast<int>(m_local.size()) ? &m_local[static_cast<size_t>(index)] : nullptr;
    }

    void onLoadLocal(CCObject* sender) {
        if (auto* config = localAt(sender->getTag())) {
            bool ok = applyCode(config->code);
            toast(ok ? "Loaded " + config->name + " (Studio: UNDO LAST PRESET takes it back)" : "That config is damaged", ok ? NotificationIcon::Success : NotificationIcon::Error);
        }
    }

    void onCopyLocal(CCObject* sender) {
        if (auto* config = localAt(sender->getTag())) {
            bool ok = geode::utils::clipboard::write(config->code);
            toast(ok ? "Code copied" : "Could not copy", ok ? NotificationIcon::Success : NotificationIcon::Error);
        }
    }

    void onDeleteLocal(CCObject* sender) {
        int index = sender->getTag();
        if (!localAt(index)) return;
        m_local.erase(m_local.begin() + index);
        saveLocal(m_local);
        rebuild();
    }

    void onLocalPage(CCObject* sender) {
        m_localPage += sender->getTag();
        rebuild();
    }

    // SHARE uploads the config; UNSHARE (it is online already) deletes it there with the secret that was kept when it was shared
    void onShare(CCObject* sender) {
        auto* config = localAt(sender->getTag());
        if (!config || m_busy) return;
        if (serverUrl().empty()) {
            m_tab = Tab::Explore;
            m_message = "Set the server first (bottom of this tab).";
            rebuild();
            return;
        }
        std::string name = config->name;
        if (!config->id.empty()) {
            std::string id = config->id;
            call("DELETE", "/configs/" + id, nullptr, config->token, [this, name, id](Reply reply) {
                for (auto& item : m_local) {
                    if (item.id == id && (reply.ok || reply.code == 404 || reply.code == 403)) {
                        item.id.clear();
                        item.token.clear();
                    }
                }
                saveLocal(m_local);
                m_message = reply.ok ? "Removed " + name + " from the server" : reply.error;
                rebuild();
            });
            return;
        }
        auto body = matjson::Value::object();
        body["name"] = config->name;
        body["desc"] = config->desc;
        body["code"] = config->code;
        body["author"] = authorName();
        body["mod"] = Mod::get()->getVersion().toVString();
        call("POST", "/configs", &body, "", [this, name](Reply reply) {
            if (reply.ok && reply.json.isObject()) {
                for (auto& item : m_local) {
                    if (item.name == name) {
                        item.id = reply.json["id"].asString().unwrapOr("");
                        item.token = reply.json["token"].asString().unwrapOr("");
                    }
                }
                saveLocal(m_local);
                m_message = "Shared " + name;
                toast("Shared " + name + " online");
            }
            else {
                m_message = reply.error;
            }
            rebuild();
        });
    }

    // ---- EXPLORE ----
    void buildExplore() {
        auto* menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_content->addChild(menu, 5);
        float y = WIN_H - 100.f;
        bool hasServer = !serverUrl().empty();
        if (hasServer) {
            m_searchInput = input(210.f, "search by name or author", 40, m_queryText, { 126.f, y }, m_content);
            menu->addChild(button("SEARCH", 76.f, 26.f, true, menu_selector(ConfigsWindow::onSearch), 0, { 292.f, y }));
            menu->addChild(button("TOP", 52.f, 26.f, m_sortTop, menu_selector(ConfigsWindow::onSort), 1, { 372.f, y }));
            menu->addChild(button("NEW", 52.f, 26.f, !m_sortTop, menu_selector(ConfigsWindow::onSort), 0, { 430.f, y }));
            menu->addChild(button("REFRESH", 80.f, 26.f, false, menu_selector(ConfigsWindow::onSearch), 1, { 520.f, y }));

            float top = y - 24.f;
            for (int row = 0; row < REMOTE_ROWS; ++row) {
                if (row >= static_cast<int>(m_remote.size())) break;
                auto const& config = m_remote[static_cast<size_t>(row)];
                float cy = top - 16.f - row * 31.f;
                auto* body = CCNode::create();
                body->setContentSize({ 330.f, 28.f });
                body->ignoreAnchorPointForPosition(false);
                body->setAnchorPoint({ 0.5f, 0.5f });
                if (auto* plate = synca::gelPanel(330.f, 28.f, row == m_selected ? ccc4(176, 52, 150, 255) : ccc4(58, 24, 62, 255), 8.f, false)) {
                    plate->setPosition({ 165.f, 14.f });
                    body->addChild(plate);
                }
                text(body, config.name, 10.f, 18.f, 0.34f, { 255, 255, 255 }, 200.f);
                text(body, fmt::format("by {}   {} likes   {} downloads", config.author, config.likes, config.downloads), 10.f, 7.f, 0.17f, { 220, 196, 220 }, 306.f, true);
                auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(ConfigsWindow::onPick));
                item->setTag(row);
                item->setPosition({ 196.f, cy });
                menu->addChild(item);
            }
            if (m_remote.empty()) {
                std::string line = m_busy ? "Loading..." : (m_listed ? "Nothing found." : "Press REFRESH to load the list.");
                text(m_content, line, 24.f, top - 20.f, 0.3f, { 215, 190, 215 }, 320.f, true);
            }
            if (m_pages > 1) {
                menu->addChild(button("<", 28.f, 20.f, false, menu_selector(ConfigsWindow::onPage), -1, { 150.f, 64.f }));
                menu->addChild(button(">", 28.f, 20.f, false, menu_selector(ConfigsWindow::onPage), 1, { 250.f, 64.f }));
                text(m_content, fmt::format("page {}/{}  ({})", m_page + 1, m_pages, m_total), 200.f, 64.f, 0.26f, { 255, 255, 255 }, 80.f, true, { 0.5f, 0.5f });
            }
            // the picked config: description, size, and what you can do with it
            if (m_selected >= 0 && m_selected < static_cast<int>(m_remote.size())) {
                auto const& config = m_remote[static_cast<size_t>(m_selected)];
                if (auto* plate = synca::gelPanel(224.f, 190.f, ccc4(46, 20, 58, 255), 10.f, false)) {
                    plate->setPosition({ 482.f, top - 100.f });
                    m_content->addChild(plate, 1);
                }
                text(m_content, config.name, 376.f, top - 18.f, 0.36f, { 255, 255, 255 }, 200.f);
                text(m_content, "by " + config.author + (config.mod.empty() ? "" : "  (Sora " + config.mod + ")"), 376.f, top - 38.f, 0.21f, { 215, 190, 215 }, 200.f, true);
                auto* desc = text(m_content, config.desc.empty() ? "(no description)" : synca::wrapText(synca::fontBody(), config.desc, 0.22f * BODY_SCALE, 200.f), 376.f, top - 56.f, 0.22f, { 230, 210, 230 }, 0.f, true, { 0.f, 1.f });
                desc->limitLabelWidth(204.f, desc->getScale(), desc->getScale() * 0.6f);
                text(m_content, fmt::format("{:.1f} KB of settings", config.size / 1024.0), 376.f, top - 150.f, 0.2f, { 190, 160, 190 }, 200.f, true);
                // one row of buttons inside the 370..594 plate: DOWNLOAD 374..462, LIKE 468..528, DELETE 534..590
                menu->addChild(button("DOWNLOAD", 88.f, 26.f, true, menu_selector(ConfigsWindow::onDownload), 0, { 418.f, top - 176.f }));
                menu->addChild(button(config.liked ? "UNLIKE" : "LIKE", 60.f, 26.f, false, menu_selector(ConfigsWindow::onLike), 0, { 498.f, top - 176.f }));
                if (isMine(config.id)) menu->addChild(button("DELETE", 56.f, 26.f, false, menu_selector(ConfigsWindow::onDeleteMine), 0, { 562.f, top - 176.f }));
            }
        }
        else {
            text(m_content, "ONLINE CONFIGS NEED A SERVER", 24.f, y, 0.4f, { 255, 190, 235 });
            std::string help = "Configs other people shared live on a small server you run yourself (one free Cloudflare Worker, about 5 minutes, steps are in "
                               "server/README.md). Paste its address below and press SAVE. Until then LOCAL works without it: save, load, copy and paste codes.";
            text(m_content, synca::wrapText(synca::fontBody(), help, 0.27f * BODY_SCALE, WIN_W - 56.f), 28.f, y - 24.f, 0.27f, { 230, 210, 230 }, 0.f, true, { 0.f, 1.f });
        }
        // the server address (kept in the mod setting "online-configs-url")
        text(m_content, "SERVER", 24.f, 36.f, 0.26f, { 255, 190, 235 });
        m_serverInput = input(330.f, "https://sora-configs.manguste066.workers.dev", 120, Mod::get()->getSettingValue<std::string>("online-configs-url"), { 270.f, 22.f + 14.f }, m_content);
        if (hasServer) {
            m_serverInput->setPosition({ 330.f, 36.f });
        }
        menu->addChild(button("SAVE", 64.f, 24.f, false, menu_selector(ConfigsWindow::onSaveServer), 0, { 548.f, 36.f }));
        if (!m_message.empty()) text(m_content, m_message, 24.f, 12.f, 0.22f, { 255, 214, 150 }, WIN_W - 48.f, true);
    }

    bool isMine(std::string const& id) const {
        for (auto const& item : m_local) {
            if (item.id == id && !item.token.empty()) return true;
        }
        return false;
    }

    std::string tokenOf(std::string const& id) const {
        for (auto const& item : m_local) {
            if (item.id == id) return item.token;
        }
        return "";
    }

    void onSaveServer(CCObject*) {
        if (!m_serverInput) return;
        std::string url = m_serverInput->getString();
        Mod::get()->setSettingValue<std::string>("online-configs-url", url);
        m_message = url.empty() ? "Server cleared" : "Server saved";
        m_listed = false;
        m_remote.clear();
        rebuild();
        if (!serverUrl().empty()) fetchList();
    }

    void onTab(CCObject* sender) {
        Tab wanted = sender->getTag() == 1 ? Tab::Explore : Tab::Local;
        if (wanted == m_tab) return;
        m_tab = wanted;
        m_message.clear();
        rebuild();
        if (m_tab == Tab::Explore && !m_listed && !serverUrl().empty()) fetchList();
    }

    void onSearch(CCObject* sender) {
        keepTexts();
        if (sender && sender->getTag() == 0) m_page = 0;
        fetchList();
    }

    void onSort(CCObject* sender) {
        bool top = sender->getTag() == 1;
        if (top == m_sortTop) return;
        m_sortTop = top;
        m_page = 0;
        keepTexts();
        fetchList();
    }

    void onPage(CCObject* sender) {
        int next = std::clamp(m_page + sender->getTag(), 0, std::max(0, m_pages - 1));
        if (next == m_page) return;
        m_page = next;
        keepTexts();
        fetchList();
    }

    void onPick(CCObject* sender) {
        m_selected = sender->getTag();
        rebuild();
    }

    void fetchList() {
        if (m_busy || serverUrl().empty()) return;
        m_busy = true;
        m_message = "Loading...";
        m_selected = -1;
        rebuild();
        std::string path = fmt::format("/configs?sort={}&page={}&q={}&voter={}", m_sortTop ? "top" : "new", m_page, urlEncode(m_queryText), voterId());
        call("GET", path, nullptr, "", [this](Reply reply) {
            m_busy = false;
            m_listed = true;
            m_remote.clear();
            if (!reply.ok || !reply.json.isObject()) {
                m_message = reply.error.empty() ? "The server did not answer." : reply.error;
                rebuild();
                return;
            }
            m_message.clear();
            auto const& list = reply.json["configs"];
            for (size_t i = 0; list.isArray() && i < list.size(); ++i) {
                auto const& item = list[i];
                RemoteConfig config;
                config.id = item["id"].asString().unwrapOr("");
                config.name = item["name"].asString().unwrapOr("");
                config.desc = item["desc"].asString().unwrapOr("");
                config.author = item["author"].asString().unwrapOr("");
                config.mod = item["mod"].asString().unwrapOr("");
                config.likes = static_cast<int>(item["likes"].asInt().unwrapOr(0));
                config.downloads = static_cast<int>(item["downloads"].asInt().unwrapOr(0));
                config.size = static_cast<int>(item["size"].asInt().unwrapOr(0));
                config.liked = item["liked"].asBool().unwrapOr(false);
                if (!config.id.empty()) m_remote.push_back(std::move(config));
            }
            m_pages = std::max(1, static_cast<int>(reply.json["pages"].asInt().unwrapOr(1)));
            m_total = static_cast<int>(reply.json["total"].asInt().unwrapOr(static_cast<int64_t>(m_remote.size())));
            rebuild();
        });
    }

    RemoteConfig* picked() {
        return m_selected >= 0 && m_selected < static_cast<int>(m_remote.size()) ? &m_remote[static_cast<size_t>(m_selected)] : nullptr;
    }

    // DOWNLOAD fetches the code, applies it and keeps a copy in LOCAL
    void onDownload(CCObject*) {
        auto* config = picked();
        if (!config || m_busy) return;
        std::string id = config->id;
        m_busy = true;
        m_message = "Downloading...";
        rebuild();
        call("GET", fmt::format("/configs/{}?dl=1", id), nullptr, "", [this, id](Reply reply) {
            m_busy = false;
            if (!reply.ok || !reply.json.isObject()) {
                m_message = reply.error.empty() ? "Download failed." : reply.error;
                rebuild();
                return;
            }
            std::string code = reply.json["code"].asString().unwrapOr("");
            std::string name = reply.json["name"].asString().unwrapOr("config");
            if (!applyCode(code)) {
                m_message = "That config is not a Sora setup.";
                rebuild();
                return;
            }
            LocalConfig saved;
            saved.name = name;
            saved.desc = reply.json["desc"].asString().unwrapOr("");
            saved.code = code;
            bool known = false;
            for (auto& item : m_local) known = known || item.name == saved.name;
            if (!known) {
                m_local.push_back(std::move(saved));
                saveLocal(m_local);
            }
            for (auto& item : m_remote) {
                if (item.id == id) ++item.downloads;
            }
            m_message = "Loaded " + name + " (Studio: UNDO LAST PRESET takes it back)";
            toast("Loaded " + name);
            rebuild();
        });
    }

    void onLike(CCObject*) {
        auto* config = picked();
        if (!config || m_busy) return;
        std::string id = config->id;
        auto body = matjson::Value::object();
        body["voter"] = voterId();
        m_busy = true;
        call("POST", fmt::format("/configs/{}/like", id), &body, "", [this, id](Reply reply) {
            m_busy = false;
            if (reply.ok && reply.json.isObject()) {
                for (auto& item : m_remote) {
                    if (item.id == id) {
                        item.likes = static_cast<int>(reply.json["likes"].asInt().unwrapOr(item.likes));
                        item.liked = reply.json["liked"].asBool().unwrapOr(item.liked);
                    }
                }
                m_message.clear();
            }
            else {
                m_message = reply.error;
            }
            rebuild();
        });
    }

    void onDeleteMine(CCObject*) {
        auto* config = picked();
        if (!config || m_busy) return;
        std::string id = config->id;
        m_busy = true;
        call("DELETE", "/configs/" + id, nullptr, tokenOf(id), [this, id](Reply reply) {
            m_busy = false;
            if (reply.ok) {
                for (auto& item : m_local) {
                    if (item.id == id) {
                        item.id.clear();
                        item.token.clear();
                    }
                }
                saveLocal(m_local);
                m_remote.erase(std::remove_if(m_remote.begin(), m_remote.end(), [&](RemoteConfig const& c) { return c.id == id; }), m_remote.end());
                m_selected = -1;
                m_message = "Deleted";
            }
            else {
                m_message = reply.error;
            }
            rebuild();
        });
    }

    // ---- the server ----
    void call(char const* method, std::string const& path, matjson::Value const* body, std::string const& token, std::function<void(Reply)> done) {
        std::string base = serverUrl();
        if (base.empty()) {
            Reply reply;
            reply.error = "No server set.";
            done(reply);
            return;
        }
        // One short-lived thread per request: the blocking call of Geode's web client runs there, and the answer is handed back to the main
        // thread. (The future based API made the MSVC 14.51 compiler crash with an internal error in arc/future/Pollable.hpp.)
        std::string verb = method;
        std::string url = base + path;
        std::string payload = body ? body->dump(matjson::NO_INDENTATION) : std::string();
        bool hasBody = body != nullptr;
        std::string agent = fmt::format("Synca/{}", Mod::get()->getVersion().toVString());
        std::string secret = token;
        std::shared_ptr<bool> alive = m_alive;
        std::thread([verb, url, payload, hasBody, agent, secret, alive, done = std::move(done)]() mutable {
            web::WebRequest request;
            request.userAgent(agent);
            if (!secret.empty()) request.header("X-Token", secret);
            if (hasBody) {
                request.header("Content-Type", "application/json");
                request.bodyString(payload);
            }
            synca::compat::timeoutSecs(request, 20);   // v1.78.0: a server that never answers no longer leaves the window waiting
            auto response = request.sendSync(verb, url);
            Reply reply;
            reply.code = response.code();
            reply.ok = response.ok();
            auto parsed = response.json();
            if (parsed.isOk()) reply.json = parsed.unwrap();
            if (!reply.ok) {
                if (reply.json.isObject()) reply.error = reply.json["error"].asString().unwrapOr("");
                if (reply.error.empty()) {
                    std::string detail(response.errorMessage());
                    reply.error = detail.empty() ? fmt::format("The server answered {}.", reply.code) : detail;
                }
            }
            geode::queueInMainThread([alive, reply = std::move(reply), done = std::move(done)]() mutable {
                if (!*alive) return;
                done(std::move(reply));
            });
        }).detach();
    }

    void onClose(CCObject*) {
        // back into the CONFIGS button (when it is still there), then gone
        synca::theme::morphBack(m_panel);
        synca::theme::forgetOrigin(m_panel);
        this->unscheduleAllSelectors();
        this->removeFromParentAndCleanup(true);
    }
};

// ===================================================================================================================================
// Sora ONLINE (v1.78.0, milestone 10): one window for three libraries on the same server as the online configs (server/worker.js, /items)
//   CONFIGS   setup codes: preview what they change, apply after a confirmation, UNDO puts your previous setup back
//   MACROS    macro files (.synca2): downloaded into macros2/online, opened in the Macro panel only when you press OPEN (never played)
//   PROFILES  a level's learned click memory (saved spots + adaptive bonus): imported into that level's memory only when you press IMPORT
// Three views per library: BROWSE (search, author, newest / most downloaded, this version only, pages), DOWNLOADED (on this PC, delete),
// PUBLISH (pick a local one, name it, review, confirm; UNPUBLISH what you published). Every download is checked twice (online_core.hpp,
// and macro_core's full read for macros) before it is saved, and written to a .part file first so a broken download never leaves a file.

namespace fs = std::filesystem;
using synca::online::Kind;

struct OnlineItem {
    std::string id, kind, name, desc, author, mod, level;
    std::vector<std::string> modes;
    int downloads = 0;
    int size = 0;
    int format = 1;
    long long created = 0;
};

struct OnlineLocal {   // DOWNLOADED (from meta/<id>.json) or a PUBLISH source
    std::string id, name, author, desc, mod, level, extra;
    fs::path file;
    std::string code;          // PUBLISH of a config: the setup text
    bool published = false;    // PUBLISH: an entry of "your published" (id + token)
    std::string token;
};

fs::path onlineRoot() {
    return synca::compat::saveDir() / "online";
}

fs::path kindDir(Kind k) {
    // macros live in the macro library's own folder (macros2/online), so the Macro panel and the editor list them like any other
    if (k == Kind::Macro) return synca::compat::saveDir() / "macros2" / "online";
    return onlineRoot() / synca::online::kindFolder(k);
}

void ensureOnlineDirs() {
    std::error_code ec;
    for (auto k : { Kind::Cfg, Kind::Macro, Kind::Profile }) fs::create_directories(kindDir(k), ec);
    fs::create_directories(onlineRoot() / "meta", ec);
    fs::create_directories(onlineRoot() / "cache", ec);
    // a download that was cut (game closed, crash) leaves only a .part in the cache: never a broken file next to the real ones
    for (auto const& e : fs::directory_iterator(onlineRoot() / "cache", ec)) {
        if (e.path().extension() == ".part") fs::remove(e.path(), ec);
    }
}

std::string readFileText(fs::path const& path, size_t limit) {
    std::error_code ec;
    auto size = fs::file_size(path, ec);
    if (ec || size > limit) return {};
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool writeFileAtomic(fs::path const& target, std::string const& text) {
    std::error_code ec;
    auto part = onlineRoot() / "cache" / (target.filename().string() + ".part");
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << text;
        out.flush();
        if (!out.good()) {
            out.close();
            fs::remove(part, ec);
            return false;
        }
    }
    if (readFileText(part, text.size() + 1) != text) {   // read back: what is on the disk is what was downloaded
        fs::remove(part, ec);
        return false;
    }
    fs::rename(part, target, ec);
    if (ec) {
        fs::copy_file(part, target, fs::copy_options::none, ec);
        fs::remove(part, ec);
    }
    return fs::exists(target);
}

// a file name that is not taken yet (never overwrites anything)
fs::path freePath(fs::path const& dir, std::string const& stem, char const* ext) {
    std::error_code ec;
    auto path = dir / (stem + ext);
    for (int i = 2; fs::exists(path, ec) && i < 1000; ++i) path = dir / fmt::format("{} ({}){}", stem, i, ext);
    return path;
}

std::string levelKeyOf(GJGameLevel* level) {
    if (!level) return {};
    int id = level->m_levelID.value();
    if (id > 0) return fmt::format("level_{}", id);
    std::string name = level->m_levelName;
    for (auto& c : name) {
        if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
    }
    return "local_" + name;
}

std::string modVersion() {
    return Mod::get()->getVersion().toVString();
}

std::string majorMinor(std::string v) {
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v = v.substr(1);
    size_t a = v.find('.');
    size_t b = a == std::string::npos ? std::string::npos : v.find('.', a + 1);
    return b == std::string::npos ? v : v.substr(0, b);
}

// what a setup code would change: recognised keys whose value differs, recognised keys already set that way, keys this Synca does not know
struct CfgPreview {
    std::vector<std::string> changed;
    int same = 0;
    std::vector<std::string> unknown;
    std::string applied;   // only the recognised keys (sensitive ones dropped)
};

CfgPreview previewCode(std::string const& code) {
    CfgPreview out;
    std::unordered_map<std::string, std::string> now;
    {
        std::string snap = synca::studioPresetSnapshot();
        size_t pos = 0;
        while (pos < snap.size()) {
            size_t end = snap.find(';', pos);
            if (end == std::string::npos) end = snap.size();
            std::string item = snap.substr(pos, end - pos);
            pos = end + 1;
            size_t eq = item.find('=');
            if (eq != std::string::npos) now[item.substr(0, eq)] = item.substr(eq + 1);
        }
    }
    std::set<std::string> known;
    for (auto const& [key, type] : synca::studioPresetKeys()) known.insert(key);
    std::string text = withoutSensitive(code.size() > 7 ? code.substr(7) : std::string());
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(';', pos);
        if (end == std::string::npos) end = text.size();
        std::string item = text.substr(pos, end - pos);
        pos = end + 1;
        size_t eq = item.find('=');
        if (eq == std::string::npos) continue;
        std::string key = item.substr(0, eq), value = item.substr(eq + 1);
        if (!known.count(key)) {
            out.unknown.push_back(key);
            continue;
        }
        out.applied += item + ";";
        auto found = now.find(key);
        bool differs = found == now.end();
        if (!differs) {
            try {
                differs = std::abs(std::stod(found->second) - std::stod(value)) > 1e-6;
            }
            catch (...) {
                differs = found->second != value;
            }
        }
        if (differs) out.changed.push_back(key);
        else ++out.same;
    }
    return out;
}

std::string joinShort(std::vector<std::string> const& list, size_t most) {
    std::string out;
    for (size_t i = 0; i < list.size() && i < most; ++i) out += (i ? ", " : "") + list[i];
    if (list.size() > most) out += fmt::format(" and {} more", list.size() - most);
    return out;
}

std::string dateText(long long unix) {
    if (unix <= 0) return "?";
    std::time_t t = static_cast<std::time_t>(unix);
    std::tm local {};
    localtime_s(&local, &t);
    return fmt::format("{:04}-{:02}-{:02}", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
}

// the gamemodes a macro uses (its inputs' modes, dual, 2-player): compatibility information for the list
std::vector<std::string> macroModes(synca::mc::Macro const& m) {
    std::set<int> modes;
    for (auto const& e : m.events) modes.insert(e.mode);
    std::vector<std::string> out;
    for (int mode : modes) {
        std::string name = synca::macro::modeName(mode);
        for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        out.push_back(name);
    }
    bool dual = false;
    for (auto const& k : m.markers) dual = dual || (k.kind == synca::mc::MarkerKind::Dual && k.value == 1);
    for (auto const& e : m.events) dual = dual || (e.flags & synca::mc::FLAG_SHARED);
    if (dual) out.push_back("dual");
    if (m.twoPlayer) out.push_back("2player");
    return out;
}

class OnlineWindow : public CCLayerColor {
    enum class View { Browse, Downloaded, Publish };

    Kind m_kind = Kind::Cfg;
    View m_view = View::Browse;
    CCNode* m_panel = nullptr;
    CCNode* m_content = nullptr;
    TextInput* m_searchInput = nullptr;
    TextInput* m_authorInput = nullptr;
    TextInput* m_nameInput = nullptr;
    TextInput* m_descInput = nullptr;
    TextInput* m_serverInput = nullptr;
    std::string m_query, m_author, m_pubName, m_pubDesc;
    std::string m_message;
    bool m_messageBad = false;
    std::vector<OnlineItem> m_items;
    std::vector<OnlineLocal> m_locals;
    int m_page = 0, m_pages = 1, m_total = 0;
    int m_localPage = 0;
    int m_selected = -1;
    bool m_popular = false;
    bool m_thisVersion = false;
    bool m_busy = false;
    bool m_listed = false;
    std::string m_confirm;   // the action that waits for its second press ("apply", "import", "delete", "publish", "report", "unpublish")
    std::function<void()> m_retry;
    // the running download: its progress (0..1, -1 unknown) and the flag CANCEL sets (the answer is then dropped, nothing is saved)
    std::shared_ptr<std::atomic<float>> m_progress;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    CCLayerColor* m_bar = nullptr;
    CCLabelBMFont* m_barText = nullptr;
    float m_barW = 0.f;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

    static constexpr int ROWS = 6;

public:
    static void show() {
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene || scene->getChildByID("synca-online")) return;
        auto* layer = new OnlineWindow();
        if (layer->initWithColor(ccc4(0, 0, 0, 0))) {
            layer->autorelease();
            layer->setID("synca-online");
            scene->addChild(layer, 10000);
            ensureOnlineDirs();
            layer->build();
            if (!serverUrl().empty()) layer->fetch();
            synca::menuBlockInput(true);
        }
        else {
            delete layer;
        }
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 1, true);
    }
    bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }
    void keyBackClicked() override { onClose(nullptr); }

    void onExit() override {
        *m_alive = false;
        if (m_cancel) m_cancel->store(true);
        synca::menuBlockInput(false);
        CCLayerColor::onExit();
    }

    void build() {
        auto win = CCDirector::get()->getWinSize();
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);
        this->runAction(CCFadeTo::create(0.2f, 170));
        m_panel = CCNode::create();
        m_panel->setContentSize({ WIN_W, WIN_H });
        m_panel->ignoreAnchorPointForPosition(false);
        m_panel->setAnchorPoint({ 0.5f, 0.5f });
        m_panel->setPosition({ win.width / 2.f, win.height / 2.f });
        float fit = std::min(1.f, std::min((win.width - 24.f) / WIN_W, (win.height - 24.f) / WIN_H));
        m_panel->setScale(fit);
        this->addChild(m_panel, 1);
        if (!synca::theme::morphInto({ m_panel }, synca::theme::screenRect(m_panel, fit)) && synca::motion::settings.quality > 0 &&
            !synca::motion::settings.reduced) {
            m_panel->setScale(fit * 0.88f);
            m_panel->runAction(CCEaseBackOut::create(CCScaleTo::create(synca::motion::dur(0.36f), fit)));
        }
        if (auto* back = synca::gelPanel(WIN_W, WIN_H, ccc4(30, 12, 42, 252), 18.f)) {
            back->setPosition({ WIN_W / 2.f, WIN_H / 2.f });
            m_panel->addChild(back);
        }
        // v1.79.0 SAKURA GLASS: drifting light in the glass, blossom sprays on two corners (under the header and the rows), stars
        synca::kit::liquidSheen(m_panel, WIN_W, WIN_H, 18.f);
        synca::kit::sakuraCorners(m_panel, WIN_W, WIN_H, 112.f, synca::kit::CORNER_TL | synca::kit::CORNER_BR, 0.3f, 0);
        synca::kit::sparkleStar(m_panel, { WIN_W - 8.f, WIN_H - 6.f }, 26.f, 0.8f, 6);
        synca::kit::kitFrame(m_panel, WIN_W, WIN_H, 2, 4, 4.f, true);   // v1.80.0 the kit's hand-drawn neon frame
        if (auto* band = synca::gelPanel(WIN_W - 24.f, 30.f, ccc4(204, 56, 172, 255), 10.f, false)) {
            band->setPosition({ WIN_W / 2.f, WIN_H - 26.f });
            m_panel->addChild(band, 1);
        }
        text(m_panel, "SORA ONLINE", 28.f, WIN_H - 26.f, 0.62f, { 255, 255, 255 }, 260.f);
        rebuild();
        this->schedule(schedule_selector(OnlineWindow::tickBar));
    }

    // ---- helpers (the CONFIGS window's look) ----
    static CCLabelBMFont* text(CCNode* parent, std::string const& value, float x, float y, float scale, ccColor3B color, float maxWidth = 0.f,
        bool body = false, CCPoint anchor = { 0.f, 0.5f }) {
        if (body) scale *= BODY_SCALE;
        auto* label = synca::trLabel(value, body ? synca::fontBody() : synca::fontDisplay());
        label->setAnchorPoint(anchor);
        label->setScale(scale);
        if (maxWidth > 0.f) label->limitLabelWidth(maxWidth, scale, scale * 0.5f);
        label->setColor(color);
        label->setPosition({ x, y });
        parent->addChild(label, 3);
        return label;
    }

    CCMenuItemSpriteExtra* button(char const* label, float w, float h, bool primary, SEL_MenuHandler handler, int tag, CCPoint at) {
        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        body->ignoreAnchorPointForPosition(false);
        body->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* panel = synca::gelPanel(w, h, primary ? ccc4(204, 56, 172, 255) : ccc4(86, 32, 80, 255), h * 0.36f, false)) {
            panel->setPosition({ w / 2.f, h / 2.f });
            body->addChild(panel);
        }
        auto* title = synca::trLabel(label, synca::fontDisplay());
        title->limitLabelWidth(w - 10.f, std::min(0.46f, h / 50.f), 0.14f);
        title->setPosition({ w / 2.f, h / 2.f + 1.f });
        body->addChild(title, 2);
        auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, handler);
        item->setTag(tag);
        item->setPosition(at);
        synca::motion::Hover::attach(item, 1.05f);
        return item;
    }

    TextInput* input(float width, char const* placeholder, size_t maxChars, std::string const& value, CCPoint at) {
        auto* box = TextInput::create(width, placeholder, "chatFont.fnt");
        box->setMaxCharCount(maxChars);
        box->setFilter(" abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_+.!?()#&'/:,");
        box->setString(value, false);
        box->setPosition(at);
        m_content->addChild(box, 4);
        return box;
    }

    void keepTexts() {
        if (m_searchInput) m_query = m_searchInput->getString();
        if (m_authorInput) m_author = m_authorInput->getString();
        if (m_nameInput) m_pubName = m_nameInput->getString();
        if (m_descInput) m_pubDesc = m_descInput->getString();
    }

    void say(std::string const& text, bool bad = false) {
        m_message = text;
        m_messageBad = bad;
    }

    // ---- layout ----
    void rebuild(bool slide = false) {
        keepTexts();
        if (m_content) m_content->removeFromParentAndCleanup(true);
        m_searchInput = m_authorInput = m_nameInput = m_descInput = m_serverInput = nullptr;
        m_bar = nullptr;
        m_barText = nullptr;
        m_content = CCNode::create();
        m_content->setContentSize({ WIN_W, WIN_H });
        m_panel->addChild(m_content, 2);
        // the category / view change: the page slides in (motion settings respected)
        if (slide && synca::motion::settings.quality > 0 && !synca::motion::settings.reduced) {
            m_content->setPositionX(22.f);
            m_content->runAction(CCEaseExponentialOut::create(CCMoveTo::create(synca::motion::dur(0.28f), { 0.f, 0.f })));
        }
        auto* menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_content->addChild(menu, 5);
        menu->addChild(button("X", 30.f, 24.f, false, menu_selector(OnlineWindow::onClose), 0, { WIN_W - 36.f, WIN_H - 26.f }));
        static constexpr char const* KINDS[3] = { "CONFIGS", "MACROS", "PROFILES" };
        for (int i = 0; i < 3; ++i) {
            menu->addChild(button(KINDS[i], 90.f, 24.f, static_cast<int>(m_kind) == i, menu_selector(OnlineWindow::onKind), i, { 66.f + 94.f * i, WIN_H - 62.f }));
        }
        static constexpr char const* VIEWS[3] = { "BROWSE", "DOWNLOADED", "PUBLISH" };
        static constexpr float VX[3] = { 356.f, 452.f, 548.f };
        for (int i = 0; i < 3; ++i) {
            menu->addChild(button(VIEWS[i], 90.f, 24.f, static_cast<int>(m_view) == i, menu_selector(OnlineWindow::onView), i, { VX[i], WIN_H - 62.f }));
        }
        if (m_view == View::Browse) buildBrowse(menu);
        else if (m_view == View::Downloaded) buildDownloaded(menu);
        else buildPublish(menu);
        if (m_busy && m_progress) buildBar(menu);
        if (!m_message.empty()) {
            text(m_content, m_message, 24.f, 20.f, 0.21f, m_messageBad ? ccColor3B { 255, 150, 150 } : ccColor3B { 255, 214, 150 }, m_retry ? 470.f : 552.f, true);
        }
        if (m_retry && !m_busy) menu->addChild(button("RETRY", 64.f, 22.f, true, menu_selector(OnlineWindow::onRetry), 0, { WIN_W - 50.f, 20.f }));
    }

    bool needServer(CCMenu* menu) {
        if (!serverUrl().empty()) return false;
        float y = WIN_H - 104.f;
        text(m_content, "SORA ONLINE NEEDS A SERVER", 24.f, y, 0.4f, { 255, 190, 235 });
        std::string help = "The online library lives on a small server you run yourself (one free Cloudflare Worker, steps in server/README.md). "
                           "Paste its address below and press SAVE. DOWNLOADED works without it.";
        text(m_content, synca::wrapText(synca::fontBody(), help, 0.26f * BODY_SCALE, WIN_W - 56.f), 28.f, y - 22.f, 0.26f, { 230, 210, 230 }, 0.f, true, { 0.f, 1.f });
        text(m_content, "SERVER", 24.f, 60.f, 0.26f, { 255, 190, 235 });
        m_serverInput = input(330.f, "https://sora-configs.manguste066.workers.dev", 120, "", { 270.f, 60.f });
        menu->addChild(button("SAVE", 64.f, 24.f, true, menu_selector(OnlineWindow::onSaveServer), 0, { 482.f, 60.f }));
        return true;
    }

    // ---- BROWSE ----
    void buildBrowse(CCMenu* menu) {
        if (needServer(menu)) return;
        float y = WIN_H - 100.f;
        m_searchInput = input(150.f, m_kind == Kind::Cfg ? "name" : "name or level", 40, m_query, { 95.f, y });
        m_authorInput = input(100.f, "author", 24, m_author, { 230.f, y });
        menu->addChild(button("SEARCH", 62.f, 26.f, true, menu_selector(OnlineWindow::onSearch), 0, { 318.f, y }));
        menu->addChild(button(m_popular ? "MOST DOWNLOADED" : "NEWEST", 96.f, 26.f, false, menu_selector(OnlineWindow::onSort), 0, { 404.f, y }));
        menu->addChild(button(m_thisVersion ? "THIS VERSION" : "ALL VERSIONS", 92.f, 26.f, m_thisVersion, menu_selector(OnlineWindow::onVersionFilter), 0,
            { 504.f, y }));
        float top = y - 26.f;
        for (int row = 0; row < ROWS && row < static_cast<int>(m_items.size()); ++row) {
            auto const& item = m_items[static_cast<size_t>(row)];
            std::string sub = fmt::format("by {}   {} downloads", item.author, item.downloads);
            if (!item.level.empty()) sub += "   " + item.level;
            menu->addChild(rowItem(item.name, sub, row, top - 16.f - row * 31.f, row == m_selected));
        }
        if (m_items.empty()) {
            std::string line = m_busy ? "Loading..." : (m_listed ? "Nothing found." : "Press SEARCH to load the list.");
            text(m_content, line, 24.f, top - 20.f, 0.28f, { 215, 190, 215 }, 320.f, true);
        }
        if (m_pages > 1) pager(menu, m_page, m_pages, fmt::format("({} in all)", m_total));
        if (m_selected >= 0 && m_selected < static_cast<int>(m_items.size())) browseDetail(menu, m_items[static_cast<size_t>(m_selected)], top);
    }

    CCMenuItemSpriteExtra* rowItem(std::string const& title, std::string const& sub, int tag, float cy, bool picked) {
        auto* body = CCNode::create();
        body->setContentSize({ 330.f, 28.f });
        body->ignoreAnchorPointForPosition(false);
        body->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* plate = synca::gelPanel(330.f, 28.f, picked ? ccc4(176, 52, 150, 255) : ccc4(58, 24, 62, 255), 8.f, false)) {
            plate->setPosition({ 165.f, 14.f });
            body->addChild(plate);
        }
        text(body, title, 10.f, 18.f, 0.32f, { 255, 255, 255 }, 300.f);
        text(body, sub, 10.f, 7.f, 0.16f, { 220, 196, 220 }, 306.f, true);
        auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(OnlineWindow::onPick));
        item->setTag(tag);
        item->setPosition({ 180.f, cy });
        return item;
    }

    void pager(CCMenu* menu, int page, int pages, std::string const& extra) {
        menu->addChild(button("<", 28.f, 20.f, false, menu_selector(OnlineWindow::onPage), -1, { 120.f, 56.f }));
        menu->addChild(button(">", 28.f, 20.f, false, menu_selector(OnlineWindow::onPage), 1, { 240.f, 56.f }));
        text(m_content, fmt::format("page {}/{} {}", page + 1, pages, extra), 180.f, 56.f, 0.24f, { 255, 255, 255 }, 84.f, true, { 0.5f, 0.5f });
    }

    CCNode* detailPlate(float top) {
        if (auto* plate = synca::gelPanel(236.f, 214.f, ccc4(46, 20, 58, 255), 10.f, false)) {
            plate->setPosition({ 474.f, top - 107.f });
            m_content->addChild(plate, 1);
            return plate;
        }
        return nullptr;
    }

    // why an item cannot be used by this Synca (empty = it can)
    std::string incompatible(OnlineItem const& item) const {
        if (m_kind == Kind::Macro && item.format != synca::mc::FORMAT_VERSION) return fmt::format("macro format {}, this Sora reads format {}", item.format, synca::mc::FORMAT_VERSION);
        if (m_kind == Kind::Profile && item.format != synca::online::PROFILE_FORMAT) return fmt::format("profile format {}, this Sora reads format {}", item.format, synca::online::PROFILE_FORMAT);
        if (m_kind == Kind::Cfg && item.format != 1) return "a setup code of another format";
        if (static_cast<size_t>(std::max(0, item.size)) > synca::online::maxSize(m_kind)) return "larger than Sora accepts";
        return {};
    }

    void browseDetail(CCMenu* menu, OnlineItem const& item, float top) {
        detailPlate(top);
        float x = 364.f, y = top - 14.f;
        text(m_content, item.name, x, y, 0.34f, { 255, 255, 255 }, 220.f);
        text(m_content, fmt::format("by {}   published {}", item.author, dateText(item.created)), x, y - 18.f, 0.17f, { 215, 190, 215 }, 220.f, true);
        std::string why = incompatible(item);
        bool sameLine = !item.mod.empty() && majorMinor(item.mod) == majorMinor(modVersion());
        std::string compat = !why.empty() ? "NOT COMPATIBLE: " + why
            : (item.mod.empty() ? "Sora version not given" : (sameLine ? "made with " + item.mod + " (this version)" : "made with Sora " + item.mod));
        text(m_content, compat, x, y - 34.f, 0.17f, why.empty() ? ccColor3B { 170, 255, 200 } : ccColor3B { 255, 150, 150 }, 220.f, true);
        std::string facts = fmt::format("{:.1f} KB   {} downloads", item.size / 1024.0, item.downloads);
        if (!item.level.empty()) facts += "   level " + item.level;
        text(m_content, facts, x, y - 48.f, 0.17f, { 230, 210, 230 }, 220.f, true);
        if (!item.modes.empty()) text(m_content, "modes: " + joinShort(item.modes, 9), x, y - 62.f, 0.17f, { 230, 210, 230 }, 220.f, true);
        auto* desc = text(m_content, item.desc.empty() ? "(no description)" : synca::wrapText(synca::fontBody(), item.desc, 0.2f * BODY_SCALE, 214.f), x, y - 76.f,
            0.2f, { 230, 210, 230 }, 0.f, true, { 0.f, 1.f });
        desc->limitLabelWidth(216.f, desc->getScale(), desc->getScale() * 0.6f);
        float by = top - 196.f;
        if (m_busy) {
            menu->addChild(button("CANCEL", 80.f, 24.f, false, menu_selector(OnlineWindow::onCancel), 0, { 414.f, by }));
            return;
        }
        bool have = fs::exists(onlineRoot() / "meta" / (item.id + ".json"));
        if (have) menu->addChild(button("DOWNLOADED", 92.f, 24.f, false, menu_selector(OnlineWindow::onShowDownloaded), 0, { 418.f, by }));
        else if (why.empty()) menu->addChild(button("DOWNLOAD", 92.f, 24.f, true, menu_selector(OnlineWindow::onDownload), 0, { 418.f, by }));
        bool mine = !tokenOf(item.id).empty();
        if (mine) {
            menu->addChild(button(m_confirm == "unpublish" ? "SURE?" : "UNPUBLISH", 74.f, 24.f, m_confirm == "unpublish", menu_selector(OnlineWindow::onUnpublish), 0,
                { 512.f, by }));
        }
        else {
            menu->addChild(button(m_confirm == "report" ? "REPORT IT?" : "REPORT", 74.f, 24.f, m_confirm == "report", menu_selector(OnlineWindow::onReport), 0, { 512.f, by }));
        }
    }

    // ---- DOWNLOADED ----
    void loadDownloaded() {
        m_locals.clear();
        std::error_code ec;
        for (auto const& e : fs::directory_iterator(onlineRoot() / "meta", ec)) {
            if (e.path().extension() != ".json") continue;
            auto parsed = matjson::parse(readFileText(e.path(), 64 * 1024));
            if (!parsed || !parsed.unwrap().isObject()) continue;
            auto const& j = parsed.unwrap();
            if (j["kind"].asString().unwrapOr("") != synca::online::kindKey(m_kind)) continue;
            OnlineLocal l;
            l.id = j["id"].asString().unwrapOr("");
            l.name = j["name"].asString().unwrapOr("?");
            l.author = j["author"].asString().unwrapOr("?");
            l.desc = j["desc"].asString().unwrapOr("");
            l.mod = j["mod"].asString().unwrapOr("");
            l.level = j["level"].asString().unwrapOr("");
            l.file = kindDir(m_kind) / j["file"].asString().unwrapOr("");
            // a file the player deleted by hand: its record goes too
            if (!synca::online::validId(l.id) || !fs::exists(l.file, ec)) {
                fs::remove(e.path(), ec);
                continue;
            }
            m_locals.push_back(std::move(l));
        }
        std::sort(m_locals.begin(), m_locals.end(), [](auto const& a, auto const& b) { return a.name < b.name; });
    }

    void buildDownloaded(CCMenu* menu) {
        float top = WIN_H - 100.f;
        text(m_content, fmt::format("On this PC ({})", kindDir(m_kind).filename().string() == "online" ? "macros2/online" : std::string("online/") + synca::online::kindFolder(m_kind)),
            24.f, top + 8.f, 0.24f, { 255, 190, 235 }, 320.f);
        localList(menu, top);
        if (m_locals.empty()) {
            text(m_content, "Nothing downloaded yet. Find something in BROWSE and press DOWNLOAD.", 24.f, top - 30.f, 0.26f, { 215, 190, 215 }, 320.f, true);
            return;
        }
        if (m_selected < 0 || m_selected >= static_cast<int>(m_locals.size())) return;
        auto const& l = m_locals[static_cast<size_t>(m_selected)];
        detailPlate(top);
        float x = 364.f, y = top - 14.f;
        text(m_content, l.name, x, y, 0.34f, { 255, 255, 255 }, 220.f);
        text(m_content, "by " + l.author + (l.mod.empty() ? "" : "   Sora " + l.mod), x, y - 18.f, 0.17f, { 215, 190, 215 }, 220.f, true);
        text(m_content, l.file.filename().string(), x, y - 32.f, 0.16f, { 200, 180, 200 }, 220.f, true);
        float by = top - 196.f;
        if (m_kind == Kind::Cfg) {
            std::string code = readFileText(l.file, synca::online::MAX_CFG);
            auto p = previewCode(code);
            std::string what = fmt::format("changes {} setting{}, {} already the same", p.changed.size(), p.changed.size() == 1 ? "" : "s", p.same);
            text(m_content, what, x, y - 50.f, 0.18f, { 230, 210, 230 }, 220.f, true);
            if (!p.changed.empty()) {
                auto* list = text(m_content, synca::wrapText(synca::fontBody(), joinShort(p.changed, 10), 0.17f * BODY_SCALE, 214.f), x, y - 64.f, 0.17f,
                    { 200, 230, 255 }, 0.f, true, { 0.f, 1.f });
                list->limitLabelWidth(216.f, list->getScale(), list->getScale() * 0.6f);
            }
            if (!p.unknown.empty()) {
                text(m_content, fmt::format("{} unknown setting{} will be skipped", p.unknown.size(), p.unknown.size() == 1 ? "" : "s"), x, y - 140.f, 0.17f,
                    { 255, 200, 150 }, 220.f, true);
            }
            menu->addChild(button(m_confirm == "apply" ? "CONFIRM APPLY" : "APPLY", 96.f, 24.f, true, menu_selector(OnlineWindow::onUse), 0, { 414.f, by }));
            if (Mod::get()->getSavedValue<std::string>("online-cfg-before", "").size() > 0) {
                menu->addChild(button("UNDO", 56.f, 24.f, false, menu_selector(OnlineWindow::onUndoCfg), 0, { 494.f, by }));
            }
        }
        else if (m_kind == Kind::Macro) {
            text(m_content, synca::wrapText(synca::fontBody(), "OPEN loads it in the Macro panel. It never plays by itself: press PLAY there when you want.",
                0.18f * BODY_SCALE, 214.f), x, y - 50.f, 0.18f, { 230, 210, 230 }, 0.f, true, { 0.f, 1.f });
            if (!l.level.empty()) text(m_content, "level " + l.level, x, y - 110.f, 0.17f, { 200, 230, 255 }, 220.f, true);
            menu->addChild(button("OPEN", 80.f, 24.f, true, menu_selector(OnlineWindow::onUse), 0, { 414.f, by }));
        }
        else {
            std::string err;
            auto prof = synca::online::readProfile(readFileText(l.file, synca::online::MAX_PROFILE), err);
            std::string what = prof ? fmt::format("{} learned spots for {}{}", prof->spots.size(), prof->levelName.empty() ? prof->key : prof->levelName,
                                          prof->adaptive.empty() ? "" : " + adaptive bonus")
                                    : "BROKEN: " + err;
            text(m_content, synca::wrapText(synca::fontBody(), what, 0.18f * BODY_SCALE, 214.f), x, y - 50.f, 0.18f, prof ? ccColor3B { 230, 210, 230 } : ccColor3B { 255, 150, 150 },
                0.f, true, { 0.f, 1.f });
            if (prof) {
                bool has = fs::exists(synca::compat::saveDir() / "memory" / (prof->key + "_v3.txt"));
                text(m_content, synca::wrapText(synca::fontBody(), has ? "IMPORT replaces what Sora learned on that level (a copy of yours is kept)." : "IMPORT gives that level this memory. Nothing is switched on.",
                    0.17f * BODY_SCALE, 214.f), x, y - 100.f, 0.17f, { 200, 230, 255 }, 0.f, true, { 0.f, 1.f });
                menu->addChild(button(m_confirm == "import" ? "CONFIRM IMPORT" : "IMPORT", 100.f, 24.f, true, menu_selector(OnlineWindow::onUse), 0, { 418.f, by }));
            }
        }
        menu->addChild(button(m_confirm == "delete" ? "DELETE IT?" : "DELETE", 70.f, 24.f, m_confirm == "delete", menu_selector(OnlineWindow::onDeleteLocal), 0,
            { 554.f, by }));
    }

    void localList(CCMenu* menu, float top) {
        int total = static_cast<int>(m_locals.size());
        int pages = std::max(1, (total + ROWS - 1) / ROWS);
        m_localPage = std::clamp(m_localPage, 0, pages - 1);
        for (int row = 0; row < ROWS; ++row) {
            int index = m_localPage * ROWS + row;
            if (index >= total) break;
            auto const& l = m_locals[static_cast<size_t>(index)];
            std::string sub = l.published ? "published: UNPUBLISH removes it from the server" : (l.extra.empty() ? (l.author.empty() ? l.desc : "by " + l.author) : l.extra);
            menu->addChild(rowItem((l.published ? "ONLINE  " : "") + l.name, sub, index, top - 16.f - row * 31.f, index == m_selected));
        }
        if (pages > 1) pager(menu, m_localPage, pages, "");
    }

    // ---- PUBLISH ----
    void loadSources() {
        m_locals.clear();
        std::error_code ec;
        if (m_kind == Kind::Cfg) {
            OnlineLocal now;
            now.name = "Your current setup";
            now.extra = "everything Studio has set now";
            now.code = "synca1;" + synca::studioPresetSnapshot();
            m_locals.push_back(std::move(now));
            for (auto const& c : loadLocal()) {
                OnlineLocal l;
                l.name = c.name;
                l.desc = c.desc;
                l.extra = "saved in CONFIGS";
                l.code = c.code;
                m_locals.push_back(std::move(l));
            }
        }
        else if (m_kind == Kind::Macro) {
            for (auto const& path : synca::mc::library()) {
                OnlineLocal l;
                l.name = path.stem().string();
                l.file = path;
                l.extra = path.parent_path().filename().string() == "autosave" ? "autosave" : (path.parent_path().filename().string() == "online" ? "downloaded" : "your macro");
                m_locals.push_back(std::move(l));
            }
        }
        else {
            for (auto const& e : fs::directory_iterator(synca::compat::saveDir() / "memory", ec)) {
                std::string name = e.path().filename().string();
                if (name.size() <= 7 || name.substr(name.size() - 7) != "_v3.txt") continue;
                std::string key = name.substr(0, name.size() - 7);
                if (!synca::online::validKey(key)) continue;
                OnlineLocal l;
                l.name = key.rfind("local_", 0) == 0 ? key.substr(6) : key;
                l.level = key;
                l.file = e.path();
                l.extra = "what Sora learned on this level";
                m_locals.push_back(std::move(l));
            }
        }
        // what you published of this kind: UNPUBLISH
        auto pub = published();
        for (size_t i = 0; i < pub.size(); ++i) {
            auto const& j = pub[i];
            if (j["kind"].asString().unwrapOr("") != synca::online::kindKey(m_kind)) continue;
            OnlineLocal l;
            l.published = true;
            l.id = j["id"].asString().unwrapOr("");
            l.name = j["name"].asString().unwrapOr("?");
            l.token = j["token"].asString().unwrapOr("");
            if (synca::online::validId(l.id)) m_locals.push_back(std::move(l));
        }
    }

    void buildPublish(CCMenu* menu) {
        if (needServer(menu)) return;
        float top = WIN_H - 100.f;
        text(m_content, "Pick what to publish", 24.f, top + 8.f, 0.24f, { 255, 190, 235 }, 320.f);
        localList(menu, top);
        if (m_locals.empty()) {
            text(m_content, "Nothing of this kind on this PC yet.", 24.f, top - 30.f, 0.26f, { 215, 190, 215 }, 320.f, true);
            return;
        }
        if (m_selected < 0 || m_selected >= static_cast<int>(m_locals.size())) return;
        auto const& l = m_locals[static_cast<size_t>(m_selected)];
        detailPlate(top);
        float x = 364.f, y = top - 14.f, by = top - 196.f;
        if (l.published) {
            text(m_content, l.name, x, y, 0.34f, { 255, 255, 255 }, 220.f);
            text(m_content, synca::wrapText(synca::fontBody(), "You published this. UNPUBLISH removes it from the server; copies others downloaded stay theirs.",
                0.18f * BODY_SCALE, 214.f), x, y - 22.f, 0.18f, { 230, 210, 230 }, 0.f, true, { 0.f, 1.f });
            menu->addChild(button(m_confirm == "unpublish" ? "SURE?" : "UNPUBLISH", 90.f, 24.f, m_confirm == "unpublish", menu_selector(OnlineWindow::onUnpublish), 0,
                { 418.f, by }));
            return;
        }
        text(m_content, "NAME", x, y, 0.22f, { 255, 190, 235 });
        if (m_pubName.empty()) m_pubName = l.name.substr(0, 40);
        m_nameInput = input(160.f, "name (2+ letters)", 40, m_pubName, { 498.f, y });
        text(m_content, "ABOUT", x, y - 30.f, 0.22f, { 255, 190, 235 });
        m_descInput = input(160.f, "description", 200, m_pubDesc, { 498.f, y - 30.f });
        // the review: exactly what is sent
        std::string review = reviewOf(l);
        text(m_content, synca::wrapText(synca::fontBody(), review, 0.17f * BODY_SCALE, 214.f), x, y - 52.f, 0.17f, { 230, 210, 230 }, 0.f, true, { 0.f, 1.f });
        text(m_content, synca::wrapText(synca::fontBody(), "Sent: the name, the description, your game name and this content. Nothing else.", 0.15f * BODY_SCALE, 214.f),
            x, y - 150.f, 0.15f, { 200, 180, 200 }, 0.f, true, { 0.f, 1.f });
        if (m_busy) return;
        menu->addChild(button(m_confirm == "publish" ? "CONFIRM PUBLISH" : "PUBLISH", 110.f, 24.f, true, menu_selector(OnlineWindow::onPublish), 0, { 424.f, by }));
    }

    // what PUBLISH would send for `l` and whether it is valid (content, modes, level); the review text, or the reason it cannot go
    struct Outgoing {
        bool ok = false;
        std::string content, level, error;
        std::vector<std::string> modes;
    };

    Outgoing outgoing(OnlineLocal const& l) const {
        Outgoing out;
        std::string err;
        if (m_kind == Kind::Cfg) {
            out.content = l.code;
            out.ok = synca::online::checkCfg(out.content, err);
        }
        else if (m_kind == Kind::Macro) {
            out.content = readFileText(l.file, synca::online::MAX_MACRO);
            if (synca::online::checkMacroText(out.content, err)) {
                auto m = synca::mc::read(out.content, err);
                if (m) {
                    out.ok = !m->events.empty();
                    if (!out.ok) err = "the macro has no inputs";
                    out.modes = macroModes(*m);
                    out.level = fmt::format("{} {}", m->levelId, m->levelName);
                }
            }
            else if (out.content.empty()) {
                err = "the file is missing or larger than 1.9 MB";
            }
        }
        else {
            synca::online::Profile p;
            p.key = l.level;
            if (l.level.rfind("level_", 0) == 0) {
                try {
                    p.levelId = std::stoi(l.level.substr(6));
                }
                catch (...) {
                }
            }
            p.levelName = l.name;
            std::ifstream in(l.file);
            std::string line;
            while (std::getline(in, line) && p.spots.size() < synca::online::MAX_PROFILE_ROWS) {
                std::istringstream fields(line);
                synca::online::SpotRow s;
                if (fields >> s.slice >> s.ok >> s.bad >> s.deaths >> s.delaySum) {
                    fields >> s.last >> s.broken;
                    p.spots.push_back(s);
                }
            }
            std::string adapt = Mod::get()->getSavedValue<std::string>("adaptive2-" + l.level, "");
            size_t pos = 0;
            while (pos < adapt.size()) {
                size_t end = adapt.find(',', pos);
                if (end == std::string::npos) break;
                try {
                    p.adaptive.push_back(std::clamp(std::stoi(adapt.substr(pos, end - pos)), 0, 32));
                }
                catch (...) {
                    p.adaptive.push_back(0);
                }
                pos = end + 1;
            }
            out.content = synca::online::writeProfile(p);
            out.level = p.levelId > 0 ? std::to_string(p.levelId) + " " + p.levelName : p.levelName;
            // the written text must read back (what others get is what was checked here)
            out.ok = synca::online::readProfile(out.content, err).has_value() && !p.spots.empty();
            if (out.ok == false && err.empty()) err = "nothing learned on this level yet";
        }
        out.error = err;
        return out;
    }

    std::string reviewOf(OnlineLocal const& l) const {
        auto o = outgoing(l);
        if (!o.ok) return "CANNOT PUBLISH: " + (o.error.empty() ? std::string("not valid") : o.error);
        std::string text = fmt::format("{:.1f} KB, Sora {}", o.content.size() / 1024.0, modVersion());
        if (!o.level.empty()) text += ", level " + o.level;
        if (!o.modes.empty()) text += ", modes: " + joinShort(o.modes, 9);
        if (m_kind == Kind::Cfg) text += ", settings only (\"assists in normal runs\" is never shared)";
        return text;
    }

    // ---- the bar ----
    void buildBar(CCMenu* menu) {
        (void)menu;
        m_barW = 300.f;
        if (auto* back = synca::gelPanel(m_barW + 6.f, 12.f, ccc4(58, 24, 62, 255), 6.f, false)) {
            back->setPosition({ 180.f, 40.f });
            m_content->addChild(back, 6);
        }
        m_bar = CCLayerColor::create(ccc4(255, 110, 210, 255), m_barW, 6.f);
        m_bar->setPosition({ 180.f - m_barW / 2.f, 37.f });
        m_bar->setScaleX(0.02f);
        m_bar->ignoreAnchorPointForPosition(false);
        m_bar->setAnchorPoint({ 0.f, 0.f });
        m_content->addChild(m_bar, 7);
        m_barText = text(m_content, "", 340.f, 40.f, 0.18f, { 255, 220, 245 }, 120.f, true);
    }

    void tickBar(float) {
        if (!m_bar || !m_progress) return;
        float p = m_progress->load();
        if (p >= 0.f) {
            m_bar->setScaleX(std::clamp(p, 0.02f, 1.f));
            if (m_barText) m_barText->setString(fmt::format("{:.0f}%", p * 100.f).c_str());
        }
        else {   // the size is not known yet: a bar that sweeps
            static float t = 0.f;
            t += 0.02f;
            m_bar->setScaleX(0.1f + 0.4f * (0.5f + 0.5f * std::sin(t * 3.f)));
            if (m_barText) m_barText->setString("...");
        }
    }

    // ---- actions ----
    void onKind(CCObject* sender) {
        Kind k = static_cast<Kind>(std::clamp(sender->getTag(), 0, 2));
        if (k == m_kind || m_busy) return;
        m_kind = k;
        resetSelection();
        enterView(true);
    }

    void onView(CCObject* sender) {
        View v = static_cast<View>(std::clamp(sender->getTag(), 0, 2));
        if (v == m_view || m_busy) return;
        m_view = v;
        resetSelection();
        enterView(true);
    }

    void onShowDownloaded(CCObject*) {
        m_view = View::Downloaded;
        resetSelection();
        enterView(true);
    }

    void resetSelection() {
        m_selected = -1;
        m_confirm.clear();
        m_retry = nullptr;
        m_message.clear();
        m_items.clear();
        m_locals.clear();
        m_page = m_localPage = 0;
        m_pages = 1;
        m_pubName.clear();
        m_pubDesc.clear();
    }

    void enterView(bool slide) {
        if (m_view == View::Downloaded) loadDownloaded();
        else if (m_view == View::Publish) loadSources();
        rebuild(slide);
        if (m_view == View::Browse && !serverUrl().empty()) fetch();
    }

    void onPick(CCObject* sender) {
        if (m_busy) return;
        m_selected = sender->getTag();
        m_confirm.clear();
        m_pubName.clear();
        m_pubDesc.clear();
        rebuild();
    }

    void onPage(CCObject* sender) {
        if (m_busy) return;
        if (m_view == View::Browse) {
            int next = std::clamp(m_page + sender->getTag(), 0, std::max(0, m_pages - 1));
            if (next == m_page) return;
            m_page = next;
            fetch();
        }
        else {
            m_localPage += sender->getTag();
            m_selected = -1;
            rebuild();
        }
    }

    void onSearch(CCObject*) {
        keepTexts();
        m_page = 0;
        fetch();
    }

    void onSort(CCObject*) {
        m_popular = !m_popular;
        m_page = 0;
        keepTexts();
        fetch();
    }

    void onVersionFilter(CCObject*) {
        m_thisVersion = !m_thisVersion;
        m_page = 0;
        keepTexts();
        fetch();
    }

    void onRetry(CCObject*) {
        auto again = m_retry;
        m_retry = nullptr;
        if (again) again();
    }

    void onSaveServer(CCObject*) {
        if (!m_serverInput) return;
        Mod::get()->setSettingValue<std::string>("online-configs-url", std::string(m_serverInput->getString()));
        say(serverUrl().empty() ? "Server cleared" : "Server saved");
        enterView(false);
    }

    void onCancel(CCObject*) {
        if (m_cancel) m_cancel->store(true);
        m_busy = false;
        m_progress.reset();
        say("Cancelled: nothing was saved.");
        rebuild();
    }

    void fetch() {
        if (m_busy || serverUrl().empty()) return;
        m_busy = true;
        m_selected = -1;
        m_confirm.clear();
        m_retry = nullptr;
        say("Loading...");
        rebuild();
        std::string path = fmt::format("/items?kind={}&sort={}&page={}&q={}&author={}", synca::online::kindKey(m_kind), m_popular ? "popular" : "new", m_page,
            urlEncode(m_query), urlEncode(m_author));
        if (m_thisVersion) path += "&mod=" + urlEncode(majorMinor(modVersion()));
        Kind asked = m_kind;
        request("GET", path, nullptr, "", false, [this, asked](Reply reply) {
            m_busy = false;
            m_listed = true;
            m_items.clear();
            if (asked != m_kind || m_view != View::Browse) return;
            if (!reply.ok || !reply.json.isObject() || !reply.json["items"].isArray()) {
                say(reply.error.empty() ? "The server answered something Sora does not understand." : reply.error, true);
                m_retry = [this] { fetch(); };
                rebuild();
                return;
            }
            m_message.clear();
            auto const& list = reply.json["items"];
            for (size_t i = 0; i < list.size() && i < 50; ++i) {
                auto const& j = list[i];
                OnlineItem it;
                it.id = j["id"].asString().unwrapOr("");
                it.kind = j["kind"].asString().unwrapOr("");
                it.name = j["name"].asString().unwrapOr("").substr(0, 40);
                it.desc = j["desc"].asString().unwrapOr("").substr(0, 200);
                it.author = j["author"].asString().unwrapOr("?").substr(0, 24);
                it.mod = j["mod"].asString().unwrapOr("").substr(0, 16);
                it.level = j["level"].asString().unwrapOr("").substr(0, 60);
                it.downloads = static_cast<int>(j["downloads"].asInt().unwrapOr(0));
                it.size = static_cast<int>(j["size"].asInt().unwrapOr(0));
                it.format = static_cast<int>(j["format"].asInt().unwrapOr(1));
                it.created = j["created"].asInt().unwrapOr(0);
                if (j["modes"].isArray()) {
                    for (size_t k = 0; k < j["modes"].size() && k < 12; ++k) it.modes.push_back(j["modes"][k].asString().unwrapOr("").substr(0, 12));
                }
                // only what was asked for, with an id the server could have made
                if (synca::online::validId(it.id) && it.kind == synca::online::kindKey(m_kind)) m_items.push_back(std::move(it));
            }
            m_pages = std::max(1, static_cast<int>(reply.json["pages"].asInt().unwrapOr(1)));
            m_total = static_cast<int>(reply.json["total"].asInt().unwrapOr(static_cast<int64_t>(m_items.size())));
            rebuild();
        });
    }

    OnlineItem const* pickedItem() const {
        return m_selected >= 0 && m_selected < static_cast<int>(m_items.size()) ? &m_items[static_cast<size_t>(m_selected)] : nullptr;
    }

    OnlineLocal const* pickedLocal() const {
        return m_selected >= 0 && m_selected < static_cast<int>(m_locals.size()) ? &m_locals[static_cast<size_t>(m_selected)] : nullptr;
    }

    void onDownload(CCObject*) {
        auto const* picked = pickedItem();
        if (!picked || m_busy) return;
        OnlineItem item = *picked;
        if (auto why = incompatible(item); !why.empty()) {
            say("Not downloaded: " + why, true);
            rebuild();
            return;
        }
        if (fs::exists(onlineRoot() / "meta" / (item.id + ".json"))) {
            say("Already downloaded: it is in DOWNLOADED.");
            rebuild();
            return;
        }
        m_busy = true;
        m_retry = nullptr;
        say(fmt::format("Downloading {} ({:.1f} KB)...", item.name, item.size / 1024.0));
        m_progress = std::make_shared<std::atomic<float>>(-1.f);
        m_cancel = std::make_shared<std::atomic<bool>>(false);
        rebuild();
        Kind kind = m_kind;
        request("GET", fmt::format("/items/{}?dl=1", item.id), nullptr, "", true, [this, item, kind](Reply reply) {
            m_busy = false;
            m_progress.reset();
            if (!reply.ok || !reply.json.isObject()) {
                say(reply.error.empty() ? "Download failed." : reply.error, true);
                m_retry = [this] { onDownload(nullptr); };
                rebuild();
                return;
            }
            std::string error;
            if (!store(kind, item, reply.json, error)) {
                say("Not saved: " + error, true);
                rebuild();
                return;
            }
            for (auto& it : m_items) {
                if (it.id == item.id) ++it.downloads;
            }
            say(fmt::format("Downloaded {}. It is in DOWNLOADED: nothing was {} yet.", item.name,
                kind == Kind::Cfg ? "applied" : (kind == Kind::Macro ? "opened or played" : "imported")));
            rebuild();
        });
    }

    // the downloaded answer, checked before anything touches the disk; then the file (via a .part) and its record
    bool store(Kind kind, OnlineItem const& item, matjson::Value const& j, std::string& error) {
        std::string content = j["content"].asString().unwrapOr("");
        if (j["id"].asString().unwrapOr("") != item.id || j["kind"].asString().unwrapOr("") != synca::online::kindKey(kind)) {
            error = "the server sent another item";
            return false;
        }
        if (content.empty() || content.size() > synca::online::maxSize(kind)) {
            error = "the content is empty or too large";
            return false;
        }
        if (item.size > 0 && static_cast<int>(content.size()) != item.size) {
            error = "the content is not the size the list said (damaged on the way?)";
            return false;
        }
        if (kind == Kind::Cfg && !synca::online::checkCfg(content, error)) return false;
        if (kind == Kind::Macro) {
            if (!synca::online::checkMacroText(content, error)) return false;
            if (!synca::mc::read(content, error)) return false;   // the full read: every line of the macro
        }
        if (kind == Kind::Profile && !synca::online::readProfile(content, error)) return false;
        auto stem = synca::online::safeFileName(item.name) + "-" + item.id.substr(0, 6);
        auto path = freePath(kindDir(kind), stem, synca::online::kindExtension(kind));
        if (!writeFileAtomic(path, content)) {
            error = "the file could not be written (disk full or no access?)";
            return false;
        }
        auto meta = matjson::Value::object();
        meta["id"] = item.id;
        meta["kind"] = std::string(synca::online::kindKey(kind));
        meta["name"] = item.name;
        meta["author"] = item.author;
        meta["desc"] = item.desc;
        meta["mod"] = item.mod;
        meta["level"] = item.level;
        meta["file"] = path.filename().string();
        meta["downloaded"] = static_cast<int64_t>(std::time(nullptr));
        std::ofstream out(onlineRoot() / "meta" / (item.id + ".json"), std::ios::binary | std::ios::trunc);
        out << meta.dump();
        return true;
    }

    // APPLY (config), OPEN (macro), IMPORT (profile)
    void onUse(CCObject*) {
        auto const* l = pickedLocal();
        if (!l || m_busy) return;
        if (m_kind == Kind::Cfg) {
            if (m_confirm != "apply") {
                m_confirm = "apply";
                say("Press CONFIRM APPLY to change these settings. UNDO puts your current setup back.");
                rebuild();
                return;
            }
            m_confirm.clear();
            std::string code = readFileText(l->file, synca::online::MAX_CFG);
            std::string err;
            if (!synca::online::checkCfg(code, err)) {
                say("Not applied: " + err, true);
                rebuild();
                return;
            }
            auto p = previewCode(code);
            Mod::get()->setSavedValue("online-cfg-before", synca::studioPresetSnapshot());
            applyCode("synca1;" + p.applied);
            say(fmt::format("Applied {}: {} setting{} changed{}.", l->name, p.changed.size(), p.changed.size() == 1 ? "" : "s",
                p.unknown.empty() ? "" : fmt::format(", {} unknown skipped", p.unknown.size())));
            toast("Applied " + l->name);
        }
        else if (m_kind == Kind::Macro) {
            bool ok = synca::mc::loadPath(l->file);
            say(ok ? "Opened " + l->name + " in the Macro panel. It plays only when you press PLAY there." : synca::mc::messageLine(), !ok);
        }
        else {
            importProfile(*l);
        }
        rebuild();
    }

    void importProfile(OnlineLocal const& l) {
        std::string err;
        auto prof = synca::online::readProfile(readFileText(l.file, synca::online::MAX_PROFILE), err);
        if (!prof) {
            say("Not imported: " + err, true);
            return;
        }
        // the level that is open keeps its memory in the game: it would write over the import when you leave
        if (auto* play = GameManager::get()->m_playLayer; play && levelKeyOf(play->m_level) == prof->key) {
            say("Leave that level first: Sora is using its memory right now.", true);
            return;
        }
        auto dir = synca::compat::saveDir() / "memory";
        auto target = dir / (prof->key + "_v3.txt");
        std::error_code ec;
        bool has = fs::exists(target, ec);
        if (m_confirm != "import") {
            m_confirm = "import";
            say(has ? "That level already has learned memory: CONFIRM IMPORT replaces it (yours is kept as a .before-import copy)."
                    : "Press CONFIRM IMPORT to give that level this memory.");
            return;
        }
        m_confirm.clear();
        fs::create_directories(dir, ec);
        if (has) {
            auto keep = target;
            keep += ".before-import";
            fs::copy_file(target, keep, fs::copy_options::overwrite_existing, ec);
        }
        std::ostringstream out;
        for (auto const& s : prof->spots) out << s.slice << ' ' << s.ok << ' ' << s.bad << ' ' << s.deaths << ' ' << s.delaySum << ' ' << s.last << ' ' << s.broken << '\n';
        if (!writeFileAtomic(target, out.str())) {
            say("Not imported: the memory file could not be written.", true);
            return;
        }
        if (!prof->adaptive.empty()) {
            std::string csv;
            for (int v : prof->adaptive) csv += fmt::format("{},", v);
            Mod::get()->setSavedValue("adaptive2-" + prof->key, csv);
        }
        say(fmt::format("Imported {} learned spots for {}. Sora uses them the next time you open that level.", prof->spots.size(),
            prof->levelName.empty() ? prof->key : prof->levelName));
        toast("Profile imported");
    }

    void onUndoCfg(CCObject*) {
        std::string before = Mod::get()->getSavedValue<std::string>("online-cfg-before", "");
        if (before.empty()) return;
        applyCode("synca1;" + before);
        Mod::get()->setSavedValue("online-cfg-before", std::string());
        say("Your setup from before the last APPLY is back.");
        toast("Setup restored");
        rebuild();
    }

    void onDeleteLocal(CCObject*) {
        auto const* l = pickedLocal();
        if (!l || m_busy) return;
        if (m_confirm != "delete") {
            m_confirm = "delete";
            say("Press DELETE IT? again to delete " + l->file.filename().string() + " from this PC.");
            rebuild();
            return;
        }
        m_confirm.clear();
        std::error_code ec;
        // only inside the folder of this kind (the record could have been edited by hand)
        auto root = fs::weakly_canonical(kindDir(m_kind), ec);
        auto target = fs::weakly_canonical(l->file, ec);
        if (target.parent_path() != root) {
            say("That file is not in the online folder: not deleted.", true);
            rebuild();
            return;
        }
        fs::remove(target, ec);
        fs::remove(onlineRoot() / "meta" / (l->id + ".json"), ec);
        say("Deleted " + l->name + " from this PC.");
        m_selected = -1;
        loadDownloaded();
        rebuild();
    }

    void onPublish(CCObject*) {
        auto const* l = pickedLocal();
        if (!l || m_busy || l->published) return;
        keepTexts();
        std::string name = m_pubName;
        while (!name.empty() && name.back() == ' ') name.pop_back();
        if (name.size() < 2) {
            say("Give it a name of 2 letters or more.", true);
            rebuild();
            return;
        }
        auto o = outgoing(*l);
        if (!o.ok) {
            say("Cannot publish: " + o.error, true);
            rebuild();
            return;
        }
        if (m_confirm != "publish") {
            m_confirm = "publish";
            say("Check the review, then press CONFIRM PUBLISH. Everyone with Sora Online will see it.");
            rebuild();
            return;
        }
        m_confirm.clear();
        auto body = matjson::Value::object();
        body["kind"] = std::string(synca::online::kindKey(m_kind));
        body["name"] = name;
        body["desc"] = m_pubDesc;
        body["author"] = authorName();
        body["mod"] = modVersion();
        auto modes = matjson::Value::array();
        for (auto const& m : o.modes) modes.push(m);
        body["modes"] = modes;
        body["content"] = o.content;
        m_busy = true;
        m_progress = std::make_shared<std::atomic<float>>(-1.f);
        m_cancel = std::make_shared<std::atomic<bool>>(false);
        say("Publishing...");
        rebuild();
        Kind kind = m_kind;
        request("POST", "/items", &body, "", true, [this, name, kind](Reply reply) {
            m_busy = false;
            m_progress.reset();
            if (reply.code == 409) {
                say("The same content is already published (by you or someone else).", true);
                rebuild();
                return;
            }
            std::string id = reply.json.isObject() ? reply.json["id"].asString().unwrapOr("") : "";
            std::string token = reply.json.isObject() ? reply.json["token"].asString().unwrapOr("") : "";
            if (!reply.ok || !synca::online::validId(id) || token.empty()) {
                say(reply.error.empty() ? "Publishing failed." : reply.error, true);
                m_retry = [this] {
                    m_confirm = "publish";
                    onPublish(nullptr);
                };
                rebuild();
                return;
            }
            auto pub = published();
            auto entry = matjson::Value::object();
            entry["id"] = id;
            entry["kind"] = std::string(synca::online::kindKey(kind));
            entry["name"] = name;
            entry["token"] = token;
            pub.push(entry);
            Mod::get()->setSavedValue("online-published", pub.dump(matjson::NO_INDENTATION));
            say("Published " + name + ". UNPUBLISH (here or in BROWSE) removes it.");
            toast("Published " + name);
            if (kind == m_kind && m_view == View::Publish) loadSources();
            rebuild();
        });
    }

    matjson::Value published() const {
        auto parsed = matjson::parse(Mod::get()->getSavedValue<std::string>("online-published", "[]"));
        if (parsed && parsed.unwrap().isArray()) return parsed.unwrap();
        return matjson::Value::array();
    }

    std::string tokenOf(std::string const& id) const {
        auto pub = published();
        for (size_t i = 0; i < pub.size(); ++i) {
            if (pub[i]["id"].asString().unwrapOr("") == id) return pub[i]["token"].asString().unwrapOr("");
        }
        return {};
    }

    void forgetPublished(std::string const& id) {
        auto pub = published();
        auto keep = matjson::Value::array();
        for (size_t i = 0; i < pub.size(); ++i) {
            if (pub[i]["id"].asString().unwrapOr("") != id) keep.push(pub[i]);
        }
        Mod::get()->setSavedValue("online-published", keep.dump(matjson::NO_INDENTATION));
    }

    void onUnpublish(CCObject*) {
        if (m_busy) return;
        std::string id;
        if (m_view == View::Browse) {
            if (auto const* it = pickedItem()) id = it->id;
        }
        else if (auto const* l = pickedLocal(); l && l->published) {
            id = l->id;
        }
        std::string token = tokenOf(id);
        if (id.empty() || token.empty()) return;
        if (m_confirm != "unpublish") {
            m_confirm = "unpublish";
            say("Press SURE? to remove it from the server.");
            rebuild();
            return;
        }
        m_confirm.clear();
        m_busy = true;
        say("Removing...");
        rebuild();
        request("DELETE", "/items/" + id, nullptr, token, false, [this, id](Reply reply) {
            m_busy = false;
            if (reply.ok || reply.code == 404) {
                forgetPublished(id);
                m_items.erase(std::remove_if(m_items.begin(), m_items.end(), [&](OnlineItem const& i) { return i.id == id; }), m_items.end());
                m_selected = -1;
                say("Removed from the server.");
                if (m_view == View::Publish) loadSources();
            }
            else {
                say(reply.error.empty() ? "The server did not remove it." : reply.error, true);
            }
            rebuild();
        });
    }

    void onReport(CCObject*) {
        auto const* it = pickedItem();
        if (!it || m_busy) return;
        if (m_confirm != "report") {
            m_confirm = "report";
            say("Report it as broken, misleading or inappropriate? Press REPORT IT? again. Enough reports hide it.");
            rebuild();
            return;
        }
        m_confirm.clear();
        auto body = matjson::Value::object();
        body["reporter"] = voterId();
        body["reason"] = "reported in game";
        std::string id = it->id;
        m_busy = true;
        rebuild();
        request("POST", "/items/" + id + "/report", &body, "", false, [this](Reply reply) {
            m_busy = false;
            say(reply.ok ? "Reported. Thank you." : (reply.error.empty() ? "The report was not sent." : reply.error), !reply.ok);
            rebuild();
        });
    }

    // ---- the server: one short thread per request (no game thread waits), a time limit, progress, cancel = the answer is dropped ----
    void request(char const* method, std::string const& path, matjson::Value const* body, std::string const& token, bool big, std::function<void(Reply)> done) {
        std::string base = serverUrl();
        if (base.empty()) {
            Reply reply;
            reply.error = "No server set.";
            done(reply);
            return;
        }
        std::string verb = method, url = base + path;
        std::string payload = body ? body->dump(matjson::NO_INDENTATION) : std::string();
        bool hasBody = body != nullptr;
        std::string agent = fmt::format("Synca/{}", modVersion());
        std::shared_ptr<bool> alive = m_alive;
        auto progress = m_progress;
        auto cancel = m_cancel;
        std::thread([verb, url, payload, hasBody, agent, token, alive, progress, cancel, big, done = std::move(done)]() mutable {
            web::WebRequest request;
            request.userAgent(agent);
            synca::compat::timeoutSecs(request, big ? 120 : 20);
            if (!token.empty()) request.header("X-Token", token);
            if (hasBody) {
                request.header("Content-Type", "application/json");
                request.bodyString(payload);
            }
            if (progress) {
                request.onProgress([progress](web::WebProgress const& p) {
                    if (auto d = p.downloadProgress()) progress->store(std::clamp(*d / 100.f, 0.f, 1.f));
                    else if (auto u = p.uploadProgress()) progress->store(std::clamp(*u / 100.f, 0.f, 1.f));
                });
            }
            auto response = request.sendSync(verb, url);
            Reply reply;
            reply.code = response.code();
            reply.ok = response.ok();
            auto parsed = response.json();
            if (parsed.isOk()) reply.json = parsed.unwrap();
            if (!reply.ok) {
                if (reply.json.isObject()) reply.error = reply.json["error"].asString().unwrapOr("");
                if (reply.error.empty()) {
                    std::string detail(response.errorMessage());
                    reply.error = detail.empty() ? fmt::format("The server answered {} (offline or wrong address?).", reply.code) : detail;
                }
            }
            geode::queueInMainThread([alive, cancel, reply = std::move(reply), done = std::move(done)]() mutable {
                if (!*alive) return;
                if (cancel && cancel->load()) return;   // CANCEL was pressed: the answer is dropped, nothing is saved
                done(std::move(reply));
            });
        }).detach();
    }

    void onClose(CCObject*) {
        if (m_cancel) m_cancel->store(true);
        synca::theme::morphBack(m_panel);
        synca::theme::forgetOrigin(m_panel);
        this->unscheduleAllSelectors();
        this->removeFromParentAndCleanup(true);
    }
};

}

namespace synca {

void openConfigsWindow() {
    ConfigsWindow::show();
}

void openOnlineConfigs() {
    OnlineWindow::show();   // v1.78.0: the ONLINE card of HOME opens Sora Online
}

void openOnlineWindow() {
    OnlineWindow::show();
}

}
