constexpr char const* AUTO_TOGGLE_KEYS[6] = { "predict-moving-objects", "", "", "", "", "auto-release-normal-runs" };

constexpr char const* KEYBIND_ACTION_LABELS[17] = { "Buffer on / off", "Panic raw input", "Change stage",
    "Open Sora menu", "Path view", "Console", "Copy log", "Forget level", "Wave direct input",
    "Frame stepper on / off", "Frame step", "Frame step x5", "Frame step back", "Record macro", "Play macro",
    "Macro tab", "Path editor" };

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
            row.readout->setString(windowReadout(row.group, row.index).c_str());
            row.readout->limitLabelWidth(row.group == 0 ? 60.f : 250.f, 0.42f, 0.2f);   // v1.82.2: gamemodes: it fits left of P2
            bool inUse = row.group != 0 || studio.perMode;
            row.readout->setColor(!inUse ? themeColor({ 150, 130, 150 }) : (random ? themeColor({ 255, 190, 235 }) : synca::kit::numberColor()));
        }
        syncWindowControls(customNow());
    }
    else if (m_tab == 7 || m_tab == 9 || m_tab == 10) {
        std::vector<int> values;
        if (m_tab == 7) {
            values = { studio.pathHorizon, studio.pathRefreshMs, studio.altWaveHorizon };
        }
        else if (m_tab == 9) {
            // Start CPS stays visible with the primary Alt Assist controls, ahead of optional advanced sliders.
            values.push_back(spam2::numberValue(11));
            if (Mod::get()->getSavedValue<bool>("alt-advanced", false)) {
                for (int i : { 3, 0, 1, 2, 4, 9, 10, 5, 6, 7, 8 }) values.push_back(spam2::numberValue(i));
            }
            std::vector<int> classic;
            if (Mod::get()->getSavedValue<bool>("alt-advanced", false)) classic = { studio.altMaxTicks, studio.altSamples, studio.altTolerance, studio.altMargin, studio.altBurstGap,
                studio.altWaveLook, studio.altWaveMinGain, studio.altSmoothPct, studio.altPlanWidth, studio.altSafeKeep,
                studio.altRoomLevels, studio.spamHold, studio.altImminent, studio.altLookMax, studio.altEdges, studio.altBeam, studio.followLength, studio.followMargin };
            values.insert(values.end(), classic.begin(), classic.end());
            // the WAVE SPAM sliders at the bottom are mod settings, and a preset changes them too (they come last, in the order they were built)
            static constexpr char const* WAVE_KEYS[10] = { "rhythm-band", "rhythm-drift", "rhythm-strict-room", "alt-spam-cps", "alt-steady-pct", "rhythm-wide-room", "human-min-gap",
                "rhythm-cps-cap", "rhythm-wall-comfort", "rhythm-room-limit" };
            for (char const* key : WAVE_KEYS) values.push_back(static_cast<int>(Mod::get()->getSettingValue<int64_t>(key)));
        }
        else {
            values = { studio.sfStrength, studio.sfGap, studio.sfDead, studio.shipGuardFrom, studio.shipGuardTo };
        }
        for (size_t i = 0; i < m_customSliders.size() && i < values.size(); ++i) {
            m_customSliders[i]->setValue(static_cast<float>(values[i]));
        }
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
        bool enabled = false;
        if (m_tab == 4 && tag == 200) {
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
            else if (tag == 701) enabled = motion::settings.particles;
            else if (tag == 140) enabled = studio.nextModeHud;
            else if (tag == 120) enabled = studio.orbConfOn;
            else if (tag == 121) enabled = studio.adaptiveOn;
            else if (tag == 144) enabled = studio.frontierOn;
            else if (tag == 145) enabled = studio.centerSaves;
            else if (tag == 161) enabled = Mod::get()->getSettingValue<bool>("click-lexicon");
            else if (tag == 162) enabled = Mod::get()->getSettingValue<bool>("click-fp-care");
            else if (tag == 163) enabled = Mod::get()->getSettingValue<bool>("click-ledge-hold");
            else if (tag == 164) enabled = !Mod::get()->getSettingValue<bool>("skip-intro");
            else if (tag == 165) enabled = Mod::get()->getSettingValue<bool>("path-trajectory");
            else if (tag == 147) enabled = studio.stageBypass;
            else if (tag == 148) enabled = studio.longBypass;
            else if (tag == 149) enabled = Mod::get()->getSavedValue<bool>("studio-wheel-invert", false);
            else if (tag == 122) enabled = studio.perfGuardOn;
            else if (tag == 123) enabled = studio.p2Buffer;
        }
        else if (m_tab == 11) {
            if (tag >= 300 && tag < 300 + FUN_COUNT) enabled = studio.fun[tag - 300];
        }
        else if (m_tab == 12) {
            if (tag == 600) enabled = display.on;
            else if (tag == 601) enabled = display.monitor;
        }
        else if (m_tab == 7 || m_tab == 9 || m_tab == 10) {
            if (tag == 100) enabled = studio.altOn;
            else if (tag >= 101 && tag <= 106) {
                static constexpr int MODES[] = { SM_WAVE, SM_SHIP, SM_BALL, SM_UFO, SM_SWING, SM_SPIDER };
                enabled = studio.altMode[MODES[tag - 101]];
            }
            else if (tag == 110) enabled = buf.showPath;
            else if (tag == 111) enabled = studio.pathShowIdle;
            else if (tag == 112) enabled = studio.pathShowClick;
            else if (tag == 114) enabled = studio.progressStageBands;
            else if (tag == 115) enabled = studio.sfOn;
            else if (tag == 116) enabled = studio.altPlan;
            else if (tag == 150) enabled = studio.altRoute;
            else if (tag == 146) enabled = studio.altJitter;
            else if (tag == 152) enabled = studio.spamControl;
            else if (tag == 153) enabled = studio.altDirect;
            else if (tag == 155) enabled = studio.altPlanner;
            else if (tag == 156) enabled = studio.altLookAdaptive;
            else if (tag == 157) enabled = studio.pathCandidates;
            else if (tag == 158) enabled = studio.pathFollow;
            else if (tag == 610) enabled = Mod::get()->getSettingValue<bool>("rhythm-follow-me");
            else if (tag == 611) enabled = Mod::get()->getSettingValue<bool>("rhythm-strict");
            else if (tag == 154) enabled = studio.pathOptions;
            else if (tag == 117) enabled = studio.altSmooth;
            else if (tag == 118) enabled = studio.pathForecast;
            else if (tag == 151) enabled = studio.routeAssist;
            else if (tag == 141) enabled = studio.shipGuard;
            else if (tag >= 760 && tag < 760 + spam2::TOGGLE_COUNT) enabled = spam2::toggleValue(tag - 760);
            else if (tag == 790) enabled = Mod::get()->getSavedValue<bool>("alt-advanced", false);
            else if (tag >= 800 && tag < 800 + sched::TIMING_COUNT) enabled = sched::option(tag - 800);
        }
        updateToggleVisual(toggle, enabled);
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
        ccColor3B idle = themeColor({ 150, 130, 150 });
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
        m_studioLabels[0]->limitLabelWidth(SETTINGS_W - 20.f, 0.46f, 0.22f);
        m_studioLabels[0]->setColor(toneColor);
        m_studioLabels[1]->setString(colorText);
        m_studioLabels[1]->limitLabelWidth(SETTINGS_W - 20.f, 0.46f, 0.22f);
        m_studioLabels[1]->setColor(colorColor);
    }

    if (m_tab == 21) {
        m_syncingInputs = true;
        for (int band = 0; band < PROGRESS_BANDS && band * 2 + 1 < static_cast<int>(m_bandLabels.size()); ++band) {
            bool active = studio.bandStart[band] < studio.bandEnd[band];
            m_bandLabels[band * 2]->setColor(active ? themeColor({ 255, 238, 249 }) : themeColor({ 150, 130, 150 }));
            m_bandLabels[band * 2 + 1]->setString(bandStageName(studio.bandStage[band]).c_str());
            m_bandLabels[band * 2 + 1]->limitLabelWidth(84.f, 0.46f, 0.28f);
            for (int field = 0; field < 2 && band * 2 + field < static_cast<int>(m_bandInputs.size()); ++field) {
                std::string text = fmt::format("{}", field == 0 ? studio.bandStart[band] : studio.bandEnd[band]);
                auto* box = m_bandInputs[band * 2 + field];
                if (box->getString() != text) {
                    box->setString(text);
                }
            }
        }
        m_syncingInputs = false;
    }

    if (!m_keyLabels.empty()) {

        std::vector<std::string> bound;
        for (size_t i = 0; i < m_keyLabels.size(); ++i) {
            auto setting = std::dynamic_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(KEYBIND_KEYS[i]));
            std::string value = "Unbound";
            if (setting && !setting->getValue().empty()) value = setting->getValue().front().toString();
            bound.push_back(value);
        }
        m_keyWarning.clear();
        for (size_t i = 0; i < bound.size(); ++i) {
            bool duplicate = false;
            for (size_t j = 0; j < bound.size(); ++j) {
                if (i != j && bound[i] != "Unbound" && bound[i] == bound[j]) {
                    duplicate = true;
                    if (m_keyWarning.empty()) {
                        m_keyWarning = fmt::format("{} is used twice: {} and {}", bound[i], KEYBIND_ACTION_LABELS[i], KEYBIND_ACTION_LABELS[j]);
                    }
                }
            }
            m_keyLabels[i]->setString(bound[i].c_str());
            m_keyLabels[i]->limitLabelWidth(98.f, 0.62f, 0.34f);
            m_keyLabels[i]->setColor(duplicate ? ccColor3B{ 255, 96, 96 } : synca::kit::numberColor());
        }
    }

    if (m_captureHint) {
        bool warn = m_captureKeyIndex < 0 && !m_keyWarning.empty();
        m_captureHint->setString(m_captureKeyIndex >= 0
            ? "Press a key now (Escape cancels)"
            : (warn ? m_keyWarning.c_str() : "Tap SET KEY, then press the new key"));
        m_captureHint->setColor(warn ? ccColor3B{ 255, 110, 110 } : ccColor3B{ 150, 190, 210 });
        m_captureHint->limitLabelWidth(SETTINGS_W - 20.f, 0.50f, 0.28f);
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
        auto* plate = gelPanel(CARD_W, height, color, 12.f);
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
    for (int i = 0; i < SM_COUNT; ++i) {
        CCNode* icon = synca::modeIconNode(i);
        if (icon) icon->setScale(0.9f);
        addWindowRow(0, i, y, MODE_PAGE_HEIGHT, icon, STUDIO_MODES[i].name, 930.f, 78.f, 0.58f);
        y += WINDOW_ROW_PITCH;
    }

    y += 8.f;
    addPlate(y, ccc4(66, 30, 62, 255), ROW_H);
    addLabel("LINK ALL MODES", 892.f, y, 150.f, 0.58f, { 245, 220, 236 });
    auto* link = toggleItem(201, menu_selector(BufferMenu::onModeLink), studio.modesLinked, 66.f, 30.f);
    link->setPosition(pagePoint(1118.f, y));
    m_customMenu->addChild(link);
    m_specialToggles.push_back(link);
    y += PITCH + 8.f;

    static constexpr char const* PRESETS[3] = { "SAFE", "BALANCED", "AGGRESSIVE" };
    addPlate(y, ccc4(62, 28, 60, 255), ROW_H + 6.f);
    for (int i = 0; i < 3; ++i) {
        auto* item = actionItem(PRESETS[i], menu_selector(BufferMenu::onModePreset), i,
            84.f, 30.f, ccc4(66, 26, 62, 255));
        item->setPosition(pagePoint(929.f + 91.f * i, y));
        m_customMenu->addChild(item);
    }
    y += PITCH + 14.f;

    // v1.63.0: THE RELEASE TICKS are here, with the gamemodes they belong to (they were on the orb page): how long one of YOUR releases
    // may be held back. Nothing is ever released for you.
    addLabel("RELEASE TICKS  (0 = mode delay)", 892.f, y, 280.f, 0.5f, { 255, 190, 235 });
    y += 30.f;
    static constexpr char const* RELEASE_NAMES[3] = { "Wave release", "Robot release", "Dash release" };
    for (int i = 0; i < 3; ++i) {
        addWindowRow(2, i, y, MODE_PAGE_HEIGHT, nullptr, RELEASE_NAMES[i], 892.f, 140.f, 0.56f);
        y += WINDOW_ROW_PITCH;
    }
}

