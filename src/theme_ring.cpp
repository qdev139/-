#include "theme_ring.hpp"
#include "ui_motion.hpp"
#include "sora_scene.hpp"
#include "synca.hpp"
#include "theme_view.hpp"

#include <cmath>
#include <sstream>

using namespace geode::prelude;

namespace synca {

namespace {
    constexpr int COUNT = THEME_COUNT;
    constexpr float CARD_W = 392.f, CARD_H = 220.f, CUT = 22.f;

    // where the ring stood: it goes on from there when the menu is built again for the chosen theme
    float s_pos = 0.f, s_want = 0.f;
    std::chrono::steady_clock::time_point s_at {};

    int wrap(int i) { return (i % COUNT + COUNT) % COUNT; }
    // the shorter way round from b to a
    float apart(float a, float b) {
        float d = std::fmod(a - b, static_cast<float>(COUNT));
        if (d > COUNT / 2.f) d -= COUNT;
        if (d < -COUNT / 2.f) d += COUNT;
        return d;
    }

    // a colour of ours as theme `index` would show it
    ccColor3B colourOf(int index, ccColor3B c) {
        int keep = studio.themeIndex;
        studio.themeIndex = index;
        auto out = themeColor(c);
        studio.themeIndex = keep;
        return out;
    }

    // the small pictures of the bar, drawn with lines in a box from -10 to 10:
    // l x y x y line, c x y r circle, d x y r dot, a x y r from to arc (degrees), r x y x y box, h x y r hexagon, s x y r star, f x y r flower
    constexpr char const* ICONS[COUNT] = {
        "h 0 0 9 h 0 0 4.5",
        "l -7 -7 7 7 l -6 -1 -1 -6 l 7 7 3 7 l 7 7 7 3",
        "l -9 -8 9 -8 l -6 -8 -6 2 l -6 2 -2 2 l -2 2 -2 -8 l 1 -8 1 8 l 1 8 6 8 l 6 8 6 -8",
        "l -7 -7 7 -7 l -7 -7 -7 4 l 7 -7 7 4 l -7 4 -3 1 l -3 1 0 8 l 0 8 3 1 l 3 1 7 4",
        "l -9 7 9 7 l -7 3 7 3 l -5 7 -5 -8 l 5 7 5 -8",
        "s 3 3 6 l -2 -2 -8 -8 l 1 -5 -2 -8 l -5 1 -8 -2",
        "l 0 -9 0 -4 l -7 -4 7 -4 l -7 -4 0 9 l 7 -4 0 9",
        "f 0 0 8",
        "l 0 -9 0 9 l -8 -4.5 8 4.5 l -8 4.5 8 -4.5 c 0 0 3.4",
        "l 0 3 0 9 l 3 0 9 0 l 0 -3 0 -9 l -3 0 -9 0 l 2 2 6 6 l -2 2 -6 6 l 2 -2 6 -6 l -2 -2 -6 -6",
        "a -3.8 3 3.9 0 190 a 3.8 3 3.9 -10 180 l -7.6 2.2 0 -8 l 7.6 2.2 0 -8",
        "a -3 3 4 60 270 a 3 4 5 -90 150 l -3 -1 3 -1 l -4 -4 -5 -9 l 0 -4 -1 -9 l 4 -4 3 -9",
        "c 0 0 7",
        "a 0 0 8.5 60 300 a 7.4 0 8 113 247",
        "a -13 0 9 -50 50 a -7 0 9 -50 50 a -1 0 9 -50 50",
        "a 0 -1 8 0 180 l -8 -1 8 -1 l -6 -4 6 -4 l -4 -7 4 -7",
        "l 3 9 -5 -1 l -5 -1 5 1 l 5 1 -3 -9",
        "f 0 0 5 c 0 0 9",
        "r -8 -8 8 8 l -2 8 -8 2 l 6 8 -8 -6",
        "c 0 0 5.4 l -10 -4 10 4",
        "a -1 0 7 60 300 a 5.1 0 6.6 113 247 d 6 6 1.2 d 7 -4 1.2",
        "f 0 0 8.5 d 0 0 2.2",
        "f 0 2 6 l -9 -8 9 -8",
        "c -4 3 4.4 c 4 3 4.4 c 0 -4 4.4",
        "c 0 0 8.5 l 0 -8.5 0 8.5 d 4 0 2.6",
        "r -9 -7 9 7 c -3 2 2.2 l -9 -6 3 2 l 3 2 9 -4",
        "f 0 2 7 l 0 -4 0 -9",
        "r -9 -7 9 4 l -9 4 -9 8 l -9 8 -3 8 l -3 8 0 4",
        "d 0 0 4 c 0 0 6.6 l -10 0 -6.6 0 l 6.6 0 10 0",
        "a 0 0 8.5 0 200 a 0 0 5 180 400 d 0 0 1.8",
        "a -6 1 3 0 180 a 0 1 3 180 360 a 6 1 3 0 180 a -6 -5 3 0 180 a 0 -5 3 180 360 a 6 -5 3 0 180",
        "l -4 6 -9 0 l -9 0 -4 -6 l 4 6 9 0 l 9 0 4 -6 l 2 8 -2 -8",
        "a 0 -3 6 160 380 l -5.6 -1 1 9 l 1 9 5.6 -1 c 0 -4.4 2.2",
        "r -8.5 -8.5 8.5 8.5 r -3.6 -3.6 3.6 3.6 l -8.5 -8.5 -3.6 -3.6 l 8.5 8.5 3.6 3.6 l -8.5 8.5 -3.6 3.6 l 8.5 -8.5 3.6 -3.6",
        "a 0 1 7.6 0 180 l -7.6 1 -7.6 -9 l 7.6 1 7.6 -9 a 0 0 3.6 0 180 l -3.6 0 -3.6 -9 l 3.6 0 3.6 -9",
        "c 0 0 8.5 c 0 0 5.6 d 0 0 1.8",
        "l -3 9 3 9 l -3 9 -2 4 l 3 9 2 4 a 0 -2 6.4 110 250 a 0 -2 6.4 -70 70 l -2.4 -8.4 2.4 -8.4",
        "l -8 -6 8 -6 l -8 -6 0 8 l 8 -6 0 8 l -10 1 -4 1",
        "l -5 9 -7 3 l 0 5 -2 -1 l 6 9 4 3 l -4 -2 -6 -8 l 5 -2 3 -8",
        "f -1 3 6 a 0 -14 9 50 130",
        "a 0 0 8.5 20 160 a 0 0 8.5 200 340 d 0 0 3.6",
        "c 0 -2 6.4 l -5 2 -7 9 l 5 2 7 9 d -2.5 -1 1.2 d 2.5 -1 1.2",
        "a -4.5 3 4.5 0 180 a 4.5 3 4.5 180 360 a -4.5 -4 4.5 0 180 a 4.5 -4 4.5 180 360",
        "l 0 10 2 2 l 2 2 10 0 l 10 0 2 -2 l 2 -2 0 -10 l 0 -10 -2 -2 l -2 -2 -10 0 l -10 0 -2 2 l -2 2 0 10",
        "c 0 3 6.5 a 0 3 3.6 20 330 a 1 3 1.4 180 400 l 0 -3.5 0 -10",
   };

