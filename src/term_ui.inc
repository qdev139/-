// THE TERMINAL TAB (menu.cpp includes this after the class): the page around term::LogView. The level scan that lived here is its fourth view.

void BufferMenu::buildTerminalPage() {
    constexpr float W = 1124.f, H = 436.f;
    ClipMenu* menu = nullptr;
    auto* card = wideCard(0, 3, H, "", -1, menu);
    auto pale = ccColor3B { 238, 206, 240 };
    struct Cell { char const* text; ccColor3B color; int digits; float w; };
    Cell const cells[] = {
        { "lines", themeColor({ 255, 176, 232 }), 0, 118.f }, { "fixes", term::fixed(), 0, 118.f }, { "errors", term::broken(), 0, 118.f },
        { "ms, the last click", themeColor({ 255, 176, 232 }), 2, 168.f },
    };
    std::array<term::Live*, 4> numbers {};
    float x = 28.f;
    for (int i = 0; i < 4; ++i) {
        auto const& c = cells[i];
        numbers[static_cast<size_t>(i)] = term::Live::create(c.w - 22.f, c.color, c.digits);
        numbers[static_cast<size_t>(i)]->setPosition({ x, H - 34.f });
        card->addChild(numbers[static_cast<size_t>(i)], 3);
        auto* text = shellLabel(synca::trText(c.text), synca::fontBody(), pale, c.w - 14.f, 22.f, 1.4f, 0.5f);
        text->setPosition({ x, H - 66.f });
        card->addChild(text, 3);
        if (i) {
            auto* line = CCLayerGradient::create(ccc4(255, 255, 255, 0), ccc4(255, 255, 255, 110), { 0.f, 1.f });
            line->setContentSize({ 1.f, 54.f });
            line->setPosition({ x - 14.f, H - 74.f });
            card->addChild(line, 2);
        }
        x += c.w;
    }
    // what is written, and where
    struct Pick { char const* text; int tag; bool on; };
    Pick const picks[] = {
        { "Explain every click", 900, Mod::get()->getSettingValue<bool>("explain-inputs") }, { "Show it over the level", 901, buf.panelOpen },
    };
    for (int i = 0; i < 2; ++i) {
        float y = H - 32.f - 34.f * static_cast<float>(i);
        auto* sw = toggleItem(picks[i].tag, menu_selector(BufferMenu::onTermButton), picks[i].on, 58.f, 26.f);
        sw->setPosition({ W - 284.f, y });
        menu->addChild(sw);
        auto* name = shellLabel(synca::trText(picks[i].text), synca::fontDisplay(), { 255, 236, 250 }, 210.f, 24.f, 0.54f, 0.26f);
        name->setPosition({ W - 540.f, y });
        card->addChild(name, 3);
    }
    char const* names[] = { "COPY LOG", "CLEAR" };
    for (int i = 0; i < 2; ++i) {
        auto* b = actionItem(names[i], menu_selector(BufferMenu::onTermButton), 910 + i, 118.f, 28.f, i ? ccc4(76, 28, 90, 255) : ccc4(150, 34, 112, 255));
        b->setPosition({ W - 88.f, H - 32.f - 34.f * static_cast<float>(i) });
        menu->addChild(b);
    }
    // the screen
    constexpr float LW = W - 40.f, LH = 300.f, LY = 40.f;
    if (auto* glass = CCLayerGradient::create(ccc4(8, 2, 14, 190), ccc4(26, 6, 32, 150), { 0.f, -1.f })) {
        glass->setContentSize({ LW, LH + 8.f });
        glass->setPosition({ 20.f, LY - 4.f });
        card->addChild(glass, 1);
        auto edge = themeColor({ 255, 120, 214 });
        for (int i = 0; i < 2; ++i) {
            auto* rule = CCLayerGradient::create(ccc4(edge.r, edge.g, edge.b, i ? 40 : 170), ccc4(edge.r, edge.g, edge.b, i ? 170 : 20), { 1.f, 0.f });
            rule->setContentSize({ LW, 1.2f });
            rule->setPosition({ 20.f, i ? LY - 5.f : LY + LH + 4.f });
            card->addChild(rule, 2);
        }
    }
    auto* foot = synca::trLabel(" ", synca::fontBody());
    foot->setUserData(reinterpret_cast<void*>(1));
    foot->setPosition({ 28.f, 19.f });
    card->addChild(foot, 3);
    m_log = term::LogView::create(LW, LH, std::clamp(m_view, 0, 2), foot);
    m_log->setPosition({ 20.f, LY });
    m_log->m_counted = [numbers](std::array<int, 3> const& n, int) {
        for (size_t i = 0; i < 3; ++i) numbers[i]->set(n[i]);
        numbers[3]->set(buf.lastPerfMs);
    };
    m_log->recount();
    m_log->list()->m_tap = [this](CCPoint at) {
        if (m_log && m_log->copyAt(at)) playUiSound("synca-ui-tick.wav");
    };
    card->addChild(m_log, 4);
    termHint();
    if (!m_indexing) {
        addScrollbar(m_log->list(), m_log, 0.f, 0.f, LH);
        m_bars.back().draw->setPosition({ LW - 10.f, LH / 2.f });
    }
}

