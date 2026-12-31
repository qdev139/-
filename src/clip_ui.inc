// CLICK SYNC, THE PAGE (menu.cpp includes this). The big card: the record hexagon, what to do now, the key, the film of one click and the pictures
// of the last video. Under it the microphone and your videos; the switches and numbers come from the page's list (pages_ui.inc).

static constexpr int CLIP_KEY = 16;   // the recorder's place in KEYBIND_KEYS

void BufferMenu::buildClipCards() {
    auto const& all = clip::saved();
    std::vector<clip::Saved const*> videos;
    std::error_code ec;
    for (auto const& s : all) if (videos.size() < 4 && std::filesystem::exists(s.file, ec)) videos.push_back(&s);
    clicksync::warm();
    m_clipSeen = clip::state() == clip::State::Making ? 1 : 0;

    // ---- the big card
    {
        constexpr float W = 1124.f, H = 332.f;
        ClipMenu* menu = nullptr;
        auto* card = wideCard(0, 3, H, synca::trText("RECORD A VIDEO"), synca::uiart::IC_CLICKSYNC, menu);
        auto* gem = CCMenuItemSpriteExtra::create(clipv::RecGem::create(134.f), this, menu_selector(BufferMenu::onClipRecord));
        gem->setUserFlag("synca-fx", true);
        synca::motion::Hover::attach(gem, 1.05f);
        gem->setPosition({ 122.f, 204.f });
        menu->addChild(gem);
        auto* now = clipv::Now::create(430.f);
        now->setPosition({ 232.f, 258.f });
        card->addChild(now, 3);
        // the key, drawn as a key
        auto* cap = gelPanel(92.f, 36.f, ccc4(24, 14, 36, 255), 9.f, false);
        cap->setPosition({ 278.f, 142.f });
        card->addChild(cap, 2);
        synca::kit::kitFrame(cap, 92.f, 36.f, 2, 5, 0.f);
        m_clipKey = clipv::plain(synca::fontDisplay(), synca::kit::numberColor(), { 0.5f, 0.5f });
        m_clipKey->setPosition({ 278.f, 142.f });
        card->addChild(m_clipKey, 3);
        auto* set = actionItem("SET KEY", menu_selector(BufferMenu::onCaptureKey), CLIP_KEY, 112.f, 34.f, ccc4(66, 26, 62, 255));
        set->setPosition({ 392.f, 142.f });
        menu->addChild(set);
        m_clipHint = clipv::plain(synca::fontBody(), themeColor({ 236, 206, 244 }), { 0.f, 0.5f });
        m_clipHint->setPosition({ 460.f, 142.f });
        card->addChild(m_clipHint, 3);
        auto* how = clipv::HowTo::create(404.f, 150.f);
        how->setPosition({ 700.f, 130.f });
        card->addChild(how, 3);
        auto* film = clipv::Film::create(W - 36.f, 82.f, videos.empty() ? nullptr : videos.front());
        film->setPosition({ 18.f, 18.f });
        card->addChild(film, 3);
        if (videos.empty()) {
            auto* text = shellLabel(synca::trText("The pictures of your last video come here"), synca::fontDisplay(), { 255, 226, 246 }, 520.f, 26.f, 0.6f, 0.3f, false);
            text->setPosition({ W / 2.f, 59.f });
            card->addChild(text, 5);
        }
    }

    // ---- the microphone
    constexpr float H2 = 226.f;
    {
        constexpr float W = 364.f;
        ClipMenu* menu = nullptr;
        auto* card = wideCard(0, 1, H2, synca::trText("MICROPHONE"), synca::uiart::IC_CLICKSYNC, menu);
        auto* box = gelPanel(260.f, 32.f, ccc4(24, 14, 36, 255), 9.f, false);
        box->setPosition({ W / 2.f, 164.f });
        card->addChild(box, 2);
        auto wanted = Mod::get()->getSavedValue<std::string>("clip-mic-name", "");
        auto* name = CCLabelBMFont::create(wanted.empty() ? synca::trText("Windows' own choice").c_str() : wanted.c_str(), synca::fontBody());
        name->setUserData(reinterpret_cast<void*>(1));
        synca::fitLabel(name, 244.f, 26.f, 1.2f, 0.5f);
        name->setColor(synca::kit::numberColor());
        name->setPosition({ W / 2.f, 164.f });
        card->addChild(name, 3);
        for (int dir : { -1, 1 }) {
            auto* arrow = arrowItem(dir, menu_selector(BufferMenu::onClipMic), dir, 34.f, 34.f);
            arrow->setPosition({ W / 2.f + static_cast<float>(dir) * 150.f, 164.f });
            menu->addChild(arrow);
        }
        auto* meter = clipv::MicMeter::create(W - 48.f);
        meter->setPosition({ 24.f, 126.f });
        card->addChild(meter, 3);
        auto* test = actionItem(clipv::micTest ? "STOP THE TEST" : "TEST MIC", menu_selector(BufferMenu::onClipTest), 0, 170.f, 32.f, clipv::micTest ? ccc4(204, 56, 172, 255) : ccc4(66, 26, 62, 255));
        test->setPosition({ W / 2.f, 32.f });
        menu->addChild(test);
    }

    // ---- your videos
    {
        constexpr float W = 744.f, ONE = 166.f;
        ClipMenu* menu = nullptr;
        auto* card = wideCard(1, 2, H2, synca::trText("YOUR VIDEOS"), synca::uiart::IC_VISUALS, menu);
        auto* open = actionItem("OPEN FOLDER", menu_selector(BufferMenu::onClipFolder), 0, 138.f, 28.f, ccc4(66, 26, 62, 255));
        open->setPosition({ W - 88.f, H2 - 26.f });
        menu->addChild(open);
        m_clipFiles.clear();
        for (int i = 0; i < 4; ++i) {
            float x = 16.f + ONE / 2.f + static_cast<float>(i) * (ONE + 16.f), y = 128.f;
            float tall = ONE * static_cast<float>(clip::THUMB_H) / static_cast<float>(clip::THUMB_W);
            auto* body = CCNode::create();
            body->setContentSize({ ONE, tall });
            auto* back = CCDrawNode::create();
            back->drawRect({ -2.f, -2.f }, { ONE + 2.f, tall + 2.f }, neonPremul({ 0.03f, 0.01f, 0.05f, 0.75f }), 1.f, view::tone(view::good(), 0.55f));
            body->addChild(back, 0);
            bool there = i < static_cast<int>(videos.size());
            if (there) {
                auto const& s = *videos[static_cast<size_t>(i)];
                m_clipFiles.push_back(s.file);
                if (auto* p = clipv::picture(clipv::pictures(s), s.thumbs / 2, s.thumbs, ONE)) {
                    p->setPosition({ ONE / 2.f, tall / 2.f });
                    body->addChild(p, 1);
                }
                auto* gem = live::hexGem(42.f);
                if (gem) {
                    gem->setRotation(90.f);
                    gem->setPosition({ ONE / 2.f, tall / 2.f });
                    body->addChild(gem, 3);
                }
                auto* arrow = CCDrawNode::create();
                CCPoint tri[3] = { CCPoint(-5.f, -8.f), CCPoint(-5.f, 8.f), CCPoint(9.f, 0.f) };
                arrow->drawPolygon(tri, 3, { 1.f, 1.f, 1.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f });
                arrow->setPosition({ ONE / 2.f, tall / 2.f });
                body->addChild(arrow, 4);
                auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onClipPlay));
                item->setTag(i);
                item->setUserFlag("synca-fx", true);
                synca::motion::Hover::attach(item, 1.05f);
                live::hoverLight(item, nullptr, gem);
                item->setPosition({ x, y });
                menu->addChild(item);
                auto line = [&](std::string const& text, char const* font, ccColor3B color, float down, float most, float least) {
                    auto* l = CCLabelBMFont::create(text.c_str(), font);
                    l->setUserData(reinterpret_cast<void*>(1));
                    synca::fitLabel(l, ONE, 22.f, most, least);
                    l->setColor(color);
                    l->setPosition({ x, y - tall / 2.f - down });
                    card->addChild(l, 3);
                };
                line(s.name, synca::fontDisplay(), { 255, 242, 252 }, 16.f, 0.52f, 0.28f);
                line(fmt::format("{}   {} {}", clipv::clock(s.seconds), s.clicks, synca::trText("clicks")), synca::fontBody(), themeColor({ 236, 206, 244 }), 37.f, 1.4f, 0.6f);
                line(s.moved ? fmt::format("{} {}, {} {:.0f} ms", s.moved, synca::trText("moved"), synca::trText("up to"), s.biggestMs) : synca::trText("nothing had to move"), synca::fontBody(), synca::kit::numberColor(), 56.f, 1.4f, 0.6f);
            }
            else {
                if (auto* hex = live::hexLine(40.f, 1.6f)) {
                    hex->setPosition({ ONE / 2.f, tall / 2.f });
                    hex->setColor(themeColor({ 255, 130, 218 }));
                    hex->setOpacity(110);
                    if (!view::still()) hex->runAction(CCRepeatForever::create(CCRotateBy::create(9.f + static_cast<float>(i), i % 2 ? 360.f : -360.f)));
                    body->addChild(hex, 2);
                }
                body->setAnchorPoint({ 0.5f, 0.5f });
                body->setPosition({ x, y });
                card->addChild(body, 1);
            }
        }
        if (videos.empty()) {
            auto* text = shellLabel(synca::trText("No video yet. Press REC, then open a level."), synca::fontDisplay(), { 255, 226, 246 }, W - 60.f, 26.f, 0.56f, 0.3f, false);
            text->setPosition({ W / 2.f, 50.f });
            card->addChild(text, 3);
        }
    }
    refreshClip();
}