    void drawIcon(CCDrawNode* n, char const* code, ccColor4F c, float k, float line) {
        std::istringstream in(code);
        char what;
        auto num = [&] { float v = 0.f; in >> v; return v * k; };
        auto arc = [&](CCPoint m, float r, float from, float to) {
            int parts = std::max(4, static_cast<int>(std::abs(to - from) / 24.f));
            CCPoint last = m + CCPoint(std::cos(from * 0.01745329f) * r, std::sin(from * 0.01745329f) * r);
            for (int i = 1; i <= parts; ++i) {
                float a = (from + (to - from) * static_cast<float>(i) / static_cast<float>(parts)) * 0.01745329f;
                CCPoint p = m + CCPoint(std::cos(a) * r, std::sin(a) * r);
                n->drawSegment(last, p, line, c);
                last = p;
            }
        };
        while (in >> what) {
            float x = num(), y = num();
            CCPoint at(x, y);
            if (what == 'l') {
                float x2 = num(), y2 = num();
                n->drawSegment(at, CCPoint(x2, y2), line, c);
            }
            else if (what == 'r') {
                float x2 = num(), y2 = num();
                CCPoint p[4] = { at, CCPoint(x2, y), CCPoint(x2, y2), CCPoint(x, y2) };
                for (int i = 0; i < 4; ++i) n->drawSegment(p[i], p[(i + 1) % 4], line, c);
            }
            else if (what == 'c') arc(at, num(), 0.f, 360.f);
            else if (what == 'd') {
                float r = num();
                CCPoint p[8];
                for (int i = 0; i < 8; ++i) p[i] = at + CCPoint(std::cos(0.7853982f * i) * r, std::sin(0.7853982f * i) * r);
                n->drawPolygon(p, 8, c, 0.f, { 0.f, 0.f, 0.f, 0.f });
            }
            else if (what == 'a') {
                float r = num(), from = 0.f, to = 0.f;
                in >> from >> to;
                arc(at, r, from, to);
            }
            else if (what == 'h' || what == 's') {
                float r = num();
                int points = what == 'h' ? 6 : 10;
                CCPoint last;
                for (int i = 0; i <= points; ++i) {
                    float a = 1.5707963f + 6.2831853f * static_cast<float>(i) / static_cast<float>(points), q = what == 's' && i % 2 ? r * 0.45f : r;
                    CCPoint p = at + CCPoint(std::cos(a) * q, std::sin(a) * q);
                    if (i) n->drawSegment(last, p, line, c);
                    last = p;
                }
            }
            else if (what == 'f') {
                float r = num();
                for (int i = 0; i < 5; ++i) {
                    float a = 1.5707963f + 1.2566371f * static_cast<float>(i);
                    arc(at + CCPoint(std::cos(a) * r * 0.56f, std::sin(a) * r * 0.56f), r * 0.44f, a * 57.29578f - 125.f, a * 57.29578f + 125.f);
                }
            }
            else break;
        }
    }