void BufferMenu::termHint() {
    if (!m_log) return;
    bool explain = Mod::get()->getSettingValue<bool>("explain-inputs");
    m_log->hint(synca::trText(explain ? "Click a line to copy it." : "Explain every click is off: only a few lines are written."));
}

void BufferMenu::onTermButton(CCObject* sender) {
    auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(sender);
    int tag = item ? item->getTag() : -1;
    if (tag == 900) {
        bool on = !Mod::get()->getSettingValue<bool>("explain-inputs");
        Mod::get()->setSettingValue<bool>("explain-inputs", on);
        readSettings();
        updateToggleVisual(item, on);
        termHint();
    }
    else if (tag == 901) {
        buf.panelOpen = !buf.panelOpen;
        refreshPanel();
        updateToggleVisual(item, buf.panelOpen);
        if (m_log) m_log->tell(synca::trText(buf.panelOpen ? "The small terminal is shown over the level." : "The small terminal is hidden."));
    }
    else if (tag == 910) {
        exportConsole();
        if (m_log) m_log->tell(synca::trText("Copied, and saved to console-export.txt"));
    }
    else if (tag == 911) {
        exportLines.clear();
        if (m_log) m_log->tell(synca::trText("Cleared"));
    }
}
// THE TIMING ENGINE: the line under each switch
void BufferMenu::refreshTiming() {
    for (auto const& [line, which] : m_timingLines) {
        auto text = synca::trText(sched::optionStatus(which));
        if (text == line->getString()) continue;
        line->setString(text.c_str());
        synca::fitLabel(line, 208.f, 16.f, 1.16f, 0.4f, false);
        line->setAnchorPoint({ 0.f, 0.5f });
        line->setColor(themeColor(sched::option(which) ? ccColor3B { 255, 186, 234 } : ccColor3B { 186, 160, 196 }));
    }
}

// THE LAG MAP: how long each of Sora's jobs takes in a physics tick, live
void BufferMenu::buildLagCard() {
    constexpr float W = 1124.f, H = 214.f;
    ClipMenu* menu = nullptr;
    auto* card = wideCard(0, 3, H, synca::trText("LAG MAP"), synca::uiart::IC_ENGINE, menu);
    auto* bars = term::LagBars::create(W, H);
    card->addChild(bars, 3);
}

// STRAIGHT FLY, SEEN: the test tunnel, beside the settings
void BufferMenu::buildStraightCard() {
    constexpr float W = 744.f, H = 336.f;
    ClipMenu* menu = nullptr;
    auto* card = wideCard(0, 2, H, synca::trText("HOW STRAIGHT YOU FLY"), synca::uiart::IC_ASSIST, menu);
    m_flight = straightview::Flight::create(W, H);
    card->addChild(m_flight, 3);
}
