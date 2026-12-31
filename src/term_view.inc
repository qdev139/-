// THE BIG TERMINAL (the Terminal tab; menu.cpp includes this): every line the engine said since the level was opened, with its colour, a filter
// (all / fixes / errors), numbers that run to their value and a map of the lines beside the scroll bar. It only reads the log.

namespace term {
    inline ccColor3B fixed() { return { 122, 255, 176 }; }
    inline ccColor3B broken() { return { 255, 104, 116 }; }

    // a number that runs to its value whenever that changes
    class Live : public CCNode {
        CCLabelBMFont* m_label = nullptr;
        double m_to = 0.0, m_now = 0.0;
        float m_w = 0.f;
        int m_digits = 0;
        std::string m_shown;
        void show() {
            auto text = fmt::format("{:.{}f}", m_now, m_digits);
            if (text == m_shown) return;
            m_shown = text;
            m_label->setString(text.c_str());
            synca::fitLabel(m_label, m_w, 46.f, 1.05f, 0.36f, false);
            m_label->setAnchorPoint({ 0.f, 0.5f });
        }
    public:
        static Live* create(float w, ccColor3B color, int digits = 0) {
            auto* c = view::made(new Live());
            c->m_label = CCLabelBMFont::create("0", synca::fontTitle());
            c->m_label->setColor(color);
            c->m_label->setUserData(reinterpret_cast<void*>(1));
            c->addChild(c->m_label);
            c->m_w = w;
            c->m_digits = digits;
            c->show();
            return c;
        }
        void set(double to) {
            m_to = to;
            if (!view::still()) return;
            m_now = to;
            show();
        }
        void update(float dt) override {
            if (m_now == m_to) return;
            m_now += (m_to - m_now) * (1.0 - std::exp(-static_cast<double>(std::min(dt, 0.05f)) * 7.0));
            if (std::abs(m_to - m_now) < (m_digits ? 0.004 : 0.4)) m_now = m_to;
            show();
        }
    };

    class LogView : public CCNode {
        struct Line {
            std::string clock, text;
            int kind = 0;
        };
        struct Row {
            CCNode* node = nullptr;
            CCSprite* lit = nullptr;
            CCSprite* gem = nullptr;
            CCLabelBMFont* clock = nullptr;
            CCLabelBMFont* text = nullptr;
            int line = -1;        // which of the shown lines it carries
            float come = 0.f;     // 0 = just arrived, 1 = in its place
            float over = 0.f;
        };
        static constexpr float STEP = 28.f;

        PageList* m_list = nullptr;
        CCNode* m_page = nullptr;
        CCDrawNode* m_map = nullptr;
        CCNode* m_empty = nullptr;
        CCLabelBMFont* m_foot = nullptr;
        std::vector<Line> m_lines;
        std::vector<int> m_shown;
        std::vector<Row> m_rows;
        std::array<int, 3> m_count {};
        uint64_t m_serial = ~0ull;
        size_t m_size = ~static_cast<size_t>(0);
        int m_filter = 0, m_next = -1, m_footLine = -2;
        float m_fade = 0.f, m_w = 0.f, m_h = 0.f, m_said = 0.f, m_wave = 0.f;
        std::string m_hint;

    public:
        std::function<void(std::array<int, 3> const&, int)> m_counted;

        PageList* list() const { return m_list; }
        int filter() const { return m_next >= 0 ? m_next : m_filter; }