// the key and its hint; a finished video redraws the page
void BufferMenu::refreshClip() {
    if (m_tab != 20 || m_searchMode || !m_clipKey) return;
    bool making = clip::state() == clip::State::Making;
    if (m_clipSeen == 1 && !making) {
        m_clipSeen = 0;
        playUiSound("synca-ui-good.wav");
        keepScrollRebuild();
        return;
    }
    if (making) m_clipSeen = 1;
    bool waits = m_captureKeyIndex == CLIP_KEY;
    auto key = clipv::keyName();
    std::string shown = waits ? "..." : key.empty() ? synca::trText("none") : key;
    if (shown != m_clipKey->getString()) {
        m_clipKey->setString(shown.c_str());
        synca::fitLabel(m_clipKey, 80.f, 28.f, 0.66f, 0.3f);
        if (!view::still()) {
            float s = m_clipKey->getScale();
            m_clipKey->setScale(s * 1.5f);
            m_clipKey->runAction(CCEaseBackOut::create(CCScaleTo::create(0.28f, s)));
        }
    }
    std::string hint = waits ? synca::trText("Press a key now (Escape cancels)") : !m_keyWarning.empty() ? m_keyWarning : synca::trText("starts and stops it");
    if (hint != m_clipHint->getString()) {
        m_clipHint->setString(hint.c_str());
        synca::fitLabel(m_clipHint, 212.f, 32.f, 1.4f, 0.5f, false);
        m_clipHint->setAnchorPoint({ 0.f, 0.5f });
        m_clipHint->setColor(!waits && !m_keyWarning.empty() ? ccColor3B { 255, 120, 120 } : themeColor({ 236, 206, 244 }));
    }
}

