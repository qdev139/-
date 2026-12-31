void BufferMenu::buildGraphPage() {
    constexpr float CARD_X = CONFIG_PANEL_X;
    constexpr float CARD_W = SETTINGS_W - 8.f;
    constexpr float PAD_L = 890.f;
    auto pagePoint = [&](float x, float y) {
        return CCPoint{ x - CONFIG_PANEL_X + SETTINGS_W / 2.f, pageHeightFor(m_tab) - y };
    };
    auto addLabel = [&](char const* text, float x, float y, float width, bool caption, float scale = 0.5f) {
        auto* label = synca::trLabel(text, caption ? synca::fontDisplay() : synca::fontBody());
        label->setAnchorPoint({ 0.f, 0.5f });
        label->limitLabelWidth(width, caption ? 0.48f : scale, 0.28f);
        label->setColor(caption ? ccColor3B{ 255, 157, 220 } : ccColor3B{ 215, 234, 243 });
        label->setPosition(pagePoint(x, y));
        m_customPage->addChild(label, 1);
        if (caption) markCard(label, synca::uiart::IC_GRAPH);
        return label;
    };
    auto addCard = [&](float y, float height) {
        auto* card = rowPlate(CARD_W, height);
        card->setPosition(pagePoint(CARD_X, y + height / 2.f));
        m_customPage->addChild(card, -1);
    };

    float y = 150.f;
    addLabel("RHYTHM THE ASSIST LEARNED", 888.f, y, 250.f, true);
    y += 14.f;
    addCard(y, 160.f);
    m_graphNode = CCDrawNode::create();
    m_graphNode->setPosition(pagePoint(PAD_L + 2.f, y + 128.f));
    m_customPage->addChild(m_graphNode, 2);
    addLabel("DOWN", PAD_L + 4.f, y + 142.f, 60.f, false, 0.95f);
    addLabel("UP", PAD_L + 148.f, y + 142.f, 60.f, false, 0.95f);
    y += 174.f;
    m_graphInfo = addLabel("", PAD_L, y, 262.f, false, 0.95f);
    y += 22.f;
    m_graphForecast = addLabel("", PAD_L, y, 262.f, false, 0.95f);
    y += 40.f;

    // what the picture says, beside it
    markAt(y, "HOW TO READ IT", synca::uiart::IC_SPARK);
    y += 26.f;
    static constexpr char const* LINES[3] = {
        "The bars are the gaps between your last clicks: how long you held (DOWN) and how long you let go (UP), in ticks.",
        "The yellow line is your usual click. Bars close to it mean a steady rhythm.",
        "Click late or early all the time? The manual calibration on the Advanced page measures it for you.",
    };
    for (auto const* text : LINES) {
        pageNote(text, pagePoint(PAD_L, y));
        y += 44.f;
    }
    drawRhythmGraph();
}

// MANUAL CALIBRATION (the second view of the Advanced page): the hexagon playfield (calib_field.inc) over the whole page, played with your jump key. The
// middle of your presses says how early or late you click; APPLY puts it into Click bias
void BufferMenu::buildCalibration() {
    constexpr float W = 1124.f, H = 456.f;
    ClipMenu* menu = nullptr;
    auto* card = wideCard(0, 3, H, synca::trText("MANUAL CALIBRATION"), synca::uiart::IC_CLICKSYNC, menu);
    m_calib = HexField::create(W - 60.f, H - 110.f, m_customScroll);
    m_calib->setPosition({ 30.f, 62.f });
    m_calib->m_result = [this](double ms) {
        m_calibMs = ms;
        m_calibDone = true;
    };
    card->addChild(m_calib, 4);
    if (m_calibDone) m_calib->showResult();
    char const* names[3] = { "START", "STOP", "APPLY" };
    SEL_MenuHandler handlers[3] = { menu_selector(BufferMenu::onCalibStart), menu_selector(BufferMenu::onCalibStop), menu_selector(BufferMenu::onCalibApply) };
    for (int k = 0; k < 3; ++k) {
        auto* item = actionItem(names[k], handlers[k], 0, 150.f, 36.f, k == 1 ? ccc4(76, 28, 90, 255) : ccc4(255, 60, 180, 255));
        item->setPosition({ W / 2.f + (static_cast<float>(k) - 1.f) * 166.f, 34.f });
        menu->addChild(item);
    }
}