    void cutShape(CCPoint (&p)[6]) {
        p[0] = CCPoint(CUT, CARD_H);
        p[1] = CCPoint(CARD_W, CARD_H);
        p[2] = CCPoint(CARD_W, CUT);
        p[3] = CCPoint(CARD_W - CUT, 0.f);
        p[4] = CCPoint(0.f, 0.f);
        p[5] = CCPoint(0.f, CARD_H - CUT);
    }
}

// one theme: its picture in a cut frame, turned in perspective
struct ThemeRing::Card : public CCNode {
    int theme = 0;
    float turned = 0.f, focus = -1.f;
    CCClippingNode* clip = nullptr;
    CCLayerColor* veil = nullptr;
    CCDrawNode* edge = nullptr;
    CCLabelBMFont* label = nullptr;
    bool full = false;

    static Card* create(int index) {
        auto* c = new Card();
        c->init();
        c->autorelease();
        c->theme = index;
        c->setContentSize({ CARD_W, CARD_H });
        c->setAnchorPoint({ 0.5f, 0.5f });
        c->ignoreAnchorPointForPosition(false);
        CCPoint p[6];
        cutShape(p);
        auto* stencil = CCDrawNode::create();
        stencil->drawPolygon(p, 6, { 1.f, 1.f, 1.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f });
        c->clip = CCClippingNode::create(stencil);
        c->addChild(c->clip, 0);
        auto one = colourOf(index, { 92, 30, 96 }), two = colourOf(index, { 16, 6, 26 });
        auto* back = CCLayerGradient::create(ccc4(one.r, one.g, one.b, 255), ccc4(two.r, two.g, two.b, 255));
        back->setContentSize({ CARD_W, CARD_H });
        c->clip->addChild(back, 0);
        c->veil = CCLayerColor::create(ccc4(8, 3, 14, 0), CARD_W, CARD_H);
        c->clip->addChild(c->veil, 5);
        c->label = CCLabelBMFont::create(STUDIO_THEMES[index].name, synca::fontDisplay());
        synca::fitLabel(c->label, CARD_W - 60.f, 40.f, 1.0f, 0.3f);
        c->label->setPosition({ CARD_W / 2.f, 34.f });
        c->addChild(c->label, 7);
        c->edge = CCDrawNode::create();
        c->addChild(c->edge, 6);
        return c;
    }

