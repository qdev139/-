constexpr char const* AUTO_TOGGLE_KEYS[6] = { "predict-moving-objects", "", "", "", "", "auto-release-normal-runs" };

constexpr char const* KEYBIND_ACTION_LABELS[17] = { "Buffer on / off", "Panic raw input", "Change stage",
    "Open the menu", "Console", "Copy log", "Forget level", "Wave direct input",
    "Frame stepper on / off", "Frame step", "Frame step x5", "Frame step back", "Record macro", "Play macro",
    "Macro window", "Path editor", "Record a video" };

inline std::string bandStageName(int stage) {
    stage = std::clamp(stage, 0, STAGE_COUNT - 1);
    if (STAGES[stage].custom) return "PER MODE";
    if (!STAGES[stage].enabled) return "OFF";
    if (STAGES[stage].ticksAll == STAGES[stage].ticksWave) {
        return fmt::format("{:g}f", STAGES[stage].ticksAll * TICK);
    }
    return fmt::format("{:g}f / W{:g}f", STAGES[stage].ticksAll * TICK, STAGES[stage].ticksWave * TICK);
}

// what a window row means in frames and milliseconds (a window tick is 1/240 s; four of them are one frame at 60 FPS)
inline std::string windowReadout(int group, int index) {
    int high = studioGroupHigh(group, index);
    int low = studioGroupLow(group, index);
    if (high <= 0) {
        return group == 0 ? "off: this mode is not buffered" : (group == 1 ? "0 = uses the shared orb delay" : "0 = uses the mode delay");
    }
    auto ms = [](int ticks) { return static_cast<double>(ticks) * 1000.0 / 240.0; };
    if (studioGroupRandom(group, index) && low < high) {
        return fmt::format("{}-{}t = {:g}-{:g}f = {:.0f}-{:.0f}ms", low, high, low * TICK, high * TICK, ms(low), ms(high));
    }
    return fmt::format("{}t = {:g}f = {:.0f}ms", high, high * TICK, ms(high));
}

// the same in milliseconds only (the gamemode rows: the switches beside it leave little room)
inline std::string shortReadout(int group, int index) {
    int high = studioGroupHigh(group, index), low = studioGroupLow(group, index);
    if (high <= 0) return "OFF";
    auto ms = [](int ticks) { return static_cast<double>(ticks) * 1000.0 / 240.0; };
    if (studioGroupRandom(group, index) && low < high) return fmt::format("{:.0f}-{:.0f} ms", ms(low), ms(high));
    return fmt::format("{:.0f} ms", ms(high));
}

void BufferMenu::refreshSpecialPage() {

    if (m_tab == 3) {
        for (int i = 0; i < SM_COUNT && i < static_cast<int>(m_customSliders.size()); ++i) {
            m_customSliders[i]->setValue(static_cast<float>(studio.modeTicks[i]));
        }
    }
    else if (m_tab == 4) {
        for (int i = 0; i < SO_COUNT && i < static_cast<int>(m_customSliders.size()); ++i) {
            m_customSliders[i]->setValue(static_cast<float>(studio.orbTicks[i]));
        }
        for (int i = 0; i < 3 && SO_COUNT + i < static_cast<int>(m_customSliders.size()); ++i) {
            m_customSliders[SO_COUNT + i]->setValue(static_cast<float>(studio.releaseTicks[i]));
        }
    }
    if (m_tab == 3 || m_tab == 4) {
        // the window rows: handles, number boxes and the readout line
        for (auto& row : m_windowRows) {
            int high = studioGroupHigh(row.group, row.index);
            int low = studioGroupLow(row.group, row.index);
            bool random = studioGroupRandom(row.group, row.index);
            row.slider->setTrackWidth(random ? row.rangeW : row.singleW);
            row.slider->setPosition(random ? row.rangePos : row.singlePos);
            row.slider->setValues(low, high, random);
            auto setBox = [](geode::TextInput* box, int value) {
                std::string text = fmt::format("{}", value);
                if (box->getString() != text) box->setString(text, false);
            };
            setBox(row.highBox, high);
            setBox(row.lowBox, low);
            row.readout->setString(row.group == 0 ? shortReadout(row.group, row.index).c_str() : windowReadout(row.group, row.index).c_str());
            row.readout->limitLabelWidth(row.group == 0 ? 60.f : 250.f, 0.42f, 0.2f);   // v1.82.2: gamemodes: it fits left of P2
            bool inUse = row.group != 0 || studio.perMode;
            row.readout->setColor(!inUse ? themeColor({ 150, 130, 150 }) : (random ? themeColor({ 255, 190, 235 }) : synca::kit::numberColor()));
        }
        syncWindowControls(customNow());
    }
    else if (m_tab == 9) refreshSpam();
    else if (m_tab == 10) {
        int values[] = { studio.sfStrength, studio.sfDead, studio.sfRoom, studio.sfDrift, studio.sfHeight, studio.sfLook, studio.sfCps, studio.shipGuardFrom, studio.shipGuardTo };
        for (size_t i = 0; i < m_customSliders.size() && i < std::size(values); ++i) m_customSliders[i]->setValue(static_cast<float>(values[i]));
    }
    if (studioPartsFor(m_tab)) {
        int values[] = { studio.autoTagOpacity, studio.orbMargin, studio.swingLook, studio.adaptiveMax, studio.frontierTicks, studio.perfGuardMs };
        for (size_t i = 0; i < m_customSliders.size() && i < std::size(values); ++i) {
            m_customSliders[i]->setValue(static_cast<float>(values[i]));
        }
    }

    for (auto* toggle : m_specialToggles) {
        if (!toggle) continue;
        int tag = toggle->getTag();
        bool enabled = toggle->getUserFlag("synca-on");   // (a switch this list does not know keeps its picture, it is never shown as off)
        if (tag >= 800 && tag < 800 + sched::TIMING_COUNT) {   // the timing engine (on the Engine page they always looked off)
            enabled = sched::option(tag - 800);
        }
        else if (tag == 114) {
            enabled = studio.progressStageBands;
        }
        else if (m_tab == 4 && tag == 200) {
            enabled = studio.orbTicksLinked;
        }
        else if ((m_tab == 3 || m_tab == 4) && tag >= 500 && tag < 650) {
            // RANDOM switches: 500 + 50 * group + row
            int group = (tag - 500) / 50;
            int index = (tag - 500) % 50;
            enabled = group <= 2 && index < studioGroupCount(group) && studioGroupRandom(group, index);
        }
        else if (m_tab == 3 && tag >= 700 && tag < 700 + SM_COUNT) {
            enabled = studio.modeTicks[tag - 700] > 0;
        }
        else if (m_tab == 3 && tag >= 720 && tag < 720 + SM_COUNT) {
            enabled = studio.modeP2[tag - 720];
        }
        else if (m_tab == 3) {
            if (tag == 201) enabled = studio.modesLinked;
        }
        else if (studioPartsFor(m_tab)) {
            if (tag == 130 || tag == 135) enabled = Mod::get()->getSettingValue<bool>(AUTO_TOGGLE_KEYS[tag - 130]);
            else if (tag == 136) enabled = studio.moversAuto;
            else if (tag == 138) enabled = studio.autoTagCompact;
            else if (tag == 139) enabled = studio.autoTagHidden;
            else if (tag == 700) enabled = motion::settings.reduced;
            else if (tag == 702) enabled = motion::settings.sakura;
            else if (tag == 703) enabled = motion::settings.outlines;
            else if (tag == 704) enabled = motion::settings.buttons;
            else if (tag == 705) enabled = motion::settings.transitions;
            else if (tag == 706) enabled = motion::settings.gradients;
            else if (tag == 707) enabled = motion::settings.bloom;
            else if (tag == 708) enabled = Mod::get()->getSavedValue<bool>("ui-kit", true);
            else if (tag == 709) enabled = motion::settings.live;
            else if (tag == 701) enabled = motion::settings.particles;
            else if (tag == 140) enabled = studio.nextModeHud;
            else if (tag == 120) enabled = studio.orbConfOn;
            else if (tag == 121) enabled = studio.adaptiveOn;
            else if (tag == 144) enabled = studio.frontierOn;
            else if (tag == 145) enabled = studio.centerSaves;
            else if (tag == 161) enabled = Mod::get()->getSettingValue<bool>("click-lexicon");
            else if (tag == 162) enabled = Mod::get()->getSettingValue<bool>("click-fp-care");
            else if (tag == 163) enabled = Mod::get()->getSettingValue<bool>("click-ledge-hold");
            else if (tag == 147) enabled = studio.stageBypass;
            else if (tag == 148) enabled = studio.longBypass;
            else if (tag == 149) enabled = Mod::get()->getSavedValue<bool>("studio-wheel-invert", false);
            else if (tag == 122) enabled = studio.perfGuardOn;
            else if (tag == 123) enabled = studio.p2Buffer;
            else if (tag == 165) enabled = studio.routeAssist;
        }
        else if (m_tab == 11) {
            if (tag >= 300 && tag < 300 + FUN_COUNT) enabled = studio.fun[tag - 300];
            else if (tag == 340) enabled = deaths::on();
            else if (tag == 341) enabled = deaths::hintsOn();
        }
        else if (m_tab == 12) {
            if (tag == 600) enabled = display.on;
            else if (tag == 601) enabled = display.monitor;
        }
        else if (m_tab == 10) {
            if (tag == 115) enabled = studio.sfOn;
            else if (tag == 141) enabled = studio.shipGuard;
        }        updateToggleVisual(toggle, enabled);
    }

    if (studioPartsFor(m_tab) && m_studioLabels.size() >= 9) {
        m_studioLabels[0]->setString(STUDIO_THEMES[std::clamp(studio.themeIndex, 0, THEME_COUNT - 1)].name);
        m_studioLabels[0]->limitLabelWidth(84.f, 0.50f, 0.30f);
        for (int i = 0; i < 6; ++i) {
            int value = studio.hudOff[i];
            m_studioLabels[1 + i]->setString(value == 0 ? "0" : fmt::format("{:+}", value).c_str());
            m_studioLabels[1 + i]->limitLabelWidth(44.f, 0.50f, 0.30f);
        }
        int bias = studio.clickBias;
        m_studioLabels[7]->setString(bias == 0 ? "0" : (bias > 0 ? fmt::format("late {}", bias) : fmt::format("early {}", -bias)).c_str());
        m_studioLabels[7]->limitLabelWidth(52.f, 0.46f, 0.28f);
        std::string scanText = levelScan.done ? levelScan.summary
            : (levelScan.total > 0 ? fmt::format("Scanning... {}%", static_cast<int>(100.0 * levelScan.pos / levelScan.total))
            : (levelScan.tries > 0 ? std::string("Waiting for the level objects...") : std::string("Open a level to scan it")));
        m_studioLabels[8]->setString(scanText.c_str());
        m_studioLabels[8]->limitLabelWidth(262.f, 0.42f, 0.22f);
        if (m_studioLabels.size() >= 22) {
            if (m_tab == 17 && m_scanShown != levelScan.done) {   // the scan is done (or began again): the card gets its new height
                m_scanShown = levelScan.done;
                keepScrollRebuild();
            }
            m_studioLabels[9]->setString(levelHardestText().c_str());
            m_studioLabels[9]->limitLabelWidth(262.f, 0.46f, 0.24f);
            auto const& sections = levelScan.sections;
            for (int line = 0; line < 12; ++line) {
                std::string text;
                if (!levelScan.done) {
                    text = line == 0 ? "The timeline appears after the scan" : "";
                }
                else if (sections.size() > 12 && line == 11) {
                    text = fmt::format("... and {} more", sections.size() - 11);
                }
                else if (line < static_cast<int>(sections.size())) {
                    text = sectionText(sections[line], levelScan.lastX);
                }
                auto* row = m_studioLabels[10 + line];
                row->setString(text.c_str());
                row->limitLabelWidth(262.f, 0.48f, 0.26f);
                bool busy = levelScan.done && line < static_cast<int>(sections.size()) && !(sections.size() > 12 && line == 11) &&
                    sections[line].busy;
                row->setColor(busy ? ccColor3B{ 255, 200, 140 } : ccColor3B{ 225, 240, 250 });
            }
        }
    }

    if (m_tab == 12 && m_studioLabels.size() >= 2) {
        // where the colours are really being applied right now (display.cpp decides; see the comment at the top of that file)
        bool toneWanted = display.on && !displayToneNeutral();
        bool colorWanted = display.on && !displayColorNeutral();
        char const* toneText = "Brightness, contrast, gamma: unchanged";
        char const* colorText = "Vibrance, hue: unchanged";
        ccColor3B good = themeColor({ 150, 230, 170 });
        ccColor3B shown = themeColor({ 255, 200, 140 });
        ccColor3B idle = themeColor({ 214, 184, 220 });
        ccColor3B toneColor = idle;
        ccColor3B colorColor = idle;
        if (toneWanted) {
            switch (displayRoute.tone) {
                case 1:
                    toneText = displayRoute.softened ? "Brightness, contrast, gamma: monitor only (milder, Windows refuses extremes)"
                                                     : "Brightness, contrast, gamma: monitor only, no capture sees it";
                    toneColor = good;
                    break;
                case 2:
                    toneText = "Brightness, contrast, gamma: in the game picture, streams see it";
                    toneColor = shown;
                    break;
                default:
                    toneText = "Brightness, contrast, gamma: this PC cannot do it";
                    break;
            }
        }
        if (colorWanted) {
            switch (displayRoute.color) {
                case 3:
                    colorText = "Vibrance, hue: screen effect, OBS game capture does not see it";
                    colorColor = good;
                    break;
                case 2:
                    colorText = "Vibrance, hue: in the game picture, streams see it";
                    colorColor = shown;
                    break;
                default:
                    colorText = "Vibrance, hue: this PC cannot do it";
                    break;
            }
        }
        m_studioLabels[0]->setString(toneText);
        synca::wrapLabel(m_studioLabels[0], NOTE_ROOM, NOTE_SIZE);
        m_studioLabels[0]->setColor(toneColor);
        m_studioLabels[1]->setString(colorText);
        synca::wrapLabel(m_studioLabels[1], NOTE_ROOM, NOTE_SIZE);
        m_studioLabels[1]->setColor(colorColor);
    }

    if (m_tab == 21) refreshBands();

    if (!m_keyLabels.empty()) {

        std::vector<std::string> bound;
        for (size_t i = 0; i < m_keyLabels.size(); ++i) {
            auto setting = std::dynamic_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(KEYBIND_KEYS[i]));
            std::string value = "No key";
            if (setting && !setting->getValue().empty()) value = setting->getValue().front().toString();
            bound.push_back(value);
        }
        m_keyWarning.clear();
        for (size_t i = 0; i < bound.size(); ++i) {
            bool duplicate = false;
            for (size_t j = 0; j < bound.size(); ++j) {
                if (i != j && bound[i] != "No key" && bound[i] == bound[j]) {
                    duplicate = true;
                    if (m_keyWarning.empty()) {
                        m_keyWarning = fmt::format("{} is used twice: {} and {}", bound[i], KEYBIND_ACTION_LABELS[i], KEYBIND_ACTION_LABELS[j]);
                    }
                }
            }
            if (!m_keyLabels[i]) continue;   // (it is not on the page)
            m_keyLabels[i]->setString(bound[i].c_str());
            m_keyLabels[i]->limitLabelWidth(98.f, 0.62f, 0.34f);
            m_keyLabels[i]->setColor(duplicate ? ccColor3B{ 255, 96, 96 } : synca::kit::numberColor());
        }
    }

    // the line under the page's title says what to do (and which key is used twice)
    if (m_tab == 5 && !m_searchMode && m_subtitle) {
        bool warn = m_captureKeyIndex < 0 && !m_keyWarning.empty();
        m_subtitle->setString(m_captureKeyIndex >= 0 ? synca::trText("Press a key now (Escape cancels)").c_str()
            : (warn ? m_keyWarning.c_str() : synca::trText("Tap SET KEY, then press the new key. Backspace takes the key away").c_str()));
        m_subtitle->setColor(warn ? ccColor3B { 255, 120, 120 } : themeColor(m_captureKeyIndex >= 0 ? ccColor3B { 255, 236, 150 } : ccColor3B { 255, 190, 234 }));
        synca::fitLabel(m_subtitle, 740.f, 24.f, 1.3f, 0.3f, false);
        m_subtitle->setAnchorPoint({ 0.f, 0.5f });
    }
}