void BufferMenu::onCalibStart(CCObject*) {
    if (!m_calib) return;
    m_calibDone = false;
    m_calib->start();
}

void BufferMenu::onCalibStop(CCObject*) {
    if (m_calib) m_calib->stop();
}

void BufferMenu::onCalibApply(CCObject*) {
    if (!m_calib) return;
    if (!m_calibDone) {
        m_calib->setText(synca::trText("Do a calibration first"), synca::trText("START, then play it with your jump key."));
        return;
    }
    int bias = std::clamp(static_cast<int>(std::lround(m_calibMs * 0.24)), -8, 8);
    Mod::get()->setSavedValue("studio-click-bias", static_cast<int64_t>(bias));
    studioReadSettings();
    playUiSound("synca-ui-good.wav");
    m_calib->setText(fmt::format("{} {:+}", synca::trText("Click bias is now"), bias), synca::trText("The buffer counts with it from now on."));
}

void BufferMenu::drawRhythmGraph() {
    if (!m_graphNode || m_tab != 6 || m_view != 2) return;
    m_graphNode->clear();
    constexpr float W = 276.f, H = 100.f;
    float scale = std::max(0.25f, stepScale());
    auto inTicks = [scale](int steps) { return static_cast<float>(steps) / scale; };
    float maxTicks = 20.f;
    for (int i = 0; i < buf.altDownSampleCount; ++i) maxTicks = std::max(maxTicks, inTicks(buf.altDownSamples[i]));
    for (int i = 0; i < buf.altUpSampleCount; ++i) maxTicks = std::max(maxTicks, inTicks(buf.altUpSamples[i]));
    maxTicks = std::max(maxTicks, std::max(inTicks(buf.altDownEvery), inTicks(buf.altUpEvery)));
    ccColor4F none { 0.f, 0.f, 0.f, 0.f };
    m_graphNode->drawRect({ 0.f, 0.f }, { W, 1.5f }, neonPremul({ 1.f, 1.f, 1.f, 0.30f }), 0.f, none);
    auto bars = [&](std::array<int, 7> const& samples, int count, int estimate, float x0, ccColor4F color) {
        for (int i = 0; i < count && i < 7; ++i) {
            float h = std::max(3.f, inTicks(samples[i]) / maxTicks * (H - 6.f));
            float x = x0 + i * 17.f;
            m_graphNode->drawRect({ x, 0.f }, { x + 13.f, h }, neonPremul(color), 0.f, none);
        }
        if (count > 0) {
            float eh = inTicks(estimate) / maxTicks * (H - 6.f);
            m_graphNode->drawRect({ x0 - 3.f, eh - 1.f }, { x0 + 7 * 17.f, eh + 1.f }, neonPremul({ 1.f, 0.92f, 0.45f, 0.95f }), 0.f, none);
        }
    };
    bars(buf.altDownSamples, buf.altDownSampleCount, buf.altDownEvery, 4.f, { 0.75f, 0.4f, 1.f, 0.95f });
    bars(buf.altUpSamples, buf.altUpSampleCount, buf.altUpEvery, 148.f, { 1.f, 0.5f, 0.8f, 0.95f });
    if (m_graphInfo) {
        m_graphInfo->setString(buf.altDownSampleCount + buf.altUpSampleCount == 0
            ? "Spam to fill this."
            : fmt::format("DOWN {:.0f}t  UP {:.0f}t  ({} / {} samples)", inTicks(buf.altDownEvery), inTicks(buf.altUpEvery),
                  buf.altDownSampleCount, buf.altUpSampleCount).c_str());
        m_graphInfo->limitLabelWidth(262.f, 0.95f, 0.5f);
    }
    if (m_graphForecast) {
        m_graphForecast->setString(rhythmText().c_str());
        m_graphForecast->limitLabelWidth(262.f, 0.95f, 0.5f);
    }
}