        static LogView* create(float w, float h, int filter, CCLabelBMFont* foot) {
            auto* v = view::made(new LogView());
            v->setContentSize({ w, h });
            v->m_w = w;
            v->m_h = h;
            v->m_filter = filter;
            v->m_foot = foot;
            v->m_map = CCDrawNode::create();
            v->addChild(v->m_map, 2);
            v->m_list = PageList::create({ w, h });
            v->m_list->setPosition({ w / 2.f, h / 2.f });
            v->m_list->m_cutContent = false;   // (the rows fade out at both ends instead)
            v->m_list->m_edge = 26.f;
            v->addChild(v->m_list, 1);
            v->m_page = CCNode::create();
            v->m_list->m_contentLayer->addChild(v->m_page);
            int rows = static_cast<int>(h / STEP) + 2;
            for (int i = 0; i < rows; ++i) {
                Row r;
                r.node = CCNode::create();
                r.node->setVisible(false);
                v->m_page->addChild(r.node);
                if ((r.lit = live::hexBar(w - 34.f, STEP - 1.f, live::FADED))) {
                    r.lit->setPosition({ (w - 34.f) / 2.f, 0.f });
                    r.node->addChild(r.lit, -1);
                }
                if ((r.gem = live::hexGem(13.f, { 255, 255, 255 }, { 255, 255, 255 }))) {
                    r.gem->setPosition({ 16.f, 0.f });
                    r.node->addChild(r.gem, 1);
                }
                auto text = [&](float x) {
                    auto* l = CCLabelBMFont::create("", synca::fontBody());
                    l->setAnchorPoint({ 0.f, 0.5f });
                    l->setPosition({ x, 0.f });
                    l->setUserData(reinterpret_cast<void*>(1));
                    r.node->addChild(l, 1);
                    return l;
                };
                r.clock = text(30.f);
                r.text = text(98.f);
                v->m_rows.push_back(r);
            }
            v->m_empty = CCNode::create();
            v->m_empty->setPosition({ w / 2.f, h / 2.f });
            v->addChild(v->m_empty, 3);
            v->read(true);
            return v;
        }

        // the text under the list: what it says while no line is under the mouse
        void hint(std::string const& text) {
            m_hint = text;
            m_footLine = -2;
        }
        void tell(std::string const& text) {
            foot(text, { 255, 255, 255 });
            m_said = 1.8f;
            m_footLine = -2;
        }

        void setFilter(int filter) {
            if (filter == this->filter()) return;
            if (view::still()) {
                m_filter = filter;
                pick(true);
                return;
            }
            m_next = filter;   // the rows go, then the others come
        }

        // the press of a line copies it
        bool copyAt(CCPoint world) {
            int i = lineAt(world);
            if (i < 0) return false;
            geode::utils::clipboard::write(m_lines[static_cast<size_t>(m_shown[static_cast<size_t>(i)])].text);
            tell(synca::trText("Line copied"));
            return true;
        }

        void update(float dt) override {
            dt = std::min(dt, 0.05f);
            m_wave += dt;
            read(false);
            if (m_next >= 0) {
                m_fade -= dt / 0.11f;
                if (m_fade <= 0.f) {
                    m_filter = m_next;
                    m_next = -1;
                    m_fade = 1.f;
                    pick(true);
                }
            }
            else m_fade = std::min(1.f, m_fade + dt / 0.18f);
            place(dt);
            if (m_said > 0.f) m_said -= dt;
            else {
                int over = lineAt(mouse());
                if (over != m_footLine) {
                    m_footLine = over;
                    if (over >= 0) {
                        auto const& l = m_lines[static_cast<size_t>(m_shown[static_cast<size_t>(over)])];
                        foot(l.text, terminal::colorOf(l.text));
                    }
                    else foot(m_hint, themeColor({ 226, 190, 230 }));
                }
            }
        }

    private:
        static CCPoint mouse() {
#ifdef GEODE_IS_MOBILE
            return CCPoint(-9999.f, -9999.f);
#else
            return geode::cocos::getMousePos();
#endif
        }
        void foot(std::string const& text, ccColor3B color) {
            if (!m_foot) return;
            m_foot->setString(text.empty() ? " " : text.c_str());
            synca::fitLabel(m_foot, m_w - 20.f, 22.f, 1.4f, 0.5f, false);
            m_foot->setAnchorPoint({ 0.f, 0.5f });
            m_foot->setColor(color);
        }