void BufferMenu::buildModePage() {
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float ROW_H = 40.f;
    constexpr float PITCH = 46.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, MODE_PAGE_HEIGHT - y };
    };
    auto addPlate = [&](float y, ccColor4B color, float height) {
        (void)color;
        auto* plate = rowPlate(CARD_W, height);
        plate->setPosition(pagePoint(CONFIG_PANEL_X, y));
        m_customPage->addChild(plate, -1);
    };
    auto addLabel = [&](char const* text, float x, float y, float width, float scale, ccColor3B color) {
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->setAnchorPoint({ 0.f, 0.5f });
        label->limitLabelWidth(width, scale, scale * 0.6f);
        label->setColor(color);
        label->setPosition(pagePoint(x, y));
        m_customPage->addChild(label, 1);
    };

    // Every row has three lines: the name and the RANDOM switch, one wide slider (one handle, or two handles with RANDOM on)
    // with its number boxes, and a readout. The icons are the ones you play with, including custom ones from More Icons / a
    // texture pack (see mode_icons.cpp).
    constexpr float FIRST_ROW = 158.f;
    constexpr float WINDOW_ROW_PITCH = 116.f;
    float y = FIRST_ROW;
    static constexpr int ORDER[8] = { SM_CUBE, SM_BALL, SM_ROBOT, SM_SPIDER, SM_SHIP, SM_UFO, SM_WAVE, SM_SWING };
    static_assert(SM_COUNT == 8);
    for (int k = 0; k < SM_COUNT; ++k) {
        int i = ORDER[k];
        if (k == 0) markAt(y - 26.f, "ON THE GROUND", synca::uiart::IC_GAMEMODES);
        if (k == 4) markAt(y - 26.f, "IN THE AIR", synca::uiart::IC_FLY);
        CCNode* icon = synca::modeIconNode(i);
        if (icon) icon->setScale(0.9f);
        addWindowRow(0, i, y, MODE_PAGE_HEIGHT, icon, STUDIO_MODES[i].name, 930.f, 78.f, 0.58f);
        y += WINDOW_ROW_PITCH;
    }

    y += 8.f;
    markAt(y - 28.f, "PRESETS", synca::uiart::IC_PRESETS);
    static constexpr char const* PRESETS[3] = { "SAFE", "BALANCED", "AGGRESSIVE" };
    addPlate(y, ccc4(62, 28, 60, 255), ROW_H + 6.f);
    for (int i = 0; i < 3; ++i) {
        auto* item = actionItem(PRESETS[i], menu_selector(BufferMenu::onModePreset), i,
            84.f, 30.f, ccc4(66, 26, 62, 255));
        item->setPosition(pagePoint(929.f + 91.f * i, y));
        m_customMenu->addChild(item);
    }
    y += PITCH + 14.f;

}

// THE RELEASES (the second view of the Gamemodes page, picked in the row at the top): how long one of YOUR releases may be held back. Nothing
// is ever released for you. Three hexagon dials (shell_ui.inc: buildReleaseDials), their window rows under them
void BufferMenu::buildReleaseView() {
    static constexpr char const* RELEASE_NAMES[3] = { "Wave release", "Robot release", "Dash release" };
    float y = 158.f;
    for (int i = 0; i < 3; ++i) {
        markAt(y - 26.f, "");
        addWindowRow(2, i, y, MODE_PAGE_HEIGHT, nullptr, RELEASE_NAMES[i], 892.f, 140.f, 0.56f);
        y += 156.f;
    }
}

void BufferMenu::buildOrbPage() {
    constexpr float CARD_W = SETTINGS_W - 8.f;

    constexpr float PITCH = 46.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, ORB_PAGE_HEIGHT - y };
    };
    auto addPlate = [&](float y, ccColor4B color, float height = 40.f) {
        (void)color;
        auto* plate = rowPlate(CARD_W, height);
        plate->setPosition(pagePoint(CONFIG_PANEL_X, y));
        m_customPage->addChild(plate, -1);
    };
    auto addLabel = [&](char const* text, float x, float y, float width, float scale, ccColor3B color) {
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->setAnchorPoint({ 0.f, 0.5f });
        label->limitLabelWidth(width, scale, scale * 0.6f);
        label->setColor(color);
        label->setPosition(pagePoint(x, y));
        m_customPage->addChild(label, 1);
        return label;
    };

    auto orbSprite = [](int index) -> CCSprite* {
        static constexpr char const* FRAMES[SO_COUNT] = { "ring_01_001.png", "ring_02_001.png", "gravring_01_001.png", "ring_03_001.png",
            "dropRing_01_001.png", "gravJumpRing_01_001.png", "spiderRing_001.png", "dashRing_01_001.png", "dashRing_02_001.png" };
        if (index < 0 || index >= SO_COUNT) return nullptr;
        auto* sprite = CCSprite::createWithSpriteFrameName(FRAMES[index]);
        if (sprite) {
            auto size = sprite->getContentSize();
            sprite->setScale(28.f / std::max(1.f, std::max(size.width, size.height)));
        }
        return sprite;
    };

    // three lines per row, same as the gamemode page: name + RANDOM switch, the slider, the readout
    constexpr float FIRST_ROW = 158.f;
    constexpr float WINDOW_ROW_PITCH = 116.f;
    float y = FIRST_ROW;
    // (the order on the page; the numbers are the orbs' own: yellow, pink, red | blue, black, green | spider, dash, dash)
    static constexpr int ORDER[9] = { 0, 1, 3, 2, 4, 5, 6, 7, 8 };
    static_assert(SO_COUNT == 9);
    for (int k = 0; k < SO_COUNT; ++k) {
        if (k == 0) markAt(y - 26.f, "JUMP ORBS", synca::uiart::IC_ORBS);
        if (k == 3) markAt(y - 26.f, "GRAVITY ORBS", synca::uiart::IC_ORBS);
        if (k == 6) markAt(y - 26.f, "SPECIAL ORBS", synca::uiart::IC_ORBS);
        int i = ORDER[k];
        addWindowRow(1, i, y, ORB_PAGE_HEIGHT, orbSprite(i), STUDIO_ORBS[i].name, 928.f, 80.f, 0.56f);
        y += WINDOW_ROW_PITCH;
    }
}

// One window row (group 0 = gamemode, 1 = orb, 2 = release; y is the row's first line). Three lines:
//   name ............ RANDOM [switch]
//   one wide slider: a single handle, or two handles (FROM and TO) when RANDOM is on, with a number box at each end
//   readout in ticks / frames / milliseconds ............ (gamemodes) BUFFER [ON/OFF switch that keeps the number]
void BufferMenu::addWindowRow(int group, int index, float y, float pageHeight, CCNode* icon, char const* name,
                              float nameX, float nameWidth, float nameScale) {
    auto pagePoint = [&](float x, float py) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, pageHeight - py };
    };
    auto addLabel = [&](char const* text, float x, float ly, float width, float scale, ccColor3B color) {
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->setAnchorPoint({ 0.f, 0.5f });
        label->limitLabelWidth(width, scale, scale * 0.6f);
        label->setColor(color);
        label->setPosition(pagePoint(x, ly));
        m_customPage->addChild(label, 1);
        return label;
    };

    auto* plate = rowPlate(SETTINGS_W - 8.f, 110.f);
    plate->setPosition(pagePoint(CONFIG_PANEL_X, y + 31.f));
    m_customPage->addChild(plate, -1);
    if (icon) {
        icon->setPosition(pagePoint(903.f, y));
        m_customPage->addChild(icon, 2);
    }
    addLabel(name, nameX, y, nameWidth, nameScale, { 235, 245, 250 });

    addLabel("RANDOM", 1040.f, y, 46.f, 0.42f, { 255, 190, 235 });
    auto* random = toggleItem(500 + group * 50 + index, menu_selector(BufferMenu::onRandomToggle),
        studioGroupRandom(group, index), 58.f, 26.f);
    random->setPosition(pagePoint(1122.f, y));
    m_customMenu->addChild(random);
    m_specialToggles.push_back(random);

    float lineTwo = y + 40.f;
    int maxValue = group == 0 ? STUDIO_MODES[index].maxTicks : (group == 1 ? ORB_MAX_TICKS : 64);
    WindowRowUi row;
    row.group = group;
    row.index = index;
    // one handle: the track runs from the left edge; two handles: the FROM box takes the left end
    row.singleW = 185.f;
    row.singlePos = pagePoint(900.f + row.singleW / 2.f, lineTwo);
    row.rangeW = 130.f;
    row.rangePos = pagePoint(955.f + row.rangeW / 2.f, lineTwo);
    row.slider = RangeSlider::create(row.singleW, 0, maxValue, [this, group, index](int value, bool isLow) {
        onWindowEdit(group, index, static_cast<float>(value), isLow);
    });
    row.slider->setLowMin(1);
    row.slider->m_clip = m_customScroll;
    row.slider->setPosition(row.singlePos);
    m_customPage->addChild(row.slider, 20);

    row.lowBox = numberInput(46.f, "0", 3);
    row.lowBox->setPosition(pagePoint(917.f, lineTwo));
    row.lowBox->setCallback([this, group, index](std::string const& text) { onWindowText(group, index, true, text); });
    m_customPage->addChild(row.lowBox, 21);
    m_customInputs.push_back(row.lowBox);

    row.highBox = numberInput(46.f, "0", 3);
    row.highBox->setPosition(pagePoint(1131.f, lineTwo));
    row.highBox->setCallback([this, group, index](std::string const& text) { onWindowText(group, index, false, text); });
    m_customPage->addChild(row.highBox, 21);
    m_customInputs.push_back(row.highBox);
    // v1.63.0: both boxes can be dragged left / right too (click still types)
    synca::ui::attachDrag(row.lowBox, synca::ui::NumberSpec { 0.0, static_cast<double>(maxValue), 1.0, 5.0 }, m_customScroll);
    synca::ui::attachDrag(row.highBox, synca::ui::NumberSpec { 0.0, static_cast<double>(maxValue), 1.0, 5.0 }, m_customScroll);

    float lineThree = y + 72.f;
    row.readout = addLabel("", group == 0 ? 872.f : 892.f, lineThree, group == 0 ? 60.f : 250.f, 0.42f, synca::kit::numberColor());
    if (group == 0) {
        // v1.82.2: starts at the row's left edge and grows right (centred, a long readout ran out of the panel on the left)
        row.readout->setAnchorPoint({ 0.f, 0.5f });
        row.readout->setPosition(pagePoint(884.f, lineThree));
        // v1.84.3: P2 buffer per gamemode (Player 2 in 2-player levels and dual)
        addLabel("P2", 948.f, lineThree, 18.f, 0.38f, { 190, 215, 235 });
        auto* p2 = toggleItem(720 + index, menu_selector(BufferMenu::onModeP2), studio.modeP2[index], 46.f, 22.f);
        p2->setPosition(pagePoint(992.f, lineThree));
        m_customMenu->addChild(p2);
        m_specialToggles.push_back(p2);
        addLabel("BUFFER", 1056.f, lineThree, 40.f, 0.38f, { 190, 215, 235 });
        auto* power = toggleItem(700 + index, menu_selector(BufferMenu::onModePower), studio.modeTicks[index] > 0, 58.f, 24.f);
        power->setPosition(pagePoint(1122.f, lineThree));
        m_customMenu->addChild(power);
        m_specialToggles.push_back(power);
    }
    m_windowRows.push_back(row);
}