// YOUR CLICKS (click_stats.cpp counts them): one level, or every level together. The numbers, how early each click was, where your last clicks
// landed, where in the level, what came before a death, and every gamemode
void BufferMenu::buildClickPage() {
    bool all = m_view == 1;
    auto levels = clickstats::levels();
    std::string key = m_statKey.empty() ? clickstats::currentKey() : m_statKey;
    auto* found = clickstats::find(key);
    if (!found && !levels.empty()) found = levels.front();
    clickstats::Rec rec = all ? clickstats::all() : found ? *found : clickstats::Rec {};
    ClipMenu* menu = nullptr;
    auto white = ccColor3B { 255, 255, 255 }, pale = ccColor3B { 238, 206, 240 };

    if (rec.clicks == 0) {
        constexpr float W = 1124.f, H = 452.f;
        auto* card = wideCard(0, 3, H, "", -1, menu);
        auto* radar = view::Radar::create(120.f, {});
        radar->setPosition({ W / 2.f, H - 178.f });
        card->addChild(radar, 3);
        auto* a = shellLabel(synca::trText("Ready. Play a level"), synca::fontTitle(), white, W - 100.f, 44.f, 1.f, 0.4f, false);
        a->setPosition({ W / 2.f, 112.f });
        card->addChild(a, 3);
        auto* b = shellLabel(synca::trText("Every click you make is counted here: how early it was, and what the buffer did with it."), synca::fontBody(), pale, W - 100.f, 26.f, 1.5f, 0.5f, false);
        b->setPosition({ W / 2.f, 72.f });
        card->addChild(b, 3);
        return;
    }

    // the numbers
    {
        constexpr float W = 1124.f, H = 134.f;
        auto* card = wideCard(0, 3, H, "", -1, menu);
        bool browse = !all && levels.size() > 1;
        float x = browse ? 62.f : 26.f;
        auto* name = shellLabel(all ? fmt::format("{}  ({})", synca::trText("All levels together"), levels.size()) : rec.name, synca::fontTitle(), white, 640.f, 34.f, 0.78f, 0.3f);
        name->setPosition({ browse ? 104.f : x, H - 28.f });
        card->addChild(name, 3);
        if (browse) for (int side = 0; side < 2; ++side) {
            auto* arrow = actionItem(side ? ">" : "<", menu_selector(BufferMenu::onStatLevel), side, 30.f, 28.f, ccc4(66, 26, 62, 255));
            arrow->setPosition({ side ? 76.f : 40.f, H - 28.f });
            menu->addChild(arrow);
        }
        auto* reset = actionItem("RESET", menu_selector(BufferMenu::onStatReset), 0, 92.f, 26.f, ccc4(76, 28, 90, 255));
        reset->setPosition({ W - 72.f, H - 28.f });
        menu->addChild(reset);
        double early = rec.moved ? static_cast<double>(rec.early) / rec.moved : 0.0;
        auto whole = [](double v) { return fmt::format("{:.0f}", v); };
        struct Cell { double value; char const* text; std::function<std::string(double)> show; };
        std::vector<Cell> cells = {
            { static_cast<double>(rec.clicks), "clicks", whole },
            { static_cast<double>(rec.moved), "moved by the buffer", whole },
            { early, "ticks early on average", [](double v) { return fmt::format("{:.1f}", v); } },
            { static_cast<double>(rec.late), "came too late", whole },
            { static_cast<double>(rec.deaths), "deaths", whole },
            { static_cast<double>(rec.seconds) / 60.0, "minutes played", whole },
        };
        float step = (W - 40.f) / static_cast<float>(cells.size());
        for (size_t i = 0; i < cells.size(); ++i) {
            float cx = 26.f + step * static_cast<float>(i);
            auto* count = view::Count::create(cells[i].value, step - 24.f, themeColor({ 255, 176, 232 }), 0.1f + 0.06f * static_cast<float>(i), cells[i].show);
            count->setPosition({ cx, 62.f });
            card->addChild(count, 3);
            auto* text = shellLabel(synca::trText(cells[i].text), synca::fontBody(), pale, step - 24.f, 24.f, 1.5f, 0.5f);
            text->setPosition({ cx, 26.f });
            card->addChild(text, 3);
            if (i > 0) {
                auto* line = CCLayerGradient::create(ccc4(255, 255, 255, 0), ccc4(255, 255, 255, 110), { 0.f, 1.f });
                line->setContentSize({ 1.f, 62.f });
                line->setPosition({ cx - 16.f, 16.f });
                card->addChild(line, 2);
            }
        }
    }
    auto tip = [&](CCNode* card, float w, float h) {
        auto* l = synca::trLabel(" ", synca::fontDisplay());
        l->setScale(0.46f);
        l->setAnchorPoint({ 1.f, 0.5f });
        l->setColor(white);
        l->setUserData(reinterpret_cast<void*>(1));
        l->setPosition({ w - 24.f, h - 25.f });
        card->addChild(l, 4);
        return l;
    };
    auto caption = [&](CCNode* card, std::string const& text, CCPoint at, float w, ccColor3B color, float anchor) {
        auto* l = shellLabel(text, synca::fontBody(), pale, w, 22.f, 1.45f, 0.5f);
        l->setColor(color);
        l->setAnchorPoint({ anchor, 0.5f });
        l->setPosition(at);
        card->addChild(l, 3);
    };
    // how early
    {
        constexpr float W = 744.f, H = 290.f;
        auto* card = wideCard(0, 2, H, synca::trText("YOUR CLICKS"), synca::uiart::IC_GRAPH, menu);
        auto* chart = view::EarlyChart::create(W - 60.f, H - 104.f, rec, tip(card, W, H));
        chart->setPosition({ 30.f, 48.f });
        card->addChild(chart, 3);
        caption(card, fmt::format("32+ {}", synca::trText("ticks early")), { 30.f, 24.f }, 200.f, view::early(), 0.f);
        caption(card, synca::trText("perfect"), { 30.f + chart->perfectX(), 24.f }, 90.f, white, 0.5f);
        caption(card, synca::trText("too late"), { W - 30.f, 24.f }, 90.f, view::late(), 1.f);
    }
    // where the last ones landed
    {
        constexpr float W = 364.f, H = 290.f;
        auto* card = wideCard(2, 1, H, synca::trText("YOUR LAST CLICKS"), synca::uiart::IC_CLICKSYNC, menu);
        auto* radar = view::Radar::create(100.f, rec.recent);
        radar->setPosition({ W / 2.f, 138.f });
        card->addChild(radar, 3);
        caption(card, synca::trText("early"), { 24.f, 138.f }, 60.f, view::early(), 0.f);
        caption(card, synca::trText("too late"), { W - 20.f, 138.f }, 62.f, view::late(), 1.f);
        caption(card, synca::trText("The middle is the perfect moment"), { W / 2.f, 20.f }, W - 40.f, pale, 0.5f);
    }
    if (all) {   // the levels, a tap opens one
        constexpr float W = 744.f, H = 258.f;
        auto* card = wideCard(0, 2, H, synca::trText("YOUR LEVELS"), synca::uiart::IC_LEVEL, menu);
        for (size_t i = 0; i < levels.size() && i < 6; ++i) {
            auto const& r = *levels[i];
            float w = W - 48.f, y = H - 62.f - 33.f * static_cast<float>(i), part = r.clicks ? static_cast<float>(r.moved) / static_cast<float>(r.clicks) : 0.f;
            auto* body = CCNode::create();
            body->setContentSize({ w, 31.f });
            auto* name = shellLabel(r.name, synca::fontDisplay(), white, 300.f, 20.f, 0.52f, 0.26f);
            name->setPosition({ 6.f, 18.f });
            body->addChild(name, 2);
            auto* info = shellLabel(fmt::format("{} {},  {} {}", r.clicks, synca::trText("clicks"), r.deaths, synca::trText("deaths")), synca::fontBody(), pale, 260.f, 22.f, 1.4f, 0.5f);
            info->setAnchorPoint({ 1.f, 0.5f });
            info->setPosition({ w - 82.f, 18.f });
            body->addChild(info, 2);
            auto* percent = shellLabel(fmt::format("{:.0f}%", part * 100.f), synca::fontDisplay(), { 255, 150, 222 }, 60.f, 20.f, 0.52f, 0.3f);
            percent->setAnchorPoint({ 1.f, 0.5f });
            percent->setPosition({ w - 8.f, 18.f });
            body->addChild(percent, 2);
            auto* under = CCLayerColor::create(ccc4(255, 255, 255, 26), w - 12.f, 3.f);
            under->setPosition({ 6.f, 3.f });
            body->addChild(under, 0);
            auto pink = view::good(), violet = view::early();
            auto* bar = CCLayerGradient::create(ccc4(pink.r, pink.g, pink.b, 255), ccc4(violet.r, violet.g, violet.b, 255), { 1.f, 0.f });
            bar->setContentSize({ std::max(3.f, (w - 12.f) * part), 3.f });
            bar->ignoreAnchorPointForPosition(false);
            bar->setAnchorPoint({ 0.f, 0.f });
            bar->setPosition({ 6.f, 3.f });
            body->addChild(bar, 1);
            if (!view::still()) {
                bar->setScaleX(0.001f);
                bar->runAction(CCSequence::create(CCDelayTime::create(0.2f + 0.07f * static_cast<float>(i)), CCEaseExponentialOut::create(CCScaleTo::create(0.8f, 1.f, 1.f)), nullptr));
            }
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onStatPick));
            item->setTag(static_cast<int>(i));
            synca::motion::Hover::attach(item, 1.015f);
            item->setPosition({ W / 2.f, y });
            menu->addChild(item);
        }
    }
    else {
        constexpr float W = 744.f, H = 258.f;
        auto* card = wideCard(0, 2, H, synca::trText("WHERE IN THE LEVEL"), synca::uiart::IC_LEVEL, menu);
        auto* chart = view::PlaceChart::create(W - 60.f, H - 96.f, rec, tip(card, W, H));
        chart->setPosition({ 30.f, 46.f });
        card->addChild(chart, 3);
        caption(card, "0%", { 30.f, 24.f }, 50.f, white, 0.f);
        caption(card, "100%", { W - 30.f, 24.f }, 50.f, white, 1.f);
        caption(card, synca::trText("clicks"), { 196.f, 24.f }, 110.f, view::early(), 0.5f);
        caption(card, synca::trText("moved by the buffer"), { 352.f, 24.f }, 180.f, view::good(), 0.5f);
        caption(card, synca::trText("deaths"), { 510.f, 24.f }, 110.f, view::late(), 0.5f);
    }
    // what came before a death
    {
        constexpr float W = 364.f, H = 258.f;
        auto* card = wideCard(2, 1, H, synca::trText("BEFORE YOU DIED"), synca::uiart::IC_FUN, menu);
        static constexpr char const* WHY[clickstats::CAUSES] = { "No click near it", "A click that came too late", "A click the buffer moved", "A click on time" };
        uint32_t most = 1;
        for (auto v : rec.cause) most = std::max(most, v);
        for (int i = 0; i < clickstats::CAUSES; ++i) {
            uint32_t v = rec.cause[static_cast<size_t>(i)];
            float y = H - 66.f - 49.f * static_cast<float>(i);
            auto* text = shellLabel(synca::trText(WHY[i]), synca::fontBody(), v ? white : ccColor3B { 170, 150, 178 }, W - 110.f, 24.f, 1.5f, 0.5f);
            text->setPosition({ 24.f, y });
            card->addChild(text, 3);
            auto* number = shellLabel(fmt::format("{}", v), synca::fontDisplay(), white, 70.f, 20.f, 0.52f, 0.3f);
            number->setAnchorPoint({ 1.f, 0.5f });
            number->setPosition({ W - 24.f, y });
            card->addChild(number, 3);
            if (auto* back = live::hexBar(W - 48.f, 9.f, live::GLASS)) {
                back->setPosition({ W / 2.f, y - 18.f });
                card->addChild(back, 2);
            }
            float full = std::max(10.f, (W - 48.f) * static_cast<float>(v) / static_cast<float>(most));
            if (auto* bar = v ? live::hexBar(full, 8.f, live::PILL) : nullptr) {
                float s = bar->getScaleX();
                bar->setAnchorPoint({ 0.f, 0.5f });
                bar->setPosition({ 24.f + full / 2.f - bar->getContentSize().width * s / 2.f, y - 18.f });
                card->addChild(bar, 3);
                if (!view::still()) {
                    bar->setScaleX(0.001f);
                    bar->runAction(CCSequence::create(CCDelayTime::create(0.25f + 0.08f * static_cast<float>(i)), CCEaseExponentialOut::create(CCScaleTo::create(0.8f, s, bar->getScaleY())), nullptr));
                }
            }
        }
    }
    // every gamemode: how many of its clicks were in time
    {
        constexpr float W = 1124.f, H = 176.f;
        auto* card = wideCard(0, 3, H, synca::trText("CLICKS IN TIME, BY GAMEMODE"), synca::uiart::IC_GAMEMODES, menu);
        for (int i = 0; i < SM_COUNT && i < clickstats::MODES; ++i) {
            size_t n = static_cast<size_t>(i);
            float x = 78.f + (W - 156.f) / 7.f * static_cast<float>(i);
            uint32_t clicks = rec.modeClicks[n], intime = clicks - std::min(clicks, rec.modeLate[n]);
            float part = clicks ? static_cast<float>(intime) / static_cast<float>(clicks) : 0.f;
            auto* ring = view::Ring::create(36.f, part, 0.15f + 0.06f * static_cast<float>(i));
            ring->setPosition({ x, 96.f });
            card->addChild(ring, 3);
            if (auto* icon = synca::modeIconNode(i)) {
                icon->setScale(icon->getScale() * (clicks ? 0.95f : 0.8f));
                icon->setPosition({ x, 96.f });
                if (!clicks) if (auto* c = dynamic_cast<CCRGBAProtocol*>(icon)) c->setOpacity(90);
                card->addChild(icon, 4);
            }
            auto* percent = shellLabel(clicks ? fmt::format("{:.0f}%", part * 100.f) : "-", synca::fontDisplay(), white, 90.f, 20.f, 0.56f, 0.3f, false);
            percent->setPosition({ x, 44.f });
            card->addChild(percent, 3);
            auto* count = shellLabel(fmt::format("{} {}", clicks, synca::trText("clicks")), synca::fontBody(), pale, 120.f, 22.f, 1.4f, 0.5f, false);
            count->setPosition({ x, 22.f });
            card->addChild(count, 3);
        }
    }
}