        int lineAt(CCPoint world) const {
            if (m_shown.empty()) return -1;
            auto at = const_cast<LogView*>(this)->convertToNodeSpace(world);
            if (at.x < 0.f || at.x > m_w - 30.f || at.y < 0.f || at.y > m_h) return -1;
            float content = m_list->m_contentLayer->getContentHeight();
            int i = static_cast<int>((content - (at.y - m_list->m_contentLayer->getPositionY())) / STEP);
            return i >= 0 && i < static_cast<int>(m_shown.size()) ? i : -1;
        }

        // the log as it is now
        void read(bool first) {
            if (!first && m_serial == buf.logSerial && m_size == exportLines.size()) return;
            bool more = !first && m_size != ~static_cast<size_t>(0) && buf.logSerial > m_serial;
            uint64_t fresh = more ? buf.logSerial - m_serial : 0;
            m_serial = buf.logSerial;
            m_size = exportLines.size();
            m_lines.clear();
            m_count.fill(0);
            for (auto const& raw : exportLines) {
                Line l;
                // "[ clock] text"
                auto end = raw.find("] ");
                if (!raw.empty() && raw[0] == '[' && end != std::string::npos) {
                    auto from = raw.find_first_not_of(' ', 1);
                    if (from < end) l.clock = raw.substr(from, end - from);
                    l.text = raw.substr(end + 2);
                }
                else l.text = raw;
                for (char& c : l.text) if (c == '\n' || c == '\r') c = ' ';
                l.kind = terminal::kindOf(l.text);
                ++m_count[0];
                if (l.kind) ++m_count[static_cast<size_t>(l.kind)];
                m_lines.push_back(std::move(l));
            }
            pick(first, fresh);
            if (m_counted) m_counted(m_count, static_cast<int>(m_lines.size()));
        }

    public:
        void recount() {
            if (m_counted) m_counted(m_count, static_cast<int>(m_lines.size()));
        }

    private:
        // which lines the filter shows; at the newest line the list stays there
        void pick(bool whole, uint64_t fresh = 0) {
            auto* content = m_list->m_contentLayer;
            bool atEnd = whole || content->getPositionY() >= -3.f;
            float before = content->getContentHeight();
            size_t had = m_shown.size();
            m_shown.clear();
            for (size_t i = 0; i < m_lines.size(); ++i) if (m_filter == 0 || m_lines[i].kind == m_filter) m_shown.push_back(static_cast<int>(i));
            float tall = std::max(m_h, STEP * static_cast<float>(m_shown.size()));
            content->setContentSize({ m_w, tall });
            m_page->setContentSize({ m_w, tall });   // (a child without a size is hidden by the list)
            content->setPositionY(atEnd ? 0.f : std::clamp(content->getPositionY() + before - tall, m_h - tall, 0.f));
            size_t added = m_shown.size() > had ? m_shown.size() - had : fresh ? 1 : 0;
            for (auto& r : m_rows) {
                if (whole) r.come = 0.f;
                r.line = -1;
            }
            m_new = whole ? 0 : added;
            m_first = whole;
            drawMap();
            buildEmpty();
        }
        size_t m_new = 0;
        bool m_first = true;