// the FROM box only exists for rows with RANDOM on; hidden or disabled controls take no touches
void BufferMenu::syncWindowControls(bool controlsEnabled) {
    for (auto& row : m_windowRows) {
        if (!row.slider || !row.lowBox || !row.highBox) continue;
        bool random = studioGroupRandom(row.group, row.index);
        row.slider->setEnabled(controlsEnabled);
        row.highBox->setEnabled(controlsEnabled);
        row.lowBox->setVisible(random);
        row.lowBox->setEnabled(random && controlsEnabled);
    }
}

void BufferMenu::onRandomToggle(CCObject* sender) {
    int tag = sender->getTag() - 500;
    int group = tag / 50;
    int index = tag % 50;
    if (tag < 0 || group > 2 || index >= studioGroupCount(group)) return;
    studioSetRandom(group, index, !studioGroupRandom(group, index));
    refreshSpecialPage();
    refresh();
}

// the user moved a handle (or typed in a box): the TO handle is the normal window, the FROM handle is the random range's bottom
void BufferMenu::onWindowEdit(int group, int index, float value, bool isLow) {
    if (group < 0 || group > 2 || index < 0 || index >= studioGroupCount(group)) return;
    if (isLow) {
        // same guard as the other sliders: refreshSpecialPage sets the handles, which must not call back into a refresh
        if (!studioGroupRandom(group, index)) return;
        int low = std::max(1, static_cast<int>(std::lround(value)));
        if (low == studioGroupLow(group, index)) return;
        studioSetRandomLow(group, index, low);
        refreshSpecialPage();
    }
    else if (group == 0) onModeSlider(index, value);
    else if (group == 1) onOrbSlider(index, value);
    else onReleaseSlider(index, value);
}

void BufferMenu::onWindowText(int group, int index, bool isLow, std::string const& text) {
    if (text.empty() || text.size() > 3 || group < 0 || group > 2 || index < 0 || index >= studioGroupCount(group)) return;
    int value = 0;
    try {
        value = std::stoi(text);
    }
    catch (...) {
        return;
    }
    // a half-typed number is ignored instead of being corrected under the user's fingers ("1" on the way to "16")
    bool random = studioGroupRandom(group, index);
    if (isLow) {
        if (!random || value < 1 || value > studioGroupHigh(group, index)) return;
    }
    else if (random && value < studioGroupLow(group, index)) {
        return;
    }
    onWindowEdit(group, index, static_cast<float>(value), isLow);
}

void BufferMenu::buildKeybindPage() {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PITCH = 62.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, KEY_PAGE_HEIGHT - y };
    };
    m_captureHint = nullptr;

    // v1.0.19: the eight you need; the other ones have no key until you set one, and stand behind a button
    // (m_keyLabels stays in the order of the keys themselves)
    static constexpr int SLOT[KEYBIND_COUNT] = { 1, 9, 8, 0, 10, 2, 11, 12, 5, 6, 13, 7, 14, 15, 4, 16, 3 };
    auto rowY = [](int slot) { return 196.f + PITCH * static_cast<float>(slot) + (slot >= 8 ? 142.f : slot >= 4 ? 40.f : 0.f); };
    markAt(rowY(0) - 40.f, "MAIN KEYS", synca::uiart::IC_KEYBINDS);
    markAt(rowY(4) - 40.f, "MACRO", synca::uiart::IC_MACRO);
    {
        auto* more = actionItem(m_moreKeys ? "HIDE THE OTHER KEYS" : "MORE KEYS", menu_selector(BufferMenu::onMoreKeys), 0, 240.f, 32.f, ccc4(66, 26, 62, 255));
        more->setPosition(pagePoint(CARD_X, rowY(7) + 56.f));
        m_customMenu->addChild(more);
    }
    if (m_moreKeys) markAt(rowY(8) - 40.f, "MORE KEYS", synca::uiart::IC_KEYBINDS);
    for (int i = 0; i < KEYBIND_COUNT; ++i) {
        if (SLOT[i] >= 8 && !m_moreKeys) {
            m_keyLabels.push_back(nullptr);
            continue;
        }
        float y = rowY(SLOT[i]);
        auto* card = rowPlate(CARD_W, 56.f);
        card->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(card, -1);

        auto* name = synca::trLabel(KEYBIND_ACTION_LABELS[i], synca::fontDisplay());
        name->setAnchorPoint({ 0.f, 0.5f });
        name->limitLabelWidth(CARD_W - 24.f, 0.62f, 0.36f);
        name->setColor({ 235, 245, 250 });
        name->setPosition(pagePoint(890.f, y - 14.f));
        m_customPage->addChild(name, 1);

        auto* keyPlate = gelPanel(106.f, 28.f, ccc4(24, 14, 36, 255), 9.f, false);
        keyPlate->setPosition(pagePoint(946.f, y + 13.f));
        m_customPage->addChild(keyPlate, 0);
        auto* key = synca::trLabel("...", synca::fontDisplay());
        key->limitLabelWidth(98.f, 0.62f, 0.34f);
        key->setColor(synca::kit::numberColor());
        key->setPosition(pagePoint(946.f, y + 13.f));
        m_customPage->addChild(key, 1);
        m_keyLabels.push_back(key);

        auto* button = actionItem("SET KEY", menu_selector(BufferMenu::onCaptureKey), i,
            100.f, 28.f, ccc4(66, 26, 62, 255));
        button->setPosition(pagePoint(1098.f, y + 13.f));
        m_customMenu->addChild(button);
    }
}

// STRAIGHT FLIGHT: the rows beside its preview (term_ui.inc buildStraightCard)
void BufferMenu::buildStraightPage() {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PAD_L = 890.f;
    constexpr float TOGGLE_X = 1122.f;
    constexpr float ROW = 38.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, pageHeightFor(m_tab) - y };
    };
    auto addPlate = [&](float y, ccColor4B color = ccc4(52, 24, 53, 255), float height = 32.f) {
        (void)color;
        auto* plate = height <= 40.f ? rowDivider(CARD_W, height) : rowPlate(CARD_W, height);   // v1.81.0 rows: no box
        plate->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(plate, -1);
    };
    auto addLabel = [&](char const* text, float x, float y, float width, bool caption = false) {
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->setAnchorPoint({ 0.f, 0.5f });
        label->limitLabelWidth(width, caption ? 0.48f : 0.54f, 0.34f);
        label->setColor(caption ? ccColor3B{ 255, 157, 220 } : ccColor3B{ 215, 234, 243 });
        label->setPosition(pagePoint(x, y));
        m_customPage->addChild(label, 1);
        if (caption) markCard(label);   // a new card begins here (flowCards)
    };
    auto addToggle = [&](int tag, char const* text, bool value, SEL_MenuHandler callback, float y) {
        addPlate(y);
        addLabel(text, PAD_L, y, 196.f);
        auto* toggle = toggleItem(tag, callback, value, 60.f, 26.f);
        toggle->setPosition(pagePoint(TOGGLE_X, y));
        m_customMenu->addChild(toggle);
        m_specialToggles.push_back(toggle);
    };
    auto addSlider = [&](char const* text, float y, float minimum, float maximum, float value,
                         std::function<void(geode::SliderNode*, float)> callback) {
        addPlate(y);
        addLabel(text, PAD_L, y, 106.f);
        constexpr float INPUT_W = 40.f;
        auto* input = numberInput(INPUT_W, "0", 3);
        auto* slider = styledSlider(88.f, minimum, maximum, value, std::move(callback));
        slider->linkTextInput(input, 0);
        synca::ui::attachDrag(input, synca::ui::NumberSpec { minimum, maximum, 1.0, 10.0 }, m_customScroll);   // v1.63.0: drag the box
        slider->setPosition(pagePoint(1064.f, y));
        input->setPosition(pagePoint(1132.f, y));
        m_customPage->addChild(slider, 20);
        m_customPage->addChild(input, 21);
        m_customSliders.push_back(slider);
        m_customInputs.push_back(input);
    };

    auto addNote = [&](char const* text, float y) { pageNote(text, pagePoint(PAD_L, y - 8.f)); };
    float y = 160.f;
    addLabel("GAP CENTERING (STRAIGHT FLY)", 888.f, y, 230.f, true);
    y += 34.f;
    addToggle(115, "Center me in tight gaps", studio.sfOn, menu_selector(BufferMenu::onStraightToggle), y);
    y += ROW;
    addSlider("Center strength (%)", y, 10.f, 100.f, static_cast<float>(studio.sfStrength),
        [this](geode::SliderNode*, float value) { onSfSlider(0, value); });
    y += ROW;
    addSlider("Dead zone (ticks)", y, 0.f, 6.f, static_cast<float>(studio.sfDead),
        [this](geode::SliderNode*, float value) { onSfSlider(1, value); });
    y += ROW;
    addSlider("Tight gap size (ship)", y, 40.f, 300.f, static_cast<float>(studio.sfRoom),
        [this](geode::SliderNode*, float value) { onSfSlider(2, value); });
    y += ROW;
    addSlider("Allowed drift (ship)", y, 0.f, 12.f, static_cast<float>(studio.sfDrift),
        [this](geode::SliderNode*, float value) { onSfSlider(3, value); });
    y += ROW;
    addSlider("Line height (ship)", y, -60.f, 60.f, static_cast<float>(studio.sfHeight),
        [this](geode::SliderNode*, float value) { onSfSlider(4, value); });
    y += ROW;
    addSlider("Look ahead (ship)", y, 24.f, 120.f, static_cast<float>(studio.sfLook),
        [this](geode::SliderNode*, float value) { onSfSlider(5, value); });
    y += 34.f;
    addNote("Ship: your clicks wait a few ticks to keep you on the line. Wave:", y);
    y += 20.f;
    addNote("the spam assist keeps you in the middle (Alt Assist).", y);
    y += 34.f;
    auto* best = actionItem("BEST SHIP SETTINGS", menu_selector(BufferMenu::onStraightBest), 0, 220.f, 28.f, ccc4(204, 56, 172, 255));
    best->setPosition(pagePoint(CONFIG_PANEL_X, y));
    m_customMenu->addChild(best);

    y += 52.f;
    addLabel("SHIP GUARD (TIGHT SHIP CORRIDORS)", 888.f, y, 250.f, true);
    y += 34.f;
    addToggle(141, "Switch the ship for me", studio.shipGuard, menu_selector(BufferMenu::onStudioToggle), y);
    y += ROW;
    addSlider("Ship clicks a second", y, 6.f, 20.f, static_cast<float>(studio.sfCps),
        [this](geode::SliderNode*, float value) { onSfSlider(6, value); });
    y += ROW;
    addSlider("From level (%)", y, 0.f, 99.f, static_cast<float>(studio.shipGuardFrom),
        [this](geode::SliderNode*, float value) { onGuardSlider(0, value); });
    y += ROW;
    addSlider("To level (%)", y, 1.f, 100.f, static_cast<float>(studio.shipGuardTo),
        [this](geode::SliderNode*, float value) { onGuardSlider(1, value); });
    y += 34.f;
    addNote("For a ship part like the one at about 40% of Tidal Wave: set", y);
    y += 20.f;
    addNote("From 35 and To 45. In a tight gap the ship flies the middle line", y);
    y += 20.f;
    addNote("by itself, elsewhere it switches at the last safe moment. Needs", y);
    y += 20.f;
    addNote("Practice or 'Allow in normal runs'.", y);
    refreshSpecialPage();
}

