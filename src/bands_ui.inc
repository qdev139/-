// STAGE BANDS (the Stage Switch page): another buffer stage in each part of the level. The timeline on top can be dragged; every band has a card
// under it (one tap picks its stage), and the last card has ADD, DUPLICATE and DELETE. Up to ten bands.

namespace {
    std::string bandKey(int band, char const* field) { return fmt::format("studio-band{}-{}", band + 1, field); }

    void bandWrite(int band, int from, int to, int stage) {
        auto* mod = Mod::get();
        mod->setSavedValue<int64_t>(bandKey(band, "start"), std::clamp(from, 0, 99));
        mod->setSavedValue<int64_t>(bandKey(band, "end"), std::clamp(to, 0, 100));
        mod->setSavedValue<int64_t>(bandKey(band, "stage"), std::clamp(stage, 0, STAGE_COUNT - 1));
    }

    void bandsRead() {
        studioReadSettings();
        if (auto* layer = GameManager::get()->m_playLayer) updateProgressStageBand(layer);
    }

    // the widest part of the level without a band (from, to)
    std::pair<int, int> bandGap() {
        std::array<bool, 100> taken {};
        for (int i = 0; i < studio.bandCount; ++i) for (int p = studio.bandStart[i]; p < studio.bandEnd[i] && p < 100; ++p) taken[static_cast<size_t>(p)] = true;
        int best = 0, at = 0, run = 0;
        for (int p = 0; p < 100; ++p) {
            run = taken[static_cast<size_t>(p)] ? 0 : run + 1;
            if (run > best) {
                best = run;
                at = p - run + 1;
            }
        }
        return { at, at + best };
    }
}

// the eight stages as hexagons: 2 4 8 16 24 32, the gamemodes' own ticks, off. `band` 9x = the stage outside the bands
void BufferMenu::bandStages(CCMenu* menu, float x0, float y, float pitch, int band) {
    auto& lit = m_bandLit[static_cast<size_t>(band)];
    for (int i = 0; i < STAGE_COUNT; ++i) {
        constexpr float G = 41.f, B = 42.f;
        auto* body = CCNode::create();
        body->setContentSize({ B, B });
        if (auto* grey = live::hexGem(G, { 122, 114, 134 }, { 58, 52, 70 })) {
            grey->setPosition({ B / 2.f, B / 2.f });
            body->addChild(grey);
        }
        auto c = band < PROGRESS_BANDS ? view::BandLine::color(band) : ccColor3B { 255, 84, 184 };
        if (auto* on = live::hexGem(G, c, view::mix(c, { 70, 24, 150 }, 0.55f))) {
            on->setPosition({ B / 2.f, B / 2.f });
            on->setOpacity(0);
            body->addChild(on, 1);
            lit[static_cast<size_t>(i)] = on;
        }
        std::string text = !STAGES[i].enabled ? synca::trText("OFF") : STAGES[i].custom ? synca::trText("MODE") : fmt::format("{}", STAGES[i].ticksAll);
        auto* label = shellLabel(text, synca::fontDisplay(), { 255, 255, 255 }, G - 11.f, 20.f, 0.56f, 0.2f, false);
        label->setPosition({ B / 2.f, B / 2.f + 0.5f });
        body->addChild(label, 2);
        auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onBandPick));
        item->setTag(band * 10 + i);
        item->setUserFlag("synca-switch", true);
        synca::motion::Hover::attach(item, 1.1f);
        item->setPosition({ x0 + pitch * static_cast<float>(i), y });
        menu->addChild(item);
    }
}