// the arrows: the level played before or after this one
void BufferMenu::onStatLevel(CCObject* sender) {
    auto levels = clickstats::levels();
    if (levels.empty()) return;
    std::string key = m_statKey.empty() ? clickstats::currentKey() : m_statKey;
    int at = 0, n = static_cast<int>(levels.size());
    for (int i = 0; i < n; ++i) if (levels[static_cast<size_t>(i)]->key == key) at = i;
    at = (at + (sender->getTag() ? 1 : n - 1)) % n;
    m_statKey = levels[static_cast<size_t>(at)]->key;
    setViewSoon(0);
}

void BufferMenu::onStatPick(CCObject* sender) {
    auto levels = clickstats::levels();
    size_t i = static_cast<size_t>(std::max(0, sender->getTag()));
    if (i >= levels.size()) return;
    m_statKey = levels[i]->key;
    setViewSoon(0);
}

void BufferMenu::onStatReset(CCObject*) {
    bool all = m_view == 1;
    std::string key = m_statKey.empty() ? clickstats::currentKey() : m_statKey;
    if (!clickstats::find(key) && !clickstats::levels().empty()) key = clickstats::levels().front()->key;
    synca::askWindow("Click graph", all ? "Forget the clicks of every level?" : "Forget the clicks of this level?", "No", "Yes", [this, all, key](bool yes) {
        if (!yes || !isOpen()) return;
        clickstats::forget(all ? std::string() : key);
        m_statKey.clear();
        setViewSoon(m_view);
    });
}