void BufferMenu::buildFunPage() {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PAD_L = 890.f;
    constexpr float TOGGLE_X = 1122.f;
    constexpr float ROW = 38.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, pageHeightFor(m_tab) - y };
    };
    auto addPlate = [&](float y) {
        auto* plate = rowDivider(CARD_W, 32.f);   // v1.81.0 no box round the row (the kit)
        plate->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(plate, -1);
    };
    auto addLabel = [&](char const* text, float x, float y, float width, bool caption) {
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->setAnchorPoint({ 0.f, 0.5f });
        label->limitLabelWidth(width, caption ? 0.48f : 0.54f, 0.34f);
        label->setColor(caption ? ccColor3B{ 255, 157, 220 } : ccColor3B{ 215, 234, 243 });
        label->setPosition(pagePoint(x, y));
        m_customPage->addChild(label, 1);
        if (caption) markCard(label);   // a new card begins here (flowCards)
    };
    auto addToggle = [&](int index, float y) {
        addPlate(y);
        addLabel(FUN_NAMES[index], PAD_L, y, 200.f, false);
        auto* toggle = toggleItem(300 + index, menu_selector(BufferMenu::onStudioToggle), studio.fun[index], 60.f, 26.f);
        toggle->setPosition(pagePoint(TOGGLE_X, y));
        m_customMenu->addChild(toggle);
        m_specialToggles.push_back(toggle);
    };
    float y = 160.f;
    addLabel("ON-SCREEN INFO (LEFT SIDE)", 888.f, y, 240.f, true);
    y += 34.f;
    for (int i = 0; i <= 12; ++i) {
        addToggle(i, y);
        y += ROW;
    }
    y += 10.f;
    addLabel("SOUNDS AND FLASHES", 888.f, y, 240.f, true);
    y += 34.f;
    for (int i = 13; i <= 16; ++i) {
        addToggle(i, y);
        y += ROW;
    }
    y += 10.f;
    addLabel("TEXT AND LOOK", 888.f, y, 240.f, true);
    y += 34.f;
    for (int i = 17; i <= 19; ++i) {
        addToggle(i, y);
        y += ROW;
    }
    y += 10.f;
    addLabel("TOO EARLY OR TOO LATE?", 888.f, y, 240.f, true);
    y += 34.f;
    addToggle(20, y);
    y += ROW;
    pageNote("After a death it says how far off your last click was: Too early! off by 0.94 frames. From 0.01 frames up to the ticks of that gamemode (Gamemodes tab).", pagePoint(PAD_L, y));
    y += 62.f;
    addLabel("WHY YOU DIED", 888.f, y, 240.f, true);
    y += 34.f;
    auto addSwitch = [&](int tag, char const* text, bool value) {
        addPlate(y);
        addLabel(text, PAD_L, y, 200.f, false);
        auto* toggle = toggleItem(tag, menu_selector(BufferMenu::onStudioToggle), value, 60.f, 26.f);
        toggle->setPosition(pagePoint(TOGGLE_X, y));
        m_customMenu->addChild(toggle);
        m_specialToggles.push_back(toggle);
        y += ROW;
    };
    addSwitch(340, "Reasons in the terminal", deaths::on());
    addSwitch(341, "Late click hints", deaths::hintsOn());
    pageNote("The terminal says after each death if you were late, the mod waited wrong or no click could save it. The last 30 deaths are kept on this PC. Hints come at spots you were late at three times.", pagePoint(PAD_L, y));
    refreshSpecialPage();
}

void BufferMenu::buildDisplayPage() {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PAD_L = 890.f;
    constexpr float TOGGLE_X = 1122.f;
    constexpr float ROW = 42.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, pageHeightFor(m_tab) - y };
    };
    auto addPlate = [&](float y) {
        auto* plate = rowDivider(CARD_W, 32.f);   // v1.81.0 no box round the row (the kit)
        plate->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(plate, -1);
    };
    auto addLabel = [&](char const* text, float x, float y, float width, bool caption) {
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->setAnchorPoint({ 0.f, 0.5f });
        label->limitLabelWidth(width, caption ? 0.48f : 0.54f, 0.30f);
        label->setColor(caption ? ccColor3B{ 255, 157, 220 } : ccColor3B{ 215, 234, 243 });
        label->setPosition(pagePoint(x, y));
        m_customPage->addChild(label, 1);
        if (caption) markCard(label);
    };
    float y = 160.f;
    addLabel("PICTURE (THE WHOLE GAME)", 888.f, y, 250.f, true);
    y += 34.f;
    addPlate(y);
    addLabel("Adjust the picture", PAD_L, y, 196.f, false);
    auto* toggle = toggleItem(600, menu_selector(BufferMenu::onStudioToggle), display.on, 60.f, 26.f);
    toggle->setPosition(pagePoint(TOGGLE_X, y));
    m_customMenu->addChild(toggle);
    m_specialToggles.push_back(toggle);
    y += ROW;
    // ON: the colours change on the monitor itself, so OBS, Discord and screen shares do not get them (the two lines at the bottom say how)
    addPlate(y);
    addLabel("Only on my monitor", PAD_L, y, 196.f, false);
    auto* monitor = toggleItem(601, menu_selector(BufferMenu::onStudioToggle), display.monitor, 60.f, 26.f);
    monitor->setPosition(pagePoint(TOGGLE_X, y));
    m_customMenu->addChild(monitor);
    m_specialToggles.push_back(monitor);
    y += ROW;
    static constexpr char const* NAMES[5] = { "Brightness", "Contrast", "Gamma", "Digital vibrance", "Hue" };
    for (int i = 0; i < 5; ++i) {
        addPlate(y);
        addLabel(NAMES[i], PAD_L, y, 106.f, false);
        constexpr float INPUT_W = 40.f;
        auto* input = numberInput(INPUT_W, "0", 3);
        auto* slider = styledSlider(88.f, 0.f, 100.f, static_cast<float>(displayValue(i)),
            [this, i](geode::SliderNode*, float v) { onDisplaySlider(i, v); });
        slider->linkTextInput(input, 0);
        synca::ui::attachDrag(input, synca::ui::NumberSpec { 0.0, 100.0, 1.0, 10.0 }, m_customScroll);
        input->setString(fmt::format("{}", displayValue(i)), false);
        slider->setPosition(pagePoint(1064.f, y));
        input->setPosition(pagePoint(1132.f, y));
        m_customPage->addChild(slider, 20);
        m_customPage->addChild(input, 21);
        m_customSliders.push_back(slider);
        m_customInputs.push_back(input);
        y += ROW;
    }
    y += 6.f;
    auto* reset = actionItem("RESET ALL", menu_selector(BufferMenu::onDisplayReset), 0, 150.f, 26.f, ccc4(66, 26, 62, 255));
    reset->setPosition(pagePoint(CARD_X, y));
    m_customMenu->addChild(reset);
    y += 40.f;
    addLabel("50% = THE GAME AS IT IS", PAD_L, y, 250.f, false);
    y += 26.f;
    addLabel("VIBRANCE 0% = BLACK AND WHITE", PAD_L, y, 250.f, false);
    y += 26.f;
    addLabel("SAVED FOR THE NEXT START (PC)", PAD_L, y, 250.f, false);
    y += 34.f;
    addLabel("WHERE THE COLOURS ARE APPLIED", 888.f, y, 250.f, true);
    for (int line = 0; line < 2; ++line) {
        y += line == 0 ? 36.f : 44.f;
        auto* plate = rowPlate(CARD_W, 40.f);   // (it holds two lines, whatever the text says)
        plate->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(plate, -1);
        auto* status = synca::trLabel("", synca::fontBody());
        status->setAnchorPoint({ 0.f, 0.5f });
        status->setPosition(pagePoint(PAD_L, y));
        m_customPage->addChild(status, 1);
        m_studioLabels.push_back(status);
    }
    refreshSpecialPage();
}

void BufferMenu::onDisplaySlider(int which, float value) {
    if (which < 0 || which > 4) return;
    int number = std::clamp(static_cast<int>(std::lround(value)), 0, 100);
    if (number == displayValue(which)) return;
    displaySet(which, number);
}

void BufferMenu::onDisplayReset(CCObject*) {
    for (int i = 0; i < 5; ++i) displaySet(i, 50);
    Mod::get()->setSavedValue("display-on", true);
    displayLoad();
    selectTab(12);
}