void BufferMenu::onClipRecord(CCObject*) { clip::toggle(); }

void BufferMenu::onClipFolder(CCObject*) { clip::openFolder(); }

void BufferMenu::onClipPlay(CCObject* sender) {
    auto i = static_cast<size_t>(std::max(0, sender->getTag()));
    if (i < m_clipFiles.size()) clip::play(m_clipFiles[i]);
}

void BufferMenu::onClipTest(CCObject*) {
    if (clip::state() != clip::State::Idle) {   // (the recorder has the microphone: the level is already there)
        ::synca::notify(synca::trText("The recorder is using the microphone."), NotificationIcon::Info, 2.f);
        return;
    }
    clipv::micTest = !clipv::micTest;
    clicksync::hold(clipv::micTest);
    playUiSound(clipv::micTest ? "synca-ui-on.wav" : "synca-ui-off.wav");
    keepScrollRebuild();
}

// the next (or the one before) of the microphones Windows knows; the first is "whatever Windows uses"
void BufferMenu::onClipMic(CCObject* sender) {
    auto names = clicksync::micNames();
    if (names.empty()) {
        ::synca::notify(synca::trText("Windows knows no microphone."), NotificationIcon::Warning, 3.f);
        return;
    }
    auto now = Mod::get()->getSavedValue<std::string>("clip-mic-name", "");
    int n = static_cast<int>(names.size()), at = 0;
    for (int i = 1; i < n; ++i) if (names[static_cast<size_t>(i)] == now) at = i;
    at = (at + sender->getTag() + n) % n;
    Mod::get()->setSavedValue<std::string>("clip-mic-name", at == 0 ? std::string() : names[static_cast<size_t>(at)]);
    playUiSound("synca-ui-tick.wav");
    clicksync::load();   // (a running test goes on with the new one)
    keepScrollRebuild();
}