void BufferMenu::buildBandPage() {
    m_bandLine = nullptr;
    for (auto& row : m_bandLit) row.fill(nullptr);
    m_bandShown.fill(-1);
    {
        constexpr float W = 1124.f, H = 186.f;
        ClipMenu* menu = nullptr;
        auto* card = wideCard(0, 3, H, synca::trText("STAGE BANDS"), synca::uiart::IC_BANDS, menu);
        auto* name = shellLabel(synca::trText("Switch the stage by level %"), synca::fontDisplay(), { 255, 238, 249 }, 250.f, 24.f, 0.56f, 0.3f);
        name->setPosition({ 26.f, H - 62.f });
        card->addChild(name, 3);
        auto* toggle = toggleItem(114, menu_selector(BufferMenu::onStageBands), studio.progressStageBands, 66.f, 30.f);
        toggle->setPosition({ 318.f, H - 62.f });
        menu->addChild(toggle);
        m_specialToggles.push_back(toggle);
        auto* rest = shellLabel(synca::trText("Everywhere else"), synca::fontDisplay(), { 255, 238, 249 }, 210.f, 24.f, 0.56f, 0.3f);
        rest->setPosition({ 520.f, H - 62.f });
        card->addChild(rest, 3);
        bandStages(menu, 752.f, H - 62.f, 48.f, PROGRESS_BANDS);
        m_bandLine = view::BandLine::create(W - 96.f, m_customScroll);
        m_bandLine->setPosition({ 48.f, 60.f });
        m_bandLine->m_name = [](int band) { return stageName(studio.bandStage[band]); };
        m_bandLine->m_pick = [this](int band) { chooseBand(band, true); };
        m_bandLine->m_changed = [this](int band, bool done) {
            if (done) {
                bandWrite(band, studio.bandStart[band], studio.bandEnd[band], studio.bandStage[band]);
                bandsRead();
            }
            refreshSpecialPage();
        };
        card->addChild(m_bandLine, 5);
    }
    for (int band = 0; band < studio.bandCount; ++band) {
        bool lastOne = band == studio.bandCount - 1;
        constexpr float W = 364.f;
        float more = lastOne ? 50.f : 0.f, h = 218.f + more;
        ClipMenu* menu = nullptr;
        auto* card = wideCard(band % 3, 1, h, fmt::format("{} {}", synca::trText("BAND"), band + 1), synca::uiart::IC_BANDS, menu);
        m_bandCards[static_cast<size_t>(band)] = card;
        auto* stone = view::Light::create();   // (in the band's own colour, like on the timeline)
        view::gem(stone->mesh, { W - 62.f, h - 25.f }, 9.f, view::BandLine::color(band));
        card->addChild(stone, 3);
        if (studio.bandCount > 1) {
            auto* x = actionItem("X", menu_selector(BufferMenu::onBandButton), 300 + band, 26.f, 24.f, ccc4(76, 28, 90, 255));
            x->setPosition({ W - 32.f, h - 25.f });
            menu->addChild(x);
        }
        bandStages(menu, 34.f, h - 66.f, 42.3f, band);
        auto* says = shellLabel(" ", synca::fontBody(), { 240, 206, 240 }, W - 40.f, 24.f, 1.45f, 0.5f, false);
        says->setPosition({ W / 2.f, h - 98.f });
        card->addChild(says, 3);
        m_bandLabels.push_back(says);
        auto* strip = view::BandStrip::create(W - 56.f, band, view::BandLine::color(band));
        strip->setPosition({ 28.f, h - 121.f });
        card->addChild(strip, 3);
        float y = more + 72.f;
        for (int field = 0; field < 2; ++field) {
            float x0 = field == 0 ? 20.f : 194.f;
            auto* caption = shellLabel(synca::trText(field == 0 ? "FROM %" : "TO %"), synca::fontDisplay(), { 236, 214, 240 }, 44.f, 20.f, 0.46f, 0.26f);
            caption->setPosition({ x0, y });
            card->addChild(caption, 3);
            for (int k = 1; k <= 2; ++k) {
                auto* item = actionItem(k == 1 ? "-" : "+", menu_selector(BufferMenu::onBandStep), band * 100 + field * 10 + k, 26.f, 26.f, ccc4(66, 26, 62, 255));
                item->setPosition({ x0 + (k == 1 ? 61.f : 139.f), y });
                menu->addChild(item);
            }
            auto* box = numberInput(44.f, "0", 3);
            box->setPosition({ x0 + 100.f, y });
            box->setCallback([this, band, field](std::string const& text) { onBandInput(band, field, text); });
            synca::ui::attachDrag(box, synca::ui::NumberSpec { 0.0, 100.0, 1.0, 10.0 }, m_customScroll);
            card->addChild(box, 21);
            m_customInputs.push_back(box);
            m_bandInputs.push_back(box);
            auto* here = actionItem(field == 0 ? "FROM HERE" : "TO HERE", menu_selector(BufferMenu::onGenericAction), (field + 1) * 100 + band, 156.f, 28.f, ccc4(140, 30, 100, 255));
            here->setPosition({ field == 0 ? 98.f : 266.f, more + 32.f });
            menu->addChild(here);
        }
        if (lastOne) {
            static constexpr char const* TEXT[3] = { "ADD", "DUPLICATE", "DELETE" };
            for (int k = 0; k < 3; ++k) {
                auto* item = actionItem(TEXT[k], menu_selector(BufferMenu::onBandButton), (k + 1) * 100 + band, 102.f, 34.f, k == 2 ? ccc4(76, 28, 90, 255) : ccc4(255, 60, 180, 255));
                item->setPosition({ 72.f + 110.f * static_cast<float>(k), 32.f });
                menu->addChild(item);
            }
        }
    }
    refreshBands();
}