void BufferMenu::buildStudioPage() {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PAD_L = 890.f;
    constexpr float TOGGLE_X = 1122.f;
    constexpr float ROW = 38.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, pageHeightFor(m_tab) - y };
    };
    auto addPlate = [&](float y, ccColor4B color = ccc4(52, 24, 53, 255), float height = 32.f) {
        (void)color;
        auto* plate = height <= 40.f ? rowDivider(CARD_W, height) : rowPlate(CARD_W, height);   // v1.81.0 rows: no box
        plate->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(plate, -1);
    };
    auto addLabel = [&](char const* text, float x, float y, float width, bool caption = false) {
        auto* label = synca::trLabel(text, synca::fontDisplay());
        label->setAnchorPoint({ 0.f, 0.5f });
        synca::fitLabel(label, width, 28.f, caption ? 0.48f : 0.54f, 0.30f, false);
        label->setColor(caption ? ccColor3B{ 255, 157, 220 } : ccColor3B{ 215, 234, 243 });
        label->setPosition(pagePoint(x, y));
        m_customPage->addChild(label, 1);
        if (caption) markCard(label);
        return label;
    };
    auto addValue = [&](float x, float y) {
        auto* value = synca::trLabel("0", synca::fontDisplay());
        value->setColor({ 255, 225, 244 });
        value->setPosition(pagePoint(x, y));
        m_customPage->addChild(value, 1);
        m_studioLabels.push_back(value);
        return value;
    };
    auto addButton = [&](char const* text, SEL_MenuHandler handler, int tag, float x, float y, float w) {
        auto* item = actionItem(text, handler, tag, w, 24.f, ccc4(66, 26, 62, 255));
        item->setPosition(pagePoint(x, y));
        m_customMenu->addChild(item);
    };
    auto addToggle = [&](int tag, char const* text, bool value, float y) {
        addPlate(y);
        addLabel(text, PAD_L, y, 196.f);
        auto* toggle = toggleItem(tag, menu_selector(BufferMenu::onStudioToggle), value, 60.f, 26.f);
        toggle->setPosition(pagePoint(TOGGLE_X, y));
        m_customMenu->addChild(toggle);
        m_specialToggles.push_back(toggle);
    };
    auto addSlider = [&](char const* text, float y, float minimum, float maximum, float value, int which) {
        addPlate(y);
        addLabel(text, PAD_L, y, 106.f);
        constexpr float INPUT_W = 40.f;
        auto* input = numberInput(INPUT_W, "0", 3);
        auto* slider = styledSlider(88.f, minimum, maximum, value,
            [this, which](geode::SliderNode*, float v) { onStudioSlider(which, v); });
        slider->linkTextInput(input, 0);
        synca::ui::attachDrag(input, synca::ui::NumberSpec { minimum, maximum, 1.0, 10.0 }, m_customScroll);   // v1.63.0: drag the box
        slider->setPosition(pagePoint(1064.f, y));
        input->setPosition(pagePoint(1132.f, y));
        m_customPage->addChild(slider, 20);
        m_customPage->addChild(input, 21);
        m_customSliders.push_back(slider);
        m_customInputs.push_back(input);
    };
    static constexpr float STEP_X[4] = { 972.f, 1006.f, 1098.f, 1132.f };

    // v1.54.0: THE ALPHA'S TABS. This page is built in sections, and a tab shows only its own (studioPartsFor): Buffer Tuning, Engine, This
    // Level and Interface. A section that is not on this tab is still built (the refresh finds its values by position) but hidden, takes
    // no room and takes no clicks.
    float y = m_studioStartY;
    int sectionPart = 0;
    float sectionY = y;
    unsigned sectionPageKids = 0, sectionMenuKids = 0;
    size_t sectionMarks = m_marks.size();
    auto endSection = [&] {
        if (!sectionPart || (m_studioParts & sectionPart)) return;
        while (m_marks.size() > sectionMarks) m_marks.pop_back();   // a hidden section has no card
        auto* pageKids = m_customPage->getChildren();
        for (unsigned i = sectionPageKids; pageKids && i < pageKids->count(); ++i) {
            if (auto* node = typeinfo_cast<CCNode*>(pageKids->objectAtIndex(i)); node && node != m_customMenu) {
                node->setVisible(false);
                node->setPositionY(-100000.f);   // far away: a hidden number box can never take a click
            }
        }
        auto* menuKids = m_customMenu->getChildren();
        for (unsigned i = sectionMenuKids; menuKids && i < menuKids->count(); ++i) {
            if (auto* item = typeinfo_cast<CCMenuItem*>(menuKids->objectAtIndex(i))) {
                item->setVisible(false);
                item->setEnabled(false);
                item->setPositionY(-100000.f);
            }
        }
        y = sectionY;
    };
    auto section = [&](int part) {
        endSection();
        sectionPart = part;
        sectionY = y;
        sectionPageKids = m_customPage->getChildrenCount();
        sectionMenuKids = m_customMenu->getChildrenCount();
        sectionMarks = m_marks.size();
    };
    section(SP_PRESETS);
    addLabel("BUILT-IN PRESETS", 888.f, y, 200.f, true);
    y += 34.f;
    addPlate(y + 16.f, ccc4(62, 28, 60, 255), 70.f);
    static constexpr char const* BUILTIN_NAMES[4] = { "SAFE", "BALANCED", "AGGRESSIVE", "PERFORMANCE" };
    for (int i = 0; i < 4; ++i) {
        float bx = i % 2 == 0 ? 951.f : 1089.f;
        float by = y + (i < 2 ? 0.f : 32.f);
        auto* item = actionItem(BUILTIN_NAMES[i], menu_selector(BufferMenu::onBuiltinPreset), i, 130.f, 26.f, ccc4(66, 26, 62, 255));
        item->setPosition(pagePoint(bx, by));
        m_customMenu->addChild(item);
    }
    y += 74.f;

    section(SP_AUTO);
    addLabel("AUTO ASSISTS", 888.f, y, 200.f, true);
    y += 34.f;
    addToggle(130, "Predict moving hazards", Mod::get()->getSettingValue<bool>(AUTO_TOGGLE_KEYS[0]), y);
    y += ROW;
    addToggle(136, "Auto-on in levels with movers", studio.moversAuto, y);
    y += ROW;
    addToggle(135, "Allow assists in normal runs", Mod::get()->getSettingValue<bool>(AUTO_TOGGLE_KEYS[5]), y);
    y += ROW;
    addToggle(139, "Hide the AUTO INPUTS ON text", studio.autoTagHidden, y);
    y += ROW;
    addToggle(138, "Auto tag: start / pause / end only", studio.autoTagCompact, y);
    y += ROW;
    addSlider("Auto tag opacity (%)", y, 25.f, 100.f, static_cast<float>(studio.autoTagOpacity), 4);
    y += 28.f;
    pageNote("Auto inputs work in Practice, or with 'Allow in normal runs'. The AUTO INPUTS ON text can be hidden, dimmed, or shown only at attempt start / pause / end.",
        pagePoint(PAD_L, y - 8.f));    y += 36.f;

    section(SP_NOWHERE);   // (the themes themselves are on the ring, shell_ui.inc: this label only keeps its place in m_studioLabels)
    addValue(CARD_X, y);
    y += ROW;
    section(SP_THEME);
    y += 24.f;
    markAt(y - 24.f, "ANIMATIONS", synca::uiart::IC_SPARK);
    addPlate(y);
    addLabel("Effects", PAD_L, y, 52.f);
    {
        static constexpr char const* FX_NAMES[3] = { "CLEAN", "NORMAL", "FULL" };
        for (int i = 0; i < 3; ++i) {
            auto* item = actionItem(FX_NAMES[i], menu_selector(BufferMenu::onFxLevel), i, 66.f, 24.f,
                i == studio.fxLevel ? ccc4(222, 70, 190, 255) : ccc4(64, 28, 60, 255));
            item->setPosition(pagePoint(985.f + 72.f * static_cast<float>(i), y));
            m_customMenu->addChild(item);
        }
    }

    // v1.64.0 MOTION: how much the menus move
    y += ROW;
    addPlate(y);
    addLabel("Animations", PAD_L, y, 74.f);
    {
        static constexpr char const* Q_NAMES[3] = { "OFF", "SIMPLE", "FULL" };
        for (int i = 0; i < 3; ++i) {
            auto* item = actionItem(Q_NAMES[i], menu_selector(BufferMenu::onMotionQuality), i, 62.f, 24.f,
                i == motion::settings.quality ? ccc4(222, 70, 190, 255) : ccc4(64, 28, 60, 255));
            item->setPosition(pagePoint(990.f + 66.f * static_cast<float>(i), y));
            m_customMenu->addChild(item);
        }
    }
    y += ROW;
    addToggle(709, "Moving background", motion::settings.live, y);
    y += ROW;
    addToggle(700, "Reduced motion (fades only)", motion::settings.reduced, y);
    y += ROW;
    addToggle(701, "Theme particles", motion::settings.particles, y);
    y += ROW;
    addPlate(y);
    addLabel("Animation speed", PAD_L, y, 150.f);
    {
        synca::ui::NumberSpec spec { 0.25, 3.0, 0.05, 0.25, 2, "x", {} };
        auto* field = synca::ui::NumberField::create(spec, [] { return static_cast<double>(motion::settings.speed); }, [](double v) {
            Mod::get()->setSavedValue("motion-speed", v);
            motion::load();
        }, 70.f, 24.f, kCCMenuHandlerPriority - 2, synca::kit::numberColor());
        field->setFont(synca::fontDisplay(), 0.5f);
        field->setClip(m_customScroll);
        field->setPosition(pagePoint(1106.f, y));
        m_customPage->addChild(field, 2);
    }
    // v1.66.0: how strong the effects are, and each effect on its own
    y += ROW;
    addPlate(y);
    addLabel("Effect intensity", PAD_L, y, 150.f);
    {
        synca::ui::NumberSpec spec { 20, 100, 5, 20, 0, "%", {} };
        auto* field = synca::ui::NumberField::create(spec, [] { return static_cast<double>(motion::settings.intensity * 100.f); }, [](double v) {
            Mod::get()->setSavedValue<int64_t>("motion-intensity", static_cast<int64_t>(std::lround(v)));
            motion::load();
        }, 70.f, 24.f, kCCMenuHandlerPriority - 2, synca::kit::numberColor());
        field->setFont(synca::fontDisplay(), 0.5f);
        field->setClip(m_customScroll);
        field->setPosition(pagePoint(1106.f, y));
        m_customPage->addChild(field, 2);
    }
    static constexpr char const* FX_ROWS[6] = { "Sakura flowers", "Animated outlines", "Button effects", "Panel transitions", "Moving gradients and shines",
        "Glow (bloom)" };
    for (int i = 0; i < 6; ++i) {
        y += ROW;
        bool on = i == 0 ? motion::settings.sakura : i == 1 ? motion::settings.outlines : i == 2 ? motion::settings.buttons : i == 3 ? motion::settings.transitions
            : i == 4 ? motion::settings.gradients : motion::settings.bloom;
        addToggle(702 + i, FX_ROWS[i], on, y);
    }
    y += ROW;
    {
        auto* replay = actionItem("REPLAY TUTORIAL", menu_selector(BufferMenu::onReplayTutorial), 0, 266.f, 26.f, ccc4(204, 56, 172, 255));
        replay->setPosition(pagePoint(CARD_X, y));
        m_customMenu->addChild(replay);
    }
    // v1.66.0 FONTS: your own fonts (put a .ttf / .otf in the fonts folder; Synca turns them into the menu's fonts on this PC)


    section(SP_HUD);
    y += 48.f;
    addLabel("HUD POSITION", 888.f, y, 170.f, true);
    y += 8.f;
    float top = y + 18.f;
    static constexpr char const* HUD_NAMES[3] = { "WATERMARK", "CONSOLE PANEL", "ORB DOT" };
    static constexpr char const* STEP10[4] = { "-10", "-1", "+1", "+10" };
    for (int element = 0; element < 3; ++element) {
        addPlate(top + 52.f, ccc4(62, 28, 60, 255), 104.f);
        auto* title = addLabel(HUD_NAMES[element], PAD_L, top + 20.f, 112.f);
        title->setColor({ 255, 238, 249 });
        addButton("RESET", menu_selector(BufferMenu::onHudReset), element, 1116.f, top + 20.f, 66.f);
        for (int axis = 0; axis < 2; ++axis) {
            float rowY = top + 54.f + 32.f * axis;
            addLabel(axis == 0 ? "X (px)" : "Y (px)", PAD_L, rowY, 60.f);
            for (int k = 0; k < 4; ++k) {
                addButton(STEP10[k], menu_selector(BufferMenu::onHudStep), element * 100 + axis * 10 + k, STEP_X[k], rowY, 32.f);
            }
            addValue(1052.f, rowY);
        }
        top += 112.f;
    }

    y = top + 14.f;
    section(SP_SETUP_A);
    // the six PRESET slots are gone (v1.44.1): CONFIGS in the topbar saves named setups instead
    addLabel("SETUP", 888.f, y, 170.f, true);
    y += 32.f;
    // LANGUAGE (v1.45.0): the menu closes and opens again in the new language
    addPlate(y);
    addLabel("LANGUAGE", PAD_L, y, 90.f);
    // the 18 languages have their own tab (v2.0.0); this row jumps there
    addButton("OPEN", menu_selector(BufferMenu::onLanguage), -100, 1100.f, y, 70.f);
    y += ROW;
    addPlate(y);
    addLabel("SETUP CHECK", PAD_L, y, 80.f);
    addButton("CHECK MY SETUP", menu_selector(BufferMenu::onSetupCheck), 0, 1105.f, y, 110.f);
    y += ROW;
    section(SP_SETUP_B);
    addPlate(y);
    addLabel("SETUP CODE", PAD_L, y, 80.f);
    addButton("COPY", menu_selector(BufferMenu::onSetupCopy), 0, 1072.f, y, 50.f);
    addButton("PASTE", menu_selector(BufferMenu::onSetupPaste), 0, 1128.f, y, 50.f);
    y += ROW;
    addPlate(y);
    addLabel("UNDO LAST PRESET", PAD_L, y, 120.f);
    addButton("UNDO / REDO", menu_selector(BufferMenu::onSetupUndo), 0, 1105.f, y, 110.f);
    y += ROW;

    section(SP_CLICK);
    y += 10.f;
    addLabel("CLICK TIMING", 888.f, y, 200.f, true);
    y += 34.f;
    addPlate(y);
    addLabel("Click bias", PAD_L, y, 70.f);
    static constexpr char const* STEP2[4] = { "-2", "-1", "+1", "+2" };
    for (int k = 0; k < 4; ++k) {
        addButton(STEP2[k], menu_selector(BufferMenu::onTuneStep), k, STEP_X[k], y, 32.f);
    }
    addValue(1052.f, y);
    y += ROW;
    addSlider("Orb margin (ticks)", y, 0.f, 4.f, static_cast<float>(studio.orbMargin), 0);
    y += ROW;
    addSlider("Swing look (ticks)", y, 16.f, 96.f, static_cast<float>(studio.swingLook), 1);
    y += ROW;
    addToggle(120, "Orb confidence dot", studio.orbConfOn, y);
    y += ROW;
    addToggle(145, "Centre saves in the safe window", studio.centerSaves, y);
    y += ROW;
    section(SP_KINDS);
    y += 12.f;
    addLabel("CLICK KINDS", 888.f, y, 200.f, true);
    y += 34.f;
    addToggle(161, "Click catalogue (132 click kinds)", Mod::get()->getSettingValue<bool>("click-lexicon"), y);
    y += ROW;
    addToggle(162, "Frame-perfect care (measure windows)", Mod::get()->getSettingValue<bool>("click-fp-care"), y);
    y += ROW;
    addToggle(163, "Ledge jumps: hold to the edge", Mod::get()->getSettingValue<bool>("click-ledge-hold"), y);
    y += ROW;
    section(SP_KINDS);
    addPlate(y);
    addLabel("CLICK LIST", PAD_L, y, 120.f);
    addButton("OPEN", menu_selector(BufferMenu::onClickList), 0, 1072.f, y, 50.f);
    addButton("RESET", menu_selector(BufferMenu::onClickList), 1, 1128.f, y, 50.f);
    y += ROW;
    section(SP_SPEED);
    y += 12.f;
    addLabel("SPEED", 888.f, y, 200.f, true);
    y += 34.f;
    addPlate(y);
    addLabel("GHOST SPEED TEST", PAD_L, y, 180.f);
    addButton("TEST", menu_selector(BufferMenu::onClickList), 2, 1110.f, y, 70.f);
    y += ROW;
    section(SP_ROUTE);
    addToggle(165, "Plan my next jumps", studio.routeAssist, y);
    y += ROW;
    section(SP_ADAPT);
    y += 12.f;
    addLabel("ADAPTIVE BUFFER", 888.f, y, 200.f, true);
    y += 34.f;
    addToggle(121, "Adaptive buffer", studio.adaptiveOn, y);
    y += ROW;
    addSlider("Adaptive max (ticks)", y, 2.f, 32.f, static_cast<float>(studio.adaptiveMax), 2);
    y += ROW;
    addToggle(144, "Extra buffer near my best %", studio.frontierOn, y);
    y += ROW;
    addSlider("Near-best extra (ticks)", y, 2.f, 32.f, static_cast<float>(studio.frontierTicks), 5);
    y += ROW;
    section(SP_SPEED);
    addToggle(122, "Performance guard", studio.perfGuardOn, y);
    y += ROW;
    addSlider("Guard limit (ms)", y, 8.f, 60.f, static_cast<float>(studio.perfGuardMs), 3);
    y += ROW;
    // v1.76.3 (M3): the timing engine
    y += 12.f;
    addLabel("TIMING ENGINE", 888.f, y, 200.f, true);
    y += 34.f;
    for (int i = 0; i < sched::TIMING_COUNT; ++i) {
        y += 7.f;
        addPlate(y, ccc4(52, 24, 53, 255), 40.f);
        addLabel(sched::TIMING[i].label, PAD_L, y - 8.f, 196.f);
        // what it is doing right now (kept current by onFastRefresh)
        auto* live = synca::trLabel(" ", synca::fontBody());
        live->setAnchorPoint({ 0.f, 0.5f });
        live->setPosition(pagePoint(PAD_L, y + 11.f));
        live->setUserData(reinterpret_cast<void*>(1));
        m_customPage->addChild(live, 1);
        if (m_studioParts & SP_SPEED) m_timingLines.push_back({ live, i });
        auto* toggle = toggleItem(800 + i, menu_selector(BufferMenu::onTimingToggle), sched::option(i), 60.f, 26.f);
        toggle->setPosition(pagePoint(TOGGLE_X, y));
        m_customMenu->addChild(toggle);
        m_specialToggles.push_back(toggle);
        y += ROW + 7.f;
    }
    refreshTiming();
    section(SP_P2);
    y += 12.f;
    addLabel("PLAYERS", 888.f, y, 200.f, true);
    y += 34.f;
    addToggle(123, "Own buffer for Player 2", studio.p2Buffer, y);
    y += ROW;
    section(SP_STAGES);
    y += 12.f;
    addLabel("STAGES", 888.f, y, 200.f, true);
    y += 34.f;
    addToggle(147, "My delays on every stage", studio.stageBypass, y);
    y += ROW;
    addToggle(148, "Long-delay bypass (12+ frames)", studio.longBypass, y);
    y += ROW;
    section(SP_WHEEL);
    addToggle(149, "Invert scroll wheel", Mod::get()->getSavedValue<bool>("studio-wheel-invert", false), y);

    section(SP_SCAN);
    y += 48.f;
    addLabel("THIS LEVEL (SCAN)", 888.f, y, 200.f, true);
    y += 34.f;
    addPlate(y + 12.f, ccc4(62, 28, 60, 255), 64.f);
    addValue(1020.f, y - 6.f);
    addButton("RESCAN", menu_selector(BufferMenu::onRescan), 0, 1020.f, y + 20.f, 100.f);
    y += 58.f;
    addToggle(140, "Show the next gamemode", studio.nextModeHud, y);
    y += ROW;

    addPlate(y, ccc4(62, 28, 60, 255), 32.f);
    {
        auto* hardest = synca::trLabel("", synca::fontDisplay());
        hardest->setAnchorPoint({ 0.f, 0.5f });
        hardest->setColor({ 255, 190, 190 });
        hardest->setPosition(pagePoint(PAD_L, y));
        m_customPage->addChild(hardest, 1);
        m_studioLabels.push_back(hardest);
    }
    y += 48.f;
    addLabel("GAMEMODE TIMELINE", 888.f, y, 220.f, true);
    y += 30.f;
    constexpr int TIMELINE_LINES = 12;
    constexpr float LINE = 27.f;
    m_scanShown = levelScan.done;
    int const shownLines = m_scanShown ? std::clamp(static_cast<int>(levelScan.sections.size()), 1, TIMELINE_LINES) : 1;
    addPlate(y - 14.f + (shownLines * LINE + 10.f) / 2.f, ccc4(52, 24, 53, 255), shownLines * LINE + 10.f);
    for (int line = 0; line < TIMELINE_LINES; ++line) {
        auto* row = synca::trLabel("", synca::fontDisplay());
        row->setAnchorPoint({ 0.f, 0.5f });
        row->setColor({ 225, 240, 250 });
        row->setPosition(pagePoint(PAD_L, y - 4.f + LINE * std::min(line, shownLines - 1)));
        m_customPage->addChild(row, 1);
        m_studioLabels.push_back(row);
    }
    endSection();
    refreshSpecialPage();
}