        void fill(Row& r, int i) {
            auto const& l = m_lines[static_cast<size_t>(m_shown[static_cast<size_t>(i)])];
            r.line = i;
            auto color = terminal::colorOf(l.text);
            if (l.kind && color.r == 255 && color.g == 255 && color.b == 255) color = l.kind == 1 ? ccColor3B { 190, 255, 214 } : ccColor3B { 255, 168, 176 };
            r.clock->setString(l.clock.c_str());
            synca::fitLabel(r.clock, 62.f, STEP - 3.f, 1.4f, 0.4f, false);
            r.clock->setAnchorPoint({ 0.f, 0.5f });
            r.clock->setColor(themeColor({ 206, 160, 214 }));
            // a long line is cut with dots (whole under the list while the mouse is on it, and in the copied log)
            float room = m_w - 34.f - 108.f;
            std::string text = l.text;
            r.text->setString(text.c_str());
            float wide = r.text->getContentSize().width * 1.36f;
            if (wide > room && text.size() > 16) {
                auto keep = static_cast<size_t>(static_cast<float>(text.size()) * room / wide);
                keep = keep > 14 ? keep - 3 : 11;
                while (keep > 0 && (static_cast<unsigned char>(text[keep]) & 0xC0) == 0x80) --keep;
                r.text->setString((text.substr(0, keep) + "...").c_str());
            }
            synca::fitLabel(r.text, room, STEP, 1.62f, 0.6f, false);
            r.text->setAnchorPoint({ 0.f, 0.5f });
            r.text->setColor(color);
            auto kind = l.kind == 1 ? fixed() : l.kind == 2 ? broken() : themeColor({ 214, 120, 226 });
            if (r.gem) r.gem->setColor(kind);
            if (r.lit) r.lit->setColor(l.kind == 2 ? ccColor3B { 255, 120, 130 } : l.kind == 1 ? ccColor3B { 150, 255, 200 } : ccColor3B { 255, 255, 255 });
        }

        void place(float dt) {
            auto* content = m_list->m_contentLayer;
            float tall = content->getContentHeight(), top = -content->getPositionY() + m_h;   // the content's own height at the list's upper edge
            int first = std::max(0, static_cast<int>((tall - top) / STEP));
            int count = static_cast<int>(m_shown.size()), rows = static_cast<int>(m_rows.size());
            float speed = view::still() ? 1000.f : 1.f / 0.24f;
            int over = lineAt(mouse());
            for (int k = 0; k < rows; ++k) {
                int i = first + ((k - first) % rows + rows) % rows;   // (a row keeps its line while the list moves)
                auto& r = m_rows[static_cast<size_t>(k)];
                if (i >= count) {
                    r.node->setVisible(false);
                    r.line = -1;
                    continue;
                }
                if (r.line != i) {
                    fill(r, i);
                    r.over = 0.f;
                    if (m_first) r.come = view::still() ? 1.f : -0.10f * static_cast<float>(i - first);
                    else r.come = i >= count - static_cast<int>(m_new) ? 0.f : 1.f;
                }
                r.come = std::min(1.f, r.come + dt * speed);
                float in = view::ease(r.come);
                float y = tall - STEP * (static_cast<float>(i) + 0.5f);
                float seen = y + content->getPositionY();   // in the list's window
                float edge = std::clamp(std::min(seen, m_h - seen) / (STEP * 0.5f), 0.f, 1.f);
                float alpha = edge * in * (m_next >= 0 ? std::max(0.f, m_fade) : 1.f);
                r.node->setVisible(alpha > 0.01f);
                r.node->setPosition({ (1.f - in) * 46.f + r.over * 5.f, y });
                r.over += ((i == over ? 1.f : 0.f) - r.over) * (1.f - std::exp(-dt * 18.f));
                bool newest = i == count - 1 && m_filter == 0;
                auto a = [&](float v) { return static_cast<GLubyte>(std::clamp(v * alpha, 0.f, 1.f) * 255.f); };
                int kind = m_lines[static_cast<size_t>(m_shown[static_cast<size_t>(i)])].kind;
                r.text->setOpacity(a(1.f));
                r.clock->setOpacity(a(0.62f + 0.38f * r.over));
                if (r.gem) {
                    r.gem->setOpacity(a(kind ? 1.f : 0.6f));
                    r.gem->setRotation((1.f - in) * -240.f + r.over * 60.f);
                }
                float base = kind == 2 ? 0.34f : kind == 1 ? 0.24f : (i % 2 ? 0.10f : 0.f);
                if (newest) base = std::max(base, 0.42f + 0.18f * std::sin(m_wave * 3.f));
                if (r.lit) r.lit->setOpacity(a(std::min(1.f, base + 0.55f * r.over)));
            }
            m_first = false;
            m_new = 0;
        }