    void fill() {
        if (full) return;
        full = true;
        if (auto* thumb = synca::theme::makeThumbnail(theme, CARD_W, CARD_H, 0.1f)) {
            thumb->setPosition({ CARD_W / 2.f, CARD_H / 2.f });
            clip->addChild(thumb, 1);
        }
    }

    // f: 1 in the middle, 0 at the side
    void light(float f) {
        if (std::abs(f - focus) < 0.02f && (f > 0.f || focus == 0.f) && (f < 1.f || focus == 1.f)) return;
        focus = f;
        veil->setOpacity(static_cast<GLubyte>(150.f * (1.f - f)));
        label->setOpacity(static_cast<GLubyte>(255.f * std::clamp(1.f - f * 1.8f, 0.f, 1.f)));
        CCPoint p[6];
        cutShape(p);
        auto tint = colourOf(theme, { 255, 120, 214 });
        auto mix = [&](float k, float a) {
            return ccColor4F { (tint.r / 255.f * (1.f - k) + k) * a, (tint.g / 255.f * (1.f - k) + k) * a, (tint.b / 255.f * (1.f - k) + k) * a, a };
        };
        edge->clear();
        edge->setBlendFunc({ GL_ONE, GL_ONE_MINUS_SRC_ALPHA });
        for (int i = 0; i < 6; ++i) {
            auto a = p[i], b = p[(i + 1) % 6];
            if (f > 0.02f) {
                edge->drawSegment(a, b, 9.f, mix(0.2f, 0.07f * f));
                edge->drawSegment(a, b, 5.f, mix(0.4f, 0.13f * f));
                edge->drawSegment(a, b, 2.8f, mix(0.6f, 0.25f * f));
            }
            edge->drawSegment(a, b, 0.7f + 0.7f * f, mix(0.35f + 0.65f * f, 0.55f + 0.45f * f));
        }
    }