void BufferMenu::onBuiltinPreset(CCObject* sender) {
    int index = sender->getTag();
    if (index < 0 || index > 3) return;
    studioPresetApply(studioBuiltinPreset(index));
    studioReadSettings();
    resetRhythm();
    studioPresetStage(STUDIO_STAGE_CUSTOM);
    refreshSpecialPage();
    refresh();
}

void BufferMenu::onBandInput(int band, int field, std::string const& text) {
    if (m_syncingInputs || text.empty() || band < 0 || band >= PROGRESS_BANDS || field < 0 || field > 1) return;
    int value = 0;
    try {
        value = std::stoi(text);
    }
    catch (...) {
        return;
    }
    value = std::clamp(value, 0, field == 0 ? 99 : 100);
    int current = field == 0 ? studio.bandStart[band] : studio.bandEnd[band];
    if (value == current) return;
    Mod::get()->setSavedValue(fmt::format("studio-band{}-{}", band + 1, field == 0 ? "start" : "end"), static_cast<int64_t>(value));
    studioReadSettings();
    if (auto* layer = GameManager::get()->m_playLayer) updateProgressStageBand(layer);
    refreshSpecialPage();
}

void BufferMenu::onRescan(CCObject*) {
    if (auto* layer = GameManager::get()->m_playLayer) {
        scanLevel(layer);
    }
    refreshSpecialPage();
}

void BufferMenu::onFxLevel(CCObject* sender) {
    int level = std::clamp(sender->getTag(), 0, 2);
    if (level == studio.fxLevel) return;
    studio.fxLevel = level;
    Mod::get()->setSavedValue("studio-fx-level", static_cast<int64_t>(level));
    int tab = m_tab;
    queueInMainThread([tab] {
        if (s_instance) s_instance->finishClose();
        BufferMenu::open();
        if (s_instance) s_instance->selectTab(tab);
    });
}

void BufferMenu::onTheme(CCObject* sender) {
    int tag = sender->getTag();
    int next = tag >= 100 ? std::clamp(tag - 100, 0, THEME_COUNT - 1)
        : (studio.themeIndex + (tag == 0 ? -1 : 1) + THEME_COUNT) % THEME_COUNT;
    if (next == studio.themeIndex) return;
    CCPoint from { CCDirector::get()->getWinSize().width / 2.f, CCDirector::get()->getWinSize().height / 2.f };
    if (auto* node = typeinfo_cast<CCNode*>(sender)) from = node->convertToWorldSpace({ node->getContentSize().width / 2.f, node->getContentSize().height / 2.f });
    applyTheme(next, from);
}

void BufferMenu::onFontsFolder(CCObject*) {
    synca::compat::openFolder(synca::fontsFolder());
}

void BufferMenu::onFontsReload(CCObject*) {
    synca::fontsRefresh();
    ::synca::notify("Fonts: made again from the fonts folder. Close and open the menu to see them.", geode::NotificationIcon::Info, 2.5f);
}

void BufferMenu::onMotionQuality(CCObject* sender) {
    Mod::get()->setSavedValue("motion-quality", static_cast<int64_t>(std::clamp(sender->getTag(), 0, 2)));
    motion::load();
    playUiSound("synca-ui-tick.wav"_spr);
    int tab = m_tab;
    queueInMainThread([tab] {
        if (s_instance) s_instance->selectTab(tab);
    });
}

void BufferMenu::onThemes(CCObject* sender) {
    synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
    playUiSound("synca-ui-whoosh.wav"_spr);
    synca::theme::openGallery();
}

// v1.63.0: the new colours spread out of the swatch. A picture of the screen as it is now covers it; under it the menu is built again in
// the new colours (no opening animation), then a circle cut out of the picture grows from the swatch over it.
// v1.64.0: also from the THEMES gallery (built again under the picture too) and after an accent change (the same theme, new colours)
void BufferMenu::applyTheme(int next, CCPoint from) {
    Ref<CCNode> snapshot = screenSnapshot();
    bool same = next == studio.themeIndex;
    studio.themeIndex = next;
    if (same) playUiSound("synca-ui-good.wav"_spr);
    else playThemeSound("pick", next);
    menuMusicTheme();
    Mod::get()->setSavedValue("studio-theme-id", std::string(STUDIO_THEMES[next].id));
    clearPaintCache();

    // never inside the swatch's own click (the menu that owns it is closed): the next frame builds the menu again, the one after starts the
    // reveal (so the time the rebuild took is not a jump in it)
    auto* cover = snapshot ? CCNode::create() : nullptr;
    if (cover) {
        cover->setID("synca-theme-cover");
        cover->addChild(snapshot.data());
        if (auto* scene = CCDirector::get()->getRunningScene()) scene->addChild(cover, 30001);
    }
    int tab = s_instance ? s_instance->m_tab : -1, view = s_instance ? s_instance->m_view : 0;
    Ref<CCNode> keepCover = cover;
    geode::queueInMainThread([tab, view, from, next, snapshot, keepCover] {
        if (s_instance) {
            s_instance->finishClose();
            s_quietOpen = true;
            BufferMenu::open();
            if (s_instance && tab >= 0) {
                s_instance->m_viewNext = view;
                s_instance->selectTab(tab);
            }
        }
        synca::theme::refreshGallery();
        geode::queueInMainThread([from, next, snapshot, keepCover] {
            if (keepCover) {
                if (snapshot && snapshot->getParent() == keepCover.data()) snapshot->removeFromParentAndCleanup(false);
                keepCover->removeFromParent();
            }
            themeReveal(snapshot.data(), from, next);
        });
    });
}

void BufferMenu::onHudStep(CCObject* sender) {
    static constexpr int DELTA[4] = { -10, -1, 1, 10 };
    static constexpr char const* KEYS[6] = { "studio-hud-wm-x", "studio-hud-wm-y", "studio-hud-panel-x",
        "studio-hud-panel-y", "studio-hud-dot-x", "studio-hud-dot-y" };
    int tag = sender->getTag();
    int element = tag / 100;
    int axis = (tag / 10) % 10;
    int step = tag % 10;
    if (element < 0 || element > 2 || axis > 1 || step > 3) return;
    int index = element * 2 + axis;
    int next = std::clamp(studio.hudOff[index] + DELTA[step], -900, 900);
    if (next == studio.hudOff[index]) return;
    Mod::get()->setSavedValue(KEYS[index], static_cast<int64_t>(next));
    studioReadSettings();
    applyHudLayout();
    refreshSpecialPage();
}

void BufferMenu::onHudReset(CCObject* sender) {
    static constexpr char const* KEYS[6] = { "studio-hud-wm-x", "studio-hud-wm-y", "studio-hud-panel-x",
        "studio-hud-panel-y", "studio-hud-dot-x", "studio-hud-dot-y" };
    int element = sender->getTag();
    if (element < 0 || element > 2) return;
    for (int axis = 0; axis < 2; ++axis) {
        Mod::get()->setSavedValue(KEYS[element * 2 + axis], static_cast<int64_t>(0));
    }
    studioReadSettings();
    applyHudLayout();
    refreshSpecialPage();
}

void BufferMenu::onLanguage(CCObject* sender) {
    // the Studio row's OPEN: go to the LANGUAGE tab (after this click is over: the page that holds the button is rebuilt)
    (void)sender;
    this->retain();
    geode::queueInMainThread([self = this]() {
        if (self->getParent()) self->selectTab(13);
        self->release();
    });
}

// THE LANGUAGE TAB (v2.0.0): AUTO (your system language) and the 18 languages, each in its own name, with how many menu texts it has.
// Picking one closes the menu and opens it again in that language.
void BufferMenu::buildLanguagePage() {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PITCH = 46.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, LANG_PAGE_HEIGHT - y };
    };
    // a native name needs its own letters: Cyrillic and the Romanian letters are only in Exo 2, so those names always use it
    static char const* exoFont = geode::cocos::fileExistsInSearchPaths("exo-display.fnt"_spr) ? "exo-display.fnt"_spr : synca::fontDisplay();
    auto nameFont = [](int language) {
        return (language == LANG_RU || language == LANG_UK || language == LANG_RO) ? exoFont : synca::fontDisplay();
    };
    int current = uiLanguage();
    bool isAuto = uiLanguageIsAuto();

    float y = 150.f;
    markAt(y, "LANGUAGE", synca::uiart::IC_LANGUAGE);
    y += 34.f;

    auto row = [&](int tag, std::string const& title, std::string const& sub, char const* font, bool selected, int delayIndex) {
        auto* card = selected ? gelPanel(CARD_W, 40.f, ccc4(176, 52, 150, 255), 12.f) : rowPlate(CARD_W, 42.f);
        card->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(card, -1);
        auto* name = CCLabelBMFont::create(title.c_str(), font);
        name->setAnchorPoint({ 0.f, 0.5f });
        name->limitLabelWidth(150.f, 0.56f, 0.30f);
        name->setColor(selected ? ccColor3B { 255, 255, 255 } : ccColor3B { 235, 245, 250 });
        name->setPosition(pagePoint(888.f, y - 6.f));
        m_customPage->addChild(name, 1);
        auto* subLabel = CCLabelBMFont::create(sub.c_str(), synca::fontBody());
        subLabel->setAnchorPoint({ 0.f, 0.5f });
        subLabel->limitLabelWidth(150.f, 0.72f, 0.40f);
        subLabel->setColor({ 200, 170, 220 });
        subLabel->setPosition(pagePoint(888.f, y + 10.f));
        m_customPage->addChild(subLabel, 1);
        auto* pick = actionItem(selected ? "ON" : "USE", menu_selector(BufferMenu::onPickLanguage), tag, 64.f, 26.f,
            selected ? ccc4(255, 90, 200, 255) : ccc4(66, 26, 62, 255));
        pick->setPosition(pagePoint(1116.f, y));
        m_customMenu->addChild(pick);
        (void)delayIndex;   // v1.64.1: the rows arrive with every page's cascade (theme_view.cpp); their own slide fought it and left them shifted

        y += PITCH;
    };

    int system = systemLanguage();
    row(-1, fmt::format("AUTO  ({})", languageNative(system)), synca::trText("Your system language"), nameFont(system), isAuto, 0);
    y += 8.f;
    for (int l = 0; l < LANG_COUNT; ++l) {
        std::string sub = l == LANG_EN ? std::string("English") : fmt::format("{}  {} texts", languageEnglish(l), languageCoverage(l));
        row(l, languageNative(l), sub, nameFont(l), !isAuto && l == current, l + 1);
    }
}

