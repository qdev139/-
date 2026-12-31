    // ALT ASSIST (v1.0.15, menu.cpp includes this inside BufferMenu): the whole spam assist on one open page. On top its switch and the three levels
    // (they set every gamemode at once); under them the gamemodes, each with the level it stands on; then the settings of the one you picked, which
    // can be copied to another one or to all of them

    struct SpamParts {
        CCNode* card = nullptr;
        CCMenuItemSpriteExtra* switches[3] = {};   // the assist, orb spam, also in normal runs
        CCNode* levelLit[3] = {};
        CCLabelBMFont* levelText[3][2] = {};
        CCNode* modeLit[SM_COUNT] = {};
        CCLabelBMFont* modeText[SM_COUNT] = {};
        CCMenuItemSpriteExtra* chips[spam::L_COUNT] = {};
        CCNode* icon = nullptr;
        CCLabelBMFont* name = nullptr;
        CCLabelBMFont* line = nullptr;
        CCLabelBMFont* hint = nullptr;
        HexDial* dials[3] = {};                    // starts at, longest wait, Full flies at
        CCNode* dialParts[3] = {};
        CCLabelBMFont* values[3] = {};
        CCLabelBMFont* units[3] = {};
        int shownMode = -1;
        std::string shown;
    };
    SpamParts m_spam;
    int m_spamMode = SM_WAVE;
    inline static std::optional<SpamMode> s_spamCopy;
    inline static int s_spamFrom = 0;

    // what a level does in a gamemode, in one sentence
    static char const* spamLine(int mode, int level) {
        if (level == spam::L_OFF) return "Only the normal buffer helps here.";
        if (mode == SM_WAVE) {
            static constexpr char const* WAVE[3] = { "Only moves a click that would kill you.", "In the middle, clicks when you are late.", "Flies the spam for you while you click." };
            return WAVE[level - 1];
        }
        if (level == spam::L_SAFE) return "A click that would kill you waits a moment.";
        if (level == spam::L_AGGRESSIVE) return "A click may wait longer, so more of them live.";
        return mode == SM_BALL || mode == SM_UFO || mode == SM_SPIDER || mode == SM_SWING ? "Flies the route for you while you click." : "Works like Aggressive here.";
    }
    void buildSpamCard() {
        constexpr float W = 1124.f, HH = 462.f;
        auto* card = live::Tilt::create(W, HH, 1.6f);
        auto* menu = ClipMenu::make(m_customScroll);
        menu->setContentSize({ W, HH });
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({ 0.f, 0.f });
        menu->setPosition({ 0.f, 0.f });
        card->addChild(menu, 10);
        m_wide.push_back({ card, 0, 3, HH, menu });
        m_spam = {};
        m_spam.card = card;
        m_spamMode = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("shell-spam-mode", SM_WAVE)), 0, SM_COUNT - 1);
        auto line = themeColor({ 255, 150, 224 });
        fadeBand(card, -70.f, HH - 104.f, 460.f, 104.f, { 6, 2, 10 }, 150, -2);
        fadeBand(card, -70.f, 0.f, 600.f, 252.f, { 6, 2, 10 }, 150, -2);
        fadeBand(card, 440.f, 0.f, 740.f, 252.f, { 6, 2, 10 }, 120, -2);
        auto put = [&](CCNode* node, float x, float y, int z = 3) {
            node->setPosition({ x, y });
            card->addChild(node, z);
        };
        auto addSwitch = [&](int i, bool on, float x, float y) {
            m_spam.switches[i] = toggleItem(i, menu_selector(BufferMenu::onSpamSwitch), on, 56.f, 27.f);
            m_spam.switches[i]->setPosition({ x, y });
            menu->addChild(m_spam.switches[i]);
        };

        // ---- the assist and its three levels
        put(shellLabel("Spam assist", synca::fontTitle(), { 255, 240, 255 }, 310.f, 46.f, 1.55f, 0.6f), 14.f, HH - 34.f);
        put(shellLabel("Help me while I spam", synca::fontDisplay(), { 255, 240, 255 }, 236.f, 24.f, 0.58f, 0.3f), 15.f, HH - 80.f);
        addSwitch(0, studio.altOn, 296.f, HH - 80.f);
        for (int i = 0; i < 3; ++i) {
            constexpr float CW = 250.f, CH = 96.f;
            auto* body = CCNode::create();
            body->setContentSize({ CW, CH });
            if (auto* bar = live::hexBar(CW, CH)) {
                bar->setPosition({ CW / 2.f, CH / 2.f });
                body->addChild(bar, 0);
            }
            if (auto* lit = live::hexBar(CW, CH, live::PILL)) {
                lit->setPosition({ CW / 2.f, CH / 2.f });
                lit->setOpacity(0);
                body->addChild(lit, 1);
                m_spam.levelLit[i] = lit;
            }
            auto* name = shellLabel(spam::LEVEL_NAMES[i + 1], synca::fontTitle(), { 255, 255, 255 }, CW - 60.f, 34.f, 1.1f, 0.5f, false);
            name->setPosition({ CW / 2.f, 67.f });
            body->addChild(name, 2);
            auto* says = shellLabel(spamLine(SM_WAVE, i + 1), synca::fontBody(), { 244, 226, 250 }, CW - 52.f, 38.f, 1.5f, 0.7f, false);
            says->setPosition({ CW / 2.f, 32.f });
            body->addChild(says, 2);
            m_spam.levelText[i][0] = name;
            m_spam.levelText[i][1] = says;
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onSpamPreset));
            item->setTag(i + 1);
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.03f);
            item->setPosition({ 482.f + 260.f * static_cast<float>(i), HH - 56.f });
            menu->addChild(item);
        }

        // ---- the gamemodes, each on its own hexagon
        if (auto* floor = live::hexBar(W - 10.f, 70.f, live::FADED)) {
            floor->setOpacity(150);
            put(floor, W / 2.f, HH - 164.f, 0);
        }
        for (int i = 0; i < SM_COUNT; ++i) {
            constexpr float BW = 122.f, BH = 86.f;
            auto* body = CCNode::create();
            body->setContentSize({ BW, BH });
            for (int k = 0; k < 2; ++k) {
                auto* stand = live::hexStand(k == 1);
                if (!stand) continue;
                stand->setPosition({ BW / 2.f, 46.f });
                body->addChild(stand, k);
                if (k) {
                    stand->setOpacity(0);
                    m_spam.modeLit[i] = stand;
                    if (auto* flow = live::hexFlow(live::STAND_R - 1.f, live::FLOW_STAND, stand)) {
                        flow->setPosition(stand->getPosition());
                        body->addChild(flow, 2);
                    }
                }
            }
            if (auto* icon = synca::modeIconNode(i)) {
                icon->setScale(icon->getScale() * 0.95f);
                icon->setPosition({ BW / 2.f, 64.f });
                body->addChild(icon, 3);
            }
            auto* name = shellLabel(STUDIO_MODES[i].name, synca::fontDisplay(), { 255, 244, 255 }, BW - 8.f, 16.f, 0.46f, 0.26f, false);
            name->setPosition({ BW / 2.f, 22.f });
            body->addChild(name, 3);
            m_spam.modeText[i] = shellLabel("-", synca::fontDisplay(), { 255, 206, 244 }, BW, 15.f, 0.44f, 0.24f, false);
            m_spam.modeText[i]->setPosition({ BW / 2.f, 7.f });
            body->addChild(m_spam.modeText[i], 3);
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onSpamMode));
            item->setTag(i);
            item->setUserFlag("synca-switch", true);
            synca::motion::Hover::attach(item, 1.08f);
            item->setPosition({ W / 2.f + (static_cast<float>(i) - 3.5f) * 138.f, HH - 156.f });
            menu->addChild(item);
        }

        // ---- the picked gamemode: its level, and copying it
        m_spam.name = shellLabel("", synca::fontTitle(), { 255, 240, 255 }, 320.f, 44.f, 1.45f, 0.6f);
        put(m_spam.name, 94.f, 220.f);
        m_spam.line = shellLabel("-", synca::fontBody(), { 244, 226, 250 }, 420.f, 26.f, 1.6f, 0.7f);
        put(m_spam.line, 15.f, 176.f);
        for (int i = 0; i < spam::L_COUNT; ++i) {
            auto* chip = CCMenuItemSpriteExtra::create(chipBody(synca::trText(spam::LEVEL_NAMES[i]), 102.f, 36.f, false), this, menu_selector(BufferMenu::onSpamLevel));
            chip->setTag(i);
            chip->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(chip, 1.05f);
            chip->setPosition({ 65.f + 108.f * static_cast<float>(i), 138.f });
            menu->addChild(chip);
            m_spam.chips[i] = chip;
        }
        m_spam.hint = shellLabel("-", synca::fontBody(), { 255, 190, 150 }, 424.f, 20.f, 1.35f, 0.7f);
        put(m_spam.hint, 15.f, 104.f);
        auto pill = [&](char const* text, float x, float w, int tag) {
            auto* item = CCMenuItemSpriteExtra::create(chipBody(synca::trText(text), w, 32.f, false), this, menu_selector(BufferMenu::onSpamCopy));
            item->setTag(tag);
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.05f);
            item->setPosition({ x + w / 2.f, 70.f });
            menu->addChild(item);
        };
        pill("Copy", 14.f, 102.f, 0);
        pill("Paste", 122.f, 102.f, 1);
        pill("Copy to every mode", 230.f, 210.f, 2);
        fadeBand(card, 0.f, 44.f, 450.f, 1.f, line, 90, 1);
        put(shellLabel("Orb spam", synca::fontDisplay(), { 255, 240, 255 }, 100.f, 22.f, 0.54f, 0.28f), 15.f, 20.f);
        addSwitch(1, studio.spamOrbs, 152.f, 20.f);
        put(shellLabel("Also in normal runs", synca::fontDisplay(), { 255, 240, 255 }, 178.f, 22.f, 0.54f, 0.28f), 208.f, 20.f);
        addSwitch(2, buf.autoNormalRuns, 416.f, 20.f);

        // ---- its three dials
        static constexpr char const* DIALS[3] = { "Starts at", "Longest wait", "Full flies at" };
        for (int i = 0; i < 3; ++i) {
            auto* part = CCNode::create();
            put(part, 572.f + 218.f * static_cast<float>(i), 112.f, 4);
            m_spam.dialParts[i] = part;
            if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
                glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                glow->setColor(themeColor({ 255, 60, 190 }));
                glow->setOpacity(60);
                glow->setScale(240.f / std::max(1.f, glow->getContentSize().width));
                part->addChild(glow, 0);
            }
            auto* dial = HexDial::create(84.f, m_customScroll);
            dial->m_most = [i] { return i == 0 ? spam::START_HIGH : i == 1 ? spam::WAIT_HIGH : spam::CPS_HIGH; };
            dial->m_get = [this, i] {
                auto const& s = studio.spam[m_spamMode];
                return i == 0 ? s.start : i == 1 ? s.wait : s.cps;
            };
            dial->m_set = [this, i](int value) {
                auto& s = studio.spam[m_spamMode];
                int& now = i == 0 ? s.start : i == 1 ? s.wait : s.cps;
                int next = i == 0 ? std::max(value, spam::START_LOW) : i == 1 ? value : std::max(value, spam::CPS_LOW);
                if (next == now) return;
                now = next;
                spam::save(m_spamMode);
                refreshSpam();
            };
            part->addChild(dial, 2);
            m_spam.dials[i] = dial;
            auto* name = shellLabel(DIALS[i], synca::fontDisplay(), { 255, 246, 255 }, 200.f, 24.f, 0.62f, 0.3f, false);
            name->setPosition({ 0.f, 118.f });
            part->addChild(name, 3);
            m_spam.values[i] = shellLabel("-", synca::fontTitle(), { 255, 255, 255 }, 112.f, 40.f, 1.2f, 0.4f, false);
            m_spam.values[i]->setPosition({ 0.f, 12.f });
            part->addChild(m_spam.values[i], 3);
            m_spam.units[i] = shellLabel("-", synca::fontBody(), { 236, 200, 240 }, 104.f, 30.f, 1.3f, 0.5f, false);
            m_spam.units[i]->setPosition({ 0.f, -24.f });
            part->addChild(m_spam.units[i], 3);
        }
        refreshSpam();
    }

    // everything the page shows, from the settings (only what changed)
    void refreshSpam() {
        if (!m_spam.card || m_tab != 9) return;
        auto const& s = studio.spam[m_spamMode];
        std::string now = fmt::format("{}|{}|{}|{}|{}|{}|{}|{}", m_spamMode, s.level, s.start, s.wait, s.cps, studio.altOn, studio.spamOrbs, buf.autoNormalRuns);
        for (auto const& m : studio.spam) now += fmt::format("|{}.{}", m.level, m.start);
        if (now == m_spam.shown) return;
        bool first = m_spam.shown.empty(), at = first || !motion::on(motion::settings.transitions);
        m_spam.shown = now;
        bool on[3] = { studio.altOn, studio.spamOrbs, buf.autoNormalRuns };
        for (int i = 0; i < 3; ++i) updateToggleVisual(m_spam.switches[i], on[i]);
        auto set = [](CCLabelBMFont* label, std::string const& text, float w, float h, float most, float least, bool left) {
            label->setString(text.c_str());
            synca::fitLabel(label, w, h, most, least, !left);
            label->setAnchorPoint({ left ? 0.f : 0.5f, 0.5f });
        };
        int all = spam::presetNow();
        for (int i = 0; i < 3; ++i) {
            bool lit = studio.altOn && all == i + 1;
            if (m_spam.levelLit[i]) blend(m_spam.levelLit[i], lit, at);
            m_spam.levelText[i][0]->setColor(lit ? litText() : themeColor({ 255, 255, 255 }));
            m_spam.levelText[i][1]->setColor(lit ? litText() : themeColor({ 236, 212, 244 }));
        }
        for (int i = 0; i < SM_COUNT; ++i) {
            auto const& m = studio.spam[i];
            if (m_spam.modeLit[i]) blend(m_spam.modeLit[i], i == m_spamMode, at);
            bool helps = studio.altOn && m.level > spam::L_OFF;
            set(m_spam.modeText[i], m.level == spam::L_OFF ? synca::trText("Off") : fmt::format("{} {}+", synca::trText(spam::LEVEL_NAMES[m.level]), m.start), 118.f, 15.f, 0.44f, 0.24f, false);
            m_spam.modeText[i]->setColor(themeColor(helps ? ccColor3B { 255, 176, 236 } : ccColor3B { 176, 160, 186 }));
        }
        if (m_spam.shownMode != m_spamMode) {
            m_spam.shownMode = m_spamMode;
            if (m_spam.icon) m_spam.icon->removeFromParent();
            m_spam.icon = synca::modeIconNode(m_spamMode);
            if (m_spam.icon) {
                float size = m_spam.icon->getScale() * 1.6f;
                m_spam.icon->setPosition({ 52.f, 219.f });
                m_spam.card->addChild(m_spam.icon, 4);
                m_spam.icon->setScale(at ? size : size * 0.4f);
                if (!at) m_spam.icon->runAction(CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.34f), size)));
            }
            set(m_spam.name, synca::trText(STUDIO_MODES[m_spamMode].name), 320.f, 44.f, 1.45f, 0.6f, true);
            // Full has a rhythm of its own only in the wave: two dials stand in the middle for the others
            bool wave = m_spamMode == SM_WAVE;
            m_spam.dialParts[2]->setVisible(wave);
            for (int i = 0; i < 3; ++i) {
                CCPoint home(wave ? 572.f + 218.f * static_cast<float>(i) : 660.f + 260.f * static_cast<float>(i), 112.f);
                m_spam.dialParts[i]->stopAllActions();
                if (at) m_spam.dialParts[i]->setPosition(home);
                else m_spam.dialParts[i]->runAction(CCEaseExponentialOut::create(CCMoveTo::create(motion::dur(0.4f), home)));
            }
        }
        for (int i = 0; i < spam::L_COUNT; ++i) {
            auto* body = m_spam.chips[i]->getNormalImage();
            bool lit = s.level == i;
            if (body) blend(body->getChildByTag(71), lit, at);
            if (auto* name = body ? typeinfo_cast<CCLabelBMFont*>(body->getChildByTag(72)) : nullptr) name->setColor(lit ? litText() : themeColor({ 232, 206, 244 }));
        }
        set(m_spam.line, synca::trText(spamLine(m_spamMode, s.level)), 420.f, 26.f, 1.6f, 0.7f, true);
        // the one thing that has to be known before it helps: the switch above is off, or a normal run does not let it click
        bool off = !studio.altOn, quiet = spam::canAdd(m_spamMode, s.level) && !buf.autoNormalRuns;
        m_spam.hint->setVisible(off || quiet);
        if (off || quiet) set(m_spam.hint, synca::trText(off ? "The assist is off: switch it on above." : "In normal runs it only moves your own clicks."), 424.f, 20.f, 1.35f, 0.7f, true);
        std::string cps = synca::trText("clicks a second");
        set(m_spam.values[0], fmt::format("{}", s.start), 112.f, 40.f, 1.2f, 0.4f, false);
        set(m_spam.units[0], cps, 104.f, 30.f, 1.3f, 0.5f, false);
        set(m_spam.values[1], s.wait ? fmt::format("{}", s.wait) : synca::trText("AUTO"), 112.f, 40.f, 1.2f, 0.4f, false);
        set(m_spam.units[1], s.wait ? fmt::format("{} = {:.0f} ms", synca::trText("ticks"), s.wait * 1000.f / 240.f) : synca::trText("like the buffer"), 104.f, 30.f, 1.3f, 0.5f, false);
        set(m_spam.values[2], fmt::format("{}", s.cps), 112.f, 40.f, 1.2f, 0.4f, false);
        set(m_spam.units[2], cps, 104.f, 30.f, 1.3f, 0.5f, false);
    }

    void onSpamSwitch(CCObject* sender) {
        auto* mod = Mod::get();
        int which = sender->getTag();
        bool on = false;
        if (which == 0) {
            on = !studio.altOn;
            mod->setSavedValue("studio-alt-enabled", on);
        }
        else if (which == 1) {
            on = !studio.spamOrbs;
            mod->setSavedValue("spam-orbs", on);
        }
        else {
            on = !buf.autoNormalRuns;
            mod->setSettingValue<bool>("auto-release-normal-runs", on);
        }
        studioReadSettings();
        readSettings();
        refreshAutoTag();
        playUiSound(on ? "synca-ui-on.wav" : "synca-ui-off.wav");
        refreshSpam();
        refresh();
    }

    void onSpamPreset(CCObject* sender) {
        spam::preset(sender->getTag());
        if (!studio.altOn) {
            Mod::get()->setSavedValue("studio-alt-enabled", true);
            studioReadSettings();
        }
        refreshAutoTag();
        playUiSound("synca-ui-on.wav");
        say("spam assist: {} in every gamemode", spam::LEVEL_NAMES[std::clamp(sender->getTag(), 1, 3)]);
        if (auto* item = typeinfo_cast<CCNode*>(sender); item && m_spam.card && moving())
            live::burst(m_spam.card, m_spam.card->convertToNodeSpace(item->convertToWorldSpace({ item->getContentSize().width / 2.f, item->getContentSize().height / 2.f })), 80.f);
        refreshSpam();
        refresh();
    }

    void onSpamMode(CCObject* sender) {
        int mode = std::clamp(sender->getTag(), 0, SM_COUNT - 1);
        if (mode == m_spamMode) return;
        m_spamMode = mode;
        Mod::get()->setSavedValue("shell-spam-mode", static_cast<int64_t>(mode));
        playUiSound("synca-ui-on.wav");
        refreshSpam();
    }

    void onSpamLevel(CCObject* sender) {
        int level = std::clamp(sender->getTag(), 0, spam::L_COUNT - 1);
        if (studio.spam[m_spamMode].level == level) return;
        studio.spam[m_spamMode].level = level;
        spam::save(m_spamMode);
        refreshAutoTag();
        playUiSound(level ? "synca-ui-on.wav" : "synca-ui-off.wav");
        refreshSpam();
        refresh();
    }

    // 0 = remember this gamemode's settings, 1 = put them here, 2 = give this gamemode's settings to all
    void onSpamCopy(CCObject* sender) {
        int what = sender->getTag();
        auto name = [](int mode) { return synca::trText(STUDIO_MODES[mode].name); };
        if (what == 0) {
            s_spamCopy = studio.spam[m_spamMode];
            s_spamFrom = m_spamMode;
            ::synca::notify(fmt::format("{}: {}", synca::trText("Copied"), name(m_spamMode)), geode::NotificationIcon::Success);
        }
        else if (what == 1) {
            if (!s_spamCopy) {
                ::synca::notify(synca::trText("Pick a gamemode and press Copy first."), geode::NotificationIcon::Warning);
                return;
            }
            studio.spam[m_spamMode] = *s_spamCopy;
            spam::save(m_spamMode);
            ::synca::notify(fmt::format("{} > {}", name(s_spamFrom), name(m_spamMode)), geode::NotificationIcon::Success);
        }
        else {
            for (auto& m : studio.spam) m = SpamMode(studio.spam[m_spamMode]);
            spam::saveAll();
            ::synca::notify(fmt::format("{} > {}", name(m_spamMode), synca::trText("every gamemode")), geode::NotificationIcon::Success);
        }
        refreshAutoTag();
        playUiSound("synca-ui-on.wav");
        refreshSpam();
        refresh();
    }