    void visit() override {
        if (!m_bVisible) return;
        kmGLPushMatrix();
        live::turnMatrix(this->getPosition(), 0.f, turned, 1.f);
        CCNode::visit();
        kmGLPopMatrix();
    }
};

ThemeRing* ThemeRing::create(float w, float h) {
    auto* r = new ThemeRing();
    if (!r->setup(w, h)) {
        delete r;
        return nullptr;
    }
    r->autorelease();
    return r;
}

ThemeRing::~ThemeRing() = default;

bool ThemeRing::setup(float w, float h) {
    if (!CCNode::init()) return false;
    m_w = w;
    m_h = h;
    m_k = std::clamp((h - 150.f) / 228.f, 0.5f, 1.32f);
    this->setContentSize({ w, h });
    this->ignoreAnchorPointForPosition(false);
    this->setAnchorPoint({ 0.5f, 0.5f });
    this->setID("theme-ring");
    m_pos = m_want = static_cast<float>(studio.themeIndex);
    if (std::chrono::duration<float>(std::chrono::steady_clock::now() - s_at).count() < 1.5f) {
        m_pos = s_pos;
        m_want = s_want;
    }
    // a dark floor, so the cards stand clear of the moving scene
    if (auto* shade = CCSprite::create("synca-dot-glow.png"_spr)) {
        shade->setColor({ 5, 2, 9 });
        shade->setOpacity(190);
        shade->setScaleX(w * 1.25f / std::max(1.f, shade->getContentSize().width));
        shade->setScaleY(h * 1.3f / std::max(1.f, shade->getContentSize().height));
        shade->setPosition({ w / 2.f, h * 0.45f });
        this->addChild(shade, -2);
    }
    m_stage = CCNode::create();
    this->addChild(m_stage, 1);
    m_cards.assign(COUNT, nullptr);

    m_name = CCLabelBMFont::create(" ", synca::fontTitle());
    m_name->setPosition({ w / 2.f, 106.f });
    this->addChild(m_name, 4);
    m_line = CCLabelBMFont::create(" ", synca::fontBody());
    m_line->setPosition({ w / 2.f, 73.f });
    this->addChild(m_line, 4);

    if (auto* bar = live::hexBar(w, 42.f, live::FADED)) {
        bar->setPosition({ w / 2.f, this->barY() });
        this->addChild(bar, 2);
    }
    float pitch = (w - 90.f) / static_cast<float>(COUNT);
    for (int i = 0; i < COUNT; ++i) {
        Icon icon;
        auto* n = CCDrawNode::create();
        n->setBlendFunc({ GL_ONE, GL_ONE_MINUS_SRC_ALPHA });
        auto c = colourOf(i, { 255, 150, 224 });
        drawIcon(n, ICONS[i], { c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f }, 0.72f, 0.62f);
        icon.node = n;
        icon.x = 45.f + pitch * (static_cast<float>(i) + 0.5f);
        n->setPosition({ icon.x, this->barY() });
        this->addChild(n, 5);
        m_icons.push_back(icon);
    }
    m_lit = CCNode::create();
    if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
        glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        glow->setColor(themeColor({ 255, 80, 196 }));
        glow->setScale(54.f / std::max(1.f, glow->getContentSize().width));
        m_lit->addChild(glow);
    }
    if (auto* ring = live::hexLine(32.f, 1.5f)) {
        ring->setRotation(90.f);
        ring->runAction(CCRepeatForever::create(CCRotateBy::create(14.f, 360.f)));
        m_lit->addChild(ring, 1);
    }
    this->addChild(m_lit, 3);
    m_litX = m_icons[static_cast<size_t>(wrap(static_cast<int>(std::lround(m_pos))))].x;
    this->place(0.f);
    this->scheduleUpdate();
    return true;
}

void ThemeRing::caption(int theme) {
    if (theme == m_shown) return;
    m_shown = theme;
    auto const& t = STUDIO_THEMES[theme];
    m_name->setString(t.name);
    synca::fitLabel(m_name, 620.f, 46.f, 1.7f, 0.4f, false);
    auto c = colourOf(theme, { 255, 196, 240 });
    m_name->setColor({ static_cast<GLubyte>((c.r + 255) / 2), static_cast<GLubyte>((c.g + 255) / 2), static_cast<GLubyte>((c.b + 255) / 2) });
    m_line->setString(fmt::format("{}   {} / {}", synca::trText(t.blurb), theme + 1, COUNT).c_str());
    synca::fitLabel(m_line, 640.f, 24.f, 1.45f, 0.5f, false);
    m_line->setColor(themeColor({ 236, 208, 244 }));
    if (motion::on(motion::settings.transitions)) {
        for (auto* l : { m_name, m_line }) {
            l->stopAllActions();
            l->setOpacity(60);
            l->runAction(CCFadeTo::create(motion::dur(0.22f), 255));
        }
    }
}