void BufferMenu::buildOrbPage() {
    constexpr float CARD_W = SETTINGS_W - 8.f;

    constexpr float PITCH = 46.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, ORB_PAGE_HEIGHT - y };
    };
    auto addPlate = [&](float y, ccColor4B color, float height = 40.f) {
        auto* plate = gelPanel(CARD_W, height, color, 12.f);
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
    for (int i = 0; i < SO_COUNT; ++i) {
        addWindowRow(1, i, y, ORB_PAGE_HEIGHT, orbSprite(i), STUDIO_ORBS[i].name, 928.f, 80.f, 0.56f);
        y += WINDOW_ROW_PITCH;
    }
    y += 8.f;
    addPlate(y, ccc4(66, 30, 62, 255));
    addLabel("LINK ALL ORBS", 892.f, y, 150.f, 0.58f, { 245, 220, 236 });
    auto* link = toggleItem(200, menu_selector(BufferMenu::onOrbLink), studio.orbTicksLinked, 66.f, 30.f);
    link->setPosition(pagePoint(1118.f, y));
    m_customMenu->addChild(link);
    m_specialToggles.push_back(link);
    y += PITCH + 4.f;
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

    auto* plate = gelPanel(SETTINGS_W - 8.f, 108.f, ccc4(52, 24, 53, 255), 12.f);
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
    int maxValue = group == 0 ? STUDIO_MODES[index].maxTicks : (group == 1 ? 120 : 64);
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

    m_captureHint = synca::trLabel("", synca::fontDisplay());
    m_captureHint->setColor({ 150, 190, 210 });
    m_captureHint->setPosition(pagePoint(CARD_X, 152.f));
    m_customPage->addChild(m_captureHint, 1);

    for (int i = 0; i < KEYBIND_COUNT; ++i) {
        float y = 196.f + PITCH * i;
        auto* card = gelPanel(CARD_W, 54.f, ccc4(48, 22, 49, 245), 12.f);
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

void BufferMenu::buildPathAssistPage() {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PAD_L = 890.f;
    constexpr float TOGGLE_X = 1122.f;
    constexpr float ROW = 38.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, pageHeightFor(m_tab) - y };
    };
    auto addPlate = [&](float y, ccColor4B color = ccc4(52, 24, 53, 255), float height = 32.f) {
        auto* plate = height <= 40.f ? rowDivider(CARD_W, height) : gelPanel(CARD_W, height, color, 10.f);   // v1.81.0 rows: no box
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

    auto addNote = [&](char const* text, float y, float width = 270.f) {
        auto* note = synca::trLabel(text, synca::fontBody());
        note->setAnchorPoint({ 0.5f, 0.5f });
        note->limitLabelWidth(width, 0.50f, 0.28f);
        note->setColor({ 189, 150, 179 });
        note->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(note, 1);
    };
    bool onPath = m_tab == 7;
    bool onAlt = m_tab == 9;
    bool onGap = m_tab == 10;
    bool onBands = m_tab == 21;   // v1.54.0: the band cards have their own tab again (the alpha's STAGE BANDS)
    float y = 160.f;
    if (onPath) {
        addLabel("PATH VIEW", 888.f, y, 170.f, true);
        y += 32.f;
        addToggle(110, "Show predicted route", buf.showPath, menu_selector(BufferMenu::onPathToggle), y);
        y += ROW;
        addToggle(111, "Show route with no input", studio.pathShowIdle, menu_selector(BufferMenu::onPathToggle), y);
        y += ROW;
        addToggle(112, "Show route after input", studio.pathShowClick, menu_selector(BufferMenu::onPathToggle), y);
        y += ROW;
        addToggle(118, "Also draw my expected spam", studio.pathForecast, menu_selector(BufferMenu::onStudioToggle), y);
        y += ROW;
        addToggle(154, "Show hold / let-go options", studio.pathOptions, menu_selector(BufferMenu::onStudioToggle), y);
        y += ROW;
        addToggle(157, "Show the planner's other routes", studio.pathCandidates, menu_selector(BufferMenu::onStudioToggle), y);
        y += ROW;
        addToggle(151, "Plan my next jumps (1 s ahead)", studio.routeAssist, menu_selector(BufferMenu::onStudioToggle), y);
        y += ROW;
        addSlider("Path horizon", y, 24.f, 480.f, static_cast<float>(studio.pathHorizon),
            [this](geode::SliderNode*, float value) { onPathHorizonSlider(value); });
        y += ROW;
        addSlider("Path refresh (ms)", y, 8.f, 100.f, static_cast<float>(studio.pathRefreshMs),
            [this](geode::SliderNode*, float value) { onPathRefreshSlider(value); });
        y += ROW;
        addSlider("Spam path length", y, 60.f, 480.f, static_cast<float>(studio.altWaveHorizon),
            [this](geode::SliderNode*, float value) { onAltWaveHorizonSlider(value); });
        y += 34.f;
        addNote("Off = the wave path is what you hold right now, a straight line.", y);
        y += 20.f;
        addNote("On = it also draws the spam it expects from you (the old zigzag).", y);
    }
    if (onAlt) {
    // v1.68.2: ten one-tap presets of the whole wave assist; every single setting only with SHOW ADVANCED SETTINGS
    bool altAdvanced = Mod::get()->getSavedValue<bool>("alt-advanced", false);
    // v1.71.7: the ALTERNATE ASSIST / USKC WAVE header row is gone (the presets below cover it)

    addToggle(100, "Adjust my real inputs", studio.altOn, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW + 6.f;
    {
        int chosen = static_cast<int>(Mod::get()->getSavedValue<int64_t>("alt-engine-preset", -1));
        addLabel("ALT ASSIST PRESETS", PAD_L, y, 200.f, true);
        y += 30.f;
        for (int p = 0; p < ALT_ENGINE_PRESETS; ++p) {
            auto* item = actionItem(altEnginePresetName(p), menu_selector(BufferMenu::onAltEngine), p, 128.f, 28.f,
                p == chosen ? ccc4(204, 56, 172, 255) : ccc4(66, 26, 62, 255));
            item->setPosition(pagePoint(CARD_X + (p % 2 == 0 ? -67.f : 67.f), y + 34.f * (p / 2)));
            m_customMenu->addChild(item);
        }
        y += 34.f * ((ALT_ENGINE_PRESETS + 1) / 2);
        {
            auto* mine = actionItem("YOUR CONFIG", menu_selector(BufferMenu::onAltEngine), 10, 262.f, 28.f,
                chosen == 10 ? ccc4(204, 56, 172, 255) : ccc4(98, 34, 78, 255));
            mine->setPosition(pagePoint(CARD_X, y));
            m_customMenu->addChild(mine);
            y += 38.f;
        }
        addNote(chosen >= 0 && chosen < ALT_ENGINE_PRESETS ? altEnginePresetBlurb(chosen) : chosen == ALT_ENGINE_PRESETS ? "Your own saved setup." : "Pick a preset: it sets the whole wave assist at once.", y);
        y += 20.f;
        addNote("Also sets Straight Fly (gap centering), which works together with it.", y);
        y += 32.f;
        addLabel("STRAIGHT SPAM / OPEN SPACE", PAD_L, y, 235.f, true);
        y += 28.f;
        addNote("Straight handles flat or empty space; controlled handles slopes. Fill adds flips up to Target CPS.", y, 300.f);
        y += 24.f;
        addToggle(760 + 21, spam2::TOGGLES[21].label, spam2::toggleValue(21), menu_selector(BufferMenu::onA2Toggle), y);
        y += ROW;
        addToggle(760 + 22, spam2::TOGGLES[22].label, spam2::toggleValue(22), menu_selector(BufferMenu::onA2Toggle), y);
        y += ROW;
        addToggle(760 + 20, spam2::TOGGLES[20].label, spam2::toggleValue(20), menu_selector(BufferMenu::onA2Toggle), y);
        y += ROW;
        addToggle(760 + 24, spam2::TOGGLES[24].label, spam2::toggleValue(24), menu_selector(BufferMenu::onA2Toggle), y);
        y += ROW;
        addToggle(760 + 25, spam2::TOGGLES[25].label, spam2::toggleValue(25), menu_selector(BufferMenu::onA2Toggle), y);
        y += ROW;
        addSlider("Start CPS", y, static_cast<float>(spam2::NUMBERS[11].lo), static_cast<float>(spam2::NUMBERS[11].hi),
            static_cast<float>(spam2::numberValue(11)), [](geode::SliderNode*, float value) {
                spam2::setNumber(11, static_cast<int>(std::lround(value)));
            });
        y += ROW;
        addToggle(760 + 23, spam2::TOGGLES[23].label, spam2::toggleValue(23), menu_selector(BufferMenu::onA2Toggle), y);   // v1.76.1
        y += ROW;
        addToggle(760 + 19, spam2::TOGGLES[19].label, spam2::toggleValue(19), menu_selector(BufferMenu::onA2Toggle), y);
        y += ROW;
        addToggle(790, "Show advanced settings", altAdvanced, menu_selector(BufferMenu::onA2Toggle), y);
        y += ROW + 10.f;
    }

    // ---- ALTERNATE ASSIST 2.0 (v1.68.0): the fast corridor planner, orbs in every mode, presets, diagnostics
    if (altAdvanced) {
        auto a2Toggle = [&](int i) {
            addToggle(760 + i, spam2::TOGGLES[i].label, spam2::toggleValue(i), menu_selector(BufferMenu::onA2Toggle), y);
            y += ROW;
        };
        auto a2Number = [&](int i) {
            auto const& n = spam2::NUMBERS[i];
            addSlider(n.label, y, static_cast<float>(n.lo), static_cast<float>(n.hi), static_cast<float>(spam2::numberValue(i)),
                [i](geode::SliderNode*, float value) { spam2::setNumber(i, static_cast<int>(std::lround(value))); });
            y += ROW;
        };
        y += 12.f;
        addLabel("ALTERNATE ASSIST 2.0", 888.f, y, 230.f, true);
        y += 30.f;
        addNote("Plans the spam through the corridor itself: no ghost runs, no lag.", y);
        y += 26.f;
        addLabel("GENERAL", PAD_L, y, 150.f, true);
        y += 30.f;
        for (int i : { 0, 1, 2, 3, 4, 5, 20 }) a2Toggle(i);
        a2Number(3);
        addNote("Automatic: only in spam sections (narrower than the room below).", y);
        y += 20.f;
        addNote("Low confidence: the old ghost planner (or your input) takes over.", y);
        y += 30.f;
        addLabel("WAVE", PAD_L, y, 150.f, true);
        y += 30.f;
        for (int i : { 0, 1, 2, 4, 9, 10 }) a2Number(i);
        for (int i : { 6, 7, 8, 9, 10, 11 }) a2Toggle(i);
        y += 8.f;
        addLabel("ORBS (EVERY MODE)", PAD_L, y, 200.f, true);
        y += 30.f;
        for (int i : { 12, 13, 14, 15, 16, 17, 18 }) a2Toggle(i);
        y += 8.f;
        addLabel("PATTERNS", PAD_L, y, 150.f, true);
        {
            auto* current = synca::trLabel(spam2::presetName(spam2::cfg().preset), synca::fontDisplay());
            current->setAnchorPoint({ 1.f, 0.5f });
            current->limitLabelWidth(150.f, 0.46f, 0.26f);
            current->setColor({ 255, 214, 244 });
            current->setPosition(pagePoint(1150.f, y));
            m_customPage->addChild(current, 1);
        }
        y += 32.f;
        for (int p = 0; p < spam2::PRESET_COUNT; ++p) {
            bool selected = spam2::cfg().preset == p;
            auto* item = actionItem(spam2::presetName(p), menu_selector(BufferMenu::onA2Preset), p, 84.f, 26.f,
                selected ? ccc4(204, 56, 172, 255) : ccc4(66, 26, 62, 255));
            item->setPosition(pagePoint(929.f + 91.f * (p % 3), y + 30.f * (p / 3)));
            m_customMenu->addChild(item);
        }
        y += 30.f * ((spam2::PRESET_COUNT + 2) / 3) + 6.f;
        for (int i : { 5, 6, 7, 8 }) a2Number(i);
        for (int s = 0; s < 3; ++s) {
            auto* save = actionItem(fmt::format("SAVE {}", s + 1).c_str(), menu_selector(BufferMenu::onA2Preset), 20 + s, 84.f, 24.f, ccc4(66, 26, 62, 255));
            save->setPosition(pagePoint(929.f + 91.f * s, y));
            m_customMenu->addChild(save);
            auto* load = actionItem(fmt::format("LOAD {}", s + 1).c_str(), menu_selector(BufferMenu::onA2Preset), 30 + s, 84.f, 24.f, ccc4(98, 34, 78, 255));
            load->setPosition(pagePoint(929.f + 91.f * s, y + 30.f));
            m_customMenu->addChild(load);
        }
        y += 66.f;
        addNote("Presets set a starting behaviour; the corridor decides the timing.", y);
        y += 30.f;
        addLabel("DIAGNOSTICS", PAD_L, y, 150.f, true);
        y += 30.f;
        a2Toggle(19);
        addNote("CPS, effective CPS, pattern, direction, corridor, moved / passed", y);
        y += 20.f;
        addNote("edges, fallbacks, confidence and the next orb, top right.", y);
        y += 36.f;
        addLabel("CLASSIC ASSIST", 888.f, y, 230.f, true);
        y += 34.f;
    }
    if (altAdvanced) {
    addPlate(y + 29.f, ccc4(62, 28, 60, 255), 98.f);
    addLabel("ASSIST PRESET", PAD_L, y - 10.f, 170.f);
    static constexpr char const* ASSIST_NAMES[3] = { "SAFE", "BALANCED", "AGGRESSIVE" };
    for (int i = 0; i < 3; ++i) {
        auto* item = actionItem(ASSIST_NAMES[i], menu_selector(BufferMenu::onAssistPreset), i, 84.f, 24.f, ccc4(66, 26, 62, 255));
        item->setPosition(pagePoint(929.f + 91.f * i, y + 22.f));
        m_customMenu->addChild(item);
    }
    // the one-tap wave setup for Mesmerized (UNDO LAST PRESET in the Studio tab takes it back)
    auto* mesmerized = actionItem("MESMERIZED WAVE", menu_selector(BufferMenu::onMesmerizedPreset), 0, 266.f, 24.f, ccc4(98, 34, 78, 255));
    mesmerized->setPosition(pagePoint(CARD_X, y + 56.f));
    m_customMenu->addChild(mesmerized);
    y += 102.f;
    }

    addPlate(y + 33.f, ccc4(62, 28, 60, 255), 98.f);
    addLabel("SUPPORTED MODES", PAD_L, y - 4.f, 150.f, true);
    static constexpr int MODE_TAGS[] = { 101, 102, 103, 104, 105, 106 };
    static constexpr char const* MODE_NAMES[] = { "WAVE", "SHIP", "BALL", "UFO", "SWING", "SPIDER" };
    static constexpr int MODE_IDS[] = { SM_WAVE, SM_SHIP, SM_BALL, SM_UFO, SM_SWING, SM_SPIDER };
    for (size_t i = 0; i < std::size(MODE_TAGS); ++i) {
        float columnX = CARD_X + (static_cast<float>(i) - 2.5f) * 46.f;
        // the icon you play with in this gamemode (a custom one from More Icons / a texture pack if you have it equipped)
        if (auto* icon = synca::modeIconNode(MODE_IDS[i])) {
            auto size = icon->getContentSize();
            float side = std::max(1.f, std::max(size.width, size.height));
            icon->setScale(std::min(0.62f, 30.f / side));
            icon->setPosition(pagePoint(columnX, y + 14.f));
            m_customPage->addChild(icon, 2);
        }
        auto* label = synca::trLabel(MODE_NAMES[i], synca::fontDisplay());
        label->limitLabelWidth(44.f, 0.42f, 0.30f);
        label->setColor({ 215, 234, 243 });
        label->setPosition(pagePoint(columnX, y + 36.f));
        m_customPage->addChild(label, 1);
        auto* toggle = toggleItem(MODE_TAGS[i], menu_selector(BufferMenu::onAltToggle), studio.altMode[MODE_IDS[i]], 40.f, 24.f);
        toggle->setPosition(pagePoint(columnX, y + 60.f));
        m_customMenu->addChild(toggle);
        m_specialToggles.push_back(toggle);
    }
    y += 104.f;

    if (altAdvanced) {
    addSlider("Max correction", y, 1.f, 64.f, static_cast<float>(studio.altMaxTicks),
        [this](geode::SliderNode*, float value) { onAltSlider(value); });
    y += ROW;
    addSlider("Rhythm samples", y, 3.f, 7.f, static_cast<float>(studio.altSamples),
        [this](geode::SliderNode*, float value) { onAltSamplesSlider(value); });
    y += ROW;
    addSlider("Timing tolerance", y, 0.f, 8.f, static_cast<float>(studio.altTolerance),
        [this](geode::SliderNode*, float value) { onAltToleranceSlider(value); });
    y += ROW;
    addSlider("Safety margin", y, 0.f, 4.f, static_cast<float>(studio.altMargin),
        [this](geode::SliderNode*, float value) { onAltMarginSlider(value); });
    y += ROW;
    addSlider("Burst gap cutoff", y, 8.f, 48.f, static_cast<float>(studio.altBurstGap),
        [this](geode::SliderNode*, float value) { onAltBurstGapSlider(value); });
    y += ROW;
    addSlider("Wave look (ticks)", y, 4.f, 64.f, static_cast<float>(studio.altWaveLook),
        [this](geode::SliderNode*, float value) { onAltWaveLookSlider(value); });
    y += ROW;
    addSlider("Minimum gain", y, 1.f, 24.f, static_cast<float>(studio.altWaveMinGain),
        [this](geode::SliderNode*, float value) { onAltWaveMinGainSlider(value); });
    y += ROW;
    addToggle(116, "Plan 2 edges ahead", studio.altPlan, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW;
    addToggle(150, "Follow the route when stuck", studio.altRoute, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW;
    addToggle(117, "Keep the zigzag even", studio.altSmooth, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW;
    addToggle(146, "Survive timing jitter", studio.altJitter, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW;
    addToggle(152, "Spam control (wave)", studio.spamControl, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW;
    addToggle(158, "Path follow (edges ride the route)", studio.pathFollow, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW;
    addToggle(153, "Simple mode (only near death)", studio.altDirect, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW;
    addToggle(155, "Planner (routes with flips)", studio.altPlanner, menu_selector(BufferMenu::onAltToggle), y);
    y += ROW;
    addToggle(156, "Look grows in busy parts", studio.altLookAdaptive, menu_selector(BufferMenu::onAltToggle), y);

        y += ROW;
        addSlider("Even zigzag (%)", y, 0.f, 100.f, static_cast<float>(studio.altSmoothPct),
            [this](geode::SliderNode*, float value) { onMoreSlider(0, value); });
        y += ROW;
        addSlider("Plan width", y, 1.f, 8.f, static_cast<float>(studio.altPlanWidth),
            [this](geode::SliderNode*, float value) { onMoreSlider(1, value); });
        y += ROW;
        addSlider("Safe choices kept", y, 2.f, 6.f, static_cast<float>(studio.altSafeKeep),
            [this](geode::SliderNode*, float value) { onMoreSlider(2, value); });
        y += ROW;
        addSlider("Room levels", y, 1.f, 6.f, static_cast<float>(studio.altRoomLevels),
            [this](geode::SliderNode*, float value) { onMoreSlider(3, value); });
        y += ROW;
        addSlider("Path hold limit (ticks)", y, 4.f, 60.f, static_cast<float>(studio.spamHold),
            [this](geode::SliderNode*, float value) { onMoreSlider(6, value); });
        y += ROW;
        addSlider("Act when death within (t)", y, 1.f, 64.f, static_cast<float>(studio.altImminent),
            [this](geode::SliderNode*, float value) { onMoreSlider(7, value); });
        y += ROW;
        addSlider("Wave look max (t)", y, 8.f, 64.f, static_cast<float>(studio.altLookMax),
            [this](geode::SliderNode*, float value) { onMoreSlider(8, value); });
        y += ROW;
        addSlider("Edges ahead", y, 1.f, 6.f, static_cast<float>(studio.altEdges),
            [this](geode::SliderNode*, float value) { onMoreSlider(9, value); });
        y += ROW;
        addSlider("Routes kept (beam)", y, 1.f, 8.f, static_cast<float>(studio.altBeam),
            [this](geode::SliderNode*, float value) { onMoreSlider(10, value); });
        y += ROW;
        addSlider("Route length (t)", y, 40.f, 200.f, static_cast<float>(studio.followLength),
            [this](geode::SliderNode*, float value) { onMoreSlider(11, value); });
        y += ROW;
        addSlider("Route margin (t)", y, 1.f, 12.f, static_cast<float>(studio.followMargin),
            [this](geode::SliderNode*, float value) { onMoreSlider(12, value); });
        y += 48.f;
        addLabel("WAVE SPAM (CLICKS PER SECOND)", 888.f, y, 250.f, true);
        y += 34.f;
        addToggle(610, "Follow my CPS", Mod::get()->getSettingValue<bool>("rhythm-follow-me"), menu_selector(BufferMenu::onStudioToggle), y);
        y += ROW;
        addToggle(611, "Strict in tight corridors", Mod::get()->getSettingValue<bool>("rhythm-strict"), menu_selector(BufferMenu::onStudioToggle), y);
        y += ROW;
        {
            static constexpr char const* WAVE_NAMES[10] = { "Fixed CPS band", "Drift (ticks)", "Strict corridor (t)", "Take over from CPS", "Steady counts from %", "Full route, wide gaps", "Human limit (ticks)",
                "CPS cap (fastest)", "Stay off the walls (t)", "Zigzag room limit (t)" };
            static constexpr float WAVE_LO[10] = { 0.f, 0.f, 6.f, 1.f, 30.f, 0.f, 2.f, 8.f, 0.f, 6.f };
            static constexpr float WAVE_HI[10] = { 20.f, 12.f, 80.f, 40.f, 100.f, 120.f, 12.f, 21.f, 30.f, 80.f };
            static constexpr char const* WAVE_KEYS[10] = { "rhythm-band", "rhythm-drift", "rhythm-strict-room", "alt-spam-cps", "alt-steady-pct", "rhythm-wide-room", "human-min-gap",
                "rhythm-cps-cap", "rhythm-wall-comfort", "rhythm-room-limit" };
            for (int w = 0; w < 10; ++w) {
                addSlider(WAVE_NAMES[w], y, WAVE_LO[w], WAVE_HI[w], static_cast<float>(Mod::get()->getSettingValue<int64_t>(WAVE_KEYS[w])),
                    [this, w](geode::SliderNode*, float value) { onWaveSetting(w, value); });
                y += ROW;
            }
        }
        y += 4.f;
        addNote("Follow my CPS: the path is planned at YOUR click rate. Off = the fixed band.", y);
        y += 20.f;
        addNote("Strict: in a tight corridor it only helps at about 13+ CPS or more.", y);
        y += 20.f;
        addNote("Human limit: no route may flip faster than this (5 ticks = about 24 CPS).", y);
        y += 20.f;
        addNote("CPS cap: the most the assist plays. Your own clicks are not slowed.", y);
        y += 20.f;
        addNote("Stay off the walls: wide gaps keep this far from walls and saws (0 = off).", y);
        y += 20.f;
        addNote("Zigzag room limit: the steady zigzag is tried up to this much room.", y);
        y += 36.f;
    }
    }
    if (onBands) {
        y = 150.f;
        addLabel("STAGE BANDS", 888.f, y, 220.f, true);
        y += 34.f;
        addToggle(114, "Auto switch by level %", studio.progressStageBands, menu_selector(BufferMenu::onPathToggle), y);
        y += 30.f;
        {
            auto* hint = synca::trLabel("Pick a stage for each % range. PER MODE = your Gamemodes ticks.", synca::fontBody());
            hint->limitLabelWidth(CARD_W - 16.f, 0.46f, 0.30f);
            hint->setColor({ 189, 150, 179 });
            hint->setPosition(pagePoint(CARD_X, y));
            m_customPage->addChild(hint, 1);
        }

        constexpr float BAND_H = 140.f;
        constexpr float BAND_PITCH = 146.f;
        float bandTop = y + 14.f;
        static constexpr char const* STEP_TEXT[4] = { "-5", "-1", "+1", "+5" };
        static constexpr float STEP_X[4] = { 972.f, 1006.f, 1098.f, 1132.f };
        for (int band = 0; band < PROGRESS_BANDS; ++band) {
            addPlate(bandTop + BAND_H / 2.f, ccc4(62, 28, 60, 255), BAND_H);

            float rowY = bandTop + 20.f;
            auto* title = synca::trLabel(fmt::format("BAND {}", band + 1).c_str(), synca::fontDisplay());
            title->setAnchorPoint({ 0.f, 0.5f });
            title->limitLabelWidth(66.f, 0.50f, 0.34f);
            title->setColor({ 255, 238, 249 });
            title->setPosition(pagePoint(PAD_L, rowY));
            m_customPage->addChild(title, 1);
            m_bandLabels.push_back(title);
            for (int dir = 0; dir < 2; ++dir) {
                auto* arrow = actionItem(dir == 0 ? "<" : ">", menu_selector(BufferMenu::onBandStage), band * 10 + dir,
                    32.f, 24.f, ccc4(66, 26, 62, 255));
                arrow->setPosition(pagePoint(dir == 0 ? 972.f : 1132.f, rowY));
                m_customMenu->addChild(arrow);
            }
            auto* stageName = synca::trLabel("", synca::fontDisplay());
            stageName->setColor({ 255, 225, 244 });
            stageName->setPosition(pagePoint(1052.f, rowY));
            m_customPage->addChild(stageName, 1);
            m_bandLabels.push_back(stageName);

            for (int field = 0; field < 2; ++field) {
                float fieldY = bandTop + 54.f + 32.f * field;
                auto* caption = synca::trLabel(field == 0 ? "FROM %" : "TO %", synca::fontDisplay());
                caption->setAnchorPoint({ 0.f, 0.5f });
                caption->limitLabelWidth(56.f, 0.46f, 0.32f);
                caption->setColor({ 215, 234, 243 });
                caption->setPosition(pagePoint(PAD_L, fieldY));
                m_customPage->addChild(caption, 1);
                for (int k = 0; k < 4; ++k) {
                    auto* item = actionItem(STEP_TEXT[k], menu_selector(BufferMenu::onBandStep), band * 100 + field * 10 + k,
                        32.f, 24.f, ccc4(66, 26, 62, 255));
                    item->setPosition(pagePoint(STEP_X[k], fieldY));
                    m_customMenu->addChild(item);
                }

                auto* box = numberInput(44.f, "0", 3);
                box->setPosition(pagePoint(1052.f, fieldY));
                box->setCallback([this, band, field](std::string const& text) { onBandInput(band, field, text); });
                synca::ui::attachDrag(box, synca::ui::NumberSpec { 0.0, 100.0, 1.0, 10.0 }, m_customScroll);
                m_customPage->addChild(box, 21);
                m_customInputs.push_back(box);
                m_bandInputs.push_back(box);
            }
            // FROM HERE / TO HERE take the percent you are at in the level, CLEAR empties the band (the alpha's band card)
            {
                float btnY = bandTop + 114.f;   // v1.71.7: inside the card, smaller
                static constexpr char const* BTN[3] = { "FROM HERE", "TO HERE", "CLEAR" };
                static constexpr float BTN_X[3] = { 946.f, 1040.f, 1124.f };
                static constexpr float BTN_W[3] = { 82.f, 82.f, 58.f };
                for (int k = 0; k < 3; ++k) {
                    auto* item = actionItem(BTN[k], menu_selector(BufferMenu::onGenericAction), (k + 1) * 100 + band, BTN_W[k], 20.f,
                        ccc4(140, 30, 100, 255));
                    item->setPosition(pagePoint(BTN_X[k], btnY));
                    m_customMenu->addChild(item);
                }
            }
            // the band's colour along its left edge
            {
                static constexpr ccColor4B EDGE[4] = { { 90, 190, 255, 255 }, { 255, 205, 110, 255 }, { 255, 110, 190, 255 }, { 110, 230, 130, 255 } };
                if (auto* edge = paintedPanel(4.f, BAND_H - 16.f, 2.f, GlassKind::Button, EDGE[band % 4], 1.f, false)) {
                    edge->setPosition(pagePoint(CARD_X - CARD_W / 2.f + 8.f, bandTop + BAND_H / 2.f));
                    m_customPage->addChild(edge, 1);
                }
            }
            bandTop += BAND_PITCH;
        }

    }
    if (onGap) {
        addLabel("GAP CENTERING (STRAIGHT FLY)", 888.f, y, 230.f, true);
        y += 34.f;
        addToggle(115, "Center me in 1-block gaps", studio.sfOn, menu_selector(BufferMenu::onAltToggle), y);
        y += ROW;
        addSlider("Center strength (%)", y, 10.f, 100.f, static_cast<float>(studio.sfStrength),
            [this](geode::SliderNode*, float value) { onSfSlider(0, value); });
        y += ROW;
        addSlider("Gap size", y, 12.f, 48.f, static_cast<float>(studio.sfGap),
            [this](geode::SliderNode*, float value) { onSfSlider(1, value); });
        y += ROW;
        addSlider("Dead zone (ticks)", y, 0.f, 6.f, static_cast<float>(studio.sfDead),
            [this](geode::SliderNode*, float value) { onSfSlider(2, value); });
        y += 34.f;
        addNote("Needs the alternate assist on. In a 1-block gap each edge waits", y);
        y += 20.f;
        addNote("so your zigzag turns at symmetric points around the middle.", y);

        y += 52.f;
        addLabel("SHIP GUARD (TIGHT SHIP CORRIDORS)", 888.f, y, 250.f, true);
        y += 34.f;
        addToggle(141, "Switch the ship for me", studio.shipGuard, menu_selector(BufferMenu::onStudioToggle), y);
        y += ROW;
        addSlider("From level (%)", y, 0.f, 99.f, static_cast<float>(studio.shipGuardFrom),
            [this](geode::SliderNode*, float value) { onMoreSlider(4, value); });
        y += ROW;
        addSlider("To level (%)", y, 1.f, 100.f, static_cast<float>(studio.shipGuardTo),
            [this](geode::SliderNode*, float value) { onMoreSlider(5, value); });
        y += 34.f;
        addNote("For a ship part like the one at about 40% of Tidal Wave: set", y);
        y += 20.f;
        addNote("From 35 and To 45. When holding or letting go would hit a wall,", y);
        y += 20.f;
        addNote("it switches at the last safe moment. Needs Practice or 'Allow in", y);
        y += 20.f;
        addNote("normal runs'. Your own input comes back as soon as it is safe.", y);
    }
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
    addLabel("50% = THE GAME AS IT IS", 888.f, y, 250.f, true);
    y += 26.f;
    addLabel("VIBRANCE 0% = BLACK AND WHITE", 888.f, y, 250.f, true);
    y += 26.f;
    addLabel("SAVED FOR THE NEXT START (PC)", 888.f, y, 250.f, true);
    y += 34.f;
    addLabel("WHERE THE COLOURS ARE APPLIED", 888.f, y, 250.f, true);
    for (int line = 0; line < 2; ++line) {
        y += 22.f;
        auto* status = synca::trLabel("", synca::fontBody());
        status->setAnchorPoint({ 0.f, 0.5f });
        status->setPosition(pagePoint(CARD_X - CARD_W / 2.f + 6.f, y));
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
        auto* plate = height <= 40.f ? rowDivider(CARD_W, height) : gelPanel(CARD_W, height, color, 10.f);   // v1.81.0 rows: no box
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
    auto endSection = [&] {
        if (!sectionPart || (m_studioParts & sectionPart)) return;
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
    {
        auto* hint = synca::trLabel("Auto inputs work in Practice, or with 'Allow in normal runs'. The AUTO INPUTS ON text can be hidden, dimmed, or shown only at attempt start / pause / end.", synca::fontBody());
        hint->limitLabelWidth(CARD_W - 16.f, 0.46f, 0.28f);
        hint->setColor({ 189, 150, 179 });
        hint->setPosition(pagePoint(CARD_X, y));
        m_customPage->addChild(hint, 1);
    }
    y += 36.f;

    section(SP_THEME);
    addLabel("COLOR THEME", 888.f, y, 170.f, true);
    y += 34.f;
    // v1.64.0: the theme in use as a card (its painted scene, its particles moving over it); the card and THEMES open the gallery
    {
        constexpr float TH = 100.f;
        auto* body = CCNode::create();
        body->setContentSize({ CARD_W, TH });
        body->ignoreAnchorPointForPosition(false);
        body->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* frame = gelPanel(CARD_W + 6.f, TH + 6.f, ccc4(255, 90, 200, 255), 14.f)) {
            frame->setPosition({ CARD_W / 2.f, TH / 2.f });
            body->addChild(frame, 0);
        }
        if (auto* thumb = synca::theme::makeThumbnail(studio.themeIndex, CARD_W, TH, 12.f)) {
            thumb->setPosition({ CARD_W / 2.f, TH / 2.f });
            body->addChild(thumb, 1);
        }
        if (auto* amb = synca::theme::makeAmbient(CARD_W, TH, studio.themeIndex, 0.3f)) {
            amb->setPosition({ CARD_W / 2.f, TH / 2.f });
            body->addChild(amb, 2);
        }
        auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onThemes));
        item->setPosition(pagePoint(CARD_X, y + TH / 2.f));
        m_customMenu->addChild(item);
        motion::Hover::attach(item, 1.03f);
        y += TH + 14.f;
    }
    addValue(CARD_X, y);
    y += ROW;
    addButton("BROWSE ALL THEMES", menu_selector(BufferMenu::onThemes), 0, CARD_X, y, CARD_W - 20.f);
    y += ROW;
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
    addPlate(y);
    addLabel("WELCOME", PAD_L, y, 80.f);
    addButton("REPLAY", menu_selector(BufferMenu::onReplayWelcome), 0, 1105.f, y, 110.f);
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
    section(SP_INTRO);
    addToggle(164, "Startup animation", !Mod::get()->getSettingValue<bool>("skip-intro"), y);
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
    section(SP_PATHLIGHT);
    addToggle(165, "Path view: light trajectory", Mod::get()->getSettingValue<bool>("path-trajectory"), y);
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
        addPlate(y);
        addLabel(sched::TIMING[i].label, PAD_L, y, 196.f);
        auto* toggle = toggleItem(800 + i, menu_selector(BufferMenu::onA2Toggle), sched::option(i), 60.f, 26.f);
        toggle->setPosition(pagePoint(TOGGLE_X, y));
        m_customMenu->addChild(toggle);
        m_specialToggles.push_back(toggle);
        y += ROW;
    }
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
    addPlate(y - 14.f + (TIMELINE_LINES * LINE + 10.f) / 2.f, ccc4(52, 24, 53, 255), TIMELINE_LINES * LINE + 10.f);
    for (int line = 0; line < TIMELINE_LINES; ++line) {
        auto* row = synca::trLabel("", synca::fontDisplay());
        row->setAnchorPoint({ 0.f, 0.5f });
        row->setColor({ 225, 240, 250 });
        row->setPosition(pagePoint(PAD_L, y - 4.f + LINE * line));
        m_customPage->addChild(row, 1);
        m_studioLabels.push_back(row);
    }
    section(SP_CALIB);
    buildCalibration(y);
    endSection();
    refreshSpecialPage();
}

void BufferMenu::onBuiltinPreset(CCObject* sender) {
    int index = sender->getTag();
    if (index < 0 || index > 3) return;
    studioPresetApply(studioBuiltinPreset(index));
    studioReadSettings();
    resetAlternateRhythm();
    buf.lastPathUpdate = {};
    studioSetStage(STUDIO_STAGE_CUSTOM);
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
    buf.lastPathUpdate = {};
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
    playUiSound("synca-ui-good.wav"_spr);
    studio.themeIndex = next;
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
    int tab = s_instance ? s_instance->m_tab : -1;
    Ref<CCNode> keepCover = cover;
    geode::queueInMainThread([tab, from, next, snapshot, keepCover] {
        if (s_instance) {
            s_instance->finishClose();
            s_quietOpen = true;
            BufferMenu::open();
            if (s_instance && tab >= 0) s_instance->selectTab(tab);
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
    int next = std::clamp(studio.hudOff[index] + DELTA[step], -400, 400);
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

void BufferMenu::onReplayWelcome(CCObject*) {
    replayWelcome();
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
    auto* hint = synca::trLabel("Pick a language. AUTO follows your system language.", synca::fontBody());
    hint->limitLabelWidth(CARD_W - 16.f, 0.9f, 0.5f);
    hint->setColor({ 222, 200, 240 });
    hint->setPosition(pagePoint(CARD_X, y));
    m_customPage->addChild(hint, 1);
    y += 40.f;

    auto row = [&](int tag, std::string const& title, std::string const& sub, char const* font, bool selected, int delayIndex) {
        auto* card = gelPanel(CARD_W, 40.f, selected ? ccc4(176, 52, 150, 255) : ccc4(48, 22, 49, 245), 12.f);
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
        FLAlertLayer::create("Ghost speed", ghostSpeedTest(), "OK")->show();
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
    FLAlertLayer::create("Setup check", studioAdvice(), "OK")->show();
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
        resetAlternateRhythm();
        refreshWatermark();
        applyHudLayout();
        buf.lastPathUpdate = {};
        refreshSpecialPage();
    }
    ::synca::notify(ok ? "Setup restored (press again to redo)" : "Nothing to undo yet", ok ? geode::NotificationIcon::Success : geode::NotificationIcon::Warning);
}

void BufferMenu::onSetupPaste(CCObject*) {
    std::string text = geode::utils::clipboard::read();
    if (text.rfind("synca1;", 0) != 0) {
        ::synca::notify("The clipboard has no Sora setup", geode::NotificationIcon::Warning);
        return;
    }
    studioPresetApply(text.substr(7));
    studioReadSettings();
    applyStage();
    readSettings();
    resetAlternateRhythm();
    refreshWatermark();
    applyHudLayout();
    buf.lastPathUpdate = {};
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
    resetAlternateRhythm();
    refreshWatermark();
    applyHudLayout();
    buf.lastPathUpdate = {};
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
    if (which < 0 || which > 6) return;
    int ticks = std::clamp(static_cast<int>(std::lround(value)), LO[which], HI[which]);
    int current[6] = { studio.orbMargin, studio.swingLook, studio.adaptiveMax, studio.perfGuardMs, studio.autoTagOpacity, studio.frontierTicks };
    if (ticks == current[which]) return;
    Mod::get()->setSavedValue(KEYS[which], static_cast<int64_t>(ticks));
    studioReadSettings();
    if (which == 4) refreshAutoTag();
    refreshSpecialPage();
}

void BufferMenu::onWaveSetting(int which, float value) {
    static constexpr char const* KEYS[10] = { "rhythm-band", "rhythm-drift", "rhythm-strict-room", "alt-spam-cps", "alt-steady-pct", "rhythm-wide-room", "human-min-gap",
        "rhythm-cps-cap", "rhythm-wall-comfort", "rhythm-room-limit" };
    static constexpr int LO[10] = { 0, 0, 6, 1, 30, 0, 2, 8, 0, 6 };
    static constexpr int HI[10] = { 20, 12, 80, 40, 100, 120, 12, 21, 30, 80 };
    if (which < 0 || which > 9) return;
    int number = std::clamp(static_cast<int>(std::lround(value)), LO[which], HI[which]);
    if (number == static_cast<int>(Mod::get()->getSettingValue<int64_t>(KEYS[which]))) return;
    Mod::get()->setSettingValue<int64_t>(KEYS[which], number);
    if (which == 6) readSettings();   // the human limit is read once into the engine
}

void BufferMenu::onMoreSlider(int which, float value) {
    static constexpr char const* KEYS[13] = { "studio-alt-smooth-pct", "studio-alt-plan-width", "studio-alt-safe-keep",
        "studio-alt-room-levels", "studio-ship-guard-from", "studio-ship-guard-to", "studio-spam-hold", "studio-alt-imminent", "studio-alt-look-max", "studio-alt-edges", "studio-alt-beam", "studio-follow-length", "studio-follow-margin" };
    static constexpr int LO[13] = { 0, 1, 2, 1, 0, 1, 4, 1, 8, 1, 1, 40, 1 };
    static constexpr int HI[13] = { 100, 8, 6, 6, 99, 100, 60, 64, 64, 6, 8, 200, 12 };
    if (which < 0 || which > 12) return;
    int number = std::clamp(static_cast<int>(std::lround(value)), LO[which], HI[which]);
    int current[13] = { studio.altSmoothPct, studio.altPlanWidth, studio.altSafeKeep, studio.altRoomLevels,
        studio.shipGuardFrom, studio.shipGuardTo, studio.spamHold, studio.altImminent, studio.altLookMax, studio.altEdges, studio.altBeam, studio.followLength, studio.followMargin };
    if (number == current[which]) return;
    Mod::get()->setSavedValue(KEYS[which], static_cast<int64_t>(number));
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
    else if (tag >= 161 && tag <= 165) {
        char const* key = tag == 161 ? "click-lexicon" : tag == 162 ? "click-fp-care" : tag == 163 ? "click-ledge-hold" : tag == 165 ? "path-trajectory" : "skip-intro";
        mod->setSettingValue<bool>(key, !mod->getSettingValue<bool>(key));
    }
    else if (tag == 610 || tag == 611) {
        char const* key = tag == 610 ? "rhythm-follow-me" : "rhythm-strict";
        mod->setSettingValue<bool>(key, !mod->getSettingValue<bool>(key));
    }
    else if (tag == 136) mod->setSavedValue("studio-movers-auto", !studio.moversAuto);
    else if (tag == 138) mod->setSavedValue("studio-auto-tag-compact", !studio.autoTagCompact);
    else if (tag == 139) mod->setSavedValue("studio-auto-tag-hidden", !studio.autoTagHidden);
    else if (tag == 708) {
        mod->setSavedValue("ui-kit", !mod->getSavedValue<bool>("ui-kit", true));
        rebuildPageLater();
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
    else if (tag == 118) mod->setSavedValue("studio-path-forecast", !studio.pathForecast);
    else if (tag == 151) mod->setSavedValue("studio-route-assist", !studio.routeAssist);
    else if (tag == 154) mod->setSavedValue("studio-path-options", !studio.pathOptions);
    else if (tag == 157) mod->setSavedValue("studio-path-candidates", !studio.pathCandidates);
    else if (tag == 141) mod->setSavedValue("studio-ship-guard", !studio.shipGuard);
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
    if (studio.modesLinked) refreshSpecialPage();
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

void BufferMenu::onAssistPreset(CCObject* sender) {
    int index = sender->getTag();
    if (index < 0 || index > 2) return;
    studioPresetApply(studioAssistPreset(index));
    studioReadSettings();
    resetAlternateRhythm();
    buf.lastPathUpdate = {};
    refreshSpecialPage();
    refresh();
}

// the aggressive wave setup for Mesmerized (see studioMesmerizedPreset); it goes through the same path as the other presets, so UNDO LAST PRESET
// (Studio tab) puts every value it changed back
void BufferMenu::onMesmerizedPreset(CCObject*) {
    studioPresetApply(studioMesmerizedPreset());
    studioReadSettings();
    readSettings();
    resetAlternateRhythm();
    buf.lastPathUpdate = {};
    refreshSpecialPage();
    refresh();
    ::synca::notify("Mesmerized wave setup is on. UNDO LAST PRESET (Studio tab) takes it back.", geode::NotificationIcon::Success, 3.f);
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

void BufferMenu::onAltEngine(CCObject* sender) {
    int p = std::clamp(sender->getTag(), 0, ALT_ENGINE_PRESETS);
    studioPresetApply(p == ALT_ENGINE_PRESETS ? std::string(ALT_OWNER_CONFIG) : altEnginePreset(p));
    Mod::get()->setSavedValue<int64_t>("alt-engine-preset", p);
    studioReadSettings();
    readSettings();
    spam2::reload();
    resetAlternateRhythm();
    buf.lastPathUpdate = {};
    if (p == ALT_ENGINE_PRESETS) say("alt assist preset: your config");
    else say("alt assist preset: {} ({})", altEnginePresetName(p), altEnginePresetBlurb(p));
    rebuildPageLater();
}

void BufferMenu::onA2Toggle(CCObject* sender) {
    if (sender->getTag() == 790) {
        auto* mod = Mod::get();
        mod->setSavedValue("alt-advanced", !mod->getSavedValue<bool>("alt-advanced", false));
        rebuildPageLater();
        return;
    }
    if (int t = sender->getTag() - 800; t >= 0 && t < sched::TIMING_COUNT) {
        sched::setOption(t, !sched::option(t));
        refresh();
        return;
    }
    int i = sender->getTag() - 760;
    if (i < 0 || i >= spam2::TOGGLE_COUNT) return;
    spam2::setToggle(i, !spam2::toggleValue(i));
    refreshSpecialPage();
    refresh();
}

void BufferMenu::onA2Preset(CCObject* sender) {
    int tag = sender->getTag();
    if (tag >= 0 && tag < spam2::PRESET_COUNT) spam2::setPreset(tag);
    else if (tag >= 20 && tag < 23) spam2::saveCustom(tag - 20);
    else if (tag >= 30 && tag < 33 && !spam2::loadCustom(tag - 30)) say("alternate assist 2.0: slot {} is empty (SAVE it first)", tag - 29);
    // the page is built again (the lit pattern and the custom numbers), at the same scroll position
    rebuildPageLater();
}

void BufferMenu::onAltToggle(CCObject* sender) {
    auto* mod = Mod::get();
    int tag = sender->getTag();
    if (tag == 100) {
        mod->setSavedValue("studio-alt-enabled", !studio.altOn);
    }
    else if (tag == 115) {
        mod->setSavedValue("studio-sf-enabled", !studio.sfOn);
    }
    else if (tag == 116) {
        mod->setSavedValue("studio-alt-plan", !studio.altPlan);
    }
    else if (tag == 150) {
        mod->setSavedValue("studio-alt-route", !studio.altRoute);
    }
    else if (tag == 117) {
        mod->setSavedValue("studio-alt-smooth", !studio.altSmooth);
    }
    else if (tag == 152) {
        mod->setSavedValue("studio-spam-control", !studio.spamControl);
    }
    else if (tag == 153) {
        mod->setSavedValue("studio-alt-direct", !studio.altDirect);
    }
    else if (tag == 158) {
        mod->setSavedValue("studio-path-follow", !studio.pathFollow);
    }
    else if (tag == 155) {
        mod->setSavedValue("studio-alt-planner", !studio.altPlanner);
    }
    else if (tag == 156) {
        mod->setSavedValue("studio-alt-look-adaptive", !studio.altLookAdaptive);
    }
    else if (tag == 146) {
        mod->setSavedValue("studio-alt-jitter", !studio.altJitter);
    }
    else if (tag >= 101 && tag <= 106) {
        static constexpr int MODES[] = { SM_WAVE, SM_SHIP, SM_BALL, SM_UFO, SM_SWING, SM_SPIDER };
        static constexpr char const* KEYS[] = {
            "studio-alt-wave", "studio-alt-ship", "studio-alt-ball", "studio-alt-ufo", "studio-alt-swing", "studio-alt-spider"
        };
        int index = tag - 101;
        mod->setSavedValue(KEYS[index], !studio.altMode[MODES[index]]);
    }
    studioReadSettings();
    resetAlternateRhythm();
    refreshSpecialPage();
    refresh();
}

void BufferMenu::onPathToggle(CCObject* sender) {
    auto* mod = Mod::get();
    int tag = sender->getTag();
    if (tag == 110) {
        buf.showPath = !buf.showPath;
        studio.pathEnabled = buf.showPath;
        mod->setSavedValue("studio-path-enabled", studio.pathEnabled);
        buf.lastPathUpdate = {};
        if (buf.pathNode) buf.pathNode->clear();
    }
    else if (tag == 111) {
        studio.pathShowIdle = !studio.pathShowIdle;
        mod->setSavedValue("studio-path-show-idle", studio.pathShowIdle);
    }
    else if (tag == 112) {
        studio.pathShowClick = !studio.pathShowClick;
        mod->setSavedValue("studio-path-show-click", studio.pathShowClick);
    }
    else if (tag == 114) {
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
    }
    refreshSpecialPage();
}

void BufferMenu::onAltSlider(float value) {
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 1, 64);
    if (ticks == studio.altMaxTicks) return;
    Mod::get()->setSavedValue("studio-alt-max-delay", static_cast<int64_t>(ticks));
    studioReadSettings();
    refreshSpecialPage();
    refresh();
}

void BufferMenu::onUSKCPreset(CCObject*) {
    auto* mod = Mod::get();

    mod->setSavedValue("studio-alt-enabled", true);
    mod->setSavedValue("studio-alt-wave", true);
    mod->setSavedValue("studio-alt-ship", false);
    mod->setSavedValue("studio-alt-ball", false);
    mod->setSavedValue("studio-alt-ufo", false);
    mod->setSavedValue("studio-alt-swing", false);
    mod->setSavedValue("studio-alt-spider", false);
    mod->setSavedValue("studio-alt-max-delay", static_cast<int64_t>(8));
    mod->setSavedValue("studio-alt-samples", static_cast<int64_t>(3));
    mod->setSavedValue("studio-alt-tolerance", static_cast<int64_t>(3));
    mod->setSavedValue("studio-alt-margin", static_cast<int64_t>(1));
    mod->setSavedValue("studio-alt-burst-gap", static_cast<int64_t>(30));
    mod->setSavedValue("studio-alt-wave-look", static_cast<int64_t>(12));
    mod->setSavedValue("studio-alt-wave-min-gain", static_cast<int64_t>(1));
    mod->setSavedValue("studio-alt-wave-horizon", static_cast<int64_t>(96));
    mod->setSavedValue("studio-sf-enabled", false);
    mod->setSavedValue("studio-sf-strength", static_cast<int64_t>(100));
    mod->setSavedValue("studio-sf-gap", static_cast<int64_t>(26));
    mod->setSavedValue("studio-sf-dead", static_cast<int64_t>(1));

    mod->setSavedValue("studio-path-enabled", true);
    mod->setSavedValue("studio-path-show-idle", true);
    mod->setSavedValue("studio-path-show-click", false);
    mod->setSavedValue("studio-path-horizon", static_cast<int64_t>(120));
    mod->setSavedValue("studio-path-refresh-ms", static_cast<int64_t>(24));

    mod->setSettingValue<bool>("auto-release-normal-runs", false);
    buf.showPath = true;
    buf.lastPathUpdate = {};
    if (buf.pathNode) buf.pathNode->clear();
    readSettings();
    resetAlternateRhythm();
    refreshSpecialPage();
    refresh();
}

void BufferMenu::onAltSamplesSlider(float value) {
    int samples = std::clamp(static_cast<int>(std::lround(value)), 3, 7);
    if (samples == studio.altSamples) return;
    Mod::get()->setSavedValue("studio-alt-samples", static_cast<int64_t>(samples));
    studioReadSettings();
    resetAlternateRhythm();
    refreshSpecialPage();
}

void BufferMenu::onAltToleranceSlider(float value) {
    int tolerance = std::clamp(static_cast<int>(std::lround(value)), 0, 8);
    if (tolerance == studio.altTolerance) return;
    Mod::get()->setSavedValue("studio-alt-tolerance", static_cast<int64_t>(tolerance));
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onAltMarginSlider(float value) {
    int margin = std::clamp(static_cast<int>(std::lround(value)), 0, 4);
    if (margin == studio.altMargin) return;
    Mod::get()->setSavedValue("studio-alt-margin", static_cast<int64_t>(margin));
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onAltBurstGapSlider(float value) {
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 8, 48);
    if (ticks == studio.altBurstGap) return;
    Mod::get()->setSavedValue("studio-alt-burst-gap", static_cast<int64_t>(ticks));
    studioReadSettings();
    resetAlternateRhythm();
    refreshSpecialPage();
}

void BufferMenu::onAltWaveHorizonSlider(float value) {
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 60, 480);
    if (ticks == studio.altWaveHorizon) return;
    Mod::get()->setSavedValue("studio-alt-wave-horizon", static_cast<int64_t>(ticks));
    studioReadSettings();
    resetAlternateRhythm();
    buf.lastPathUpdate = {};
    refreshSpecialPage();
}

void BufferMenu::onPathRefreshSlider(float value) {
    int ms = std::clamp(static_cast<int>(std::lround(value)), 8, 100);
    if (ms == studio.pathRefreshMs) return;
    Mod::get()->setSavedValue("studio-path-refresh-ms", static_cast<int64_t>(ms));
    studioReadSettings();
    buf.lastPathUpdate = {};
    refreshSpecialPage();
}

void BufferMenu::onAltWaveLookSlider(float value) {
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 4, 64);
    if (ticks == studio.altWaveLook) return;
    Mod::get()->setSavedValue("studio-alt-wave-look", static_cast<int64_t>(ticks));
    studioReadSettings();
    resetAlternateRhythm();
    refreshSpecialPage();
}

void BufferMenu::onAltWaveMinGainSlider(float value) {
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 1, 24);
    if (ticks == studio.altWaveMinGain) return;
    Mod::get()->setSavedValue("studio-alt-wave-min-gain", static_cast<int64_t>(ticks));
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onSfSlider(int which, float value) {
    static constexpr char const* KEYS[] = { "studio-sf-strength", "studio-sf-gap", "studio-sf-dead" };
    static constexpr int LO[] = { 10, 12, 0 };
    static constexpr int HI[] = { 100, 48, 6 };
    if (which < 0 || which > 2) return;
    int ticks = std::clamp(static_cast<int>(std::lround(value)), LO[which], HI[which]);
    int current[] = { studio.sfStrength, studio.sfGap, studio.sfDead };
    if (ticks == current[which]) return;
    Mod::get()->setSavedValue(KEYS[which], static_cast<int64_t>(ticks));
    studioReadSettings();
    refreshSpecialPage();
}

void BufferMenu::onPathHorizonSlider(float value) {
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 24, 480);
    if (ticks == studio.pathHorizon) return;
    Mod::get()->setSavedValue("studio-path-horizon", static_cast<int64_t>(ticks));
    studioReadSettings();
    buf.lastPathUpdate = {};
    refreshSpecialPage();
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
    buf.lastPathUpdate = {};
    if (auto* layer = GameManager::get()->m_playLayer) updateProgressStageBand(layer);
    refreshSpecialPage();
}

void BufferMenu::onBandStage(CCObject* sender) {
    int tag = sender->getTag();
    int band = tag / 10;
    int dir = tag % 10 == 0 ? -1 : 1;
    if (band < 0 || band >= PROGRESS_BANDS) return;
    int stage = (studio.bandStage[band] + dir + STAGE_COUNT) % STAGE_COUNT;
    Mod::get()->setSavedValue(fmt::format("studio-band{}-stage", band + 1), static_cast<int64_t>(stage));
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
    say("gamemode windows set to the {} preset (undo in the Studio tab brings your setup back)", preset == 0 ? "SAFE" : preset == 1 ? "BALANCED" : "AGGRESSIVE");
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
    int ticks = std::clamp(studio.orbTicks[orb] + DELTA[tag % 10], 0, 120);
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
    int ticks = std::clamp(static_cast<int>(std::lround(value)), 0, 120);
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
    refreshSpecialPage();
}

void BufferMenu::acceptCapturedKey(enumKeyCodes key) {
    if (m_captureKeyIndex < 0 || m_captureKeyIndex >= KEYBIND_COUNT) return;
    if (key == KEY_Escape) {
        m_captureKeyIndex = -1;
        refreshSpecialPage();
        return;
    }
    if (key == KEY_None) return;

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