        // every fix and error of the shown lines, small, where it is in the list
        void drawMap() {
            m_map->clear();
            if (m_shown.size() < 2) return;
            float x = m_w - 26.f, step = m_h / static_cast<float>(m_shown.size());
            ccColor4F none { 0.f, 0.f, 0.f, 0.f };
            m_map->drawRect({ x, 0.f }, { x + 7.f, m_h }, neonPremul({ 1.f, 1.f, 1.f, 0.05f }), 0.f, none);
            for (size_t i = 0; i < m_shown.size(); ++i) {
                int kind = m_lines[static_cast<size_t>(m_shown[i])].kind;
                if (!kind) continue;
                float y = m_h - step * (static_cast<float>(i) + 0.5f), h = std::clamp(step * 0.5f, 0.9f, 3.f);
                m_map->drawRect({ x, y - h }, { x + 7.f, y + h }, view::tone(kind == 1 ? fixed() : broken(), 0.9f), 0.f, none);
            }
        }

        void buildEmpty() {
            m_empty->removeAllChildren();
            if (!m_shown.empty()) return;
            bool none = m_lines.empty();
            for (int i = 0; i < 2; ++i) if (auto* ring = live::hexLine(i ? 74.f : 104.f, i ? 2.2f : 1.4f)) {
                ring->setColor(themeColor(i ? ccColor3B { 255, 120, 214 } : ccColor3B { 200, 120, 255 }));
                ring->setPosition({ 0.f, 34.f });
                m_empty->addChild(ring);
                if (!view::still()) ring->runAction(CCRepeatForever::create(CCRotateBy::create(i ? 9.f : 15.f, i ? -360.f : 360.f)));
            }
            if (auto* mark = CCSprite::create("synca-mark.png"_spr)) {
                mark->setScale(44.f / std::max(1.f, mark->getContentSize().width));
                mark->setPosition({ 0.f, 34.f });
                m_empty->addChild(mark, 1);
            }
            auto line = [&](std::string const& text, char const* font, float y, float h, float most) {
                auto* l = CCLabelBMFont::create(text.c_str(), font);
                l->setUserData(reinterpret_cast<void*>(1));
                synca::fitLabel(l, m_w - 80.f, h, most, 0.4f, false);
                l->setPosition({ 0.f, y });
                l->setColor({ 255, 240, 255 });
                m_empty->addChild(l, 1);
            };
            line(synca::trText(none ? "Nothing yet" : m_filter == 2 ? "No errors" : "No fixes yet"), synca::fontTitle(), -46.f, 34.f, 0.8f);
            line(synca::trText(none ? "Play a level: what the buffer does with your clicks is written here." : "The other lines are under All."), synca::fontBody(), -80.f, 24.f, 1.45f);
        }
    };
    // THE LAG MAP: six jobs, a bar for the usual time and a mark for the worst one (a full bar is 4 ms: a spike)
    class LagBars : public CCNode {
        CCDrawNode* m_draw = nullptr;
        CCLabelBMFont* m_head = nullptr;
        std::array<CCLabelBMFont*, 6> m_text {};
        std::array<float, 6> m_mean {}, m_worst {};
        sched::LagView m_view;
        float m_w = 0.f, m_h = 0.f, m_wait = 0.f, m_t = 0.f;
        CCPoint spot(int i) const { return CCPoint(24.f + static_cast<float>(i / 3) * (m_w - 28.f) / 2.f, m_h - 66.f - 38.f * static_cast<float>(i % 3)); }
    public:
        static LagBars* create(float w, float h) {
            auto* b = view::made(new LagBars());
            b->m_w = w;
            b->m_h = h;
            b->m_draw = CCDrawNode::create();
            b->addChild(b->m_draw, 1);
            auto text = [&](CCPoint at, CCPoint anchor, ccColor3B color) {
                auto* l = CCLabelBMFont::create(" ", synca::fontBody());
                l->setUserData(reinterpret_cast<void*>(1));
                l->setAnchorPoint(anchor);
                l->setPosition(at);
                l->setColor(color);
                b->addChild(l, 2);
                return l;
            };
            b->m_head = text({ w - 24.f, h - 25.f }, { 1.f, 0.5f }, { 255, 236, 250 });
            float half = (w - 28.f) / 2.f - 30.f;
            for (int i = 0; i < 6; ++i) {
                auto at = b->spot(i);
                auto* name = CCLabelBMFont::create(synca::trText(sched::jobName(i)).c_str(), synca::fontDisplay());
                name->setUserData(reinterpret_cast<void*>(1));
                synca::fitLabel(name, half * 0.5f, 20.f, 0.5f, 0.26f, false);
                name->setAnchorPoint({ 0.f, 0.5f });
                name->setPosition(at);
                name->setColor({ 255, 236, 250 });
                b->addChild(name, 2);
                b->m_text[static_cast<size_t>(i)] = text(at + CCPoint(half, 0.f), { 1.f, 0.5f }, themeColor({ 255, 196, 236 }));
            }
            b->update(0.f);
            return b;
        }
        void update(float dt) override {
            m_t += dt;
            m_wait -= dt;
            if (m_wait <= 0.f) {
                m_wait = 0.25f;
                m_view = sched::lagView();
                m_head->setString(m_view.ticks ? fmt::format("{}   {} ticks, {} spikes, frame {:.1f} ms (worst {:.0f})", m_view.level, m_view.ticks, m_view.spikes, m_view.frameMean, m_view.frameWorst).c_str()
                    : synca::trText("Play a level: its numbers come here.").c_str());
                synca::fitLabel(m_head, m_w * 0.62f, 22.f, 1.4f, 0.5f, false);
                m_head->setAnchorPoint({ 1.f, 0.5f });
                for (size_t i = 0; i < 6; ++i) {
                    m_text[i]->setString(m_view.ticks ? fmt::format("{:.3f} ms   worst {:.2f}", m_view.mean[i], m_view.worst[i]).c_str() : "-");
                    synca::fitLabel(m_text[i], 210.f, 20.f, 1.35f, 0.5f, false);
                    m_text[i]->setAnchorPoint({ 1.f, 0.5f });
                }
            }
            float k = view::still() ? 1.f : 1.f - std::exp(-std::min(dt, 0.05f) * 6.f);
            auto part = [](double ms) { return static_cast<float>(std::sqrt(std::clamp(ms / 4.0, 0.0, 1.0))); };
            ccColor4F none { 0.f, 0.f, 0.f, 0.f };
            m_draw->clear();
            float half = (m_w - 28.f) / 2.f - 30.f;
            for (int i = 0; i < 6; ++i) {
                auto n = static_cast<size_t>(i);
                m_mean[n] += (part(m_view.mean[n]) - m_mean[n]) * k;
                m_worst[n] += (part(m_view.worst[n]) - m_worst[n]) * k;
                auto at = spot(i) + CCPoint(0.f, -15.f);
                m_draw->drawRect(at, at + CCPoint(half, 5.f), neonPremul({ 1.f, 1.f, 1.f, 0.09f }), 0.f, none);
                auto lit = m_view.worst[n] > 4.0 ? broken() : view::good();
                m_draw->drawRect(at, at + CCPoint(half * m_worst[n], 5.f), view::tone(lit, 0.30f), 0.f, none);
                m_draw->drawRect(at, at + CCPoint(half * m_mean[n], 5.f), view::tone(lit, 0.95f), 0.f, none);
                float x = at.x + half * m_worst[n];
                m_draw->drawRect({ x - 1.f, at.y - 2.f }, { x + 1.f, at.y + 7.f }, view::tone({ 255, 255, 255 }, 0.75f + 0.2f * std::sin(m_t * 3.f + static_cast<float>(i))), 0.f, none);
            }
        }
    };
}