void ThemeRing::place(float dt) {
    CCPoint mouse(-5000.f, -5000.f);
#ifdef GEODE_IS_WINDOWS
    if (m_enabled) mouse = this->convertToNodeSpace(geode::cocos::getMousePos());
#endif
    // the cards: made one a frame, the nearest first
    int middle = static_cast<int>(std::lround(m_pos));
    bool made = false;
    for (int step = 0; step <= 4; ++step) for (int side = 0; side < (step ? 2 : 1); ++side) {
        int i = wrap(middle + (side ? -step : step));
        auto*& c = m_cards[static_cast<size_t>(i)];
        if (!c) {
            c = Card::create(i);
            m_stage->addChild(c);
        }
        if (!c->full && !made) {
            c->fill();
            made = true;
        }
    }
    float cy = m_h - 6.f - CARD_H * m_k / 2.f;
    for (auto* c : m_cards) {
        if (!c) continue;
        float d = apart(static_cast<float>(c->theme), m_pos), off = std::abs(d), sign = d < 0.f ? -1.f : 1.f;
        bool seen = off < 4.2f;
        c->setVisible(seen);
        if (!seen) continue;
        float one = std::min(off, 1.f), more = std::max(0.f, off - 1.f);
        one = one * one * (3.f - 2.f * one);
        float x = sign * (298.f * one + 112.f * more - 7.f * more * more);
        float s = 1.f - 0.18f * one - 0.115f * more;
        c->setPosition({ m_w / 2.f + x * (0.55f + 0.45f * m_k), cy - 5.f * more });
        c->setScale(std::max(0.2f, s) * m_k);
        c->turned = sign * (50.f * one + 4.f * more);
        c->light(std::clamp(1.f - off, 0.f, 1.f));
        c->veil->setOpacity(static_cast<GLubyte>(std::min(235.f, 120.f * one + 46.f * more)));
        c->setZOrder(100 - static_cast<int>(off * 10.f));
        if (off > 3.2f) c->label->setOpacity(0);
    }
    // the bar: the icons under the mouse swell like a wave, the ring glides to the chosen one
    bool over = mouse.x > 20.f && mouse.x < m_w - 20.f && std::abs(mouse.y - this->barY()) < 24.f;
    int chosen = wrap(static_cast<int>(std::lround(m_want)));
    m_hover = over ? this->iconAt(mouse) : -1;
    float ease = 1.f - std::exp(-dt * 14.f);
    for (int i = 0; i < COUNT; ++i) {
        auto& icon = m_icons[static_cast<size_t>(i)];
        float want = over ? std::exp(-std::pow((mouse.x - icon.x) / 30.f, 2.f)) : 0.f;
        if (i == chosen) want = std::max(want, 0.45f);
        icon.swell += (want - icon.swell) * (dt > 0.f ? ease : 1.f);
        icon.node->setScale(1.f + 0.75f * icon.swell);
        icon.node->setPositionY(this->barY() + 5.f * (i == chosen ? 0.f : icon.swell));
    }
    m_litX += (m_icons[static_cast<size_t>(chosen)].x - m_litX) * (dt > 0.f ? ease : 1.f);
    m_lit->setPosition({ m_litX, this->barY() });
    this->caption(m_hover >= 0 ? m_hover : chosen);   // (the name of the icon the mouse is on)
}

void ThemeRing::update(float dt) {
    dt = std::min(dt, 0.05f);
    if (!m_held && std::abs(m_speed) > 0.6f) {
        m_want += m_speed * dt;
        m_speed *= std::exp(-dt * 4.2f);
        if (std::abs(m_speed) <= 0.6f) {
            m_speed = 0.f;
            m_want = std::round(m_want);
        }
    }
    bool still = motion::settings.quality < 1;
    m_pos += (m_want - m_pos) * (still ? 1.f : 1.f - std::exp(-dt * (m_held ? 30.f : 9.f)));
    if (std::abs(m_pos - m_want) < 0.0005f) m_pos = m_want;
    if (!m_held && m_speed == 0.f && m_pos == m_want && std::abs(m_pos) > COUNT) {   // (the number stays small)
        m_pos = m_want = static_cast<float>(wrap(static_cast<int>(std::lround(m_pos))));
    }
    s_pos = m_pos;
    s_want = m_want;
    s_at = std::chrono::steady_clock::now();
    this->place(dt);
}

void ThemeRing::turn(int by) {
    m_speed = 0.f;
    m_want = std::round(m_want) + static_cast<float>(by);
    playUiSound("synca-ui-tick.wav");
}