void BufferMenu::onPickLanguage(CCObject* sender) {
    int tag = sender ? sender->getTag() : -1;
    bool wasAuto = uiLanguageIsAuto();
    if (tag < 0) {
        if (wasAuto) return;
        setUiLanguageAuto();
    }
    else {
        if (!wasAuto && tag == uiLanguage()) return;
        setUiLanguage(tag);
    }
    ::synca::notify(fmt::format("Language: {}", tag < 0 ? std::string("Auto") : std::string(languageNative(tag))),
        geode::NotificationIcon::Success, 2.f);
    Mod::get()->setSavedValue("studio-last-tab", static_cast<int64_t>(13));
    s_reopenAfterClose = true;
    onClose(nullptr);
}

// the click catalogue (engine_clicks.cpp): every kind with this session's counts; RESET clears the counts
void BufferMenu::onClickList(CCObject* sender) {
    if (sender && sender->getTag() == 2) {
        synca::askWindow("Ghost speed", ghostSpeedTest(), "OK");
        return;
    }
    if (sender && sender->getTag() == 1) {
        clickStatsReset();
        ::synca::notify("Click counts cleared", geode::NotificationIcon::Success, 2.f);
        return;
    }
    geode::MDPopup::create("Click list", clickListMarkdown(), "OK")->show();
}

void BufferMenu::onSetupCheck(CCObject*) {
    synca::askWindow("Setup check", studioAdvice(), "OK");
}

void BufferMenu::onSetupCopy(CCObject*) {
    std::string text = "synca1;" + studioPresetSnapshot();
    bool ok = geode::utils::clipboard::write(text);
    ::synca::notify(ok ? "Setup copied to the clipboard" : "Could not copy the setup", ok ? geode::NotificationIcon::Success : geode::NotificationIcon::Error);
}

void BufferMenu::onSetupUndo(CCObject*) {
    bool ok = studioUndoSetup();
    if (ok) {
        studioReadSettings();
        applyStage();
        readSettings();
        resetRhythm();
        refreshWatermark();
        applyHudLayout();
        refreshSpecialPage();
    }
    ::synca::notify(ok ? "Setup restored (press again to redo)" : "Nothing to undo yet", ok ? geode::NotificationIcon::Success : geode::NotificationIcon::Warning);
}

void BufferMenu::onSetupPaste(CCObject*) {
    std::string text = geode::utils::clipboard::read();
    if (text.rfind("synca1;", 0) != 0) {
        ::synca::notify("The clipboard has no setup", geode::NotificationIcon::Warning);
        return;
    }
    studioPresetApply(text.substr(7));
    studioReadSettings();
    applyStage();
    readSettings();
    resetRhythm();
    refreshWatermark();
    applyHudLayout();
    refreshSpecialPage();
    ::synca::notify("Setup loaded", geode::NotificationIcon::Success);
}

void BufferMenu::onPresetSave(CCObject* sender) {
    int slot = sender->getTag();
    if (slot < 0 || slot >= PRESET_SLOTS) return;
    Mod::get()->setSavedValue(fmt::format("studio-preset-{}", slot + 1), studioPresetSnapshot());
    refreshSpecialPage();
}

void BufferMenu::onPresetLoad(CCObject* sender) {
    int slot = sender->getTag();
    if (slot < 0 || slot >= PRESET_SLOTS) return;
    std::string text = Mod::get()->getSavedValue<std::string>(fmt::format("studio-preset-{}", slot + 1), "");
    if (text.empty()) return;
    studioPresetApply(text);
    studioReadSettings();
    applyStage();
    readSettings();
    resetRhythm();
    refreshWatermark();
    applyHudLayout();
    refreshSpecialPage();
    refresh();
}

void BufferMenu::onTuneStep(CCObject* sender) {
    static constexpr int DELTA[4] = { -2, -1, 1, 2 };
    int step = sender->getTag();
    if (step < 0 || step > 3) return;
    int next = std::clamp(studio.clickBias + DELTA[step], -8, 8);
    if (next == studio.clickBias) return;
    Mod::get()->setSavedValue("studio-click-bias", static_cast<int64_t>(next));
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onStudioSlider(int which, float value) {
    static constexpr char const* KEYS[6] = { "studio-orb-margin", "studio-swing-look", "studio-adaptive-max",
        "studio-perf-guard-ms", "studio-auto-tag-opacity", "studio-frontier-ticks" };
    static constexpr int LO[6] = { 0, 16, 2, 8, 25, 2 };
    static constexpr int HI[6] = { 4, 96, 32, 60, 100, 32 };
    if (which < 0 || which > 5) return;
    int ticks = std::clamp(static_cast<int>(std::lround(value)), LO[which], HI[which]);
    int current[6] = { studio.orbMargin, studio.swingLook, studio.adaptiveMax, studio.perfGuardMs, studio.autoTagOpacity, studio.frontierTicks };
    if (ticks == current[which]) return;
    Mod::get()->setSavedValue(KEYS[which], static_cast<int64_t>(ticks));
    studioReadSettings();
    if (which == 4) refreshAutoTag();
    refreshSpecialPage();
}

void BufferMenu::onGuardSlider(int which, float value) {
    int number = std::clamp(static_cast<int>(std::lround(value)), which, 99 + which);
    if (number == (which ? studio.shipGuardTo : studio.shipGuardFrom)) return;
    Mod::get()->setSavedValue(which ? "studio-ship-guard-to" : "studio-ship-guard-from", static_cast<int64_t>(number));
    studioReadSettings();
    refreshSpecialPage();
}
void BufferMenu::onStudioToggle(CCObject* sender) {
    auto* mod = Mod::get();
    int tag = sender->getTag();
    if (tag == 130 || tag == 135) {
        char const* key = AUTO_TOGGLE_KEYS[tag - 130];
        mod->setSettingValue<bool>(key, !mod->getSettingValue<bool>(key));
        readSettings();
        refreshAutoTag();
    }
    else if (tag == 600) {
        mod->setSavedValue("display-on", !display.on);
        displayLoad();
    }
    else if (tag == 601) {
        mod->setSavedValue("display-monitor", !display.monitor);
        displayLoad();
    }
    else if (tag >= 161 && tag <= 163) {
        char const* key = tag == 161 ? "click-lexicon" : tag == 162 ? "click-fp-care" : "click-ledge-hold";
        mod->setSettingValue<bool>(key, !mod->getSettingValue<bool>(key));
    }
    else if (tag == 136) mod->setSavedValue("studio-movers-auto", !studio.moversAuto);
    else if (tag == 138) mod->setSavedValue("studio-auto-tag-compact", !studio.autoTagCompact);
    else if (tag == 139) mod->setSavedValue("studio-auto-tag-hidden", !studio.autoTagHidden);
    else if (tag == 708) {
        mod->setSavedValue("ui-kit", !mod->getSavedValue<bool>("ui-kit", true));
        rebuildPageLater();
    }
    else if (tag == 709) {
        mod->setSavedValue("motion-live", !motion::settings.live);
        motion::load();
    }
    else if (tag >= 702 && tag <= 707) {
        static constexpr char const* KEYS[6] = { "motion-sakura", "motion-outlines", "motion-buttons", "motion-transitions", "motion-gradients", "motion-bloom" };
        mod->setSavedValue(KEYS[tag - 702], !mod->getSavedValue<bool>(KEYS[tag - 702], true));
        motion::load();
    }
    else if (tag == 700 || tag == 701) {
        // v1.64.0 MOTION: reduced motion (fades only, nothing flies) and the themes' particles
        mod->setSavedValue(tag == 700 ? "motion-reduced" : "motion-particles", tag == 700 ? !motion::settings.reduced : !motion::settings.particles);
        motion::load();
    }
    else if (tag >= 300 && tag < 300 + FUN_COUNT) {
        mod->setSavedValue(fmt::format("studio-fun2-{}", tag - 300), !studio.fun[tag - 300]);
    }
    else if (tag == 340) mod->setSavedValue("why-died", !deaths::on());
    else if (tag == 341) mod->setSavedValue("late-hints", !deaths::hintsOn());
    else if (tag == 141) mod->setSavedValue("studio-ship-guard", !studio.shipGuard);
    else if (tag == 165) mod->setSavedValue("studio-route-assist", !studio.routeAssist);
    else if (tag == 140) mod->setSavedValue("studio-next-mode", !studio.nextModeHud);
    else if (tag == 144) mod->setSavedValue("studio-frontier", !studio.frontierOn);
    else if (tag == 145) mod->setSavedValue("studio-center-saves", !studio.centerSaves);
    else if (tag == 147) {
        mod->setSavedValue("studio-stage-bypass", !studio.stageBypass);
        studioReadSettings();
        applyStage();
        refreshWatermark();
    }
    else if (tag == 148) mod->setSavedValue("studio-long-bypass", !studio.longBypass);
    else if (tag == 149) mod->setSavedValue("studio-wheel-invert", !mod->getSavedValue<bool>("studio-wheel-invert", false));
    else if (tag == 120) mod->setSavedValue("studio-orb-conf", !studio.orbConfOn);
    else if (tag == 121) {
        mod->setSavedValue("studio-adaptive", !studio.adaptiveOn);
        adaptiveReset();
    }
    else if (tag == 122) {
        mod->setSavedValue("studio-perf-guard", !studio.perfGuardOn);
        perfGuard = {};
    }
    else if (tag == 123) {
        mod->setSavedValue("studio-p2-buffer", !studio.p2Buffer);
        g_p2.needsReset = true;
    }
    studioReadSettings();
    if (tag == 136) readSettings();
    refreshAutoTag();
    buf.orbConfShown = -1;
    refreshSpecialPage();
    if (tag == 141 && m_flight) m_flight->changed(8);
}

void BufferMenu::onModeStep(CCObject* sender) {
    static constexpr int DELTA[4] = { -4, -1, 1, 4 };
    int tag = sender->getTag();
    int mode = tag / 10;
    if (mode < 0 || mode >= SM_COUNT) return;
    int ticks = std::clamp(studio.modeTicks[mode] + DELTA[tag % 10], 0, STUDIO_MODES[mode].maxTicks);
    Mod::get()->setSettingValue<int64_t>(STUDIO_MODES[mode].key, ticks);
    if (ticks > 0) Mod::get()->setSavedValue(std::string(STUDIO_MODES[mode].key) + "-last", static_cast<int64_t>(ticks));
    applyStage();
    readSettings();
    refreshWatermark();
    refreshSpecialPage();
    refresh();
}

void BufferMenu::onModeSlider(int mode, float value) {
    if (mode < 0 || mode >= SM_COUNT) return;
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 0, STUDIO_MODES[mode].maxTicks);
    if (ticks == studio.modeTicks[mode]) return;
    for (int i = 0; i < SM_COUNT; ++i) {
        if (i != mode && !studio.modesLinked) continue;
        int each = std::clamp(ticks, 0, STUDIO_MODES[i].maxTicks);
        Mod::get()->setSettingValue<int64_t>(STUDIO_MODES[i].key, each);
        if (each > 0) Mod::get()->setSavedValue(std::string(STUDIO_MODES[i].key) + "-last", static_cast<int64_t>(each));
    }
    applyStage();
    readSettings();
    refreshWatermark();
    refreshSpecialPage();   // (the number beside the slider goes with your hand)
    refresh();
}

void BufferMenu::onModeLink(CCObject*) {
    bool linked = !studio.modesLinked;
    Mod::get()->setSavedValue("studio-modes-linked", linked);
    if (linked) {
        int ticks = studio.modeTicks[SM_CUBE];
        for (int i = 0; i < SM_COUNT; ++i) {
            int each = std::clamp(ticks, 0, STUDIO_MODES[i].maxTicks);
            Mod::get()->setSettingValue<int64_t>(STUDIO_MODES[i].key, each);
            if (each > 0) Mod::get()->setSavedValue(std::string(STUDIO_MODES[i].key) + "-last", static_cast<int64_t>(each));
        }
    }
    studioReadSettings();
    applyStage();
    readSettings();
    refreshWatermark();
    refreshSpecialPage();
    refresh();
}