void BufferMenu::refreshBands() {
    m_syncingInputs = true;
    for (int band = 0; band <= PROGRESS_BANDS; ++band) {
        auto n = static_cast<size_t>(band);
        bool rest = band == PROGRESS_BANDS;
        if (!rest && band >= studio.bandCount) continue;
        int stage = rest ? studio.progressBaseStage : studio.bandStage[band];
        if (m_bandShown[n] != stage) {
            bool now = m_bandShown[n] < 0 || !motion::on(motion::settings.transitions);
            m_bandShown[n] = stage;
            for (int i = 0; i < STAGE_COUNT; ++i) blend(m_bandLit[n][static_cast<size_t>(i)], i == stage, now);
        }
        if (rest) continue;
        bool active = studio.bandStart[band] < studio.bandEnd[band];
        if (n < m_bandLabels.size()) {
            auto const& s = STAGES[stage];
            std::string text = !active ? synca::trText("Empty: give it a start and an end")
                : !s.enabled ? synca::trText("The buffer is off here")
                : s.custom ? synca::trText("The ticks of the Gamemodes page")
                : s.ticksAll == s.ticksWave ? fmt::format("{} {}  ({:.0f} ms)", s.ticksAll, synca::trText("ticks early"), static_cast<float>(s.ticksAll) * 1000.f / 240.f)
                : fmt::format("{} {}, {} {}", s.ticksAll, synca::trText("ticks early"), synca::trText("wave"), s.ticksWave);
            m_bandLabels[n]->setString(text.c_str());
            synca::fitLabel(m_bandLabels[n], 324.f, 24.f, 1.45f, 0.5f);
        }
        for (size_t field = 0; field < 2 && n * 2 + field < m_bandInputs.size(); ++field) {
            std::string text = fmt::format("{}", field == 0 ? studio.bandStart[band] : studio.bandEnd[band]);
            auto* box = m_bandInputs[n * 2 + field];
            if (box->getString() != text) box->setString(text);
        }
    }
    m_syncingInputs = false;
}

// a band was taken on the timeline: its card answers
void BufferMenu::chooseBand(int band, bool show) {
    if (m_bandLine) m_bandLine->choose(band);
    auto* card = band >= 0 && band < studio.bandCount ? m_bandCards[static_cast<size_t>(band)] : nullptr;
    if (!show || !card) return;
    playUiSound("synca-ui-tick.wav");
    live::burst(card, CCPoint(card->getContentSize().width - 62.f, card->getContentSize().height - 25.f), 30.f);
}

void BufferMenu::onBandPick(CCObject* sender) {
    int band = sender->getTag() / 10, stage = std::clamp(sender->getTag() % 10, 0, STAGE_COUNT - 1);
    if (band > PROGRESS_BANDS) return;
    if (band == PROGRESS_BANDS) Mod::get()->setSavedValue<int64_t>("studio-progress-base-stage", stage);
    else {
        Mod::get()->setSavedValue<int64_t>(bandKey(band, "stage"), stage);
        chooseBand(band, false);
    }
    bandsRead();
    playUiSound("synca-ui-on.wav");
    refreshBands();
    if (auto* item = typeinfo_cast<CCNode*>(sender); item && item->getParent()) live::burst(item->getParent()->getParent(), item->getPosition(), 40.f);
    refresh();
}

// 1xx ADD, 2xx DUPLICATE, 3xx DELETE (xx = the band)
void BufferMenu::onBandButton(CCObject* sender) {
    int what = sender->getTag() / 100, band = sender->getTag() % 100, count = studio.bandCount;
    if (band < 0 || band >= count || m_bandGoing) return;
    auto* mod = Mod::get();
    if (what == 3) {
        if (count <= 1) {
            ::synca::notify("One band always stays. The switch above turns the bands off.", geode::NotificationIcon::Info);
            return;
        }
        auto remove = [this, band] {
            m_bandGoing = false;
            int now = studio.bandCount;
            for (int i = band; i + 1 < now; ++i) bandWrite(i, studio.bandStart[i + 1], studio.bandEnd[i + 1], studio.bandStage[i + 1]);
            bandWrite(now - 1, 0, 0, 3);
            Mod::get()->setSavedValue<int64_t>("studio-bands-shown", now - 1);
            bandsRead();
            keepScrollRebuild();
        };
        playUiSound("synca-ui-off.wav");
        auto* card = m_bandCards[static_cast<size_t>(band)];
        if (card && moving()) {   // the card turns away, then the others close up
            m_bandGoing = true;
            card->swingOut(78.f, 0.f, motion::dur(0.3f));
            this->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.3f)), geode::cocos::CallFuncExt::create(remove), nullptr));
        }
        else remove();
        return;
    }
    if (count >= PROGRESS_BANDS) {
        ::synca::notify("Ten bands is the most", geode::NotificationIcon::Info);
        return;
    }
    // a new one goes right behind the band if there is room, else into the widest free part of the level
    int length = what == 2 ? std::max(1, studio.bandEnd[band] - studio.bandStart[band]) : 15;
    int from = studio.bandEnd[band], room = 100;
    for (int i = 0; i < count; ++i) if (studio.bandEnd[i] > studio.bandStart[i] && studio.bandStart[i] >= from) room = std::min(room, studio.bandStart[i]);
    if (room - from < std::min(length, 5)) std::tie(from, room) = bandGap();
    if (room - from < 1) {
        ::synca::notify("The bands already cover the whole level: make one shorter first", geode::NotificationIcon::Info);
        return;
    }
    bandWrite(count, from, std::min(room, from + length), what == 2 ? studio.bandStage[band] : 3);
    mod->setSavedValue<int64_t>("studio-bands-shown", count + 1);
    bandsRead();
    playUiSound("synca-ui-on.wav");
    m_bandNew = count;
    keepScrollRebuild();
}