void ThemeRing::setEnabled(bool on) {
    m_enabled = on;
    if (!on) m_held = false;
}

int ThemeRing::iconAt(CCPoint const& p) const {
    if (std::abs(p.y - this->barY()) > 24.f) return -1;
    int best = -1;
    float least = 14.f;
    for (int i = 0; i < COUNT; ++i) {
        float d = std::abs(p.x - m_icons[static_cast<size_t>(i)].x);
        if (d < least) {
            least = d;
            best = i;
        }
    }
    return best;
}

int ThemeRing::cardAt(CCPoint const& p) const {
    int best = -1, top = -1;
    for (auto* c : m_cards) {
        if (!c || !c->isVisible()) continue;
        float w = CARD_W * c->getScale() * std::cos(c->turned * 0.01745329f) / 2.f, h = CARD_H * c->getScale() / 2.f;
        auto at = c->getPosition();
        if (std::abs(p.x - at.x) > w || std::abs(p.y - at.y) > h || c->getZOrder() <= top) continue;
        top = c->getZOrder();
        best = c->theme;
    }
    return best;
}

void ThemeRing::choose(int theme, CCPoint const& world) {
    m_speed = 0.f;
    m_want = std::round(m_want);
    m_want += apart(static_cast<float>(theme), m_want);
    s_pos = m_pos;
    s_want = m_want;
    s_at = std::chrono::steady_clock::now();
    if (theme == studio.themeIndex) {
        auto again = m_again;
        if (again && std::abs(m_pos - m_want) < 0.3f) again();
        return;
    }
    auto pick = m_pick;
    if (pick) pick(theme, world);
}

bool ThemeRing::ccTouchBegan(CCTouch* touch, CCEvent*) {
    if (!m_enabled || !geode::cocos::nodeIsVisible(this)) return false;
    auto p = this->convertToNodeSpace(touch->getLocation());
    if (p.x < 0.f || p.x > m_w || p.y < 0.f || p.y > m_h) return false;
    // (the arrows beside the name stay buttons)
    if (this->iconAt(p) < 0 && this->cardAt(p) < 0) return false;
    m_held = true;
    m_dragged = false;
    m_startX = m_lastX = p.x;
    m_grab = m_want;
    m_speed = 0.f;
    m_lastMove = std::chrono::steady_clock::now();
    return true;
}

void ThemeRing::ccTouchMoved(CCTouch* touch, CCEvent*) {
    if (!m_held) return;
    auto p = this->convertToNodeSpace(touch->getLocation());
    if (!m_dragged && std::abs(p.x - m_startX) < 7.f) return;
    m_dragged = true;
    m_want = m_grab - (p.x - m_startX) / 210.f;
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - m_lastMove).count();
    if (dt > 0.001f) {
        m_speed = m_speed * 0.6f + (m_lastX - p.x) / 210.f / dt * 0.4f;
        m_lastX = p.x;
        m_lastMove = now;
    }
}

void ThemeRing::ccTouchEnded(CCTouch* touch, CCEvent*) {
    if (!m_held) return;
    m_held = false;
    if (m_dragged) {
        float still = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_lastMove).count();
        m_speed = still < 0.09f ? std::clamp(m_speed, -16.f, 16.f) : 0.f;
        if (std::abs(m_speed) <= 0.6f) {
            m_speed = 0.f;
            m_want = std::round(m_want);
        }
        return;
    }
    auto p = this->convertToNodeSpace(touch->getLocation());
    int hit = this->iconAt(p);
    if (hit < 0) hit = this->cardAt(p);
    if (hit >= 0) this->choose(hit, touch->getLocation());
}

void ThemeRing::ccTouchCancelled(CCTouch*, CCEvent*) {
    m_held = false;
    m_speed = 0.f;
    m_want = std::round(m_want);
}

void ThemeRing::onEnter() {
    CCNode::onEnter();
    CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority, true);
}

void ThemeRing::onExit() {
    CCNode::onExit();
    CCTouchDispatcher::get()->removeDelegate(this);
}

}