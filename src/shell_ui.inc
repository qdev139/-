    // THE SHELL OF THE MENU (the hexagon redesign). This file is a part of class BufferMenu (menu.cpp includes it inside the class).
    // Top: the logo, the strip of tabs (it scrolls left and right), the stage, the power hexagon. Under it the page's title, the search box and
    // the tools. The page itself is a set of glass cards in three columns: the page builders still place their rows in one long column, and
    // flowCards cuts that column into cards at its headings. Bottom: the bar with the music, the sounds, the secret video and the links.

    CCNode* m_headLayer = nullptr;
    CCNode* m_titleLayer = nullptr;
    CCNode* m_pageLayer = nullptr;
    CCNode* m_footLayer = nullptr;
    TabStrip* m_strip = nullptr;
    CCMenuItemSpriteExtra* m_stripArrow[2] = { nullptr, nullptr };
    CCNode* m_powerOn = nullptr;
    CCNode* m_powerOff = nullptr;
    CCLabelBMFont* m_volumeLabel = nullptr;
    int m_wantedTab = -1;

    static constexpr float HEAD_AWAY = 180.f, TITLE_AWAY = -760.f, FOOT_AWAY = -100.f;

    // THE LAYOUTS (v1.0.9): where the parts of the menu stand. Saved as studio-layout, chosen on Themes > Layouts.
    enum Layout { L_CLASSIC, L_TOWER, L_ORBIT, L_COCKPIT, L_MIRROR, L_SPOTLIGHT, L_CONSOLE, L_HALO, L_COUNT };   // (the number is saved: new ones at the end)
    inline static int s_layout = L_CLASSIC;
    float m_listH = 474.f, m_listCY = 375.f;              // the lists: how tall, and their centre from the top (138..612)
    float m_pageScale = 1.f, m_titleScale = 1.f, m_footScale = 1.f;
    CCPoint m_pageAt { 0.f, 0.f }, m_headAt { 0.f, 0.f }, m_titleAt { 0.f, 0.f }, m_footAt { 0.f, 0.f };          // where the layers stand
    CCPoint m_headAway { 0.f, HEAD_AWAY }, m_titleAway { TITLE_AWAY, 0.f }, m_eyeAway { 0.f, HEAD_AWAY }, m_footAway { 0.f, FOOT_AWAY };   // and where they come from
    float TITLE_X = 28.f, TITLE_Y = 96.f, BLURB_Y = 127.f, m_blurbW = 740.f, m_titleW = 540.f, m_quickX = 280.f;
    synca::ThemeRing* m_ring = nullptr;

    void loadLayout() {
        s_layout = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("studio-layout", 0)), 0, L_COUNT - 1);
        // a layer drawn at `s` of its size whose point (0, from) comes to (x, to); from / to are counted from the top
        auto fit = [](float s, float x, float from, float to) { return CCPoint(x, (MENU_HEIGHT - to) - s * (MENU_HEIGHT - from)); };
        if (s_layout == L_MIRROR) {   // the tower at the right; on Home the dial is at the left
            m_titleScale = 0.80f;
            m_titleAt = fit(m_titleScale, 34.f, 101.f, 40.f);
            m_pageScale = m_footScale = 0.83f;
            m_listH = 660.f;
            m_pageAt = fit(m_pageScale, 5.f, m_listCY - m_listH / 2.f, 76.f);
            m_footAt = fit(m_footScale, 5.f, FOOT_Y, 652.f);
            m_headAt = CCPoint(MIRROR_X, 0.f);
            m_headAway = CCPoint(MIRROR_X + 240.f, 0.f);
            m_titleAway = m_eyeAway = m_titleAt + CCPoint(0.f, 160.f);
            m_footAway = m_footAt + CCPoint(0.f, FOOT_AWAY);
        }
        else if (s_layout == L_CONSOLE) {   // every bar at the bottom, the page on top
            m_titleAt = m_pageAt = CCPoint(0.f, 61.f);
            m_footAt = CCPoint(0.f, 60.f);
            m_headAt = CCPoint(0.f, HEAD_Y - FOOT_Y);
            m_headAway = m_headAt + CCPoint(0.f, FOOT_AWAY);
            m_footAway = m_footAt + CCPoint(0.f, FOOT_AWAY - 60.f);
        }
        else if (s_layout == L_TOWER) {   // the tabs stand in a tower at the left, the pages are taller
            m_titleScale = 0.80f;
            m_titleAt = fit(m_titleScale, 194.f, 101.f, 40.f);
            m_pageScale = m_footScale = 0.83f;
            m_listH = 660.f;
            m_listCY = 375.f;
            m_pageAt = fit(m_pageScale, 196.f, m_listCY - m_listH / 2.f, 76.f);
            m_footAt = fit(m_footScale, 196.f, FOOT_Y, 652.f);
            m_headAway = CCPoint(-240.f, 0.f);
            m_titleAway = m_titleAt + CCPoint(0.f, 160.f);
            m_eyeAway = m_titleAway;
            m_footAway = m_footAt + CCPoint(0.f, FOOT_AWAY);
        }
        else if (s_layout == L_ORBIT) {   // the tabs on a bow over the foot, the title in the head
            TITLE_X = 330.f;
            TITLE_Y = 30.f;
            BLURB_Y = 58.f;
            m_blurbW = 560.f;
            m_titleW = 520.f;
            m_quickX = 24.f;
            m_listH = 400.f;
            m_listCY = 128.f + m_listH / 2.f;
        }
        else if (s_layout == L_COCKPIT) {   // the head at the bottom like a dashboard, the foot at the top, the side cards turned to you
            m_headAt = CCPoint(0.f, HEAD_Y - FOOT_Y);
            m_footAt = CCPoint(0.f, FOOT_Y - HEAD_Y);
            m_headAway = m_headAt + CCPoint(0.f, FOOT_AWAY);
            m_footAway = m_footAt + CCPoint(0.f, HEAD_AWAY);
        }
        if (s_layout != L_TOWER && s_layout != L_MIRROR) m_titleAway = m_titleAt + CCPoint(TITLE_AWAY, 0.f);
    }

    bool overStrip(CCPoint const& world) const {
        auto p = m_strip->convertToNodeSpace(world);
        auto s = m_strip->getContentSize();
        return p.x > -60.f && p.x < s.width + 60.f && p.y > -20.f && p.y < s.height + 20.f;
    }

    // which rows of the Themes page belong to which of its views
    static int themeParts(int view) { return view == 2 ? SP_THEME : view == 3 ? SP_HUD | SP_SETUP_A | SP_WHEEL : 0; }

    // ---------------------------------------------------------------------------------------------------------------- the cards of a page

    // where a card begins on the long column: at a heading the builder placed (its label is taken off the page and drawn as the card's title),
    // or at a height with a title of its own
    struct CardMark {
        float top = 0.f;
        std::string title;
        int icon = -1;
        Ref<CCNode> label;
    };
    std::vector<CardMark> m_marks;
    // a card built by hand, placed before the others: `span` columns wide from column `col`
    struct WideCard {
        live::Tilt* node = nullptr;
        int col = 0, span = 1;
        float h = 0.f;
        CCMenu* menu = nullptr;
    };
    std::vector<WideCard> m_wide;
    std::vector<CCMenu*> m_cardMenus[2];      // 0 = the switch pages (and the search results), 1 = every other page
    std::vector<live::Tilt*> m_cards[2];
    HexDial* m_dial = nullptr;
    bool m_scanShown = false;   // was the level scan done when the timeline's card was built?

    void markCard(CCNode* label, int icon = -1) {
        auto* l = typeinfo_cast<CCLabelBMFont*>(label);
        if (!l) return;
        CardMark m;
        m.title = l->getString();
        m.icon = icon;
        m.label = l;
        m_marks.push_back(m);
    }

    void markAt(float top, char const* title, int icon = -1) {
        CardMark m;
        m.top = top;
        m.title = synca::trText(title);
        m.icon = icon;
        m_marks.push_back(m);
    }

    // a note: as many lines as it needs at a size you can read (flowCards makes the room and moves the rows under it)
    static constexpr float NOTE_SIZE = 0.9f, NOTE_ROOM = 262.f;
    static CCLabelBMFont* noteText(std::string const& text) {
        auto* note = synca::trLabel(text, synca::fontBody());
        synca::wrapLabel(note, NOTE_ROOM, NOTE_SIZE);
        note->setAnchorPoint({ 0.f, 1.f });
        note->setColor({ 224, 190, 226 });
        note->setUserFlag("synca-note", true);
        return note;
    }
    CCLabelBMFont* m_lastNote = nullptr;   // (of the page being built)
    std::string m_lastNoteText;
    float m_lastNoteY = 0.f;
    // at = the note's top left corner. A sentence that was written as two notes becomes one again
    void pageNote(char const* text, CCPoint at) {
        std::string line = synca::trText(text);
        bool goesOn = m_lastNote && !m_lastNoteText.empty() && std::string(".!?)").find(m_lastNoteText.back()) == std::string::npos
            && std::abs(m_lastNoteY - at.y) < 26.f;
        if (goesOn) {
            line = m_lastNoteText + " " + line;
            m_lastNote->setString(line.c_str());
            synca::wrapLabel(m_lastNote, NOTE_ROOM, NOTE_SIZE);
        }
        else {
            m_lastNote = noteText(line);
            m_lastNote->setPosition(at);
            m_customPage->addChild(m_lastNote, 1);
        }
        m_lastNoteText = line;
        m_lastNoteY = at.y;
    }

    // a band of light that melts away at both ends
    static void fadeBand(CCNode* to, float x, float y, float w, float h, ccColor3B c, GLubyte alpha, int z = 0) {
        for (int side = 0; side < 2; ++side) {
            auto none = ccc4(c.r, c.g, c.b, 0), full = ccc4(c.r, c.g, c.b, alpha);
            auto* half = CCLayerGradient::create(side ? full : none, side ? none : full, { 1.f, 0.f });
            half->setContentSize({ w / 2.f, h });
            half->setPosition({ x + (side ? w / 2.f : 0.f), y });
            to->addChild(half, z);
        }
    }

    // the plate under a row with several lines: no box in the box, only a breath of light and a hairline under it
    static CCNode* rowPlate(float w, float h) {
        auto* node = CCNode::create();
        node->setContentSize({ w, h });
        node->ignoreAnchorPointForPosition(false);
        node->setAnchorPoint({ 0.5f, 0.5f });
        auto c = themeColor({ 255, 150, 224 });
        fadeBand(node, 0.f, 0.f, w, h, c, 22);
        fadeBand(node, 0.f, 0.f, w, 1.f, c, 105);
        return node;
    }

    // a title in the shell's style: its colour is final (themeLabels leaves it alone)
    static CCLabelBMFont* shellLabel(std::string const& text, char const* font, ccColor3B color, float w, float h, float most, float least, bool left = true) {
        auto* label = synca::trLabel(text, font);
        synca::fitLabel(label, w, h, most, least, !left);
        label->setAnchorPoint({ left ? 0.f : 0.5f, 0.5f });
        label->setColor(themeColor(color));
        label->setUserData(reinterpret_cast<void*>(1));
        return label;
    }

    static void cardTitle(CCNode* card, float w, float h, std::string const& title, int icon) {
        if (title.empty()) return;
        float x = 18.f, y = h - 25.f;
        if (icon >= 0) {
            if (auto* ic = synca::kit::icon(icon, 17.f, themeColor({ 255, 150, 224 }))) {
                ic->setPosition({ x + 8.f, y });
                card->addChild(ic, 2);
                x += 23.f;
            }
        }
        auto* label = shellLabel(synca::upperText(title), synca::fontTitle(), { 255, 226, 246 }, w - x - 40.f, 26.f, 0.62f, 0.32f);
        label->setPosition({ x, y });
        card->addChild(label, 2);
        float from = x + label->getScaledContentSize().width + 10.f, to = w - 20.f;
        if (to - from > 14.f) {
            auto c = themeColor({ 255, 92, 200 });
            auto* line = CCLayerGradient::create(ccc4(c.r, c.g, c.b, 200), ccc4(c.r, c.g, c.b, 0), { 1.f, 0.f });
            line->setContentSize({ to - from, 1.2f });
            line->setPosition({ from, y - 0.6f });
            card->addChild(line, 2);
        }
    }

    // the room a node takes up and down (in its parent's points). A node without a size of its own (a drawing, a holder) counts by its children
    static bool nodeSpan(CCNode* node, float& low, float& high) {
        auto size = node->getContentSize();
        if (size.width > 0.5f && size.height > 0.5f) {
            auto box = node->boundingBox();
            low = std::min(low, box.getMinY());
            high = std::max(high, box.getMaxY());
            return true;
        }
        float l = 1e9f, h = -1e9f;
        bool any = false;
        if (auto* kids = node->getChildren()) {
            for (auto* child : CCArrayExt<CCNode*>(kids)) any = nodeSpan(child, l, h) || any;
        }
        float y = node->getPositionY();
        low = std::min(low, any ? y + l * node->getScaleY() : y);
        high = std::max(high, any ? y + h * node->getScaleY() : y);
        return any;
    }

    // cuts the long column of `page` (its rows, and the buttons of `menu`) into cards and lays them out in three columns
    void flowCards(CCNode* page, CCMenu* menu, float H, ScrollLayer* list, int set, bool animate) {
        constexpr float W = 364.f, GAP = 16.f, X0 = 12.f, S = 1.16f, PAD = 16.f, TITLE = 34.f, TOP = 10.f;
        m_cardMenus[set].clear();
        m_cards[set].clear();
        struct Item {
            CCNode* node;
            bool button;
            float top, bottom;
            bool note = false;
        };
        for (auto& m : m_marks) {
            if (m.label) m.top = H - m.label->getPositionY();
        }
        std::stable_sort(m_marks.begin(), m_marks.end(), [](CardMark const& a, CardMark const& b) { return a.top < b.top; });
        std::vector<Item> items;
        auto collect = [&](CCNode* parent, bool button) {
            if (!parent || !parent->getChildren()) return;
            for (auto* node : CCArrayExt<CCNode*>(parent->getChildren())) {
                if (node == menu) continue;
                bool skip = false;
                for (auto const& w : m_wide) skip = skip || w.node == node;
                for (auto const& m : m_marks) skip = skip || m.label == node;
                if (skip) continue;
                float low = 1e9f, high = -1e9f;
                nodeSpan(node, low, high);
                if (low < -50000.f) continue;   // a section that is not on this tab
                items.push_back({ node, button, H - high, H - low, node->getUserFlag("synca-note") });
            }
        };
        collect(page, false);
        collect(menu, true);
        for (auto const& m : m_marks) if (m.label && m.label->getParent()) m.label->removeFromParent();
        std::stable_sort(items.begin(), items.end(), [](Item const& a, Item const& b) { return a.top < b.top; });

        struct Card {
            std::string title;
            int icon = -1;
            std::vector<Item> items;
            float top = 0.f, bottom = 0.f, h = 0.f;
        };
        std::vector<Card> groups(m_marks.size() + 1);
        for (size_t i = 0; i < m_marks.size(); ++i) {
            groups[i + 1].title = m_marks[i].title;
            groups[i + 1].icon = m_marks[i].icon;
        }
        for (auto const& it : items) {
            float middle = it.note ? it.top + 6.f : (it.top + it.bottom) / 2.f;
            size_t g = 0;
            for (size_t i = 0; i < m_marks.size(); ++i) if (m_marks[i].top - 6.f <= middle) g = i + 1;
            groups[g].items.push_back(it);
        }
        auto measure = [&](Card& c) {
            c.top = 1e9f;
            c.bottom = -1e9f;
            for (auto const& it : c.items) {
                c.top = std::min(c.top, it.top);
                c.bottom = std::max(c.bottom, it.bottom);
            }
            c.h = (c.bottom - c.top) * S + PAD * 2.f + (c.title.empty() ? 0.f : TITLE - 4.f);
        };
        // a note takes the room it needs: the rows under it move down
        auto settle = [&](Card& c) {
            if (std::none_of(c.items.begin(), c.items.end(), [](Item const& i) { return i.note; })) return;
            struct Band {
                float top, bottom, key;
                bool note;
                std::vector<Item*> of;
            };
            std::vector<Band> bands;
            for (auto& it : c.items) {
                Band* under = nullptr;
                if (!it.note) for (auto& b : bands) if (!b.note && it.top < b.bottom - 3.f && it.bottom > b.top + 3.f) under = &b;
                if (!under) {
                    bands.push_back({ it.top, it.bottom, 0.f, it.note, {} });
                    under = &bands.back();
                }
                under->top = std::min(under->top, it.top);
                under->bottom = std::max(under->bottom, it.bottom);
                under->of.push_back(&it);
            }
            for (auto& b : bands) b.key = b.note ? b.top + 6.f : (b.top + b.bottom) / 2.f;
            std::stable_sort(bands.begin(), bands.end(), [](Band const& a, Band const& b) { return a.key < b.key; });
            float cursor = bands.front().top;
            for (size_t i = 0; i < bands.size(); ++i) {
                auto& b = bands[i];
                if (i > 0) cursor += b.note || bands[i - 1].note ? 8.f : b.top - bands[i - 1].bottom;
                float down = cursor - b.top, tall = b.bottom - b.top;
                for (auto* it : b.of) {
                    it->node->setPositionY(it->node->getPositionY() - down);
                    it->top += down;
                    it->bottom += down;
                }
                // (b.top / b.bottom stay where they were: the next gap is the one the page was written with)
                cursor += tall;
            }
            std::stable_sort(c.items.begin(), c.items.end(), [](Item const& a, Item const& b) { return a.top < b.top; });
        };
        float total = 0.f;
        for (auto& g : groups) {
            if (g.items.empty()) continue;
            settle(g);
            measure(g);
            total += g.h + GAP;
        }
        for (auto const& w : m_wide) total += (w.h + GAP) * static_cast<float>(w.span);
        float most = std::clamp(total / 3.f, 320.f, 620.f);

        // a card that is too tall goes on in the next one, cut between two rows
        std::vector<Card> cards;
        for (auto& g : groups) {
            if (g.items.empty()) continue;
            int parts = static_cast<int>(std::ceil((g.h - 30.f) / most));
            if (parts <= 1) {
                cards.push_back(std::move(g));
                continue;
            }
            std::vector<float> cuts;   // heights where nothing is
            float reach = g.items.front().bottom;
            for (auto const& it : g.items) {
                if (it.top > reach - 0.5f) cuts.push_back((it.top + reach) / 2.f);
                reach = std::max(reach, it.bottom);
            }
            float from = g.top;
            std::vector<float> chosen;
            for (int p = parts; p > 1; --p) {
                float ideal = from + (g.bottom - from) / static_cast<float>(p), best = -1.f;
                for (float c : cuts) if (c > from + 30.f && (best < 0.f || std::abs(c - ideal) < std::abs(best - ideal))) best = c;
                if (best < 0.f || best > g.bottom - 20.f) break;
                chosen.push_back(best);
                from = best;
            }
            std::vector<Card> pieces(chosen.size() + 1);
            for (auto const& it : g.items) {
                size_t p = 0;
                float middle = (it.top + it.bottom) / 2.f;
                while (p < chosen.size() && middle > chosen[p]) ++p;
                pieces[p].items.push_back(it);
            }
            std::erase_if(pieces, [](Card const& c) { return c.items.empty(); });
            for (size_t p = 0; p < pieces.size(); ++p) {
                pieces[p].title = g.title.empty() || pieces.size() < 2 ? g.title : fmt::format("{}  {}/{}", synca::trText(g.title), p + 1, pieces.size());
                pieces[p].icon = g.icon;
                measure(pieces[p]);
                cards.push_back(std::move(pieces[p]));
            }
        }

        // the columns: the cards built by hand first, then every card under the shortest column
        float column[3] = { TOP, TOP, TOP };
        struct Placed {
            live::Tilt* tilt;
            float x, y, w, h;
        };
        std::vector<Placed> placed;
        for (auto const& w : m_wide) {
            float y = 0.f, width = W * static_cast<float>(w.span) + GAP * static_cast<float>(w.span - 1);
            for (int c = w.col; c < w.col + w.span && c < 3; ++c) y = std::max(y, column[c]);
            for (int c = w.col; c < w.col + w.span && c < 3; ++c) column[c] = y + w.h + GAP;
            placed.push_back({ w.node, X0 + (W + GAP) * static_cast<float>(w.col), y, width, w.h });
            if (!w.node->getParent()) page->addChild(w.node, 1);
            if (w.menu) m_cardMenus[set].push_back(w.menu);
        }
        // a page reads down one column, then on to the next: of all the ways to cut the row of cards in three, the lowest page (then the evenest)
        int order3[3] = { 0, 1, 2 };   // (beside a big card, the empty column comes first)
        std::stable_sort(order3, order3 + 3, [&](int a, int b) { return column[a] < column[b] - 60.f; });
        size_t cutA = cards.size(), cutB = cards.size();
        float bestCost = 1e18f;
        for (size_t a = cards.size() + 1; a-- > 0;) for (size_t b = cards.size() + 1; b-- > a;) {
            float h[3] = { column[0], column[1], column[2] };
            for (size_t i = 0; i < cards.size(); ++i) h[order3[i < a ? 0 : (i < b ? 1 : 2)]] += cards[i].h + GAP;
            float top = std::max({ h[0], h[1], h[2] }), cost = top * top * 4.f + h[0] * h[0] + h[1] * h[1] + h[2] * h[2];
            if (cost < bestCost * 0.9999f) {
                bestCost = cost;
                cutA = a;
                cutB = b;
            }
        }
        for (size_t index = 0; index < cards.size(); ++index) {
            auto& card = cards[index];
            int c = order3[index < cutA ? 0 : (index < cutB ? 1 : 2)];
            auto* tilt = live::Tilt::create(W, card.h, 6.5f);
            if (!tilt) continue;
            if (auto* back = live::cardPanel(W, card.h)) {
                back->setPosition({ W / 2.f, card.h / 2.f });
                tilt->addChild(back, -5);
            }
            cardTitle(tilt, W, card.h, card.title, card.icon);
            auto* slice = CCNode::create();
            slice->setContentSize({ SETTINGS_W, H });
            slice->setAnchorPoint({ 0.f, 0.f });
            slice->setScale(S);
            float under = card.h - PAD - (card.title.empty() ? 0.f : TITLE - 4.f);
            slice->setPosition({ W / 2.f - SETTINGS_W / 2.f * S, under - (H - card.top) * S });
            tilt->addChild(slice, 3);
            ClipMenu* buttons = nullptr;
            for (auto const& it : card.items) {
                Ref<CCNode> keep = it.node;
                int z = it.node->getZOrder();
                it.node->removeFromParentAndCleanup(false);
                if (it.button) {
                    if (!buttons) {
                        buttons = ClipMenu::make(list);
                        buttons->setContentSize({ SETTINGS_W, H });
                        buttons->ignoreAnchorPointForPosition(false);
                        buttons->setAnchorPoint({ 0.f, 0.f });
                        buttons->setPosition({ 0.f, 0.f });
                        slice->addChild(buttons, 10);
                        m_cardMenus[set].push_back(buttons);
                    }
                    buttons->addChild(it.node, z);
                }
                else {
                    slice->addChild(it.node, z);
                }
            }
            page->addChild(tilt, 1);
            placed.push_back({ tilt, X0 + (W + GAP) * static_cast<float>(c), column[c], W, card.h });
            column[c] += card.h + GAP;
        }
        float height = std::max({ column[0], column[1], column[2] }) + 8.f, view = list->getContentHeight();
        page->setContentSize({ PAGE_W, height });
        page->setPosition({ 0.f, std::max(0.f, view - height) });
        list->m_contentLayer->setContentSize({ PAGE_W, std::max(view, height) });
        int order = 0;
        for (auto const& p : placed) {
            p.tilt->setClip(list);
            // COCKPIT: the cards at the sides stand turned towards you
            if (s_layout == L_COCKPIT && p.w < 400.f) p.tilt->setBase(p.x < PAGE_W / 3.f - 20.f ? 13.f : p.x > PAGE_W / 2.f ? -13.f : 0.f);
            p.tilt->setPosition({ p.x + p.w / 2.f, height - p.y - p.h / 2.f });
            m_cards[set].push_back(p.tilt);
            if (animate && p.y < view) {
                p.tilt->swingIn(p.x < PAGE_W / 3.f - 20.f ? -78.f : 78.f, motion::dur(0.03f + 0.05f * static_cast<float>(order)), motion::dur(0.62f));
                ++order;
            }
        }
        m_marks.clear();
        m_wide.clear();
    }

    void setPageInput(int set, bool on) {
        for (auto* m : m_cardMenus[set]) m->setEnabled(on);
        if (set == 1 && m_dial) m_dial->setEnabled(on);
        if (set == 1 && m_home.bars) m_home.bars->setEnabled(on);
        if (set == 1) for (auto& d : m_sideDials) d.dial->setEnabled(on);
        if (set == 1) for (auto* d : m_spam.dials) if (d) d->setEnabled(on);
        if (set == 1 && m_calib) m_calib->setEnabled(on);
        if (set == 1 && m_bandLine) m_bandLine->setEnabled(on);
        if (set == 1 && m_ring) m_ring->setEnabled(on);
    }

    // may the page move (cards that swing, the tunnel between two pages)?
    static bool moving() { return studio.fxLevel >= 1 && motion::on(motion::settings.transitions) && !motion::settings.reduced; }

    // ------------------------------------------------------------------------------------------------------------- a card built by hand

    live::Tilt* wideCard(int col, int span, float h, std::string const& title, int icon, ClipMenu*& menu) {
        float w = 364.f * static_cast<float>(span) + 16.f * static_cast<float>(span - 1);
        auto* tilt = live::Tilt::create(w, h, span > 2 ? 2.4f : span > 1 ? 4.2f : 6.5f);
        if (auto* back = live::cardPanel(w, h)) {
            back->setPosition({ w / 2.f, h / 2.f });
            tilt->addChild(back, -5);
        }
        cardTitle(tilt, w, h, title, icon);
        menu = ClipMenu::make(m_customScroll);
        menu->setContentSize({ w, h });
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({ 0.f, 0.f });
        menu->setPosition({ 0.f, 0.f });
        tilt->addChild(menu, 10);
        m_wide.push_back({ tilt, col, span, h, menu });
        return tilt;
    }

    // HOME (v1.9): an open page without boxes. Left the gamemode, its switch and what the buffer did; in the middle how early you may click; right
    // the big dial round your icon; under them the eight gamemodes. Then the windows, then the quick settings (their cards follow by themselves)
    struct HomeParts {
        HexDial* bars = nullptr;   // the straight slider
        live::Switch* helps = nullptr;
        CCLabelBMFont* hint = nullptr;
        CCLabelBMFont* values[4] = {};
    };
    HomeParts m_home;
    static constexpr int MODE_DEFAULTS[8] = { 24, 4, 24, 16, 12, 24, 16, 16 };

    void buildHomeCard() {
        constexpr float W = 1124.f, HH = 392.f;
        bool halo = s_layout == L_HALO, mirror = s_layout == L_MIRROR, centre = halo || s_layout == L_SPOTLIGHT;
        float LEFT = mirror ? 824.f : 0.f, MID = mirror ? 496.f : centre ? 812.f : 344.f, DX = mirror ? 236.f : centre ? 556.f : 884.f, DY = halo ? 200.f : 240.f, R = halo ? 92.f : 142.f;
        auto* card = live::Tilt::create(W, HH, 2.2f);
        auto* menu = ClipMenu::make(m_customScroll);
        menu->setContentSize({ W, HH });
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({ 0.f, 0.f });
        menu->setPosition({ 0.f, 0.f });
        card->addChild(menu, 10);
        m_wide.push_back({ card, 0, 3, HH, menu });
        m_dialMode = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("shell-dial-mode", 0)), 0, SM_COUNT - 1);
        auto line = themeColor({ 255, 150, 224 });
        // the texts stand on dark bands that melt away at both ends, not on a box
        fadeBand(card, LEFT - 70.f, HH - 262.f, 420.f, 262.f, { 6, 2, 10 }, 150, -2);
        fadeBand(card, MID - 64.f, HH - 262.f, 420.f, 262.f, { 6, 2, 10 }, 130, -2);

        // ---- left: the gamemode
        m_dialName = shellLabel("", synca::fontTitle(), { 255, 240, 255 }, 280.f, 62.f, 1.9f, 0.6f);
        m_dialName->setPosition({ LEFT + 14.f, HH - 40.f });
        card->addChild(m_dialName, 3);
        auto* helps = shellLabel("The buffer helps here", synca::fontDisplay(), { 255, 240, 255 }, 210.f, 24.f, 0.56f, 0.3f);
        helps->setPosition({ LEFT + 15.f, HH - 92.f });
        card->addChild(helps, 3);
        auto* on = toggleItem(0, menu_selector(BufferMenu::onHomeHelps), studio.modeTicks[m_dialMode] > 0, 50.f, 25.f);
        on->setPosition({ LEFT + 268.f, HH - 92.f });
        menu->addChild(on);
        m_home.helps = typeinfo_cast<live::Switch*>(on->getNormalImage());
        static constexpr char const* NAMES[4] = { "Stage", "Clicks saved this session", "Spots learned here", "Physics" };
        for (int i = 0; i < 4; ++i) {
            float y = HH - 132.f - 34.f * static_cast<float>(i);
            fadeBand(card, LEFT, y - 17.f, 300.f, 1.f, line, 90, 1);
            auto* name = shellLabel(NAMES[i], synca::fontBody(), { 244, 226, 250 }, 186.f, 24.f, 1.5f, 0.6f);
            name->setPosition({ LEFT + 15.f, y });
            card->addChild(name, 3);
            m_home.values[i] = shellLabel("-", synca::fontDisplay(), { 255, 255, 255 }, 96.f, 22.f, 0.54f, 0.26f);
            m_home.values[i]->setAnchorPoint({ 1.f, 0.5f });
            m_home.values[i]->setPosition({ LEFT + 290.f, y });
            card->addChild(m_home.values[i], 3);
        }

        // ---- the middle: how early
        m_dialTicks = shellLabel("", synca::fontTitle(), { 255, 214, 246 }, 130.f, 84.f, 2.6f, 0.8f);
        m_dialTicks->setPosition({ MID, HH - 50.f });
        card->addChild(m_dialTicks, 3);
        m_dialMs = shellLabel("", synca::fontDisplay(), { 255, 190, 240 }, 140.f, 20.f, 0.5f, 0.3f);
        card->addChild(m_dialMs, 3);
        auto* early = shellLabel("Ticks early", synca::fontDisplay(), { 255, 246, 255 }, 160.f, 26.f, 0.66f, 0.34f);
        early->setTag(77);
        card->addChild(early, 3);
        m_home.hint = shellLabel("", synca::fontBody(), { 240, 220, 248 }, 320.f, 30.f, 2.1f, 0.6f);
        m_home.hint->setPosition({ MID, HH - 106.f });
        card->addChild(m_home.hint, 3);
        // the same number as a straight slider (drag either one)
        m_home.bars = HexDial::line(284.f, m_customScroll);
        m_home.bars->m_get = [this] { return studio.modeTicks[m_dialMode]; };
        m_home.bars->m_most = [this] { return STUDIO_MODES[m_dialMode].maxTicks; };
        m_home.bars->m_set = [this](int ticks) { onModeSlider(m_dialMode, static_cast<float>(ticks)); };
        m_home.bars->setPosition({ MID + 2.f, HH - 155.f });
        card->addChild(m_home.bars, 4);
        auto pill = [&](char const* text, float x, float w, SEL_MenuHandler handler) {
            auto* item = CCMenuItemSpriteExtra::create(chipBody(synca::trText(text), w, 32.f, false), this, handler);
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.05f);
            item->setPosition({ x + w / 2.f, HH - 228.f });
            menu->addChild(item);
        };
        pill("Copy to every mode", MID - 6.f, 182.f, menu_selector(BufferMenu::onHomeCopy));
        pill("Reset", MID + 188.f, 100.f, menu_selector(BufferMenu::onHomeReset));

        // ---- right: the dial, with rings that turn behind it
        if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
            glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            glow->setColor(themeColor({ 255, 60, 190 }));
            glow->setOpacity(90);
            glow->setScale(R * 3.03f / std::max(1.f, glow->getContentSize().width));
            glow->setPosition({ DX, DY });
            card->addChild(glow, 0);
        }
        for (int i = 0; i < 3; ++i) {
            static constexpr float SIZE[3] = { 372.f, 232.f, 196.f }, TURN[3] = { 90.f, -60.f, 44.f }, THICK[3] = { 1.2f, 3.4f, 1.4f };
            auto* ring = live::hexLine(SIZE[i] * R / 142.f, THICK[i]);
            if (!ring) continue;
            ring->setColor(themeColor(i == 1 ? ccColor3B { 176, 96, 255 } : ccColor3B { 255, 140, 220 }));
            ring->setOpacity(i == 1 ? 150 : 90);
            ring->setPosition({ DX, DY });
            card->addChild(ring, 1);
            if (moving()) ring->runAction(CCRepeatForever::create(CCRotateBy::create(std::abs(TURN[i]), TURN[i] > 0.f ? 360.f : -360.f)));
        }
        if (auto* frames = energy::HexFrames::create(R * 1.06f)) {
            frames->setPosition({ DX, DY });
            card->addChild(frames, 2);
        }
        m_dial = HexDial::create(R, m_customScroll);
        m_dial->m_get = [this] { return studio.modeTicks[m_dialMode]; };
        m_dial->m_most = [this] { return STUDIO_MODES[m_dialMode].maxTicks; };
        m_dial->m_set = [this](int ticks) { onModeSlider(m_dialMode, static_cast<float>(ticks)); };
        m_dial->setPosition({ DX, DY });
        card->addChild(m_dial, 4);
        m_dialIconAt = CCPoint(DX, DY);
        m_dialIconScale = halo ? 2.3f : 3.3f;

        // ---- under them: the gamemodes, each on its own hexagon
        if (auto* floor = halo ? nullptr : live::hexBar(W - 10.f, 70.f, live::FADED)) {
            floor->setPosition({ W / 2.f, 36.f });
            floor->setOpacity(150);
            card->addChild(floor, 0);
        }
        for (int i = 0; i < SM_COUNT && i < 8; ++i) {
            constexpr float BW = 122.f, BH = 86.f;
            auto* body = CCNode::create();
            body->setContentSize({ BW, BH });
            for (int k = 0; k < 2; ++k) {   // the stand: a hexagon in 3D, lit (with light running round it) when it is chosen
                auto* stand = live::hexStand(k == 1);
                if (!stand) continue;
                stand->setPosition({ BW / 2.f, 46.f });
                body->addChild(stand, k);
                if (k) {
                    stand->setOpacity(0);
                    m_dialLit[i] = stand;
                    if (auto* flow = live::hexFlow(live::STAND_R - 1.f, live::FLOW_STAND, stand)) {
                        flow->setPosition(stand->getPosition());
                        body->addChild(flow, 2);
                    }
                }
            }
            if (auto* icon = energy::JumpIcon::create(i, { 0.f, 0.f }, 1.f, 5)) {
                icon->setScale(icon->getScale() * 0.95f);
                icon->setPosition({ BW / 2.f, 64.f });
                body->addChild(icon, 3);
                m_rowIcon[i] = icon;
                m_rowScale[i] = icon->getScale();
            }
            auto* name = shellLabel(STUDIO_MODES[i].name, synca::fontDisplay(), { 255, 244, 255 }, BW - 8.f, 16.f, 0.46f, 0.26f, false);
            name->setPosition({ BW / 2.f, 22.f });
            body->addChild(name, 3);
            m_dialSmall[i] = shellLabel("0", synca::fontDisplay(), { 255, 206, 244 }, BW, 15.f, 0.44f, 0.24f, false);
            m_dialSmall[i]->setPosition({ BW / 2.f, 7.f });
            body->addChild(m_dialSmall[i], 3);
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onDialMode));
            item->setTag(i);
            item->setUserFlag("synca-switch", true);
            synca::motion::Hover::attach(item, 1.08f);
            item->setPosition({ W / 2.f + (static_cast<float>(i) - 3.5f) * 138.f, 44.f });
            if (float a = 0.7853982f * static_cast<float>(i); halo) item->setPosition({ DX + 190.f * std::sin(a), DY + 147.f * std::cos(a) });
            menu->addChild(item);
        }
        for (auto& s : m_dialShown) s = -1;
        showDialMode(card);
        refreshDial();
        buildHomeDoors();
    }

    // the windows: one row under the page
    void buildHomeDoors() {
        constexpr float W = 1124.f, HH = 50.f;
        auto* card = live::Tilt::create(W, HH, 1.2f);
        auto* menu = ClipMenu::make(m_customScroll);
        menu->setContentSize({ W, HH });
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({ 0.f, 0.f });
        menu->setPosition({ 0.f, 0.f });
        card->addChild(menu, 10);
        m_wide.push_back({ card, 0, 3, HH, menu });
        struct Door {
            int tag, icon;
            char const* title;
            float w;
        };
        static constexpr Door DOORS[6] = { { 0, -1, "Open the macro panel!", 268.f }, { 1, synca::uiart::IC_EDITOR, "Editor", 150.f },
            { 2, synca::uiart::IC_SETTINGS, "Settings", 158.f }, { 5, synca::uiart::IC_SOCIAL, "Online", 150.f }, { 4, synca::uiart::IC_CONFIG, "Configs", 158.f },
            { 9, synca::uiart::IC_SPARK, "Tutorial", 158.f } };
        float x = 6.f;
        for (auto const& d : DOORS) {
            constexpr float DH = 44.f;
            auto* body = CCNode::create();
            body->setContentSize({ d.w, DH });
            if (auto* plate = live::hexBar(d.w, DH, d.tag == 0 ? live::PILL : live::GLASS)) {
                plate->setPosition({ d.w / 2.f, DH / 2.f });
                body->addChild(plate, 0);
            }
            if (auto* ic = d.icon < 0 ? synca::kit::playDisc(36.f) : synca::kit::icon(d.icon, 19.f, { 255, 236, 252 })) {
                ic->setPosition({ d.icon < 0 ? 42.f : 34.f, DH / 2.f });
                body->addChild(ic, 2);
            }
            float from = d.icon < 0 ? 68.f : 52.f;
            auto* name = shellLabel(d.title, synca::fontDisplay(), { 255, 248, 255 }, d.w - from - 22.f, 24.f, 0.62f, 0.3f);
            name->setPosition({ from, DH / 2.f + 1.f });
            body->addChild(name, 2);
            if (d.tag == 0) synca::kit::shineEvery(body, d.w, DH, -1.f, 3.6f, 0.8f);
            auto* item = CCMenuItemSpriteExtra::create(body, this, d.tag == 9 ? menu_selector(BufferMenu::onReplayTutorial) : menu_selector(BufferMenu::onHeroCard));
            item->setTag(d.tag);
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.05f);
            item->setPosition({ x + d.w / 2.f, HH / 2.f });
            if (d.tag == 4) item->setID("synca-home-configs");   // the tutorial's Configs step points here
            if (d.tag == 9) m_tutButton = item;
            menu->addChild(item);
            x += d.w + 14.f;
        }
    }

    void refreshHome(int ticks) {
        m_dialTicks->setString(fmt::format("{}", ticks).c_str());
        synca::fitLabel(m_dialTicks, 130.f, 84.f, 2.6f, 0.8f, false);
        m_dialTicks->setAnchorPoint({ 0.f, 0.5f });
        float x = m_dialTicks->getPositionX() + m_dialTicks->getScaledContentSize().width + 14.f, y = m_dialTicks->getPositionY();
        if (auto* early = m_dialTicks->getParent()->getChildByTag(77)) early->setPosition({ x, y + 12.f });
        m_dialMs->setString(fmt::format("{:.0f} ms", ticks * 1000.f / 240.f).c_str());
        m_dialMs->setPosition({ x + 1.f, y - 13.f });
        if (m_home.helps) m_home.helps->set(ticks > 0);
        refreshHomeValues();
    }

    void refreshHomeValues() {
        if (!m_home.bars) return;
        auto put = [](CCLabelBMFont* label, std::string const& text, float w) {
            if (!label || text == label->getString()) return;
            label->setString(text.c_str());
            label->limitLabelWidth(w, 0.54f, 0.26f);
        };
        auto told = sessionTelemetry();
        put(m_home.values[0], stageName(buf.enabled ? buf.stage : STUDIO_STAGE_OFF), 130.f);
        put(m_home.values[1], fmt::format("{}", told.saves), 96.f);
        put(m_home.values[2], fmt::format("{}", told.spots), 96.f);
        put(m_home.values[3], fmt::format("{:.0f} TPS", 60.f / (buf.tickLength > 0.001f ? buf.tickLength : TICK)), 96.f);
        auto hint = synca::trText(buf.enabled && STAGES[buf.stage].custom ? "Holds your click until it is safe" : "Used by the stage PER MODE");
        if (hint != m_home.hint->getString()) {
            m_home.hint->setString(hint.c_str());
            m_home.hint->limitLabelWidth(320.f, 2.1f, 0.6f);
        }
    }

    void onHomeHelps(CCObject*) {
        auto const& mode = STUDIO_MODES[m_dialMode];
        int last = static_cast<int>(Mod::get()->getSavedValue<int64_t>(std::string(mode.key) + "-last", MODE_DEFAULTS[m_dialMode]));
        bool on = studio.modeTicks[m_dialMode] > 0;
        if (on) Mod::get()->setSavedValue(std::string(mode.key) + "-last", static_cast<int64_t>(studio.modeTicks[m_dialMode]));
        onModeSlider(m_dialMode, on ? 0.f : static_cast<float>(std::max(1, last)));
        playUiSound(on ? "synca-ui-off.wav" : "synca-ui-on.wav");
    }

    void onHomeReset(CCObject*) {
        onModeSlider(m_dialMode, static_cast<float>(MODE_DEFAULTS[m_dialMode]));
        playUiSound("synca-ui-tick.wav");
    }

    void onHomeCopy(CCObject*) {
        int ticks = studio.modeTicks[m_dialMode];
        for (int i = 0; i < SM_COUNT; ++i) {
            int each = std::clamp(ticks, 0, STUDIO_MODES[i].maxTicks);
            Mod::get()->setSettingValue<int64_t>(STUDIO_MODES[i].key, each);
            if (each > 0) Mod::get()->setSavedValue(std::string(STUDIO_MODES[i].key) + "-last", static_cast<int64_t>(each));
        }
        applyStage();
        readSettings();
        refreshWatermark();
        refreshSpecialPage();
        refresh();
        playUiSound("synca-ui-on.wav");
    }
    // GAMEMODES: the hexagon ring. Pick a mode under it, drag round the ring: that many ticks early may that mode press
    int m_dialMode = 0;
    energy::JumpIcon* m_dialIcon = nullptr;
    CCNode* m_rowIcon[8] = {};      // the small icons it jumps out of
    float m_rowScale[8] = {};
    CCLabelBMFont* m_dialName = nullptr;
    CCLabelBMFont* m_dialTicks = nullptr;
    CCLabelBMFont* m_dialMs = nullptr;
    CCLabelBMFont* m_dialSmall[8] = {};
    CCNode* m_dialLit[8] = {};
    int m_dialShown[9] = {};

    void buildDialCard() {
        constexpr float W = 364.f, HH = 456.f, CX = W / 2.f, CY = HH - 190.f;
        ClipMenu* menu = nullptr;
        auto* card = wideCard(0, 1, HH, synca::trText("Ticks early"), synca::uiart::IC_GAMEMODES, menu);
        m_dialMode = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("shell-dial-mode", 0)), 0, SM_COUNT - 1);
        m_dialIconAt = CCPoint(182.f, 290.f);
        m_dialIconScale = 1.7f;
        if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
            glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            glow->setColor(themeColor({ 255, 60, 190 }));
            glow->setOpacity(70);
            glow->setScale(330.f / std::max(1.f, glow->getContentSize().width));
            glow->setPosition({ CX, CY });
            card->addChild(glow, 0);
        }
        m_dial = HexDial::create(128.f, m_customScroll);
        m_dial->m_get = [this] { return studio.modeTicks[m_dialMode]; };
        m_dial->m_most = [this] { return STUDIO_MODES[m_dialMode].maxTicks; };
        m_dial->m_set = [this](int ticks) { onModeSlider(m_dialMode, static_cast<float>(ticks)); };
        m_dial->setPosition({ CX, CY });
        card->addChild(m_dial, 4);
        m_dialName = shellLabel("", synca::fontDisplay(), { 255, 170, 230 }, 130.f, 18.f, 0.5f, 0.3f, false);
        m_dialName->setPosition({ CX, CY + 72.f });
        card->addChild(m_dialName, 5);
        m_dialTicks = shellLabel("", synca::fontTitle(), { 255, 255, 255 }, 150.f, 40.f, 0.95f, 0.4f, false);
        m_dialTicks->setPosition({ CX, CY - 30.f });
        card->addChild(m_dialTicks, 5);
        m_dialMs = shellLabel("", synca::fontBody(), { 236, 200, 240 }, 150.f, 18.f, 1.0f, 0.4f, false);
        m_dialMs->setPosition({ CX, CY - 61.f });
        card->addChild(m_dialMs, 5);
        // the modes: a honeycomb, every hexagon grey, the chosen one lit
        for (int i = 0; i < SM_COUNT && i < 8; ++i) {
            constexpr float G = 60.f, BW = 58.f, BH = 66.f;
            auto* body = CCNode::create();
            body->setContentSize({ BW, BH });
            if (auto* grey = live::hexGem(G, { 122, 114, 134 }, { 58, 52, 70 })) {
                grey->setPosition({ BW / 2.f, BH / 2.f });
                body->addChild(grey, 0);
            }
            if (auto* lit = live::hexGem(G, { 255, 70, 180 }, { 140, 66, 255 })) {
                lit->setPosition({ BW / 2.f, BH / 2.f });
                lit->setOpacity(0);
                body->addChild(lit, 1);
                m_dialLit[i] = lit;
                if (auto* flow = live::hexFlow(G / 2.f - 1.5f, live::FLOW_GEM, lit)) {
                    flow->setPosition(lit->getPosition());
                    body->addChild(flow, 1);
                }
            }
            if (auto* icon = energy::JumpIcon::create(i, { 0.f, 0.f }, 1.f, 5)) {
                icon->setScale(icon->getScale() * 0.7f);
                icon->setPosition({ BW / 2.f, BH / 2.f + 6.f });
                body->addChild(icon, 2);
                m_rowIcon[i] = icon;
                m_rowScale[i] = icon->getScale();
            }
            m_dialSmall[i] = shellLabel("0", synca::fontDisplay(), { 255, 246, 252 }, BW, 15.f, 0.46f, 0.24f, false);
            m_dialSmall[i]->setPosition({ BW / 2.f, 14.f });
            body->addChild(m_dialSmall[i], 3);
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onDialMode));
            item->setTag(i);
            item->setUserFlag("synca-switch", true);   // (its own explosion, no flash of a bar over it)
            synca::motion::Hover::attach(item, 1.08f);
            bool low = i >= 4;
            item->setPosition({ CX + (static_cast<float>(i % 4) - 1.5f) * 68.f + (low ? 17.f : -17.f), low ? 40.f : 95.f });
            menu->addChild(item);
        }
        for (auto& s : m_dialShown) s = -1;
        showDialMode(card);
        refreshDial();
    }

    // where the dial's icon stands, and how big it is (HOME has a bigger dial)
    CCPoint m_dialIconAt { 182.f, 290.f };
    float m_dialIconScale = 1.7f;

    void showDialMode(CCNode* card, bool burst = false) {
        if (!card) return;
        for (int i = 0; i < 8; ++i) if (auto* icon = m_rowIcon[i]) {
            icon->stopAllActions();
            icon->setVisible(true);
            icon->setScale(m_rowScale[i]);
        }
        if (m_dialIcon) m_dialIcon->leave();
        m_dialIcon = energy::JumpIcon::create(m_dialMode, m_dialIconAt, m_dialIconScale);
        if (m_dialIcon) {
            auto* row = m_rowIcon[m_dialMode];
            bool jump = burst && row && moving();
            card->addChild(m_dialIcon, jump ? 12 : 5);
            if (jump) {
                m_dialIcon->jumpFrom(card->convertToNodeSpace(row->getParent()->convertToWorldSpace(row->getPosition())), m_rowScale[m_dialMode] / std::max(0.01f, m_dialIconScale));
                row->setVisible(false);   // it is gone from its stand until it has landed
                row->setScale(m_rowScale[m_dialMode] * 0.2f);
                row->runAction(CCSequence::create(CCDelayTime::create(energy::JumpIcon::landsAfter()), CCShow::create(),
                    CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.3f), m_rowScale[m_dialMode])), nullptr));
            }
        }
        m_dialName->setString(synca::trText(STUDIO_MODES[m_dialMode].name).c_str());
        if (m_home.bars) {
            synca::fitLabel(m_dialName, 280.f, 62.f, 1.9f, 0.6f, false);
            m_dialName->setAnchorPoint({ 0.f, 0.5f });
        }
        else synca::fitLabel(m_dialName, 130.f, 18.f, 0.5f, 0.3f);
        for (int i = 0; i < 8; ++i) if (m_dialLit[i]) blend(m_dialLit[i], i == m_dialMode, !burst || !motion::on(motion::settings.transitions));
        if (burst && m_dialLit[m_dialMode]) {
            auto* item = m_dialLit[m_dialMode]->getParent()->getParent();
            live::burst(card, card->convertToNodeSpace(item->convertToWorldSpace({ item->getContentSize().width / 2.f, item->getContentSize().height / 2.f })), 56.f);
        }
        m_dialShown[8] = -1;
    }

    void onDialMode(CCObject* sender) {
        int mode = std::clamp(sender->getTag(), 0, SM_COUNT - 1);
        if (!m_dial || mode == m_dialMode) return;
        m_dialMode = mode;
        Mod::get()->setSavedValue("shell-dial-mode", static_cast<int64_t>(mode));
        if (!moving()) playUiSound("synca-ui-on.wav");   // (with the animations on the icon jumps, and its jump and landing have their own sounds)
        showDialMode(m_dial->getParent(), true);
        refreshDial();
    }

    // the releases: a hexagon dial for each of the three
    struct SideDial {
        HexDial* dial = nullptr;
        CCLabelBMFont* ticks = nullptr;
        CCLabelBMFont* ms = nullptr;
        int shown = -1;
    };
    std::vector<SideDial> m_sideDials;

    void buildReleaseDials() {
        static constexpr char const* NAMES[3] = { "Wave release", "Robot release", "Dash release" };
        static constexpr int ICONS[3] = { SM_WAVE, SM_ROBOT, -1 };
        constexpr float W = 364.f, HH = 292.f, CX = W / 2.f, CY = 128.f;
        for (int i = 0; i < 3; ++i) {
            ClipMenu* menu = nullptr;
            auto* card = wideCard(i, 1, HH, synca::trText(NAMES[i]), synca::uiart::IC_ASSIST, menu);
            if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
                glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                glow->setColor(themeColor({ 255, 60, 190 }));
                glow->setOpacity(60);
                glow->setScale(280.f / std::max(1.f, glow->getContentSize().width));
                glow->setPosition({ CX, CY });
                card->addChild(glow, 0);
            }
            SideDial d;
            d.dial = HexDial::create(104.f, m_customScroll);
            d.dial->m_get = [i] { return studio.releaseTicks[i]; };
            d.dial->m_most = [] { return 64; };
            d.dial->m_set = [this, i](int ticks) { onReleaseSlider(i, static_cast<float>(ticks)); };
            d.dial->setPosition({ CX, CY });
            card->addChild(d.dial, 4);
            if (auto* icon = energy::JumpIcon::create(ICONS[i], { CX, CY + 32.f }, 1.3f)) card->addChild(icon, 5);
            d.ticks = shellLabel("", synca::fontTitle(), { 255, 255, 255 }, 130.f, 34.f, 0.8f, 0.36f, false);
            d.ticks->setPosition({ CX, CY - 16.f });
            card->addChild(d.ticks, 5);
            d.ms = shellLabel("", synca::fontBody(), { 236, 200, 240 }, 120.f, 22.f, 1.3f, 0.4f, false);
            d.ms->setPosition({ CX, CY - 44.f });
            card->addChild(d.ms, 5);
            m_sideDials.push_back(d);
        }
        refreshDial();
    }

    void refreshDial() {
        for (size_t i = 0; i < m_sideDials.size(); ++i) {
            auto& d = m_sideDials[i];
            int ticks = studio.releaseTicks[i];
            if (d.shown == ticks) continue;
            d.shown = ticks;
            d.ticks->setString(ticks == 0 ? synca::trText("MODE").c_str() : fmt::format("{} {}", ticks, synca::trText("TICKS")).c_str());
            synca::fitLabel(d.ticks, 130.f, 34.f, 0.8f, 0.36f);
            d.ms->setString(ticks == 0 ? synca::trText("the mode's delay").c_str() : fmt::format("{:.0f} ms", ticks * 1000.f / 240.f).c_str());
            synca::fitLabel(d.ms, 120.f, 22.f, 1.3f, 0.4f);
        }
        if (!m_dial) return;
        for (int i = 0; i < SM_COUNT && i < 8; ++i) {
            int ticks = studio.modeTicks[i];
            if (!m_dialSmall[i] || m_dialShown[i] == ticks) continue;
            m_dialShown[i] = ticks;
            m_dialSmall[i]->setString(fmt::format("{}", ticks).c_str());
        }
        int ticks = studio.modeTicks[m_dialMode];
        if (m_dialShown[8] == ticks) return;
        m_dialShown[8] = ticks;
        if (m_home.bars) {
            refreshHome(ticks);
            return;
        }
        m_dialTicks->setString(ticks == 0 ? synca::trText("OFF").c_str() : fmt::format("{} {}", ticks, synca::trText("TICKS")).c_str());
        synca::fitLabel(m_dialTicks, 150.f, 40.f, 0.95f, 0.4f);
        m_dialMs->setString(fmt::format("{:.0f} ms", ticks * 1000.f / 240.f).c_str());
        synca::fitLabel(m_dialMs, 130.f, 24.f, 1.4f, 0.4f);
    }

    // THEMES: the ring, then the look of the panels, the gallery with every option, the themes' music and sounds
    void buildThemeCard() {
        if (m_indexing) return;
        constexpr float W = 1124.f;
        float HH = std::min(440.f, m_listH - 34.f), ringH = HH - 58.f;
        if (m_listH > 500.f) HH = 572.f, ringH = 500.f;
        auto* card = live::Tilt::create(W, HH, 1.2f);
        auto* menu = ClipMenu::make(m_customScroll);
        menu->setContentSize({ W, HH });
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({ 0.f, 0.f });
        menu->setPosition({ 0.f, 0.f });
        card->addChild(menu, 10);
        m_wide.push_back({ card, 0, 3, HH, menu });
        m_ring = synca::ThemeRing::create(W, ringH);
        if (m_ring) {
            m_ring->setPosition({ W / 2.f, HH - ringH / 2.f });
            m_ring->m_pick = [](int index, CCPoint from) { applyTheme(index, from); };
            m_ring->m_again = [this] { onThemes(nullptr); };
            card->addChild(m_ring, 2);
        }
        for (int side = 0; side < 2; ++side) {
            auto* item = arrowItem(side ? 1 : -1, menu_selector(BufferMenu::onRingArrow), side ? 1 : -1, 40.f, 44.f);
            item->setPosition({ W / 2.f + (side ? 350.f : -350.f), HH - ringH + 96.f });
            menu->addChild(item);
        }
        constexpr float Y = 24.f;
        fadeBand(card, -120.f, Y - 21.f, W + 240.f, 42.f, { 6, 2, 10 }, 150, -1);
        fadeBand(card, 0.f, Y - 21.f, W, 42.f, themeColor({ 255, 110, 210 }), 26, 0);
        auto* title = shellLabel("Panels", synca::fontDisplay(), { 255, 226, 246 }, 78.f, 22.f, 0.56f, 0.26f);
        title->setPosition({ 14.f, Y });
        card->addChild(title, 3);
        static constexpr char const* STYLES[3] = { "Normal", "Liquid glass", "Frosted" };
        float x = 98.f;
        for (int i = 0; i < 3; ++i) {
            auto* chip = CCMenuItemSpriteExtra::create(chipBody(synca::trText(STYLES[i]), 128.f, 34.f, live::g_panels == i), this, menu_selector(BufferMenu::onPanelStyle));
            chip->setTag(i);
            chip->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(chip, 1.05f);
            chip->setPosition({ x + 64.f, Y });
            menu->addChild(chip);
            x += 134.f;
        }
        auto* all = CCMenuItemSpriteExtra::create(chipBody(synca::trText("All themes and options"), 190.f, 34.f, false), this, menu_selector(BufferMenu::onThemes));
        all->setUserFlag("synca-fx", true);
        synca::motion::Hover::attach(all, 1.05f);
        all->setPosition({ x + 20.f + 95.f, Y });
        menu->addChild(all);
        static constexpr char const* SOUNDS[2] = { "Theme music", "Theme sounds" };
        for (int i = 0; i < 2; ++i) {
            float right = i ? W - 8.f : W - 196.f;
            auto* name = shellLabel(SOUNDS[i], synca::fontDisplay(), { 255, 226, 246 }, 116.f, 22.f, 0.52f, 0.24f);
            name->setPosition({ right - 178.f, Y });
            card->addChild(name, 3);
            auto* on = toggleItem(i, menu_selector(BufferMenu::onThemeSound), Mod::get()->getSavedValue<bool>(i ? "studio-theme-sfx" : "studio-theme-music", true), 50.f, 25.f);
            on->setPosition({ right - 28.f, Y });
            menu->addChild(on);
        }
    }

    void onRingArrow(CCObject* sender) {
        if (m_ring) m_ring->turn(sender->getTag());
    }

    void onThemeSound(CCObject* sender) {
        char const* key = sender->getTag() ? "studio-theme-sfx" : "studio-theme-music";
        bool on = !Mod::get()->getSavedValue<bool>(key, true);
        Mod::get()->setSavedValue(key, on);
        if (auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(sender)) updateToggleVisual(item, on);
        playUiSound(on ? "synca-ui-on.wav" : "synca-ui-off.wav");
        if (!sender->getTag()) menuMusicTheme();
    }

    static CCPoint middleOf(CCObject* sender) {
        if (auto* node = typeinfo_cast<CCNode*>(sender)) return node->convertToWorldSpace({ node->getContentSize().width / 2.f, node->getContentSize().height / 2.f });
        auto win = CCDirector::get()->getWinSize();
        return CCPoint(win.width / 2.f, win.height / 2.f);
    }

    // the panels and the layout: the menu is built again under the same round reveal as a theme
    void onPanelStyle(CCObject* sender) {
        if (sender->getTag() == live::g_panels) return;
        live::setPanels(sender->getTag());
        applyTheme(studio.themeIndex, middleOf(sender));
    }

    void onLayoutPick(CCObject* sender) {
        int pick = std::clamp(sender->getTag(), 0, L_COUNT - 1);
        if (pick == s_layout) return;
        Mod::get()->setSavedValue("studio-layout", static_cast<int64_t>(pick));
        applyTheme(studio.themeIndex, middleOf(sender));
    }

    // LAYOUTS: a small picture of the menu for each
    void buildLayoutCard() {
        constexpr float W = 1124.f, HH = 466.f, CW = 262.f, CH = 222.f;
        auto* card = live::Tilt::create(W, HH, 1.6f);
        auto* menu = ClipMenu::make(m_customScroll);
        menu->setContentSize({ W, HH });
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({ 0.f, 0.f });
        menu->setPosition({ 0.f, 0.f });
        card->addChild(menu, 10);
        m_wide.push_back({ card, 0, 3, HH, menu });
        struct Info { char const* name; char const* line; };
        static constexpr Info INFO[L_COUNT] = { { "CLASSIC", "Tabs on top, three columns." }, { "TOWER", "Tabs stand at the left, taller pages." },
            { "ORBIT", "Tabs turn on a bow at the bottom." }, { "COCKPIT", "The dashboard below, cards turned to you." },
            { "MIRROR", "Tabs at the right, the dial at the left." }, { "SPOTLIGHT", "Home: the dial in the middle." },
            { "CONSOLE", "Every bar at the bottom, pages on top." }, { "HALO", "Home: the gamemodes round the dial." } };
        for (int i = 0; i < L_COUNT; ++i) {
            bool lit = i == s_layout;
            auto* body = CCNode::create();
            body->setContentSize({ CW, CH });
            if (auto* back = live::cardPanel(CW, CH, lit)) {
                back->setPosition({ CW / 2.f, CH / 2.f });
                body->addChild(back, 0);
            }
            auto* d = CCDrawNode::create();
            d->setBlendFunc({ GL_ONE, GL_ONE_MINUS_SRC_ALPHA });
            d->setPosition({ 20.f, 84.f });
            body->addChild(d, 1);
            auto hot = themeColor({ 255, 74, 178 }), soft = themeColor({ 196, 120, 226 });
            auto ink = [](ccColor3B c, float a) { return ccColor4F { c.r / 255.f * a, c.g / 255.f * a, c.b / 255.f * a, a }; };
            auto quad = [&](CCPoint a, CCPoint b, CCPoint c, CCPoint e, ccColor4F fill, ccColor4F line) {
                CCPoint p[4] = { a, b, c, e };
                d->drawPolygon(p, 4, fill, 0.5f, line);
            };
            auto box = [&](float x, float y, float w, float h, ccColor4F fill, ccColor4F line) { quad(CCPoint(x, y), CCPoint(x + w, y), CCPoint(x + w, y + h), CCPoint(x, y + h), fill, line); };
            constexpr float PW = 222.f, PH = 128.f;
            box(0.f, 0.f, PW, PH, ink({ 10, 4, 18 }, 0.75f), ink(lit ? ccColor3B { 255, 255, 255 } : soft, lit ? 0.9f : 0.4f));
            auto tabs = ink(hot, 0.95f), other = ink(soft, 0.32f), panel = ink(soft, 0.22f), rim = ink(soft, 0.6f), none = ink(soft, 0.f);
            auto gem = [&](float x, float y, float r) {
                CCPoint hex[6];
                for (int n = 0; n < 6; ++n) hex[n] = CCPoint(x, y) + CCPoint(std::sin(1.0471976f * n), std::cos(1.0471976f * n)) * r;
                d->drawPolygon(hex, 6, panel, r > 10.f ? 1.2f : 0.5f, r > 10.f ? tabs : rim);
            };
            if (i == L_CLASSIC) {
                box(60.f, 114.f, 104.f, 8.f, other, none);
                box(78.f, 114.f, 24.f, 8.f, tabs, none);
                for (int k = 0; k < 3; ++k) box(8.f + 70.f * k, k == 1 ? 40.f : 26.f, 64.f, k == 1 ? 60.f : 74.f, panel, rim);
                box(8.f, 6.f, 206.f, 8.f, other, none);
            }
            else if (i == L_TOWER) {
                box(6.f, 6.f, 38.f, 116.f, panel, rim);
                for (int k = 0; k < 7; ++k) box(10.f, 88.f - 11.f * k, 30.f, 7.f, k == 2 ? tabs : other, none);
                for (int k = 0; k < 3; ++k) box(52.f + 56.f * k, k == 1 ? 38.f : 18.f, 50.f, k == 1 ? 72.f : 92.f, panel, rim);
                box(52.f, 6.f, 162.f, 7.f, other, none);
            }
            else if (i == L_ORBIT) {
                box(66.f, 114.f, 90.f, 8.f, other, none);
                for (int k = 0; k < 3; ++k) box(8.f + 70.f * k, 48.f, 64.f, 58.f, panel, rim);
                for (int k = -4; k <= 4; ++k) {
                    CCPoint hex[6];
                    for (int n = 0; n < 6; ++n) hex[n] = CCPoint(PW / 2.f + 22.f * k, 32.f - 0.9f * k * k) + CCPoint(std::sin(1.0471976f * n), std::cos(1.0471976f * n)) * (k == 0 ? 10.f : 7.f);
                    d->drawPolygon(hex, 6, k == 0 ? tabs : other, 0.f, none);
                }
                box(8.f, 5.f, 206.f, 6.f, other, none);
            }
            else if (i == L_MIRROR) {
                box(178.f, 6.f, 38.f, 116.f, panel, rim);
                for (int k = 0; k < 7; ++k) box(182.f, 88.f - 11.f * k, 30.f, 7.f, k == 2 ? tabs : other, none);
                gem(44.f, 72.f, 27.f);
                for (int k = 0; k < 2; ++k) box(82.f + 46.f * k, 48.f, 40.f, 50.f, panel, rim);
                box(8.f, 22.f, 162.f, 14.f, panel, rim);
                box(8.f, 6.f, 162.f, 7.f, other, none);
            }
            else if (i == L_SPOTLIGHT || i == L_HALO) {
                box(60.f, 114.f, 104.f, 8.f, other, none);
                box(78.f, 114.f, 24.f, 8.f, tabs, none);
                for (int k = 0; k < 2; ++k) box(k ? 166.f : 8.f, 42.f, 48.f, 60.f, panel, rim);
                if (i == L_HALO) for (int k = 0; k < 8; ++k) gem(111.f + 42.f * std::sin(0.7853982f * k), 62.f + 36.f * std::cos(0.7853982f * k), 7.f);
                else box(8.f, 20.f, 206.f, 12.f, panel, rim);
                gem(111.f, i == L_HALO ? 62.f : 72.f, i == L_HALO ? 20.f : 30.f);
                box(8.f, 6.f, 206.f, 7.f, other, none);
            }
            else if (i == L_CONSOLE) {
                for (int k = 0; k < 3; ++k) box(8.f + 70.f * k, k == 1 ? 50.f : 36.f, 64.f, k == 1 ? 60.f : 74.f, panel, rim);
                box(8.f, 20.f, 206.f, 8.f, other, none);
                box(60.f, 6.f, 104.f, 8.f, other, none);
                box(78.f, 6.f, 24.f, 8.f, tabs, none);
            }
            else {
                box(8.f, 114.f, 206.f, 8.f, other, none);
                quad(CCPoint(8.f, 22.f), CCPoint(68.f, 32.f), CCPoint(68.f, 98.f), CCPoint(8.f, 108.f), panel, rim);
                box(80.f, 34.f, 62.f, 62.f, panel, rim);
                quad(CCPoint(154.f, 32.f), CCPoint(214.f, 22.f), CCPoint(214.f, 108.f), CCPoint(154.f, 98.f), panel, rim);
                box(60.f, 6.f, 104.f, 8.f, other, none);
                box(78.f, 6.f, 24.f, 8.f, tabs, none);
            }
            auto* name = shellLabel(INFO[i].name, synca::fontTitle(), { 255, 246, 252 }, CW - 40.f, 34.f, 1.05f, 0.4f, false);
            name->setPosition({ CW / 2.f, 60.f });
            body->addChild(name, 2);
            auto* line = shellLabel(INFO[i].line, synca::fontBody(), { 236, 212, 244 }, CW - 34.f, 22.f, 1.35f, 0.5f, false);
            line->setPosition({ CW / 2.f, 36.f });
            body->addChild(line, 2);
            if (lit) {
                auto* now = shellLabel("IN USE", synca::fontDisplay(), { 255, 150, 224 }, 120.f, 18.f, 0.44f, 0.26f, false);
                now->setPosition({ CW / 2.f, 16.f });
                body->addChild(now, 2);
            }
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onLayoutPick));
            item->setTag(i);
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.03f);
            item->setPosition({ 143.f + 279.f * static_cast<float>(i % 4), i < 4 ? 351.f : 115.f });
            menu->addChild(item);
        }
    }

    // ----------------------------------------------------------------------------------------------------- the switch pages and the search

    std::vector<CCMenuItemSpriteExtra*> m_stageChips;
    int m_stageLit = -2;

    static std::string stageName(int i) {
        if (!STAGES[i].enabled) return synca::trText("OFF");
        if (STAGES[i].custom) return synca::trText("PER MODE");
        return fmt::format("{} {}", STAGES[i].ticksAll, synca::trText("ticks"));
    }

    // the text on a lit bar: white, or dark where the theme's bars are nearly white themselves
    static ccColor3B litText() {
        auto bar = themeColor({ 255, 74, 178 });
        return bar.r * 0.3f + bar.g * 0.59f + bar.b * 0.11f > 165.f ? ccColor3B { 34, 16, 44 } : themeColor({ 255, 255, 255 });
    }

    CCNode* chipBody(std::string const& text, float w, float h, bool lit) {
        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        body->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* bar = live::hexBar(w, h)) {
            bar->setPosition({ w / 2.f, h / 2.f });
            body->addChild(bar);
        }
        if (auto* bar = live::hexBar(w, h, live::PILL)) {   // the lit bar lies over the dark one: it fades in and out
            bar->setPosition({ w / 2.f, h / 2.f });
            bar->setOpacity(lit ? 255 : 0);
            body->addChild(bar, 0, 71);
        }
        auto* label = shellLabel(text, synca::fontDisplay(), lit ? ccColor3B { 255, 255, 255 } : ccColor3B { 232, 206, 244 }, w - 20.f, h - 6.f, 0.54f, 0.3f, false);
        if (lit) label->setColor(litText());
        label->setPosition({ w / 2.f, h / 2.f + 0.5f });
        body->addChild(label, 1, 72);
        return body;
    }

    void onStagePick(CCObject* sender) {
        studioSetStage(sender->getTag());
        playUiSound("synca-ui-on.wav");
        refresh();
    }

    void lightStages() {
        if (m_stageChips.empty()) return;
        int now = buf.enabled ? buf.stage : STUDIO_STAGE_OFF;
        if (now == m_stageLit) return;
        bool first = m_stageLit == -2;
        m_stageLit = now;
        for (auto* chip : m_stageChips) {
            auto* body = chip->getNormalImage();
            bool on = chip->getTag() == now;
            if (body) blend(body->getChildByTag(71), on, first || !motion::on(motion::settings.transitions));
            if (auto* name = body ? typeinfo_cast<CCLabelBMFont*>(body->getChildByTag(72)) : nullptr) name->setColor(on ? litText() : themeColor({ 232, 206, 244 }));
        }
    }

    void buildOptionRows(int tab, bool animate = false) {
        if (!m_scroll) return;
        constexpr float ROW = 40.f, CARD_W = SETTINGS_W - 8.f, CX = SETTINGS_W / 2.f, H = 9000.f;
        std::string query = m_searchMode ? lowerCase(m_allSearchQuery) : std::string {};
        m_tpsCard = nullptr;
        m_tpsLabel = nullptr;
        m_tpsSlider = nullptr;
        m_tpsInput = nullptr;
        m_cfgStage = m_cfgTiming = m_cfgTps = m_cfgTelemetry = m_cfgPractice = nullptr;
        m_scroll->m_contentLayer->removeAllChildrenWithCleanup(true);
        m_cardMenus[0].clear();
        m_cards[0].clear();
        m_stageChips.clear();
        m_stageLit = -2;
        m_labels.clear();
        m_toggles.clear();
        m_rowOptionIndices.clear();
        m_marks.clear();
        m_wide.clear();
        auto* page = CCNode::create();
        page->setContentSize({ SETTINGS_W, H });
        m_scroll->m_contentLayer->addChild(page);
        auto* menu = ClipMenu::make(m_scroll);
        menu->setContentSize({ SETTINGS_W, H });
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({ 0.f, 0.f });
        menu->setPosition({ 0.f, 0.f });
        page->addChild(menu, 10);
        auto at = [&](float x, float fromTop) { return CCPoint(x, H - fromTop); };
        float y = 40.f;
        auto section = [&](char const* title, int icon) {
            y += 30.f;
            markAt(y, title, icon);
            y += 26.f;
        };
        auto plate = [&](float h = 34.f) {
            auto* p = rowDivider(CARD_W, h);
            p->setPosition(at(CX, y));
            page->addChild(p, -1);
        };
        auto optionRow = [&](int i) {
            plate();
            auto* label = synca::trLabel(OPTIONS[i].label, synca::fontDisplay());
            label->setAnchorPoint({ 0.f, 0.5f });
            synca::fitLabel(label, 190.f, 30.f, 0.56f, 0.34f, false);
            label->setAnchorPoint({ 0.f, 0.5f });
            label->setColor(optionValue(OPTIONS[i]) ? m_t.soft : ccColor3B { 151, 174, 188 });
            label->setPosition(at(14.f, y));
            page->addChild(label, 1);
            auto* toggler = toggleItem(i, menu_selector(BufferMenu::onToggle), optionValue(OPTIONS[i]), 66.f, 32.f);
            toggler->setPosition(at(246.f, y));
            menu->addChild(toggler);
            m_labels.push_back(label);
            m_toggles.push_back(toggler);
            m_rowOptionIndices.push_back(i);
            y += ROW;
        };

        if (m_searchMode) {
            bool any = false;
            for (int i = 0; i < static_cast<int>(std::size(OPTIONS)); ++i) {
                if (!query.empty() && lowerCase(OPTIONS[i].label).find(query) == std::string::npos && lowerCase(synca::trText(OPTIONS[i].label)).find(query) == std::string::npos
                    && (!OPTIONS[i].key || lowerCase(OPTIONS[i].key).find(query) == std::string::npos)) continue;
                if (!any) section("SWITCHES", synca::uiart::IC_BASIC);
                any = true;
                optionRow(i);
            }
            static constexpr char const* TAB_NAMES[] = { "BUFFER", "PREDICTION", "VISUALS", "GAMEMODES", "ORB TIMING", "KEYBINDS", "CLICK GRAPH", "PATH",
                "ADVANCED", "ALT ASSIST", "STRAIGHT FLIGHT", "FUN", "DISPLAY", "LANGUAGE", "PRESETS", "MACRO", "ENGINE", "TERMINAL", "EXPERIMENTAL",
                "THEMES", "CLICK SYNC", "STAGE SWITCH", "HOME", "LATE CLICK" };
            bool placed = false;
            // a setting on another page: its name, the page it is on, and GO
            auto hitRow = [&](std::string const& text, bool translate, int where, SEL_MenuHandler handler, int tag) {
                if (!placed) section("SETTINGS", synca::uiart::IC_SETTINGS);
                placed = true;
                plate();
                auto* label = translate ? synca::trLabel(text, synca::fontDisplay()) : CCLabelBMFont::create(text.c_str(), synca::fontDisplay());
                synca::fitLabel(label, 196.f, 20.f, 0.5f, 0.3f, false);
                label->setAnchorPoint({ 0.f, 0.5f });
                label->setColor({ 240, 226, 248 });
                label->setPosition(at(14.f, y - 5.f));
                page->addChild(label, 1);
                auto* spot = synca::trLabel(TAB_NAMES[std::clamp(where, 0, TAB_COUNT - 1)], synca::fontDisplay());
                spot->setAnchorPoint({ 0.f, 0.5f });
                spot->setScale(0.3f);
                spot->setColor({ 255, 140, 214 });
                spot->setPosition(at(14.f, y + 11.f));
                page->addChild(spot, 1);
                auto* go = actionItem("GO", handler, tag, 60.f, 26.f, ccc4(204, 56, 172, 255));
                go->setPosition(at(248.f, y));
                menu->addChild(go);
                y += ROW;
            };
            std::set<std::string> named;
            int shown = 0;
            for (int h = 0; h < static_cast<int>(s_index.size()) && shown < 60; ++h) {
                auto const& hit = s_index[static_cast<size_t>(h)];
                if (hit.lower.find(query) == std::string::npos) continue;
                ++shown;
                named.insert(hit.lower);
                hitRow(hit.text, false, hit.tab, menu_selector(BufferMenu::onSearchGo), h);
            }
            for (int i = 0; i < JUMP_COUNT; ++i) {
                std::string lower = lowerCase(JUMP_LABELS[i]);
                if (lower.find(query) == std::string::npos || named.count(lower)) continue;
                hitRow(JUMP_LABELS[i], true, JUMP_TABS[i], menu_selector(BufferMenu::onJump), JUMP_TABS[i]);
            }
            if (!any && !placed) {
                section("SEARCH RESULTS", synca::uiart::IC_SPARK);
                auto* none = synca::trLabel("Nothing has that name. Try another word.", synca::fontBody());
                synca::fitLabel(none, 260.f, 40.f, 0.85f, 0.5f);
                none->setColor({ 230, 206, 240 });
                none->setPosition(at(CX, y));
                page->addChild(none, 1);
            }
        }
        else {
            struct Section {
                int tab;
                char const* title;
                int icon;
                char const* keys;   // the option keys of this card, in order, separated by blanks
            };
            static constexpr Section SECTIONS[] = {
                { 0, "BUFFER", synca::uiart::IC_BASIC, " low-latency robust-saves practice-fix pattern-lock wave-fast-help ship-buffer cbf-sync smart-prediction show-pause-button " },
                { 1, "ORBS", synca::uiart::IC_ORBS, " orb-align orb-timing orb-safety orb-safety-touching " },
                { 1, "SMART GAMEMODES", synca::uiart::IC_GAMEMODES, " ufo-smart ball-smart swing-smart robot-smart spider-smart cube-spam wave-safety-margin " },
                { 1, "MOVING HAZARDS", synca::uiart::IC_SMART, " avoid-moving-objects predict-moving-objects learn-moving-objects " },
                { 1, "MEMORY AND PRACTICE", synca::uiart::IC_LEVEL, " level-memory more-time-death-spots training-mode auto-release-normal-runs " },
                { 2, "ON SCREEN", synca::uiart::IC_VISUALS, " death-heatmap save-ding hide-watermark " },
                { 2, "PERFORMANCE", synca::uiart::IC_ENGINE, " performance-mode explain-inputs " },
            };
            std::set<int> done;
            auto has = [](char const* list, char const* key) { return key && std::string(list).find(fmt::format(" {} ", key)) != std::string::npos; };
            for (auto const& s : SECTIONS) {
                if (s.tab != tab) continue;
                section(s.title, s.icon);
                for (int i = 0; i < static_cast<int>(std::size(OPTIONS)); ++i) {
                    if (OPTIONS[i].tab != tab || !has(s.keys, OPTIONS[i].key)) continue;
                    done.insert(i);
                    optionRow(i);
                }
            }
            bool more = false;   // an option without a card of its own is never lost
            for (int i = 0; i < static_cast<int>(std::size(OPTIONS)); ++i) {
                if (OPTIONS[i].tab != tab || done.count(i)) continue;
                if (!more) section("More", synca::uiart::IC_SPARK);
                more = true;
                optionRow(i);
            }
        }

        if (!m_searchMode && tab == 0) {
            section("STAGE", synca::uiart::IC_BANDS);
            y += 2.f;
            for (int i = 0; i < STAGE_COUNT; ++i) {
                auto* chip = CCMenuItemSpriteExtra::create(chipBody(stageName(i), 136.f, 28.f, false), this, menu_selector(BufferMenu::onStagePick));
                chip->setTag(i);
                chip->setUserFlag("synca-fx", true);
                synca::motion::Hover::attach(chip, 1.04f);
                chip->setPosition(at(i % 2 ? 218.f : 74.f, y));
                menu->addChild(chip);
                m_stageChips.push_back(chip);
                if (i % 2) y += 36.f;
            }
            y += 6.f;
            auto* note = noteText("How early a click may land. PER MODE uses the numbers of the Gamemodes page.");
            note->setPosition(at(14.f, y - 8.f));
            page->addChild(note, 1);
            y += 20.f;
            lightStages();

            section("LIVE STATUS", synca::uiart::IC_GRAPH);
            auto line = [&](char const* text, bool right) {
                auto* l = synca::trLabel(text, synca::fontDisplay());
                l->setAnchorPoint({ right ? 1.f : 0.f, 0.5f });
                l->setColor(right ? ccColor3B { 255, 225, 244 } : ccColor3B { 215, 234, 243 });
                l->setScale(0.46f);
                l->setPosition(at(right ? 280.f : 14.f, y));
                page->addChild(l, 1);
                return l;
            };
            plate(30.f);
            line("BUFFER", false);
            m_cfgStage = line("PER MODE", true);
            y += 34.f;
            plate(30.f);
            m_cfgTiming = line("-", false);
            y += 34.f;
            plate(30.f);
            m_cfgTps = line("-", false);
            y += 34.f;
            plate(30.f);
            m_cfgTelemetry = line("-", false);
            y += 34.f;
            plate(30.f);
            line("PRACTICE FIX", false)->limitLabelWidth(190.f, 0.46f, 0.28f);
            m_cfgPractice = line("-", true);
            y += 26.f;
            auto* learn = noteText("Play the level in practice mode: your clicks up to every checkpoint are kept.");
            learn->setPosition(at(14.f, y - 8.f));
            page->addChild(learn, 1);
            y += 24.f;
        }
        if (!m_searchMode && tab == 2) {
            section("PHYSICS RATE", synca::uiart::IC_TUNING);
            plate();
            m_tpsLabel = synca::trLabel("PHYSICS RATE", synca::fontDisplay());
            m_tpsLabel->setAnchorPoint({ 0.f, 0.5f });
            m_tpsLabel->setColor(m_t.soft);
            m_tpsLabel->limitLabelWidth(170.f, 0.54f, 0.36f);
            m_tpsLabel->setPosition(at(14.f, y));
            page->addChild(m_tpsLabel, 1);
            m_tpsInput = numberInput(56.f, "TPS", 4);
            m_tpsInput->setString(fmt::format("{}", buf.tps));
            m_tpsSlider = styledSlider(256.f, static_cast<float>(TPS_MIN), static_cast<float>(TPS_MAX),
                static_cast<float>(buf.tps), [this](geode::SliderNode*, float value) { onTpsSlider(value); });
            m_tpsSlider->setSnapStep(10.f);
            m_tpsSlider->linkTextInput(m_tpsInput, 0);
            synca::ui::attachDrag(m_tpsInput, synca::ui::NumberSpec { static_cast<double>(TPS_MIN), static_cast<double>(TPS_MAX), 10.0, 60.0 }, m_scroll);
            m_tpsInput->setPosition(at(248.f, y));
            page->addChild(m_tpsInput, 21);
            y += 34.f;
            m_tpsSlider->setPosition(at(CX, y));
            page->addChild(m_tpsSlider, 20);
            y += 30.f;
        }
        themeLabels(page);
        flowCards(page, menu, H, m_scroll, 0, animate && moving());
        m_scroll->scrollToTop();
    }

    // ------------------------------------------------------------------------------------------------- the row at the top of a page

    // what belongs to the whole page stands in the title's row, outside the cards: its views (pills) and its link switch
    CCNode* m_quick = nullptr;
    CCMenu* m_quickMenu = nullptr;
    std::vector<CCMenuItemSpriteExtra*> m_quickPills;
    CCMenuItemSpriteExtra* m_quickLink = nullptr;
    CCNode* m_quickLinkName = nullptr;
    int m_quickLit = -1, m_quickTab = -1;
    int m_view = 0;          // the view of the page on screen (Gamemodes: 1 = the releases)
    int m_viewNext = -1;     // the view the next page opens with

    static int viewsOf(int tab) { return tab == 17 || tab == 19 ? 4 : tab == 6 ? 3 : tab == 3 || tab == 8 ? 2 : 1; }

    void showBlurb() {
        char const* text = tabBlurb(m_tab);
        if (m_tab == 3 && m_view == 1) text = "How long one of YOUR releases may be held back (0 = the gamemode's delay). Nothing is ever released for you.";
        if (m_tab == 8 && m_view == 1) text = "Measures how early or late you click, for Click bias.";
        if (m_tab == 17 && m_view == 3) text = "What the mod learned about the level you are in.";
        if (m_tab == 19) {
            static constexpr char const* LINES[4] = { "Turn the ring with the wheel or by dragging it. A click on a card wears it.", "Where the tabs, the title and the pages stand.",
                "How much the menu moves and glows.", "Menu sounds, the HUD on the level, language and setup." };
            text = LINES[std::clamp(m_view, 0, 3)];
        }
        m_subtitle->setString(synca::trText(text).c_str());
        synca::fitLabel(m_subtitle, m_blurbW, 28.f, 1.65f, 0.3f, false);
        m_subtitle->setAnchorPoint({ 0.f, 0.5f });
    }

    std::vector<char const*> quickNames() const {
        if (m_tab == 3 || m_tab == 4) return { "Gamemodes", "Releases", "Orbs" };
        if (m_tab == 8) return { "Settings", "Calibration" };
        if (m_tab == 6) return { "This level", "All levels", "Rhythm" };
        if (m_tab == 17) return { "All", "Fixes", "Errors", "This level" };
        if (m_tab == 19) return { "Themes", "Layouts", "Effects", "Interface" };
        return {};
    }
    int quickNow() const { return m_tab == 4 ? 2 : m_view; }

    void buildQuick() {
        if (m_indexing || !m_titleLayer) return;
        if (m_quick && m_quickTab == m_tab) {
            lightQuick();
            return;
        }
        int before = m_quickLit;
        bool same = (m_quickTab == 3 || m_quickTab == 4) && (m_tab == 3 || m_tab == 4);
        if (m_quick) m_quick->removeFromParent();
        m_quick = nullptr;
        m_quickMenu = nullptr;
        m_quickPills.clear();
        m_quickLink = nullptr;
        m_quickLinkName = nullptr;
        m_quickLit = -1;
        m_quickTab = m_tab;
        auto names = quickNames();
        if (names.empty()) return;
        m_quick = CCNode::create();
        m_titleLayer->addChild(m_quick, 8);
        m_quickMenu = CCMenu::create();
        m_quickMenu->setPosition({ 0.f, 0.f });
        m_quick->addChild(m_quickMenu, 2);
        constexpr float W = 98.f, H = 32.f, GAP = 4.f;
        float X0 = m_quickX;
        float x = X0 + W / 2.f;
        int order = 0;
        auto come = [&](CCNode* node) {   // it drops into its place
            if (!moving() || same) return;
            CCPoint home = node->getPosition();
            node->setPosition(home + CCPoint(0.f, 60.f));
            node->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.05f * static_cast<float>(order++))), CCEaseBackOut::create(CCMoveTo::create(motion::dur(0.42f), home)), nullptr));
        };
        for (size_t i = 0; i < names.size(); ++i) {
            auto* pill = CCMenuItemSpriteExtra::create(chipBody(synca::trText(names[i]), W, H, same && static_cast<int>(i) == before), this, menu_selector(BufferMenu::onQuick));
            pill->setTag(static_cast<int>(i));
            pill->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(pill, 1.05f);
            pill->setPosition(layoutPoint(x, TOOLS_Y));
            m_quickMenu->addChild(pill);
            m_quickPills.push_back(pill);
            come(pill);
            x += W + GAP;
        }
        if (same) m_quickLit = before;
        if (m_tab == 3 || m_tab == 4) {
            bool orbs = m_tab == 4;
            auto* name = shellLabel(synca::trText(orbs ? "Link orbs" : "Link modes"), synca::fontDisplay(), { 255, 226, 246 }, 84.f, 22.f, 0.56f, 0.26f);
            name->setPosition(layoutPoint(X0 + (W + GAP) * 3.f + 12.f, TOOLS_Y));
            m_quick->addChild(name, 2);
            m_quickLinkName = name;
            come(name);
            m_quickLink = toggleItem(orbs ? 200 : 201, orbs ? menu_selector(BufferMenu::onOrbLink) : menu_selector(BufferMenu::onModeLink), orbs ? studio.orbTicksLinked : studio.modesLinked, 62.f, 28.f);
            m_quickLink->setPosition(layoutPoint(X0 + (W + GAP) * 3.f + 132.f, TOOLS_Y));
            m_quickMenu->addChild(m_quickLink);
            come(m_quickLink);
        }
        lightQuick();
    }

    void lightQuick() {
        int now = quickNow();
        bool first = m_quickLit < 0;
        if (m_quickLit != now) {
            m_quickLit = now;
            for (auto* pill : m_quickPills) {
                auto* body = pill->getNormalImage();
                bool on = pill->getTag() == now;
                if (body) blend(body->getChildByTag(71), on, first || !motion::on(motion::settings.transitions));
                if (auto* name = body ? typeinfo_cast<CCLabelBMFont*>(body->getChildByTag(72)) : nullptr) name->setColor(on ? litText() : themeColor({ 232, 206, 244 }));
            }
        }
        bool link = !(m_tab == 3 && m_view == 1);   // (the releases have nothing to link)
        if (m_quickLink) {
            m_quickLink->setVisible(link);
            m_quickLink->setEnabled(link);
        }
        if (m_quickLinkName) m_quickLinkName->setVisible(link);
    }

    void onQuick(CCObject* sender) {
        int id = sender->getTag();
        if (m_closing || m_helpOpen || live::tunnelRunning()) return;
        if (m_searchMode || id == quickNow()) return;
        if (m_tab == 3 || m_tab == 4) {
            if (id == 2) goTab(4);
            else if (m_tab == 3) setView(id);
            else {
                m_viewNext = id;
                goTab(3);
            }
            return;
        }
        setView(id);
    }

    // (a button of the page itself asked for it: the page is built again after the press is over, the button is still in use)
    void setViewSoon(int view) {
        this->retain();
        geode::queueInMainThread([self = this, view, tab = m_tab] {
            if (self->getParent() && self->m_tab == tab) self->setView(view);
            self->release();
        });
    }

    // another view of the same page: its cards swing in
    void setView(int view) {
        m_view = std::clamp(view, 0, std::max(0, viewsOf(m_tab) - 1));
        playUiSound("synca-ui-whoosh.wav");
        lightQuick();
        showBlurb();
        if (m_log && m_view < 3) {   // the terminal: only its lines change
            m_log->setFilter(m_view);
            return;
        }
        buildCustomPage(moving());
        setPageInput(1, true);
        for (auto* slider : m_customSliders) slider->setEnabled(true);
        for (auto* input : m_customInputs) input->setEnabled(true);
        syncWindowControls(true);
        refresh();
    }

    // ------------------------------------------------------------------------------------------------------------------------- the pages

    void selectTab(int tab) {
        static constexpr char const* TITLES[] = { "BUFFER", "PREDICTION", "VISUALS",
            "GAMEMODES", "ORB TIMING", "KEYBINDS", "CLICK GRAPH", "PATH", "ADVANCED", "ALT ASSIST", "STRAIGHT FLIGHT",
            "FUN", "DISPLAY", "LANGUAGE", "PRESETS", "MACRO", "ENGINE", "TERMINAL", "EXPERIMENTAL", "THEMES & INTERFACE", "CLICK SYNC", "STAGE SWITCH", "HOME", "LATE CLICK" };
        if (m_searchMode) {
            m_searchMode = false;
            m_allSearchQuery.clear();
            if (m_allSearchInput) m_allSearchInput->setString("", false);
            updateSearchHint();
        }
        m_tab = std::clamp(tab, 0, TAB_COUNT - 1);
        if (positionOfTab(m_tab) == 0 && m_tab != 22) m_tab = 22;   // a tab that is no longer in the list: HOME
        m_wantedTab = m_tab;
        if (!m_indexing) {
            Mod::get()->setSavedValue("studio-last-tab", static_cast<int64_t>(m_tab));
            if (m_strip) m_strip->select(m_tab, m_prevTab < 0);
        }
        if (m_prevTab != m_tab || m_viewNext >= 0) m_view = std::clamp(m_viewNext, 0, std::max(0, viewsOf(m_tab) - 1));
        m_viewNext = -1;
        buildQuick();
        bool fresh = m_prevTab != m_tab && !m_indexing;
        bool animate = fresh && moving() && !s_quietOpen;
        m_configTitle->setString(synca::trText(TITLES[m_tab]).c_str());
        synca::fitLabel(m_configTitle, quickNames().empty() || s_layout == L_ORBIT ? m_titleW : 242.f, 46.f, 1.18f, 0.4f, false);
        m_configTitle->setAnchorPoint({ 0.f, 0.5f });
        showBlurb();
        if (animate) {
            CCNode* lines[2] = { m_configTitle, m_subtitle };
            CCPoint homes[2] = { layoutPoint(TITLE_X, TITLE_Y), layoutPoint(TITLE_X + 1.f, BLURB_Y) };
            for (int i = 0; i < 2; ++i) {
                lines[i]->stopAllActions();
                lines[i]->setPosition(homes[i] + CCPoint(-46.f, 0.f));
                lines[i]->runAction(CCEaseExponentialOut::create(CCMoveTo::create(motion::dur(0.55f), homes[i])));
                static_cast<CCLabelBMFont*>(lines[i])->setOpacity(0);
                lines[i]->runAction(CCFadeIn::create(motion::dur(0.3f)));
            }
        }
        updateResetChip();
        bool standardPage = standardNow(), customPage = customNow();
        if (m_allSearchInput) {
            m_allSearchInput->setVisible(true);
            m_allSearchInput->setEnabled(!m_helpOpen);
        }
        if (m_scroll) {
            m_scroll->setVisible(standardPage);
            m_scroll->setTouchEnabled(standardPage && !m_helpOpen);
            if (standardPage) buildOptionRows(m_tab, animate);
        }
        if (m_customPage && m_customScroll) {
            m_customScroll->setVisible(customPage);
            m_customScroll->setTouchEnabled(customPage && !m_helpOpen);
            if (m_tab != 5 && m_tab != 20) m_captureKeyIndex = -1;
            if (customPage) buildCustomPage(animate);
        }
        m_prevTab = m_tab;
        setPageInput(0, standardPage);
        setPageInput(1, customPage);
        for (auto* slider : m_customSliders) slider->setEnabled(customPage);
        for (auto* input : m_customInputs) input->setEnabled(customPage);
        syncWindowControls(customPage);
    }

    void buildCustomPage(bool animate) {
        float pageHeight = pageHeightFor(m_tab);
        m_customSliders.clear();
        m_customInputs.clear();
        if (m_log) {   // its scroll bar goes with it
            if (m_wheelList == m_log->list()) m_wheelList = nullptr;
            m_barDrag = -1;
            std::erase_if(m_bars, [this](ScrollBar const& bar) { return bar.target == m_log->list(); });
            m_log = nullptr;
        }
        m_customPage->removeAllChildrenWithCleanup(true);
        m_customPage->setContentSize({ SETTINGS_W, pageHeight });
        m_customPage->setPosition({ 0.f, 0.f });
        m_customMenu = nullptr;
        m_keyLabels.clear();
        m_specialValues.clear();
        m_specialValueTags.clear();
        m_specialToggles.clear();
        if (m_quickLink) m_specialToggles.push_back(m_quickLink);   // (it stands in the row at the top, the page's refresh keeps it right)
        m_bandLabels.clear();
        m_bandInputs.clear();
        m_studioLabels.clear();
        m_statusLines.clear();
        m_timingLines.clear();
        m_clipKey = m_clipHint = nullptr;
        m_windowRows.clear();
        m_captureHint = nullptr;
        m_dial = nullptr;
        m_home = {};
        m_spam = {};
        m_dialIcon = nullptr;
        for (auto& i : m_rowIcon) i = nullptr;
        m_dialName = m_dialTicks = m_dialMs = nullptr;
        for (auto& l : m_dialSmall) l = nullptr;
        for (auto& l : m_dialLit) l = nullptr;
        m_sideDials.clear();
        m_calib = nullptr;
        m_bandLine = nullptr;
        m_bandCards.fill(nullptr);
        m_ring = nullptr;
        m_lateName = nullptr;
        m_graphInfo = m_graphForecast = nullptr;
        m_tutButton = nullptr;
        m_marks.clear();
        m_wide.clear();
        m_lastNote = nullptr;
        m_cardMenus[1].clear();
        m_cards[1].clear();
        m_flight = nullptr;
        m_customMenu = ClipMenu::make(m_customScroll);
        m_customMenu->setContentSize(m_customPage->getContentSize());
        m_customMenu->ignoreAnchorPointForPosition(false);
        m_customMenu->setAnchorPoint({ 0.f, 0.f });
        m_customMenu->setPosition({ 0.f, 0.f });
        m_customPage->addChild(m_customMenu, 10);
        if (m_tab == 3 && m_view == 1) buildReleaseView();
        else if (m_tab == 3) buildModePage();
        else if (m_tab == 4) buildOrbPage();
        else if (m_tab == 5) buildKeybindPage();
        else if (m_tab == 6 && m_view == 2) buildGraphPage();
        else if (m_tab == 6) buildClickPage();
        else if (m_tab == 21) buildBandPage();
        else if (m_tab == 23) buildLatePage();
        else if (m_tab == 17 && m_view < 3) buildTerminalPage();
        else if (m_tab == 8 && m_view == 1) buildCalibration();
        else if (studioPartsFor(m_tab)) {
            // v1.54.0: Buffer Tuning, Engine, This Level, Interface: their own rows first, then their sections of the studio page
            m_genericEndY = 150.f;
            bool own = m_tab >= 14 && (m_tab != 19 || m_view == 3);
            if (own) buildGenericPage(m_tab);
            m_studioStartY = own ? m_genericEndY + 16.f : 160.f;
            m_studioParts = m_tab == 19 ? themeParts(m_view) : studioPartsFor(m_tab);
            buildStudioPage();
        }
        else if (m_tab == 11) buildFunPage();
        else if (m_tab == 12) buildDisplayPage();
        else if (m_tab == 13) buildLanguagePage();
        else if (m_tab >= 14 && m_tab != 21) buildGenericPage(m_tab);
        else if (m_tab == 10) buildStraightPage();
        themeLabels(m_customPage);
        refreshSpecialPage();
        if (m_tab == 22) buildHomeCard();
        else if (m_tab == 3 && m_view == 1) buildReleaseDials();
        else if (m_tab == 3) buildDialCard();
        if (m_tab == 19 && m_view < 2) {   // (these two views are one wide card: the rows only keep their places in the lists)
            for (CCNode* parent : { static_cast<CCNode*>(m_customPage), static_cast<CCNode*>(m_customMenu) })
                for (auto* node : CCArrayExt<CCNode*>(parent->getChildren())) if (node != m_customMenu) node->setPositionY(-100000.f);
            m_marks.clear();
        }
        if (m_tab == 19 && m_view == 0) buildThemeCard();
        else if (m_tab == 19 && m_view == 1) buildLayoutCard();
        else if (m_tab == 16 && sched::option(sched::OPT_LAG_MAP)) buildLagCard();
        else if (m_tab == 20) buildClipCards();
        else if (m_tab == 10) buildStraightCard();
        else if (m_tab == 9) buildSpamCard();
        flowCards(m_customPage, m_customMenu, pageHeight, m_customScroll, 1, animate);
        m_customScroll->scrollToTop();
        if (m_tab == 21 && m_bandNew >= 0 && m_bandNew < studio.bandCount && moving()) {
            if (auto* card = m_bandCards[static_cast<size_t>(m_bandNew)]) card->swingIn(-88.f, 0.f, motion::dur(0.5f));
        }
        m_bandNew = -1;
    }

    // a tab was clicked: the pill glides at once, the page changes behind the hexagon tunnel
    void goTab(int tab) {
        if (m_closing || m_helpOpen) return;
        m_wantedTab = tab;
        if (m_strip) m_strip->select(tab, false);
        if (live::tunnelRunning()) return;   // the tunnel's middle (or onFastRefresh) takes the newest one
        if (tab == m_tab && !m_searchMode) return;
        if (!moving()) {
            selectTab(tab);
            return;
        }
        playThemeSound("move", studio.themeIndex);
        Ref<BufferMenu> self = this;
        live::tunnel([self] {
            if (self->getParent() && !self->m_closing) self->selectTab(self->m_wantedTab);
        });
    }

    void onStripArrow(CCObject* sender) {
        if (m_strip) m_strip->scrollBy(300.f * static_cast<float>(sender->getTag()));
        playUiSound("synca-ui-tick.wav");
    }

    void pickTab(int id, CCNode* node) {
        if (id == 200 || id == 201) {
            auto* from = node ? node : static_cast<CCNode*>(this);
            int keep = from->getTag();
            from->setTag(id);
            onNavTab(from);
            from->setTag(keep);
            return;
        }
        goTab(id);
    }

    void updateResetChip() {
        if (m_resetItem) m_resetItem->setVisible(m_tab <= 2 && !m_searchMode);
        m_resetArmedAt = -100.f;
        if (m_resetLabel) {
            m_resetLabel->setString(synca::trText("Reset").c_str());
            synca::fitLabel(m_resetLabel, 60.f, 18.f, 0.5f, 0.24f);
        }
    }

    // -------------------------------------------------------------------------------------------------------------- the head and the foot

    // a small arrow: `dir` -1 = left, 1 = right; its touch area is w x h
    CCMenuItemSpriteExtra* arrowItem(int dir, SEL_MenuHandler handler, int tag, float w, float h) {
        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        if (auto* a = synca::kit::artSprite("fxart-icon-chevron.png", 11.f)) {
            if (dir < 0) a->setScaleX(-a->getScaleX());
            a->setColor(themeColor({ 255, 226, 246 }));
            a->setPosition({ w / 2.f, h / 2.f });
            body->addChild(a);
        }
        auto* item = CCMenuItemSpriteExtra::create(body, this, handler);
        item->setTag(tag);
        item->setUserFlag("synca-fx", true);
        synca::motion::Hover::attach(item, 1.25f);
        return item;
    }

    // a hexagon button standing on its point
    CCMenuItemSpriteExtra* hexItem(CCNode* icon, float size, SEL_MenuHandler handler, int tag, ccColor3B left = { 166, 28, 122 }, ccColor3B right = { 88, 34, 160 }) {
        auto* body = CCNode::create();
        body->setContentSize({ size, size });
        if (auto* gem = live::hexGem(size, left, right)) {
            gem->setRotation(90.f);
            gem->setPosition({ size / 2.f, size / 2.f });
            body->addChild(gem);
        }
        if (icon) {
            icon->setPosition({ size / 2.f, size / 2.f });
            body->addChild(icon, 2);
        }
        auto* item = CCMenuItemSpriteExtra::create(body, this, handler);
        item->setTag(tag);
        item->setUserFlag("synca-fx", true);
        synca::motion::Hover::attach(item, 1.12f);
        if (auto* ring = live::hexLine(size * 1.16f, 1.6f)) {   // a bright ring closes round it under the mouse
            ring->setColor(themeColor({ 255, 176, 236 }));
            ring->setRotation(90.f);
            ring->setPosition({ size / 2.f, size / 2.f });
            body->addChild(ring, 1);
            live::hoverLight(item, ring, ring);
        }
        return item;
    }

    // a picture inside a hexagon standing on its point
    static CCNode* hexPicture(char const* file, float size) {
        auto* stencil = CCDrawNode::create();
        CCPoint ring[6];
        for (int i = 0; i < 6; ++i) {
            float a = 0.5235988f + 1.0471976f * static_cast<float>(i);
            ring[i] = CCPoint(std::cos(a) * size / 2.f, std::sin(a) * size / 2.f);
        }
        stencil->drawPolygon(ring, 6, { 1.f, 1.f, 1.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f });
        auto* clip = CCClippingNode::create(stencil);
        clip->setAlphaThreshold(0.5f);
        if (auto* picture = CCSprite::create(file)) {
            auto s = picture->getContentSize();
            picture->setScale(size / std::max(1.f, std::min(s.width, s.height)));
            clip->addChild(picture);
        }
        return clip;
    }

    // one picture melts into the other; the first time they are simply there
    static void blend(CCNode* node, bool shown, bool now) {
        auto* s = typeinfo_cast<CCSprite*>(node);
        if (!s) return;
        s->stopActionByTag(77);
        if (now) {
            s->setOpacity(shown ? 255 : 0);
            return;
        }
        auto* fade = CCEaseSineInOut::create(CCFadeTo::create(motion::dur(0.3f), shown ? 255 : 0));
        fade->setTag(77);
        s->runAction(fade);
    }

    int m_powerShown = -1;
    void showPower() {
        int now = buf.enabled ? 1 : 0;
        if (now == m_powerShown || !m_powerOn) return;
        bool first = m_powerShown < 0 || !motion::on(motion::settings.transitions);
        m_powerShown = now;
        blend(m_powerOn, now != 0, first);
        if (!first) live::burst(m_powerOn->getParent(), m_powerOn->getPosition(), 50.f, now != 0);
    }

    void onPower(CCObject*) {
        studioToggle();
        playUiSound(buf.enabled ? "synca-ui-on.wav" : "synca-ui-off.wav");
        refresh();
    }

    void buildHead() {
        m_headLayer = CCNode::create();
        m_mainLayer->addChild(m_headLayer, 20);
        m_buttonMenu = CCMenu::create();
        m_buttonMenu->setPosition({ 0.f, 0.f });
        m_headLayer->addChild(m_buttonMenu, 5);

        bool mirror = s_layout == L_MIRROR, tower = mirror || s_layout == L_TOWER, orbit = s_layout == L_ORBIT;
        if (tower) {
            if (auto* plate = live::cardPanel(178.f, 656.f, false)) {
                plate->setPosition({ 97.f, MENU_HEIGHT / 2.f });
                m_headLayer->addChild(plate, 0);
            }
        }
        // the cat and the name; a gradient in the theme's colours travels through both
        // (a click on the cat starts the tutorial)
        if (auto* mark = view::GlowCat::create(tower ? 78.f : 64.f)) {
            auto* item = CCMenuItemSpriteExtra::create(mark, this, menu_selector(BufferMenu::onReplayTutorial));
            item->setPosition(tower ? layoutPoint(97.f, 62.f) : layoutPoint(44.f, HEAD_Y));
            m_buttonMenu->addChild(item);
        }
        if (auto* word = synca::brand::word(tower ? 140.f : 168.f)) {
            word->setPosition(tower ? layoutPoint(97.f, 122.f) : layoutPoint(174.f, HEAD_Y));
            m_headLayer->addChild(word, 3);
        }

        static const std::vector<TabEntry> NAV = {
            { 22, "Home", synca::uiart::IC_HOME }, { 0, "Buffer", synca::uiart::IC_BASIC }, { 1, "Prediction", synca::uiart::IC_SMART },
            { 2, "Visuals", synca::uiart::IC_VISUALS }, { 3, "Gamemodes", synca::uiart::IC_GAMEMODES }, { 4, "Orb Timing", synca::uiart::IC_ORBS },
            { 5, "Keybinds", synca::uiart::IC_KEYBINDS }, { 200, "Macro", synca::uiart::IC_MACRO }, { 201, "Macro Editor", synca::uiart::IC_EDITOR },
            { 19, "Themes", synca::uiart::IC_THEMES }, { 8, "Advanced", synca::uiart::IC_TUNING }, { 9, "Alt Assist", synca::uiart::IC_ASSIST },
            { 10, "Straight Flight", synca::uiart::IC_FLY }, { 23, "Late Click", synca::uiart::IC_RESCUE }, { 6, "Click Graph", synca::uiart::IC_GRAPH },
            { 20, "Click Sync", synca::uiart::IC_CLICKSYNC }, { 21, "Stage Switch", synca::uiart::IC_BANDS }, { 16, "Engine", synca::uiart::IC_ENGINE },
            { 17, "Terminal", synca::uiart::IC_TERMINAL }, { 18, "Experimental", synca::uiart::IC_EXPERIMENTAL }, { 11, "Fun", synca::uiart::IC_FUN },
            { 12, "Display", synca::uiart::IC_DISPLAY }, { 14, "Presets", synca::uiart::IC_PRESETS }, { 13, "Language", synca::uiart::IC_LANGUAGE },
        };
        constexpr float X0 = 300.f, X1 = 880.f;
        if (auto* bar = live::hexBar(X1 - X0, 42.f, live::FADED); bar && !tower) {
            bar->setPosition(layoutPoint((X0 + X1) / 2.f, HEAD_Y));
            if (orbit) bar->setOpacity(110);
            m_headLayer->addChild(bar, 1);
        }
        m_strip = tower ? TabStrip::create(166.f, 404.f, NAV, TabStrip::COLUMN) : orbit ? TabStrip::create(980.f, 92.f, NAV, TabStrip::ARC) : TabStrip::create(X1 - X0 - 12.f, 42.f, NAV);
        if (m_strip) {
            m_strip->setPosition(tower ? layoutPoint(97.f, 354.f) : orbit ? layoutPoint(MENU_WIDTH / 2.f, 584.f) : layoutPoint((X0 + X1) / 2.f, HEAD_Y));
            m_strip->m_pick = [this](int id, CCNode* node) { pickTab(id, node); };
            m_headLayer->addChild(m_strip, 4);
            m_tabs.assign(TAB_COUNT, nullptr);
            for (auto const& t : m_strip->m_items) if (t.id < TAB_COUNT) m_tabs[static_cast<size_t>(t.id)] = t.node;
        }
        for (int side = 0; side < 2 && !tower && !orbit; ++side) {
            m_stripArrow[side] = arrowItem(side ? 1 : -1, menu_selector(BufferMenu::onStripArrow), side ? 1 : -1, 26.f, 42.f);
            m_stripArrow[side]->setPosition(layoutPoint(side ? X1 + 6.f : X0 - 6.f, HEAD_Y));
            m_buttonMenu->addChild(m_stripArrow[side]);
        }

        // the stage: its name between two arrows
        float SX = tower ? 97.f : 996.f, SY = tower ? 588.f : HEAD_Y;
        auto* caption = shellLabel("STAGE", synca::fontDisplay(), { 255, 160, 226 }, 90.f, 14.f, 0.38f, 0.24f, false);
        caption->setPosition(layoutPoint(SX, SY - 14.f));
        m_headLayer->addChild(caption, 3);
        m_stage = synca::trLabel("", synca::fontDisplay());
        m_stage->setColor({ 255, 246, 252 });
        m_stage->setPosition(layoutPoint(SX, SY + 6.f));
        m_headLayer->addChild(m_stage, 3);
        auto* prev = arrowItem(-1, menu_selector(BufferMenu::onStage), -1, 28.f, 34.f);
        auto* next = arrowItem(1, menu_selector(BufferMenu::onStage), 1, 28.f, 34.f);
        prev->setPosition(layoutPoint(SX - 62.f, SY + 6.f));
        next->setPosition(layoutPoint(SX + 62.f, SY + 6.f));
        m_tutStagePrev = prev;
        m_tutStageNext = next;
        m_buttonMenu->addChild(prev);
        m_buttonMenu->addChild(next);

        // the power hexagon: the whole buffer on or off
        {
            constexpr float P = 50.f;
            auto* body = CCNode::create();
            body->setContentSize({ P, P });
            for (int on = 0; on < 2; ++on) {
                auto* gem = on ? live::hexGem(P, { 255, 58, 172 }, { 146, 62, 255 }) : live::hexGem(P, { 74, 44, 86 }, { 40, 26, 58 });
                gem->setRotation(90.f);
                gem->setPosition({ P / 2.f, P / 2.f });
                body->addChild(gem);
                (on ? m_powerOn : m_powerOff) = gem;
            }
            // the sign on it, and light that runs round it while the buffer is on
            if (auto* flow = live::hexFlow(P / 2.f + 1.5f, live::FLOW_POWER, typeinfo_cast<CCSprite*>(m_powerOn))) {
                flow->setPosition({ P / 2.f, P / 2.f });
                body->addChild(flow, 2);
            }
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onPower));
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.08f);
            item->setPosition(tower ? layoutPoint(97.f, 634.f) : layoutPoint(1096.f, HEAD_Y));
            m_buttonMenu->addChild(item);
        }
        {
            constexpr float X = 32.f;
            auto* body = CCNode::create();
            body->setContentSize({ X, X });
            if (auto* line = live::hexLine(X, 1.3f)) {
                line->setRotation(90.f);
                line->setColor(themeColor({ 255, 150, 224 }));
                line->setPosition({ X / 2.f, X / 2.f });
                body->addChild(line);
            }
            auto* cross = CCDrawNode::create();
            auto white = neonPremul({ 1.f, 0.92f, 0.98f, 1.f });
            cross->drawSegment({ -4.6f, -4.6f }, { 4.6f, 4.6f }, 1.1f, white);
            cross->drawSegment({ -4.6f, 4.6f }, { 4.6f, -4.6f }, 1.1f, white);
            cross->setPosition({ X / 2.f, X / 2.f });
            body->addChild(cross, 1);
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onClose));
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.12f);
            item->setPosition(layoutPoint(mirror ? 26.f - MIRROR_X : 1150.f, HEAD_Y));
            m_buttonMenu->addChild(item);
        }
    }

    static constexpr float HEAD_Y = 40.f, MIRROR_X = 986.f;   // (MIRROR: how far the tower moves to the right)

    void buildTitleRow() {
        m_titleLayer = CCNode::create();
        m_titleLayer->setScale(m_titleScale);
        m_mainLayer->addChild(m_titleLayer, 6);
        m_configButtonMenu = CCMenu::create();
        m_configButtonMenu->setPosition({ 0.f, 0.f });
        m_titleLayer->addChild(m_configButtonMenu, 10);

        if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
            glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            glow->setColor(themeColor({ 255, 50, 180 }));
            glow->setOpacity(64);
            auto s = glow->getContentSize();
            glow->setScaleX(420.f / std::max(1.f, s.width));
            glow->setScaleY(92.f / std::max(1.f, s.height));
            glow->setPosition(layoutPoint(TITLE_X + 110.f, TITLE_Y));
            m_titleLayer->addChild(glow, 0);
        }
        m_configTitle = synca::trLabel("", synca::fontTitle());
        m_configTitle->setAnchorPoint({ 0.f, 0.5f });
        m_configTitle->setColor({ 255, 236, 249 });
        m_configTitle->setPosition(layoutPoint(TITLE_X, TITLE_Y));
        m_titleLayer->addChild(m_configTitle, 3);
        m_subtitle = synca::trLabel("", synca::fontBody());
        m_subtitle->setAnchorPoint({ 0.f, 0.5f });
        m_subtitle->setColor(themeColor({ 255, 190, 234 }));
        m_subtitle->setUserData(reinterpret_cast<void*>(1));
        m_subtitle->setPosition(layoutPoint(TITLE_X + 1.f, BLURB_Y));
        m_titleLayer->addChild(m_subtitle, 3);
        m_status = synca::trLabel("", synca::fontBody());   // (kept up to date for the old pages; not shown)
        m_status->setVisible(false);
        m_titleLayer->addChild(m_status);

        m_allSearchInput = geode::TextInput::create(238.f, synca::trText("Search settings..."), synca::fontDisplay());
        m_allSearchInput->setCommonFilter(geode::CommonFilter::Any);
        m_allSearchInput->setMaxCharCount(48);
        synca::compat::inputAlign(m_allSearchInput, false);
        m_allSearchInput->getBGSprite()->setVisible(false);
        {
            auto inputSize = m_allSearchInput->getContentSize();
            if (auto* plate = live::hexBar(inputSize.width + 14.f, 30.f)) {
                plate->setPosition({ inputSize.width / 2.f, inputSize.height / 2.f });
                m_allSearchInput->addChild(plate, -1);
            }
        }
        synca::compat::inputColors(m_allSearchInput, { 250, 236, 255 }, { 176, 138, 196 });
        m_allSearchInput->setPosition(layoutPoint(SEARCH_X, TOOLS_Y));
        m_allSearchInput->setCallback([this](std::string const& query) { applySearch(query); });
        m_titleLayer->addChild(m_allSearchInput, 6);

        m_searchHint = synca::trLabel("", synca::fontBody());
        m_searchHint->setColor({ 255, 168, 230 });
        m_searchHintItem = CCMenuItemLabel::create(m_searchHint, this, menu_selector(BufferMenu::onSearchHint));
        m_searchHintItem->setAnchorPoint({ 0.f, 0.5f });
        m_searchHintItem->setPosition(layoutPoint(SEARCH_X - 112.f, BLURB_Y + 2.f));
        m_searchHintItem->setScale(0.95f);
        m_searchHintItem->setVisible(false);
        m_configButtonMenu->addChild(m_searchHintItem);

        // Reset (the switch pages only, press twice), Help
        {
            constexpr float W = 76.f, H = 30.f;
            auto* body = CCNode::create();
            body->setContentSize({ W, H });
            if (auto* pill = live::hexBar(W, H, live::PILL)) {
                pill->setPosition({ W / 2.f, H / 2.f });
                body->addChild(pill);
            }
            m_resetLabel = synca::trLabel("Reset", synca::fontDisplay());
            m_resetLabel->setPosition({ W / 2.f, H / 2.f + 0.5f });
            m_resetLabel->setColor({ 255, 255, 255 });
            body->addChild(m_resetLabel, 2);
            m_resetItem = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onResetTab));
            synca::motion::Hover::attach(m_resetItem, 1.05f);
            m_resetItem->setPosition(layoutPoint(SEARCH_X - 176.f, TOOLS_Y));
            m_configButtonMenu->addChild(m_resetItem);
        }
        auto* help = CCMenuItemSpriteExtra::create(chipBody(synca::trText("HELP"), 72.f, 30.f, false), this, menu_selector(BufferMenu::onHelp));
        help->setUserFlag("synca-fx", true);
        synca::motion::Hover::attach(help, 1.05f);
        help->setPosition(layoutPoint(1068.f, TOOLS_Y));
        m_configButtonMenu->addChild(help);

        // the eye (F1): everything but the moving background fades away
        m_eyeMenu = CCMenu::create();
        m_eyeMenu->setAnchorPoint({ 0.f, 0.f });
        m_eyeMenu->setScale(m_titleScale);
        m_eyeMenu->setPosition(m_titleAt);
        m_mainLayer->addChild(m_eyeMenu, 60);
        auto* body = CCNode::create();
        body->setContentSize({ 44.f, 30.f });
        if (auto* pill = live::hexBar(44.f, 30.f)) {
            pill->setPosition({ 22.f, 15.f });
            body->addChild(pill);
        }
        m_eyeIcon = synca::kit::artSprite("fxart-icon-eye.png", 18.f);
        if (m_eyeIcon) {
            m_eyeIcon->setPosition({ 22.f, 15.f });
            body->addChild(m_eyeIcon, 1);
        }
        auto* eye = geode::cocos::CCMenuItemExt::createSpriteExtra(body, [this](CCMenuItemSpriteExtra*) { toggleUi(); });
        eye->setUserFlag("synca-fx", true);
        synca::motion::Hover::attach(eye, 1.08f);
        eye->setPosition(layoutPoint(1134.f, TOOLS_Y));
        m_eyeMenu->addChild(eye);
    }

    static constexpr float TOOLS_Y = 101.f, SEARCH_X = 898.f, FOOT_Y = 645.f;

    void buildFoot() {
        m_footLayer = CCNode::create();
        m_footLayer->setScale(m_footScale);
        m_mainLayer->addChild(m_footLayer, 21);
        if (auto* bar = live::hexBar(1148.f, 46.f, live::FADED)) {
            bar->setPosition(layoutPoint(MENU_WIDTH / 2.f, FOOT_Y));
            m_footLayer->addChild(bar, 0);
        }
        m_topbarMenu = CCMenu::create();
        m_topbarMenu->setPosition({ 0.f, 0.f });
        m_footLayer->addChild(m_topbarMenu, 5);
        auto put = [&](CCMenuItemSpriteExtra* item, float x) {
            item->setPosition(layoutPoint(x, FOOT_Y));
            m_topbarMenu->addChild(item);
        };
        // the music, its volume, the sounds
        m_musicArt = synca::kit::artSprite("fxart-icon-music.png", 17.f);
        if (!m_musicArt) m_musicIcon = CCDrawNode::create();
        put(hexItem(m_musicArt ? static_cast<CCNode*>(m_musicArt) : m_musicIcon, 40.f, menu_selector(BufferMenu::onSiteMusic), 0), 62.f);
        int volume = static_cast<int>(Mod::get()->getSettingValue<int64_t>("menu-music-volume"));
        m_volumeLabel = shellLabel(fmt::format("{}", volume), synca::fontDisplay(), { 255, 240, 252 }, 34.f, 16.f, 0.5f, 0.3f, false);
        m_volumeLabel->setPosition(layoutPoint(254.f, FOOT_Y));
        m_footLayer->addChild(m_volumeLabel, 4);
        if (auto* slider = RangeSlider::create(136.f, 0, 100, [this](int value, bool) {
                synca::setMenuMusicVolume(value);
                if (m_volumeLabel) m_volumeLabel->setString(fmt::format("{}", value).c_str());
            })) {
            slider->setValues(volume, volume, false);
            slider->setPosition(layoutPoint(162.f, FOOT_Y));
            m_footLayer->addChild(slider, 4);
        }
        m_soundArt = synca::kit::artSprite("fxart-icon-sound.png", 17.f);
        if (!m_soundArt) m_soundIcon = CCDrawNode::create();
        put(hexItem(m_soundArt ? static_cast<CCNode*>(m_soundArt) : m_soundIcon, 40.f, menu_selector(BufferMenu::onSiteSound), 0), 296.f);
        // the secret video: its picture inside the hexagon, a play sign on it
        {
            auto* icon = CCNode::create();
            if (auto* picture = hexPicture("synca-secret-thumb.png"_spr, 32.f)) icon->addChild(picture);
            auto* play = CCDrawNode::create();
            CCPoint tri[3] = { { -4.f, -6.f }, { 7.f, 0.f }, { -4.f, 6.f } };
            play->drawPolygon(tri, 3, neonPremul({ 1.f, 1.f, 1.f, 0.95f }), 0.f, { 0.f, 0.f, 0.f, 0.f });
            icon->addChild(play, 1);
            put(hexItem(icon, 40.f, menu_selector(BufferMenu::onSecret), 0, { 255, 90, 190 }, { 170, 80, 255 }), 342.f);
        }
        // the star: FULL effects on or off
        auto* star = synca::kit::artSprite("fxart-icon-star.png", 17.f);
        if (star) star->setColor(studio.fxLevel >= 2 ? ccColor3B { 255, 236, 150 } : ccColor3B { 200, 170, 190 });
        put(hexItem(star, 40.f, menu_selector(BufferMenu::onSiteStar), 0), 388.f);
        paintSiteIcons();

        // the links
        float x = 428.f;
        auto link = [&](char const* text, SEL_MenuHandler handler, int tag, bool dot) {
            auto* label = shellLabel(text, synca::fontDisplay(), { 255, 232, 248 }, 84.f, 18.f, 0.52f, 0.3f);
            float w = label->getScaledContentSize().width + 18.f + (dot ? 9.f : 0.f);
            auto* body = CCNode::create();
            body->setContentSize({ w, 30.f });
            auto* light = live::hexBar(w + 10.f, 26.f, live::PILL, { 236, 58, 166 }, { 138, 62, 236 });
            if (light) {
                light->setPosition({ w / 2.f, 15.f });
                body->addChild(light, -1);
            }
            auto* gem = live::hexGem(9.f);
            if (gem) {
                gem->setPosition({ 6.f, 15.f });
                body->addChild(gem);
            }
            label->setPosition({ 14.f, 15.5f });
            body->addChild(label, 1);
            if (dot) {
                auto* live = synca::motion::StatusDot::create([](ccColor3B& c, bool& pulse) {
                    auto s = synca::mc::state();
                    if (s == synca::mc::State::Recording) { c = { 255, 70, 90 }; pulse = true; return true; }
                    if (s == synca::mc::State::Playing) { c = { 90, 255, 140 }; pulse = true; return true; }
                    if (!synca::mc::macro().events.empty()) { c = { 120, 255, 170 }; return true; }
                    return false;
                }, 3.f);
                live->setPosition({ w - 5.f, 20.f });
                body->addChild(live, 2);
            }
            auto* item = CCMenuItemSpriteExtra::create(body, this, handler);
            item->setTag(tag);
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.08f);
            live::hoverLight(item, light, gem);
            put(item, x + w / 2.f);
            x += w + 14.f;
            return item;
        };
        link("What's new", menu_selector(BufferMenu::onInfoToggle), 1, false);
        auto* online = link("Online", menu_selector(BufferMenu::onOnlineOpen), 0, false);
        online->setID("synca-online-button");
        m_tutConfigs = online;
        m_tutMacro = link("Macro", menu_selector(BufferMenu::onTopbarMacro), 0, true);
        link("Configs", menu_selector(BufferMenu::onConfigsOpen), 0, false);
        link("Update", menu_selector(BufferMenu::onUpdate), 0, false);

        // your links: their plain logos, big, nothing behind them
        static constexpr char const* KEYS[3] = { "social-discord", "social-tiktok", "social-github" };
        static constexpr char const* ICONS[3] = { "social-discord.png", "social-tiktok.png", "social-github.png" };
        static constexpr int TAGS[3] = { 1, 0, 2 };
        x += 10.f;
        for (int k = 0; k < 3; ++k) {
            constexpr float L = 30.f;
            if (synca::socialLink(KEYS[k]).empty()) continue;
            auto* logo = linkLogo(ICONS[k], L);
            if (!logo) continue;
            auto* tile = CCNode::create();
            tile->setContentSize({ L, L });
            logo->setPosition({ L / 2.f, L / 2.f });
            tile->addChild(logo, 1);
            auto* item = CCMenuItemSpriteExtra::create(tile, this, menu_selector(BufferMenu::onSocialLink));
            item->setTag(TAGS[k]);
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.15f);
            put(item, x + L / 2.f);
            x += L + 12.f;
        }
        m_footEnd = x;

        m_fpsLabel = shellLabel("", synca::fontBody(), { 226, 190, 236 }, 190.f, 18.f, 1.02f, 0.3f);
        m_fpsLabel->setAnchorPoint({ 1.f, 0.5f });
        m_fpsLabel->setPosition(layoutPoint(1140.f, FOOT_Y));
        m_footLayer->addChild(m_fpsLabel, 4);
        updateFps(0.f);
        schedule(schedule_selector(BufferMenu::updateFps), 0.5f);
    }

    void updateFps(float) {
        if (!m_fpsLabel) return;
        float dt = CCDirector::get()->getDeltaTime();
        int fps = dt > 0.f ? static_cast<int>(std::lround(1.f / dt)) : 0;
        float room = std::min(190.f, 1134.f - m_footEnd);   // (longer words in some languages push the links to the right)
        m_fpsLabel->setString((room > 130.f ? fmt::format("{}  -  {} fps", Mod::get()->getVersion().toVString(), fps) : fmt::format("{} fps", fps)).c_str());
        m_fpsLabel->setVisible(room > 36.f);
        synca::fitLabel(m_fpsLabel, std::max(20.f, room), 18.f, 1.02f, 0.3f, false);
        m_fpsLabel->setAnchorPoint({ 1.f, 0.5f });
    }

    // ------------------------------------------------------------------------------------------------------------------ opening and closing

    void playOpen() {
        bool move = moving();
        struct Part {
            CCNode* node;
            CCPoint from, home;
            float delay;
        };
        Part parts[4] = { { m_headLayer, m_headAway, m_headAt, 0.f }, { m_titleLayer, m_titleAway, m_titleAt, 0.06f }, { m_eyeMenu, m_eyeAway, m_titleAt, 0.f },
            { m_footLayer, m_footAway, m_footAt, 0.10f } };
        for (auto const& p : parts) {
            if (!p.node) continue;
            p.node->stopAllActions();
            if (!move) {
                p.node->setPosition(p.home);
                continue;
            }
            if (!m_closing) p.node->setPosition(p.from);
            p.node->runAction(CCSequence::create(CCDelayTime::create(motion::dur(p.delay)),
                CCEaseExponentialOut::create(CCMoveTo::create(motion::dur(0.62f), p.home)), nullptr));
        }
    }

    void placeShell() {
        std::pair<CCNode*, CCPoint> all[4] = { { m_headLayer, m_headAt }, { m_titleLayer, m_titleAt }, { m_eyeMenu, m_titleAt }, { m_footLayer, m_footAt } };
        for (auto const& [n, home] : all) {
            if (!n) continue;
            n->stopAllActions();
            n->setPosition(home);
        }
    }

    void playClose() {
        float seconds = moving() ? motion::dur(0.34f) : 0.01f;
        auto leave = [&](CCNode* node, CCPoint to) {
            if (!node) return;
            node->stopAllActions();
            node->runAction(CCEaseSineIn::create(CCMoveTo::create(seconds, to)));
        };
        leave(m_titleLayer, m_titleAway);
        leave(m_eyeMenu, m_eyeAway);
        leave(m_footLayer, m_footAway);
        for (auto& set : m_cards) {
            int order = 0;
            for (auto* card : set) card->swingOut(card->getPositionX() < PAGE_W / 3.f ? -88.f : 88.f, 0.f + 0.012f * static_cast<float>(std::min(order++, 8)), seconds * 0.72f);
        }
        m_headLayer->stopAllActions();
        m_headLayer->runAction(CCSequence::create(CCEaseSineIn::create(CCMoveTo::create(seconds, m_headAway)),
            CCCallFunc::create(this, callfunc_selector(BufferMenu::finishClose)), nullptr));
    }

    void reopen() {
        if (!m_headLayer) return;
        playMenuIntro();
        playUiSound("synca-ui-open.wav");
        synca::theme::setBackdropShown(m_themeBackdrop, true);
        playOpen();   // (from where the parts are now)
        m_closing = false;
        for (auto& set : m_cards) for (auto* card : set) card->swingOut(0.f, 0.f, motion::dur(0.4f));
        if (m_helpOpen) {
            m_helpOpen = false;
            if (m_helpOverlay) m_helpOverlay->setVisible(false);
            if (m_helpScroll) m_helpScroll->setTouchEnabled(false);
        }
        if (m_customScroll) m_customScroll->setVisible(customNow());
        if (m_allSearchInput) m_allSearchInput->setVisible(true);
        if (m_scroll) m_scroll->setVisible(standardNow());
        setInputEnabled(true);
        if (!Mod::get()->getSavedValue<bool>("tutorial-done", false)) {   // v1.73.1 closed half-way: it starts again
            Ref<BufferMenu> self = this;
            geode::queueInMainThread([self] { if (self->getParent() && !self->m_closing) self->startTutorial(); });
        }
    }

    void onClose(CCObject*) {
        if (m_closing) return;
        m_closing = true;
        stopMenuIntro();
        synca::theme::setBackdropShown(m_themeBackdrop, false);
        playUiSound("synca-ui-close.wav");
        setInputEnabled(false);
        if (m_helpOpen && m_helpOverlay) {
            m_helpOverlay->stopAllActions();
            m_helpOverlay->runAction(CCSequence::create(CCFadeTo::create(motion::dur(0.25f), 0), CCHide::create(), nullptr));
            live::windowOut(m_helpPanel, nullptr);
        }
        if (m_helpScroll) m_helpScroll->setTouchEnabled(false);
        m_helpOpen = false;
        if (m_infoOpen >= 0) hideInfo(m_infoOpen);
        m_infoOpen = -1;
        playClose();
    }