// Presets page: the spam assist only (Safe, Aggressive, Full)
void BufferMenu::onAssistPreset(CCObject* sender) {
    onSpamPreset(sender);
}
void BufferMenu::onModeP2(CCObject* sender) {
    int mode = sender->getTag() - 720;
    if (mode < 0 || mode >= SM_COUNT) return;
    studio.modeP2[mode] = !studio.modeP2[mode];
    int mask = 0;
    for (int i = 0; i < SM_COUNT; ++i) mask |= (studio.modeP2[i] ? 1 : 0) << i;
    Mod::get()->setSavedValue<int64_t>("studio-p2-modes", mask);
    refreshSpecialPage();
}

void BufferMenu::onModePower(CCObject* sender) {
    int mode = sender->getTag() - 700;
    if (mode < 0 || mode >= SM_COUNT) return;
    auto const& info = STUDIO_MODES[mode];
    if (studio.modeTicks[mode] > 0) {
        Mod::get()->setSettingValue<int64_t>(info.key, 0);
    }
    else {
        int last = static_cast<int>(Mod::get()->getSavedValue<int64_t>(std::string(info.key) + "-last", info.fallback));
        Mod::get()->setSettingValue<int64_t>(info.key, std::max(1, last));
    }
    applyStage();
    readSettings();
    refreshWatermark();
    refreshSpecialPage();
    refresh();
}

// the page is built again on the next frame (the button that asked is part of the page: rebuilding inside its own tap would free it mid-click),
// at the same scroll position
void BufferMenu::rebuildPageLater() {
    Ref<BufferMenu> self = this;
    float scrollY = m_customScroll ? m_customScroll->m_contentLayer->getPositionY() : 0.f;
    int tab = m_tab;
    geode::queueInMainThread([self, scrollY, tab] {
        if (!self->getParent() || self->m_tab != tab) return;
        self->selectTab(tab);
        if (self->m_customScroll) self->m_customScroll->m_contentLayer->setPositionY(scrollY);
        self->refresh();
    });
}

void BufferMenu::onTimingToggle(CCObject* sender) {
    int t = sender->getTag() - 800;
    if (t < 0 || t >= sched::TIMING_COUNT) return;
    sched::setOption(t, !sched::option(t));
    refreshSpecialPage();
    refreshTiming();
    refresh();
    if (t == sched::OPT_LAG_MAP && m_tab == 16) keepScrollRebuild();   // (its card comes or goes)
}

void BufferMenu::onStraightToggle(CCObject*) {
    Mod::get()->setSavedValue("studio-sf-enabled", !studio.sfOn);
    studioReadSettings();
    refreshSpecialPage();
    refresh();
    if (m_flight) m_flight->changed(7);
}

// the values that lived longest in the ship tests of v1.0.35 (loose drops, steps, curves; a fast and a slow, shaky player)
void BufferMenu::onStraightBest(CCObject*) {
    static constexpr std::pair<char const*, int> BEST[] = { { "studio-sf-strength", 100 }, { "studio-sf-dead", 1 }, { "studio-sf-room", 120 }, { "studio-sf-drift", 1 },
        { "studio-sf-height", 0 }, { "studio-sf-look", 100 }, { "studio-sf-cps", 13 } };
    for (auto const& [key, value] : BEST) Mod::get()->setSavedValue(key, static_cast<int64_t>(value));
    Mod::get()->setSavedValue("studio-sf-enabled", true);
    studioReadSettings();
    refreshSpecialPage();
    refresh();
    if (m_flight) m_flight->changed(7);
    Notification::create(trText("Best ship settings are on"), NotificationIcon::Success)->show();
}

void BufferMenu::onStageBands(CCObject*) {
    auto* mod = Mod::get();
    bool enable = !studio.progressStageBands;
    if (enable) {
        studio.progressBaseStage = buf.stage;
        mod->setSavedValue("studio-progress-base-stage", static_cast<int64_t>(buf.stage));
    }
    mod->setSavedValue("studio-progress-stage-bands", enable);
    studioReadSettings();
    auto* layer = GameManager::get()->m_playLayer;
    if (enable && layer) {
        updateProgressStageBand(layer);
    }
    else if (!enable && buf.stage != studio.progressBaseStage) {
        buf.stage = studio.progressBaseStage;
        mod->setSavedValue("stage", buf.stage);
        resetPending();
        if (layer && !buf.autoReleased && buf.appliedInput != buf.realInput) {
            sendButton(layer, buf.realInput);
        }
        applyStage();
        readSettings();
        refreshAutoTag();
        refreshWatermark();
        refreshPanel();
    }
    refreshSpecialPage();
}
void BufferMenu::onSfSlider(int which, float value) {
    static constexpr char const* KEYS[] = { "studio-sf-strength", "studio-sf-dead", "studio-sf-room", "studio-sf-drift", "studio-sf-height", "studio-sf-look", "studio-sf-cps" };
    static constexpr int LO[] = { 10, 0, 40, 0, -60, 24, 6 };
    static constexpr int HI[] = { 100, 6, 300, 12, 60, 120, 20 };
    if (which < 0 || which > 6) return;
    int ticks = std::clamp(static_cast<int>(std::lround(value)), LO[which], HI[which]);
    int current[] = { studio.sfStrength, studio.sfDead, studio.sfRoom, studio.sfDrift, studio.sfHeight, studio.sfLook, studio.sfCps };
    if (ticks == current[which]) return;
    Mod::get()->setSavedValue(KEYS[which], static_cast<int64_t>(ticks));
    studioReadSettings();
    refreshSpecialPage();
    if (m_flight) m_flight->changed(which);
}

void BufferMenu::onBandStep(CCObject* sender) {
    static constexpr int DELTA[4] = { -5, -1, 1, 5 };
    int tag = sender->getTag();
    int band = tag / 100;
    int field = (tag / 10) % 10;
    int step = tag % 10;
    if (band < 0 || band >= PROGRESS_BANDS || field > 1 || step > 3) return;
    int& value = field == 0 ? studio.bandStart[band] : studio.bandEnd[band];
    int next = std::clamp(value + DELTA[step], 0, field == 0 ? 99 : 100);
    if (next == value) return;
    Mod::get()->setSavedValue(fmt::format("studio-band{}-{}", band + 1, field == 0 ? "start" : "end"), static_cast<int64_t>(next));
    studioReadSettings();
    if (auto* layer = GameManager::get()->m_playLayer) updateProgressStageBand(layer);
    refreshSpecialPage();
}

void BufferMenu::onModePreset(CCObject* sender) {
    static constexpr int GROUND[3] = { 8, 16, 32 };
    static constexpr int WAVE[3] = { 8, 8, 16 };
    static constexpr int SHIP[3] = { 2, 4, 8 };
    int preset = std::clamp(sender->getTag(), 0, 2);
    // keep the setup you had, so UNDO in the Studio tab brings your own windows back (this button used to overwrite them for good)
    Mod::get()->setSavedValue("studio-backup-setup", studioPresetSnapshot());
    say("gamemode windows set to the {} preset (undo on the Presets page brings your setup back)", preset == 0 ? "SAFE" : preset == 1 ? "BALANCED" : "AGGRESSIVE");
    for (int i = 0; i < SM_COUNT; ++i) {
        int ticks = i == SM_WAVE ? WAVE[preset] : i == SM_SHIP ? SHIP[preset] : GROUND[preset];
        ticks = std::clamp(ticks, 0, STUDIO_MODES[i].maxTicks);
        Mod::get()->setSettingValue<int64_t>(STUDIO_MODES[i].key, ticks);
        Mod::get()->setSavedValue(std::string(STUDIO_MODES[i].key) + "-last", static_cast<int64_t>(ticks));
    }
    applyStage();
    readSettings();
    refreshWatermark();
    refreshSpecialPage();
}

void BufferMenu::onModeUseCustom(CCObject*) {
    studioSetStage(STUDIO_STAGE_CUSTOM);
    refresh();
    refreshSpecialPage();
}

void BufferMenu::onOrbStep(CCObject* sender) {
    static constexpr int DELTA[4] = { -4, -1, 1, 4 };
    int tag = sender->getTag();
    int orb = tag / 10;
    if (orb < 0 || orb >= SO_COUNT) return;
    int ticks = std::clamp(studio.orbTicks[orb] + DELTA[tag % 10], 0, ORB_MAX_TICKS);
    if (studio.orbTicksLinked) {
        for (int i = 0; i < SO_COUNT; ++i) Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[i].key, ticks);
    }
    else {
        Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[orb].key, ticks);
    }
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onOrbSlider(int orb, float value) {
    if (orb < 0 || orb >= SO_COUNT) return;
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 0, ORB_MAX_TICKS);
    if (ticks == studio.orbTicks[orb]) return;
    if (studio.orbTicksLinked) {
        for (int i = 0; i < SO_COUNT; ++i) Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[i].key, ticks);
    }
    else {
        Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[orb].key, ticks);
    }
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onReleaseSlider(int row, float value) {
    static constexpr char const* KEYS[3] = { "wave-release-window", "robot-release-window", "dash-release-window" };
    if (row < 0 || row > 2) return;
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 0, 64);
    if (ticks == studio.releaseTicks[row]) return;
    Mod::get()->setSettingValue<int64_t>(KEYS[row], ticks);
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onOrbLink(CCObject*) {
    bool linked = !studio.orbTicksLinked;
    Mod::get()->setSettingValue<bool>("orb-ticks-linked", linked);
    if (linked) {
        int ticks = studio.orbTicks[SO_YELLOW];
        for (int i = 0; i < SO_COUNT; ++i) Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[i].key, ticks);
    }
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onOrbLinkAll(CCObject*) {
    int ticks = studio.orbTicks[SO_YELLOW];
    for (int i = 0; i < SO_COUNT; ++i) Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[i].key, ticks);
    Mod::get()->setSettingValue<bool>("orb-ticks-linked", true);
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onTpsStep(CCObject* sender) {
    int tps = std::clamp(buf.tps + sender->getTag(), TPS_MIN, TPS_MAX);
    Mod::get()->setSettingValue<int64_t>("tps", tps);
    readSettings();
    refreshWatermark();
    refreshSpecialPage();
    refresh();
}

void BufferMenu::onTpsSlider(float value) {
    if (m_syncingSlider) return;
    int tps = std::clamp(static_cast<int>(std::lround(value / 10.f)) * 10, TPS_MIN, TPS_MAX);
    if (tps == buf.tps) return;
    Mod::get()->setSettingValue<int64_t>("tps", tps);
    readSettings();
    refreshWatermark();
    refresh();
}

void BufferMenu::onCaptureKey(CCObject* sender) {
    m_captureKeyIndex = sender->getTag();
    clip::pickingKey = true;
    refreshSpecialPage();
    refreshClip();
}

void BufferMenu::acceptCapturedKey(enumKeyCodes key) {
    if (m_captureKeyIndex < 0 || m_captureKeyIndex >= KEYBIND_COUNT) return;
    if (key == KEY_None) return;
    clip::pickingKey = false;
    clip::pickedAt = std::chrono::steady_clock::now();
    if (key == KEY_Escape) {
        m_captureKeyIndex = -1;
        refreshSpecialPage();
        return;
    }
    if (key == KEY_None) return;

    if (key == KEY_Backspace || key == KEY_Delete) {
        if (auto setting = std::dynamic_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(KEYBIND_KEYS[m_captureKeyIndex]))) setting->setValue({});
        m_keyWarning.clear();
        m_captureKeyIndex = -1;
        refreshSpecialPage();
        return;
    }

    geode::KeyboardModifier modifiers;
    auto* keyboard = CCKeyboardDispatcher::get();
    if (keyboard->getShiftKeyPressed()) modifiers |= static_cast<uint8_t>(geode::KeyboardModifier::Shift);
    if (keyboard->getControlKeyPressed()) modifiers |= static_cast<uint8_t>(geode::KeyboardModifier::Control);
    if (keyboard->getAltKeyPressed()) modifiers |= static_cast<uint8_t>(geode::KeyboardModifier::Alt);
    if (keyboard->getCommandKeyPressed()) modifiers |= static_cast<uint8_t>(geode::KeyboardModifier::Super);
    auto setting = std::dynamic_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(KEYBIND_KEYS[m_captureKeyIndex]));
    if (setting) setting->setValue({ geode::Keybind(key, modifiers) });

    m_keyWarning.clear();
    if (setting && !setting->getValue().empty()) {
        auto const* ACTION_NAMES = KEYBIND_ACTION_LABELS;
        std::string mine = setting->getValue().front().toString();
        for (int i = 0; i < KEYBIND_COUNT; ++i) {
            if (i == m_captureKeyIndex) continue;
            auto other = std::dynamic_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(KEYBIND_KEYS[i]));
            if (other && !other->getValue().empty() && other->getValue().front().toString() == mine) {
                m_keyWarning = fmt::format("{} is also used by {}", mine, ACTION_NAMES[i]);
                break;
            }
        }
    }
    m_captureKeyIndex = -1;
    refreshSpecialPage();
}
