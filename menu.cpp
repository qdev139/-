#include "macro_guide.hpp"
#include "macro_window.hpp"
#include "ui_motion.hpp"
#include "ui_number.hpp"
#include "ui_scroll.hpp"
#include "render.hpp"
#include "macro_session.hpp"
#include <Geode/ui/GeodeUI.hpp>
#include "features.hpp"
#include "clicksync.hpp"
#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#endif
#include "synca.hpp"
#include "spam2.hpp"
#include "theme_view.hpp"
#include "ui_kit.hpp"
#include "ui_art.hpp"
#include <set>
#include "help_text.hpp"
#include "site_fx.hpp"

#if __has_include(<Geode/ui/Scrollbar.hpp>)
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/utils/file.hpp>
#define SYNCA_HAS_SCROLLBAR 1
#else
#define SYNCA_HAS_SCROLLBAR 0
#endif

namespace synca {

constexpr char const* JUMP_LABELS[] = {
    "Cube delay",
    "Ship delay",
    "Ball delay",
    "UFO delay",
    "Wave delay",
    "Robot delay",
    "Spider delay",
    "Swing delay",
    "Safe / balanced / aggressive presets",
    "Yellow orb ticks",
    "Pink orb ticks",
    "Blue orb ticks",
    "Red orb ticks",
    "Black orb ticks",
    "Green orb ticks",
    "Spider orb ticks",
    "Dash orb ticks",
    "Link orb values",
    "Wave release window",
    "Robot release window",
    "Dash release window",
    "Keybind: buffer on / off",
    "Keybind: panic",
    "Keybind: change stage",
    "Keybind: open menu",
    "Keybind: path view",
    "Keybind: console",
    "Keybind: copy log",
    "Keybind: forget level",
    "Keybind: wave direct input",
    "Path view / predicted route",
    "Path horizon",
    "Alternate assist",
    "USKC wave preset",
    "Max correction",
    "Rhythm samples",
    "Timing tolerance",
    "Safety margin",
    "Burst gap cutoff",
    "Wave look",
    "Minimum gain",
    "Alternate path length",
    "Path refresh",
    "Gap centering (straight fly, 1-block gaps)",
    "Progress stage bands",
    "Auto switch by level percent",
    "Colour theme",
    "HUD position / layout",
    "Presets (save / load)",
    "Click bias early late",
    "Orb margin",
    "Orb confidence dot",
    "Swing look-ahead",
    "Adaptive buffer",
    "Performance guard"
};
constexpr int JUMP_TABS[] = { 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 5, 5, 5, 5, 5, 5, 5, 5, 5, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 8 };
constexpr int JUMP_COUNT = static_cast<int>(sizeof(JUMP_TABS) / sizeof(JUMP_TABS[0]));

// A soft fade at the top and bottom of a scrolling list. The list itself is cut off hard at its edges, so thin bands of the panel's own colour
// are laid over those edges, strongest right at the edge: rows melt away instead of being sliced in half. A side only fades while the list
// really continues there (scrolled to the very top there is no fade at the top), and the fade grows as the list moves away from that end.
class ScrollEdgeFade : public CCNode {
    static constexpr int BANDS = 12;
    static constexpr float RAMP = 30.f;
    ScrollLayer* m_target = nullptr;
    std::vector<CCLayerColor*> m_top;
    std::vector<CCLayerColor*> m_bottom;
    std::array<float, BANDS> m_cover {};
    float m_lastTop = -1.f;
    float m_lastBottom = -1.f;

    // What the glass panel looks like at a height of the window: the website's page gradient (laid over the game at 64%), the dark glass over
    // that, and the glass's white veil. Only needs to be close: the fade is a gradient from this colour to nothing.
    static ccColor3B backdropAt(float yFromTop, float windowHeight) {
        struct Stop { float at, r, g, b; };
        static constexpr Stop STOPS[6] = { { 0.00f, 217, 28, 142 }, { 0.09f, 138, 16, 96 }, { 0.22f, 74, 11, 58 }, { 0.38f, 36, 5, 32 },
            { 0.58f, 14, 2, 16 }, { 1.00f, 10, 2, 12 } };
        float t = std::clamp(yFromTop / std::max(1.f, windowHeight), 0.f, 1.f);
        int s = 0;
        while (s < 4 && t > STOPS[s + 1].at) ++s;
        float u = std::clamp((t - STOPS[s].at) / (STOPS[s + 1].at - STOPS[s].at), 0.f, 1.f);
        float site[3] = { STOPS[s].r + (STOPS[s + 1].r - STOPS[s].r) * u, STOPS[s].g + (STOPS[s + 1].g - STOPS[s].g) * u,
            STOPS[s].b + (STOPS[s + 1].b - STOPS[s].b) * u };
        float panelT = std::clamp((yFromTop - 16.f) / std::max(1.f, windowHeight - 32.f), 0.f, 1.f);
        ccColor3B glassTop = themeColor({ 24, 3, 20 });
        ccColor3B glassBottom = themeColor({ 18, 2, 14 });
        float glass[3] = { glassTop.r + (glassBottom.r - glassTop.r) * panelT, glassTop.g + (glassBottom.g - glassTop.g) * panelT,
            glassTop.b + (glassBottom.b - glassTop.b) * panelT };
        float glassAlpha = 0.80f + (0.58f - 0.80f) * panelT;
        float veil = 0.085f + (0.025f - 0.085f) * panelT;
        // the soft pink glows that drift behind the panel add a little light on average
        float lift[3] = { 0.f, 0.f, 0.f };
        if (studio.fxLevel >= 1) { lift[0] = 7.f; lift[1] = 2.f; lift[2] = 6.f; }
        GLubyte out[3];
        for (int k = 0; k < 3; ++k) {
            float behind = site[k] * 0.64f + 24.f * 0.36f;
            float withGlass = glass[k] * glassAlpha + behind * (1.f - glassAlpha);
            float withVeil = 255.f * veil + withGlass * (1.f - veil);
            out[k] = static_cast<GLubyte>(std::clamp(withVeil + lift[k], 0.f, 255.f));
        }
        return { out[0], out[1], out[2] };
    }

    void paint(std::vector<CCLayerColor*> const& bands, float strength) {
        for (int i = 0; i < BANDS && i < static_cast<int>(bands.size()); ++i) {
            bands[i]->setOpacity(static_cast<GLubyte>(std::clamp(m_cover[i] * strength, 0.f, 1.f) * 255.f + 0.5f));
        }
    }

public:
    static ScrollEdgeFade* create(ScrollLayer* target, float viewTopFromTop, float windowHeight) {
        auto* ret = new ScrollEdgeFade();
        if (ret->init(target, viewTopFromTop, windowHeight)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init(ScrollLayer* target, float viewTopFromTop, float windowHeight) {
        if (!CCNode::init() || !target) return false;
        m_target = target;
        CCSize size = target->getContentSize();
        this->setContentSize(size);
        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({ 0.5f, 0.5f });
        this->setPosition(target->getPosition());
        float bandHeight = RAMP / static_cast<float>(BANDS);
        for (int i = 0; i < BANDS; ++i) {
            float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(BANDS);   // 0 at the edge, 1 where the fade ends
            float smooth = u * u * (3.f - 2.f * u);
            m_cover[i] = 0.97f * (1.f - smooth);
            ccColor3B topColor = backdropAt(viewTopFromTop + (static_cast<float>(i) + 0.5f) * bandHeight, windowHeight);
            auto* top = CCLayerColor::create(ccc4(topColor.r, topColor.g, topColor.b, 255), size.width, bandHeight + 0.6f);
            top->setPosition({ 0.f, size.height - (static_cast<float>(i) + 1.f) * bandHeight - 0.3f });
            top->setOpacity(0);
            this->addChild(top);
            m_top.push_back(top);
            ccColor3B bottomColor = backdropAt(viewTopFromTop + size.height - (static_cast<float>(i) + 0.5f) * bandHeight, windowHeight);
            auto* bottom = CCLayerColor::create(ccc4(bottomColor.r, bottomColor.g, bottomColor.b, 255), size.width, bandHeight + 0.6f);
            bottom->setPosition({ 0.f, static_cast<float>(i) * bandHeight - 0.3f });
            bottom->setOpacity(0);
            this->addChild(bottom);
            m_bottom.push_back(bottom);
        }
        this->scheduleUpdate();
        return true;
    }

    void update(float) override {
        bool shown = m_target && m_target->isVisible();
        this->setVisible(shown);
        if (!shown) return;
        this->setPosition(m_target->getPosition());
        auto* content = m_target->m_contentLayer;
        float viewHeight = m_target->getContentHeight();
        float contentHeight = content->getContentHeight();
        float position = content->getPositionY();
        // how much of the list is out of sight above the top edge and under the bottom edge
        float above = std::max(0.f, contentHeight + position - viewHeight);
        float below = std::max(0.f, -position);
        float topStrength = std::clamp(above / RAMP, 0.f, 1.f);
        float bottomStrength = std::clamp(below / RAMP, 0.f, 1.f);
        if (std::abs(topStrength - m_lastTop) > 0.004f) {
            m_lastTop = topStrength;
            paint(m_top, topStrength);
        }
        if (std::abs(bottomStrength - m_lastBottom) > 0.004f) {
            m_lastBottom = bottomStrength;
            paint(m_bottom, bottomStrength);
        }
    }
};

// v1.66.1: a menu inside a scrolling list takes a click only where the list shows it (an item scrolled out of view, under the logo or the
// title, took clicks before: clicking the logo opened a tab)
struct ClipMenu : public CCMenu {
    CCNode* m_clip = nullptr;
    static ClipMenu* make(CCNode* clip) {
        auto* m = new ClipMenu();
        if (!m->init()) {
            delete m;
            return nullptr;
        }
        m->autorelease();
        m->m_clip = clip;
        return m;
    }
    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        if (m_clip && m_clip->getParent()) {
            auto rect = synca::theme::screenRect(m_clip);
            if (!rect.containsPoint(touch->getLocation())) return false;
        }
        return CCMenu::ccTouchBegan(touch, event);
    }
};
// v1.72.2 THE SPOTLIGHT TUTORIAL: the screen dims except the element being explained (it follows that element's real bounds every frame,
// gliding from one to the next), a glowing frame breathes round it, a card next to it explains it; Back / Next / Skip and the step
// count. Skip or Finish closes it at once and leaves nothing dimmed; the steps come from the menu (their target and the tab to show)
bool inkTheme() {
    auto c = themeColor({ 235, 245, 250 });
    return 0.30f * c.r + 0.59f * c.g + 0.11f * c.b < 128.f;
}

class SyncaTutorial : public CCLayer {
public:
    struct Step {
        std::function<void()> prepare;            // e.g. open the tab first
        std::function<bool(CCRect&)> target;      // the element's world rect; false = no target (a card in the middle)
        std::string title, text;
    };

private:
    // v1.80.0 ONE CARD, SMOOTH STEPS: the card is built once and stays; a step change slides the old title and text out and the new ones in,
    // the page dot glides, Back fades in or out, the card glides to its new place, the spotlight's neon outline glides to the next element
    // and a curved arrow from the card points at it. Opening and closing fade and scale (nothing pops).
    static constexpr float W = 320.f, H = 160.f, PIC_W = 84.f, TX = 12.f + PIC_W + 12.f;
    std::vector<Step> m_steps;
    int m_index = 0;
    CCLayerColor* m_shade[4] {};
    CCLayerColor* m_edge[4] {};                              // the old straight edges, only when the frame art is missing
    cocos2d::extension::CCScale9Sprite* m_ring = nullptr;    // the spotlight's neon outline (the kit frame)
    float m_ringK = 1.f;   // its texture's points per picture pixel
    CCRect m_hole, m_want;
    bool m_haveHole = false;
    float m_holeShow = 0.f;
    float m_shadeK = 0.f;
    bool m_closing = false;
    CCNode* m_card = nullptr;
    CCNode* m_content = nullptr;
    CCLabelBMFont* m_stepLabel = nullptr;
    CCLabelBMFont* m_nextLabel = nullptr;
    CCMenuItemSpriteExtra* m_back = nullptr;
    CCMenuItemSpriteExtra* m_prevSmall = nullptr;
    CCNode* m_dotOn = nullptr;
    std::vector<float> m_dotX;
    CCSprite* m_arrow = nullptr;
    float m_arrowShow = 0.f;
    CCMenu* m_menu = nullptr;
    float m_t = 0.f;
    float m_scale = 1.f;
    std::function<void(bool)> m_done;

    // every picture and label under a node fades (CCFadeTo does not reach children by itself)
    static void fadeTree(CCNode* node, GLubyte to, float seconds, float delay = 0.f) {
        if (!node) return;
        if (typeinfo_cast<CCRGBAProtocol*>(node)) {
            node->runAction(CCSequence::create(CCDelayTime::create(delay), CCFadeTo::create(seconds, to), nullptr));
        }
        if (auto* kids = node->getChildren())
            for (auto* c : CCArrayExt<CCNode*>(kids)) fadeTree(c, to, seconds, delay);
    }
    static void setTreeOpacity(CCNode* node, GLubyte to) {
        if (!node) return;
        if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(node)) rgba->setOpacity(to);
        if (auto* kids = node->getChildren())
            for (auto* c : CCArrayExt<CCNode*>(kids)) setTreeOpacity(c, to);
    }

public:
    std::function<bool()> m_alive;   // false = the menu it explains is gone: the tutorial closes (and shows again next time)
    static SyncaTutorial* create(std::vector<Step> steps, std::function<void(bool)> done) {
        auto* t = new SyncaTutorial();
        if (!t->init()) {
            delete t;
            return nullptr;
        }
        t->autorelease();
        t->m_steps = std::move(steps);
        t->m_done = std::move(done);
        t->setID("synca-tutorial");
        for (int i = 0; i < 4; ++i) {
            t->m_shade[i] = CCLayerColor::create(ccc4(8, 2, 14, 0), 1.f, 1.f);
            t->addChild(t->m_shade[i], 0);
        }
        t->m_ring = synca::artNine(synca::kit::fxArt("fxart-kit-frame.png"), 120.f, 120.f, 120.f, 120.f, 1.f, t->m_ringK);   // v1.81.2 pixels
        if (t->m_ring) {
            if (t->m_ring->_scale9Image) t->m_ring->_scale9Image->setBlendFunc({ GL_ONE, GL_ONE });
            t->m_ring->setOpacity(0);
            t->addChild(t->m_ring, 1);
        }
        else {
            for (int i = 0; i < 4; ++i) {
                t->m_edge[i] = CCLayerColor::create(ccc4(255, 140, 230, 230), 1.f, 1.f);
                t->m_edge[i]->setVisible(false);
                t->addChild(t->m_edge[i], 1);
            }
        }
        t->setTouchEnabled(true);
        t->setKeypadEnabled(true);
        t->scheduleUpdate();
        return t;
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, -100000, true);   // above everything of the menu (its menus sit far below -600)
    }
    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (m_closing) return false;   // closing: clicks go through at once
        if (m_menu) {
            for (auto* item : CCArrayExt<CCMenuItem*>(m_menu->getChildren())) {
                if (!item->isEnabled() || !geode::cocos::nodeIsVisible(item)) continue;
                auto p = item->convertToNodeSpace(touch->getLocation());
                auto s = item->getContentSize();
                if (p.x >= 0 && p.y >= 0 && p.x <= s.width && p.y <= s.height) {
                    item->activate();
                    return true;
                }
            }
        }
        return true;   // the rest is blocked while the tutorial shows
    }
    void keyBackClicked() override { finish(false); }

    void onEnter() override {
        CCLayer::onEnter();
        if (!m_card) buildCard();
        show(0, false);
    }

    // a glass button of the card: its label (and a chevron before or after it)
    CCMenuItemSpriteExtra* cardButton(char const* name, float w, float h, bool primary, int chevron, CCLabelBMFont** labelOut, std::function<void()> fn) {
        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        if (auto* p = synca::gelPanel(w, h, primary ? ccc4(255, 60, 180, 255) : ccc4(76, 28, 90, 255), h / 2.f, false)) {
            p->setPosition({ w / 2.f, h / 2.f });
            body->addChild(p);
        }
        float textW = w - 10.f - (chevron ? 9.f : 0.f), textX = w / 2.f + (chevron > 0 ? -4.f : chevron < 0 ? 4.f : 0.f);
        if (name && *name) {
            auto* l = synca::trLabel(name, synca::fontDisplay());
            synca::fitLabel(l, textW, h - 4.f, 0.36f, 0.16f);
            l->setPosition({ textX, h / 2.f + 0.5f });
            body->addChild(l, 1);
            if (labelOut) *labelOut = l;
        }
        if (chevron) {
            if (auto* c = synca::kit::artSprite("fxart-icon-chevron.png", 8.f)) {
                if (chevron < 0) c->setScaleX(-c->getScaleX());
                bool alone = !name || !*name;
                c->setPosition({ alone ? w / 2.f : (chevron > 0 ? w - 8.f : 8.f), h / 2.f });
                body->addChild(c, 1);
            }
        }
        auto* item = geode::cocos::CCMenuItemExt::createSpriteExtra(body, [fn](CCMenuItemSpriteExtra*) { fn(); });
        item->setUserFlag("synca-fx", true);
        m_menu->addChild(item);
        return item;
    }

    void buildCard() {
        auto win = CCDirector::get()->getWinSize();
        // the card takes about half the screen's width at most (the game's coordinates are small: 360 points were most of the screen)
        m_scale = std::clamp(win.width * 0.48f / W, 0.7f, 1.f);
        m_card = CCNode::create();
        m_card->setContentSize({ W, H });
        m_card->setAnchorPoint({ 0.5f, 0.5f });
        m_card->ignoreAnchorPointForPosition(false);
        if (auto* plate = synca::gelPanel(W, H, ccc4(60, 22, 70, 250), 16.f)) {
            plate->setPosition({ W / 2.f, H / 2.f });
            m_card->addChild(plate, 0);
        }
        synca::kit::liquidSheen(m_card, W, H, 16.f);
        synca::kit::kitFrame(m_card, W, H, 0, 7, 3.f, true);
        if (auto* pic = synca::kit::artSprite("fxart-tutorial-art.png", PIC_W)) {
            pic->setPosition({ 12.f + PIC_W / 2.f, H / 2.f - 4.f });
            m_card->addChild(pic, 1);
        }
        synca::kit::sakuraCorners(m_card, W, H, 84.f, synca::kit::CORNER_TL | synca::kit::CORNER_BR, 0.2f, 8);
        // the header: a flower, "Tutorial  n / N", the small < > and Skip at the right
        if (auto* fl = synca::kit::artSprite("fxart-flower.png", 18.f)) {
            fl->setPosition({ TX + 7.f, H - 17.f });
            m_card->addChild(fl, 2);
        }
        m_stepLabel = synca::trLabel("", synca::fontDisplay());
        m_stepLabel->setAnchorPoint({ 0.f, 0.5f });
        m_stepLabel->setColor({ 255, 200, 244 });
        m_stepLabel->setPosition({ TX + 19.f, H - 17.f });
        m_card->addChild(m_stepLabel, 2);
        m_menu = CCMenu::create();
        m_menu->setPosition({ 0.f, 0.f });
        m_card->addChild(m_menu, 4);
        Ref<SyncaTutorial> self = this;
        auto goBack = [self] {
            if (self->m_index > 0) self->show(self->m_index - 1, true);
        };
        auto goNext = [self] {
            if (self->m_index + 1 >= static_cast<int>(self->m_steps.size())) self->finish(true);
            else self->show(self->m_index + 1, true);
        };
        // v1.81.2: smaller, shorter buttons (the owner: too big)
        m_prevSmall = cardButton("", 18.f, 15.f, false, -1, nullptr, goBack);
        m_prevSmall->setPosition({ W - 85.f, H - 17.f });
        cardButton("", 18.f, 15.f, false, 1, nullptr, goNext)->setPosition({ W - 63.f, H - 17.f });
        cardButton("Skip", 38.f, 15.f, false, 0, nullptr, [self] { self->finish(false); })->setPosition({ W - 31.f, H - 17.f });
        // the bottom row: Back, the page dots, Next
        m_back = cardButton("Back", 48.f, 17.f, false, -1, nullptr, goBack);
        m_back->setPosition({ TX + 24.f, 18.f });
        cardButton("Next", 52.f, 17.f, true, 1, &m_nextLabel, goNext)->setPosition({ W - 38.f, 18.f });
        {
            int n = static_cast<int>(m_steps.size());
            float pitch = 9.f, cx = (TX + 48.f + W - 64.f) / 2.f, x0 = cx - (n - 1) * pitch / 2.f;
            m_dotX.clear();
            for (int i = 0; i < n; ++i) {
                m_dotX.push_back(x0 + i * pitch);
                if (auto* dot = synca::gelPanel(6.f, 6.f, ccc4(150, 110, 170, 255), 3.f, false)) {
                    dot->setPosition({ m_dotX.back(), 18.f });
                    m_card->addChild(dot, 2);
                }
            }
            m_dotOn = synca::gelPanel(14.f, 6.f, ccc4(255, 60, 180, 255), 3.f, false);
            if (m_dotOn) {
                m_dotOn->setPosition({ m_dotX.empty() ? W / 2.f : m_dotX[0], 18.f });
                m_card->addChild(m_dotOn, 3);
            }
        }
        this->addChild(m_card, 5);
        // the curved arrow that points from the card at the element
        if ((m_arrow = synca::kit::artSprite("fxart-curve-arrow.png", 34.f))) {
            m_arrow->setBlendFunc({ GL_ONE, GL_ONE });
            m_arrow->setOpacity(0);
            this->addChild(m_arrow, 6);
        }
        // it opens: grows a little and fades in
        bool anim = synca::motion::settings.quality > 0 && !synca::motion::settings.reduced;
        m_card->setScale(anim ? m_scale * 0.9f : m_scale);
        if (anim) {
            m_card->runAction(CCEaseBackOut::create(CCScaleTo::create(0.32f, m_scale)));
            setTreeOpacity(m_card, 0);
            fadeTree(m_card, 255, 0.25f);
        }
        m_card->setPosition({ win.width / 2.f, win.height / 2.f });
    }

    // the title and the text of a step, in a node that slides
    CCNode* makeContent(Step const& s) {
        auto* c = CCNode::create();
        auto* title = synca::trLabel(s.title, synca::fontTitle());
        synca::fitLabel(title, W - TX - 12.f, 22.f, 0.6f, 0.3f, false);
        title->setAnchorPoint({ 0.f, 0.5f });
        title->setPosition({ TX, H - 41.f });
        c->addChild(title, 2);
        // the kit's speech bubble: the text on its own glass
        float bw = W - 12.f - TX, top = H - 54.f, bottom = 34.f, bh = top - bottom;
        if (auto* bubble = synca::gelPanel(bw, bh, ccc4(40, 16, 58, 245), 10.f, false)) {
            bubble->setPosition({ TX + bw / 2.f, bottom + bh / 2.f });
            c->addChild(bubble, 1);
        }
        auto* text = synca::trLabel(s.text, synca::fontBody());
        // the text fits the bubble (smaller when a language needs more lines)
        // v1.81.2: starts bigger so a short text fills the bubble instead of one tiny line
        float tw = bw - 14.f, room = bh - 10.f, sc = 0.8f;
        for (int i = 0; i < 20; ++i) {
            text->setWidth(tw / sc);
            auto ts = text->getContentSize();
            if ((ts.height * sc <= room && ts.width * sc <= tw + 0.5f) || sc <= 0.3f) break;
            sc -= 0.03f;
        }
        text->setScale(sc);
        text->setAnchorPoint({ 0.f, 0.5f });
        text->setPosition({ TX + 7.f, bottom + bh / 2.f });
        c->addChild(text, 2);
        return c;
    }

    void show(int index, bool animate) {
        int old = m_index;
        m_index = std::clamp(index, 0, static_cast<int>(m_steps.size()) - 1);
        auto& s = m_steps[static_cast<size_t>(m_index)];
        if (s.prepare) s.prepare();
        if (!m_card) return;
        bool anim = animate && synca::motion::settings.quality > 0;
        bool slide = anim && !synca::motion::settings.reduced;
        int n = static_cast<int>(m_steps.size());
        bool last = m_index + 1 >= n;
        m_stepLabel->setString(fmt::format("{}  {} / {}", synca::trText("Tutorial"), m_index + 1, n).c_str());
        synca::fitLabel(m_stepLabel, W - TX - 116.f, 16.f, 0.42f, 0.22f, false);
        if (m_nextLabel) {
            m_nextLabel->setString(synca::trText(last ? "Finish" : "Next").c_str());
            synca::fitLabel(m_nextLabel, 52.f - 19.f, 13.f, 0.36f, 0.16f);
        }
        // Back and the small < only when there is a step before
        for (auto* b : { m_back, m_prevSmall }) {
            if (!b) continue;
            bool on = m_index > 0;
            b->setEnabled(on);
            b->stopAllActions();
            if (anim) fadeTree(b, on ? 255 : 0, 0.2f);
            else setTreeOpacity(b, on ? 255 : 0);
        }
        if (m_dotOn && m_index < static_cast<int>(m_dotX.size())) {
            m_dotOn->stopAllActions();
            CCPoint to { m_dotX[static_cast<size_t>(m_index)], 18.f };
            if (anim) m_dotOn->runAction(CCEaseExponentialOut::create(CCMoveTo::create(0.35f, to)));
            else m_dotOn->setPosition(to);
        }
        // the content: the old one slides away and fades, the new one comes in from the side it goes to
        auto* next = makeContent(s);
        m_card->addChild(next, 3);
        if (m_content) {
            auto* oldC = m_content;
            if (slide || anim) {
                float dir = m_index >= old ? 1.f : -1.f;
                if (slide) oldC->runAction(CCEaseSineIn::create(CCMoveBy::create(0.22f, { -26.f * dir, 0.f })));
                fadeTree(oldC, 0, 0.2f);
                oldC->runAction(CCSequence::create(CCDelayTime::create(0.24f), CCRemoveSelf::create(), nullptr));
                setTreeOpacity(next, 0);
                fadeTree(next, 255, 0.24f, 0.1f);
                if (slide) {
                    next->setPosition({ 26.f * dir, 0.f });
                    next->runAction(CCSequence::create(CCDelayTime::create(0.1f), CCEaseExponentialOut::create(CCMoveTo::create(0.4f, { 0.f, 0.f })), nullptr));
                }
            }
            else {
                oldC->removeFromParent();
            }
        }
        m_content = next;
    }

    // where the card goes: under the element when there is room, else above it, else beside it; always on screen. It glides there.
    void placeCard(float dt) {
        if (!m_card) return;
        auto win = CCDirector::get()->getWinSize();
        CCSize size { W * m_scale, H * m_scale };
        CCPoint at { win.width / 2.f, win.height / 2.f };
        if (m_haveHole) {
            float below = m_want.getMinY() - 16.f - size.height / 2.f;
            float above = m_want.getMaxY() + 16.f + size.height / 2.f;
            at.x = std::clamp(m_want.getMidX(), size.width / 2.f + 8.f, win.width - size.width / 2.f - 8.f);
            if (below - size.height / 2.f > 4.f) at.y = below;
            else if (above + size.height / 2.f < win.height - 4.f) at.y = above;
            else {
                at.y = std::clamp(m_want.getMidY(), size.height / 2.f + 8.f, win.height - size.height / 2.f - 8.f);
                at.x = m_want.getMaxX() + size.width / 2.f + 16.f < win.width ? m_want.getMaxX() + size.width / 2.f + 16.f : m_want.getMinX() - size.width / 2.f - 16.f;
            }
        }
        at.x = std::clamp(at.x, size.width / 2.f + 8.f, win.width - size.width / 2.f - 8.f);
        at.y = std::clamp(at.y, size.height / 2.f + 8.f, win.height - size.height / 2.f - 8.f);
        float k = 1.f - std::exp(-dt * 9.f);
        m_card->setPosition(m_card->getPosition() + (at - m_card->getPosition()) * k);
    }

    void update(float dt) override {
        m_t += dt;
        auto win = CCDirector::get()->getWinSize();
        auto ease = [dt](float& v, float to, float speed) { v += (to - v) * (1.f - std::exp(-dt * speed)); };
        if (m_closing) {
            ease(m_shadeK, 0.f, 12.f);
            ease(m_holeShow, 0.f, 12.f);
            ease(m_arrowShow, 0.f, 12.f);
        }
        else {
            if (m_alive && !m_alive()) {
                this->unscheduleUpdate();
                this->removeFromParentAndCleanup(true);
                return;
            }
            ease(m_shadeK, 1.f, 8.f);
        }
        auto& s = m_steps[static_cast<size_t>(m_index)];
        CCRect r;
        bool has = !m_closing && s.target && s.target(r);
        if (has) {
            r.origin = r.origin - CCPoint(6.f, 6.f);
            r.size = r.size + CCSize(12.f, 12.f);
            m_want = r;
        }
        else if (!m_closing) {
            m_want = CCRect(win.width / 2.f, win.height / 2.f, 0.f, 0.f);
        }
        if (!m_haveHole && has) m_hole = CCRect(m_want.getMidX(), m_want.getMidY(), 0.f, 0.f);   // a new spotlight opens from its middle
        if (!m_closing) m_haveHole = has;
        // the hole glides to its element
        float k = 1.f - std::exp(-dt * 10.f);
        m_hole.origin = m_hole.origin + (m_want.origin - m_hole.origin) * k;
        m_hole.size = CCSize(m_hole.size.width + (m_want.size.width - m_hole.size.width) * k, m_hole.size.height + (m_want.size.height - m_hole.size.height) * k);
        float x0 = m_hole.getMinX(), x1 = m_hole.getMaxX(), y0 = m_hole.getMinY(), y1 = m_hole.getMaxY();
        auto set = [](CCLayerColor* l, float x, float y, float w, float h) {
            l->setPosition({ x, y });
            l->setContentSize({ std::max(0.f, w), std::max(0.f, h) });
        };
        set(m_shade[0], 0.f, 0.f, win.width, y0);
        set(m_shade[1], 0.f, y1, win.width, win.height - y1);
        set(m_shade[2], 0.f, y0, x0, y1 - y0);
        set(m_shade[3], x1, y0, win.width - x1, y1 - y0);
        for (auto* l : m_shade) l->setOpacity(static_cast<GLubyte>(190.f * m_shadeK));
        ease(m_holeShow, has ? 1.f : 0.f, 8.f);
        float pulse = 0.75f + 0.25f * std::sin(m_t * 3.f);
        if (m_ring) {
            float hw = std::max(2.f, x1 - x0), hh = std::max(2.f, y1 - y0);
            float sc = std::clamp(std::min(hw, hh) / 154.f, 0.08f, 0.32f);
            m_ring->setScale(sc / m_ringK);
            m_ring->setContentSize({ (hw / sc + 88.f) * m_ringK, (hh / sc + 88.f) * m_ringK });
            m_ring->setPosition({ (x0 + x1) / 2.f, (y0 + y1) / 2.f });
            m_ring->setColor(themeColor({ 255, 190, 246 }));
            m_ring->setOpacity(static_cast<GLubyte>(255.f * m_holeShow * pulse));
            m_ring->setVisible(m_holeShow > 0.01f);
        }
        else {
            float t2 = 2.f;
            set(m_edge[0], x0 - t2, y0 - t2, x1 - x0 + 2 * t2, t2);
            set(m_edge[1], x0 - t2, y1, x1 - x0 + 2 * t2, t2);
            set(m_edge[2], x0 - t2, y0, t2, y1 - y0);
            set(m_edge[3], x1, y0, t2, y1 - y0);
            for (auto* e : m_edge) {
                e->setVisible(m_holeShow > 0.01f);
                e->setOpacity(static_cast<GLubyte>(230.f * m_holeShow * pulse));
                e->setColor(themeColor({ 255, 140, 230 }));
            }
        }
        if (!m_closing) placeCard(dt);
        // the curved arrow: on the card's edge nearest the element, its point turned toward it
        if (m_arrow && m_card) {
            CCPoint c = m_card->getPosition();
            float hw = W * m_scale / 2.f, hh = H * m_scale / 2.f;
            CCPoint target { m_hole.getMidX(), m_hole.getMidY() };
            CCPoint d = target - c;
            bool apart = std::abs(d.x) > hw + 10.f || std::abs(d.y) > hh + 10.f;
            ease(m_arrowShow, has && apart ? 1.f : 0.f, 8.f);
            float len = std::max(1.f, std::hypot(d.x, d.y));
            float tEdge = std::min(hw / std::max(1e-3f, std::abs(d.x)), hh / std::max(1e-3f, std::abs(d.y)));
            CCPoint edge = c + d * std::min(1.f, tEdge);
            m_arrow->setPosition(edge + d * (18.f / len));
            m_arrow->setRotation(std::atan2(d.x, d.y) * 57.29578f);
            m_arrow->setOpacity(static_cast<GLubyte>(255.f * m_arrowShow * (0.8f + 0.2f * std::sin(m_t * 4.f))));
        }
    }

    void finish(bool completed) {
        if (m_closing) return;
        Mod::get()->setSavedValue("tutorial-done", true);
        if (m_done) m_done(completed);
        // it closes smoothly: the card shrinks a little and fades, the veil and the spotlight fade (update), then it goes
        m_closing = true;
        this->setKeypadEnabled(false);
        bool anim = synca::motion::settings.quality > 0;
        if (m_card && anim) {
            m_card->stopAllActions();
            m_card->runAction(CCEaseSineIn::create(CCScaleTo::create(0.22f, m_scale * 0.92f)));
            fadeTree(m_card, 0, 0.2f);
        }
        this->runAction(CCSequence::create(CCDelayTime::create(anim ? 0.26f : 0.f), CCRemoveSelf::create(), nullptr));
    }
};
class BufferMenu : public CCLayer {
    inline static BufferMenu* s_instance = nullptr;
    inline static bool s_quietOpen = false;   // v1.63.0: the next open is a theme change's rebuild (no animation, no intro)
    struct Option {
        char const* key;
        char const* label;
        int tab;
    };
    static constexpr Option OPTIONS[] = {
        { "low-latency", "Low latency", 0 },
        { "robust-saves", "Robust saves", 0 },
        { "ship-buffer", "Ship buffering", 0 },
        { "cbf-sync", "CBF sync", 0 },
        { "show-pause-button", "Pause menu button", 0 },
        { "smart-prediction", "Orb / portal prediction", 0 },
        { "orb-align", "Orb alignment", 1 },
        { "orb-timing", "Orb timing", 1 },
        { "orb-safety", "Orb target lock", 1 },
        { "orb-safety-touching", "Never move an orb click", 1 },
        { "level-memory", "Level memory", 1 },
        { "more-time-death-spots", "More time at deaths", 1 },
        { "ufo-smart", "Smart UFO", 1 },
        { "ball-smart", "Smart ball", 1 },
        { "swing-smart", "Smart swing", 1 },
        { "avoid-moving-objects", "Avoid moving hazards", 1 },
        { "predict-moving-objects", "Predict moving hazards", 1 },
        { "learn-moving-objects", "Learn moving hazards", 1 },
        { "training-mode", "Training hints", 1 },
        { "wave-safety-margin", "Wave safety margin", 1 },
        { "robot-smart", "Smart robot jumps", 1 },
        { "spider-smart", "Smart spider flips", 1 },
        { "cube-spam", "Cube spam method", 1 },
        { "auto-release-normal-runs", "Assists in normal runs", 1 },
        { "death-heatmap", "Death heatmap", 2 },
        { "save-ding", "Ding on save", 2 },
        { "hide-watermark", "Hide watermark", 2 },
        { "performance-mode", "Performance mode", 2 },
        { "explain-inputs", "Explain inputs (debug)", 2 },
    };

    struct Theme {
        ccColor3B main, soft, accent, bg;
    };

public:
    static Theme currentTheme() {
        return { themeColor({ 176, 78, 244 }), themeColor({ 244, 224, 255 }), themeColor({ 255, 157, 220 }), themeColor({ 14, 6, 21 }) };
    }

private:
    Theme m_t = currentTheme();

    CCNode* m_mainLayer = nullptr;
    // v1.72.2 the tutorial's targets
    CCNode* m_tutConfigs = nullptr;
    CCNode* m_tutMacro = nullptr;
    CCNode* m_tutStagePrev = nullptr;
    CCNode* m_tutStageNext = nullptr;
    CCNode* m_sidebarLayer = nullptr;
    CCNode* m_configLayer = nullptr;
    // v1.82.2: the side panels slide out of view (arrows on their edges) and the eye hides the whole UI (the background stays)
    CCNode* m_leftSlide = nullptr;
    CCNode* m_rightSlide = nullptr;
    CCMenu* m_chromeMenu = nullptr;
    CCMenu* m_eyeMenu = nullptr;
    CCMenuItemSpriteExtra* m_leftArrow = nullptr;
    CCMenuItemSpriteExtra* m_rightArrow = nullptr;
    CCSprite* m_eyeIcon = nullptr;
    bool m_leftCollapsed = false, m_rightCollapsed = false, m_uiHidden = false;
    std::vector<std::pair<Ref<CCNode>, GLubyte>> m_uiFades;
    std::vector<Ref<CCNode>> m_uiHiddenNodes;
    CCMenu* m_buttonMenu = nullptr;
    CCMenu* m_configButtonMenu = nullptr;
    CCLabelBMFont* m_stage = nullptr;
    CCLabelBMFont* m_status = nullptr;
    CCLabelBMFont* m_cfgStage = nullptr;
    CCLabelBMFont* m_cfgTiming = nullptr;
    CCLabelBMFont* m_cfgTps = nullptr;
    CCLabelBMFont* m_cfgTelemetry = nullptr;
    CCLabelBMFont* m_tpsLabel = nullptr;
    CCNode* m_tpsCard = nullptr;

    static constexpr int TPS_MIN = 240;
    static constexpr int TPS_MAX = 1000;
    std::vector<CCLabelBMFont*> m_labels;
    std::vector<CCMenuItemSpriteExtra*> m_toggles;
    std::vector<int> m_rowOptionIndices;
    std::vector<CCNode*> m_rows;
    std::vector<CCMenuItemSpriteExtra*> m_tabs;
    std::vector<CCNode*> m_tabHighlights;
    std::vector<CCLabelBMFont*> m_tabLabels;
    std::vector<CCSprite*> m_tabIcons;
    ScrollLayer* m_tabScroll = nullptr;
    CCMenu* m_tabMenu = nullptr;
    CCNode* m_tabScrollbar = nullptr;
    CCNode* m_stdScrollbar = nullptr;
    CCNode* m_customScrollbar = nullptr;
    std::function<CCNode*(ScrollLayer*, CCNode*, float, float)> m_makeScrollbar;
    ScrollLayer* m_scroll = nullptr;
    ScrollLayer* m_customScroll = nullptr;
    geode::TextInput* m_allSearchInput = nullptr;
    std::string m_allSearchQuery;
    CCNode* m_customPage = nullptr;
    CCMenu* m_customMenu = nullptr;
    std::vector<geode::SliderNode*> m_customSliders;
    std::vector<geode::TextInput*> m_customInputs;
    std::vector<CCMenuItemSpriteExtra*> m_specialToggles;
    std::vector<CCLabelBMFont*> m_bandLabels;
    std::vector<geode::TextInput*> m_bandInputs;
    bool m_syncingInputs = false;
    std::string m_keyWarning;
    std::vector<CCLabelBMFont*> m_studioLabels;
    std::vector<std::pair<CCLabelBMFont*, int>> m_statusLines;   // the Macro tab's live lines (kept current by onFastRefresh)
    std::vector<CCLabelBMFont*> m_specialValues;
    std::vector<int> m_specialValueTags;
    CCLabelBMFont* m_configTitle = nullptr;
    CCLabelBMFont* m_helpBody = nullptr;
    CCLabelBMFont* m_helpTitle = nullptr;
    ScrollLayer* m_helpScroll = nullptr;
    CCLayerColor* m_helpOverlay = nullptr;
    CCNode* m_helpPanel = nullptr;
    CCMenu* m_helpMenu = nullptr;
    CCLabelBMFont* m_captureHint = nullptr;
    std::vector<CCLabelBMFont*> m_keyLabels;
    CCMenuItemSpriteExtra* m_tpsMinus = nullptr;
    CCMenuItemSpriteExtra* m_tpsPlus = nullptr;
    geode::SliderNode* m_tpsSlider = nullptr;
    geode::TextInput* m_tpsInput = nullptr;
    float m_scaleX = 1.f;
    float m_scaleY = 1.f;
    CCPoint m_openPosition = CCPointZero;
    CCPoint m_configOpenPosition = CCPointZero;
    float m_leftScale = 1.f;
    float m_rightScale = 1.f;
    CCPoint m_sidebarHome = CCPointZero;
    CCNode* m_leftHandle = nullptr;
    CCNode* m_rightHandle = nullptr;
    int m_dragging = 0;
    CCPoint m_dragFrom = CCPointZero;
    CCDrawNode* m_graphNode = nullptr;
    CCLabelBMFont* m_graphInfo = nullptr;
    CCLabelBMFont* m_graphForecast = nullptr;
    CCNode* m_calibBeat = nullptr;
    CCLabelBMFont* m_calibText = nullptr;
    bool m_calibOn = false;
    std::vector<double> m_calibOffsets;
    std::chrono::steady_clock::time_point m_calibStart {};
    int m_calibBeatPlayed = 0;
    CCDrawNode* m_calibDraw = nullptr;
    double m_calibMs = 0.0;
    bool m_calibDone = false;
    float m_dragScale = 1.f;
    bool m_closing = false;
    bool m_helpOpen = false;
    // FULL effects on a PC: a soft glow that follows the mouse and a trail of sparkles (a small pool that is reused)
    CCSprite* m_cursorGlow = nullptr;
    std::vector<CCSprite*> m_trail;
    size_t m_trailNext = 0;
    CCPoint m_lastMouse = CCPointZero;
    float m_trailClock = 0.f;
    bool m_mouseSeen = false;
    bool m_syncingSlider = false;
    int m_tab = 0;
    int m_prevTab = -1;
    bool m_tabMorph = false;   // v1.64.1: the tab was clicked: a card flies from it into the page
    CCNode* m_themeBackdrop = nullptr;   // v1.64.0 (a child of m_mainLayer)
    CCNode* m_leftPanel = nullptr;       // v1.66.0: the two big glass panels (their borders draw themselves when the menu opens)
    CCNode* m_rightPanel = nullptr;
    std::vector<CCPoint> m_tabLabelHome;   // where each tab name rests (an animation in progress never moves it for good)   // v1.64.0: the tab before (its highlight glides to the new one)
    int m_captureKeyIndex = -1;

    static void pulse(CCNode* node, float scale) {
        node->runAction(CCRepeatForever::create(CCSequence::create(CCEaseSineInOut::create(CCScaleTo::create(1.25f, scale * 1.05f)),
            CCEaseSineInOut::create(CCScaleTo::create(1.25f, scale)), nullptr)));
    }

    // ---- Full-effects extras (the look of the website): shine sweeps, orbiting dots, cursor glow and sparkles ----
    // A bright band that passes over a picture every few seconds. No stencil: the picture is cut into thin columns that each
    // flash white (added on top) one after the other, so the shine keeps the exact shape of the picture.
    static void addSheen(CCNode* parent, char const* file, CCPoint lowerLeft, float scale, int strips, float firstDelay, float quiet, int z) {
        if (!parent) return;
        auto* probe = CCSprite::create(file);
        if (!probe) return;
        CCSize size = probe->getContentSize();
        float stripW = size.width / static_cast<float>(strips);
        for (int i = 0; i < strips; ++i) {
            auto* strip = CCSprite::create(file);
            if (!strip) continue;
            strip->setTextureRect(CCRect(stripW * static_cast<float>(i), 0.f, stripW, size.height));
            strip->setAnchorPoint({ 0.f, 0.f });
            strip->setScale(scale);
            strip->setPosition({ lowerLeft.x + stripW * static_cast<float>(i) * scale, lowerLeft.y });
            strip->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            strip->setColor({ 255, 255, 255 });
            strip->setOpacity(0);
            strip->runAction(CCSequence::create(CCDelayTime::create(firstDelay + 0.05f * static_cast<float>(i)),
                CCRepeatForever::create(CCSequence::create(CCFadeTo::create(0.10f, 190), CCFadeTo::create(0.32f, 0),
                    CCDelayTime::create(quiet), nullptr)),
                nullptr));
            parent->addChild(strip, z);
        }
    }

    // Seven dots (like the dots in the logo) that circle a point slowly, one lap in about a minute.
    static CCNode* makeOrbit(float radius, int dots, float lapSeconds) {
        auto* orbit = CCNode::create();
        auto* draw = CCDrawNode::create();
        draw->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        for (int i = 0; i < dots; ++i) {
            float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(dots);
            float fade = 1.f - 0.11f * static_cast<float>(i);
            neonDisc(draw, { radius * std::cos(angle), radius * std::sin(angle) }, 2.0f, neonF(themeColor({ 255, 196, 238 }), 0.85f * fade), 10);
        }
        orbit->addChild(draw);
        orbit->runAction(CCRepeatForever::create(CCRotateBy::create(lapSeconds, 360.f)));
        return orbit;
    }

    static void slideIn(CCNode* node, CCPoint base) {
        if (!node) return;
        node->stopAllActions();
        if (studio.fxLevel < 1) {
            node->setPosition(base);
            return;
        }
        node->setPosition({ base.x + 22.f, base.y });
        node->runAction(CCEaseOut::create(CCMoveTo::create(0.24f, base), 2.5f));
    }

    static void disableMenuItemAnimation(CCMenuItemSpriteExtra* item) {
        if (!item) return;
        item->m_animationEnabled = false;
        item->m_scaleMultiplier = 1.f;
        item->setScale(1.f);
    }

    CCPoint layoutPoint(float x, float yFromTop) const {
        return { x, MENU_HEIGHT - yFromTop };
    }

    CCPoint customPoint(float x, float yFromTop) const {
        return { x - CONFIG_PANEL_X + SETTINGS_W / 2.f, MENU_HEIGHT - yFromTop };
    }

    CCNode* roundedPanel(float width, float height, ccColor4B color, float radius = -1.f) {
        return gelPanel(width, height, color, radius);
    }

    CCNode* toggleVisual(bool value, float width, float height) {
        // v1.72.2: the kit's switch (on / off), with ON / OFF beside it as before
        if (kitOn()) {
            if (auto* tex = kitArt(value ? "fxart-kit-toggle-on.png" : "fxart-kit-toggle-off.png")) {
                auto* body = CCNode::create();
                body->setContentSize({ width, height });
                body->ignoreAnchorPointForPosition(false);
                body->setAnchorPoint({ 0.5f, 0.5f });
                auto* s = CCSprite::createWithTexture(tex);
                float k = std::min(height * 0.95f / std::max(1.f, s->getContentSize().height), width * 0.95f / std::max(1.f, s->getContentSize().width));
                s->setScale(k);
                s->setPosition({ width / 2.f, height / 2.f });
                body->addChild(s);
                return body;
            }
        }
        // v1.81.0 THE KIT'S SWITCH (fxart-toggle-on/off.png): a glossy hot-pink capsule with the white knob at the right when on, dark violet
        // glass with a pale knob at the left when off, no text (the painted switch below only if the art is missing)
        if (auto* tex = synca::kit::fxArt("fxart-toggle-on.png"); tex && synca::kit::fxArt("fxart-toggle-off.png")) {
            auto* body = CCNode::create();
            body->setContentSize({ width, height });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            auto* s = CCSprite::createWithTexture(value ? tex : synca::kit::fxArt("fxart-toggle-off.png"));
            // v1.81.1 (asked): smaller and shorter: the capsule (88 x 42 of the picture's 128 x 64) is at most 19 points tall, about 40 wide
            float px = s->getContentSize().width / 128.f;
            float k = std::min({ height * 0.9f / (42.f * px), width / (88.f * px), 19.f / (42.f * px) });
            s->setScale(k);
            s->setPosition({ width - 44.f * px * k, height / 2.f });
            body->addChild(s);
            return body;
        }
        // v1.66.1 A SWITCH: the track (purple-pink glow when on, dark glass when off), a round white knob at its end, ON / OFF beside it
        float w = std::min(width, height * 2.1f);
        auto* body = CCNode::create();
        body->setContentSize({ width, height });
        body->ignoreAnchorPointForPosition(false);
        body->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* track = roundedPanel(w, height * 0.8f, value ? ccc4(255, 46, 166, 255) : ccc4(38, 26, 52, 255), height * 0.4f)) {
            track->setPosition({ width - w / 2.f, height / 2.f });
            body->addChild(track, 0);
        }
        float knobX = value ? width - height * 0.42f : width - w + height * 0.42f;
        if (auto* tex = synca::theme::particleTexture(1)) {
            auto* knob = CCSprite::createWithTexture(tex);
            knob->setScale(height * 0.72f / 12.f * knob->getContentSize().width / 48.f / std::max(1.f, knob->getContentSize().width) * 48.f);   // the disc is 12 of the sprite's 48 pixels
            knob->setPosition({ knobX, height / 2.f });
            body->addChild(knob, 2);
        }
        auto* label = synca::trLabel(value ? "ON" : "OFF", synca::fontDisplay());
        label->limitLabelWidth(w * 0.45f, 0.36f, 0.24f);
        label->setColor(value ? ccColor3B { 255, 246, 255 } : ccColor3B { 176, 156, 196 });
        label->setPosition({ value ? width - w + w * 0.34f : width - w * 0.34f, height / 2.f });
        body->addChild(label, 1);
        return body;
    }

    CCMenuItemSpriteExtra* toggleItem(int tag, SEL_MenuHandler handler, bool value,
        float width = 68.f, float height = 34.f) {
        auto* item = CCMenuItemSpriteExtra::create(toggleVisual(value, width, height),
            toggleVisual(value, width, height), this, handler);
        disableMenuItemAnimation(item);
        item->setUserFlag("synca-fx", true);
        item->setTag(tag);
        item->setContentSize({ width, height });
        return item;
    }

    CCMenuItemSpriteExtra* actionItem(char const* text, SEL_MenuHandler handler, int tag,
        float width, float height, ccColor4B fill = ccc4(70, 31, 61, 255)) {
        auto makeSprite = [&](ccColor4B color) -> CCNode* {
            auto* body = roundedPanel(width, height, color);
            if (!body) return nullptr;
            auto* label = synca::trLabel(text, synca::fontDisplay());
            synca::fitLabel(label, width - 12.f, height - 5.f, 0.58f, 0.40f);   // v1.63.0: two lines before it gets too small (no text out of its button)
            label->setColor({ 255, 249, 255 });
            label->setPosition({ width / 2.f, height / 2.f });
            body->addChild(label);
            return body;
        };
        auto* item = CCMenuItemSpriteExtra::create(makeSprite(fill),
            makeSprite(ccc4(std::min<int>(fill.r + 48, 255), std::min<int>(fill.g + 34, 255),
                std::min<int>(fill.b + 48, 255), 255)), this, handler);
        disableMenuItemAnimation(item);
        item->setUserFlag("synca-fx", true);
        item->setTag(tag);
        item->setContentSize({ width, height });
        return item;
    }

    // v1.70.3: the slider's light in the theme's colour (premultiplied)
    static ccColor4F themedGlow(ccColor3B base, float a) {
        auto c = themeColor(base);
        return neonPremul({ c.r / 255.f, c.g / 255.f, c.b / 255.f, a });
    }

    struct GlowFill : CCDrawNode {
        geode::SliderNode* slider = nullptr;
        static GlowFill* make(geode::SliderNode* owner) {
            auto* ret = new GlowFill();
            if (ret->init()) {
                ret->autorelease();
                ret->slider = owner;
                ret->scheduleUpdate();
                return ret;
            }
            delete ret;
            return nullptr;
        }
        void update(float) override {
            this->clear();
            if (!slider || !slider->isVisible()) return;
            auto* thumb = slider->getThumb();
            float x1 = thumb->getPositionX();
            float y = thumb->getPositionY();
            float x0 = 7.f;
            if (x1 <= x0 + 1.f) return;
            this->drawSegment({ x0, y }, { x1, y }, 8.5f, themedGlow({ 178, 92, 255 }, 0.10f));
            this->drawSegment({ x0, y }, { x1, y }, 6.f, themedGlow({ 184, 102, 255 }, 0.22f));
            this->drawSegment({ x0, y }, { x1, y }, 3.4f, themedGlow({ 209, 133, 255 }, 1.f));
            this->drawSegment({ x0, y + 0.8f }, { x1, y + 0.8f }, 1.1f, neonPremul({ 1.f, 1.f, 1.f, 0.55f }));
        }
    };

    // v1.81.0 the pink capsule follows the (invisible) thumb: it fills the track from its left end to the value
    struct ArtFill : CCNode {
        geode::SliderNode* slider = nullptr;
        cocos2d::extension::CCScale9Sprite* fill = nullptr;
        cocos2d::extension::CCScale9Sprite* track = nullptr;
        float width = 0.f;
        float k = 1.f;
        static ArtFill* make(geode::SliderNode* owner, cocos2d::extension::CCScale9Sprite* art, cocos2d::extension::CCScale9Sprite* under, float w, float k) {
            auto* ret = new ArtFill();
            if (ret->init()) {
                ret->autorelease();
                ret->slider = owner;
                ret->fill = art;
                ret->track = under;
                ret->k = k;
                ret->width = w;
                ret->scheduleUpdate();
                return ret;
            }
            delete ret;
            return nullptr;
        }
        void update(float) override {
            if (!slider || !fill) return;
            auto* thumb = slider->getThumb();
            float x1 = std::clamp(thumb->getPositionX() + 4.f, 0.f, width + 4.f);
            fill->setVisible(x1 > 2.f);
            fill->setContentSize({ std::max(34.f, (x1 + 4.f) / 0.5f) * k, 32.f * k });
            fill->setPositionY(thumb->getPositionY());
            if (track) track->setPositionY(thumb->getPositionY());
            // the thumb's touch box covers the bar whatever the value (never the number field beside it)
            float boxW = width + 16.f;
            thumb->setContentSize({ boxW, 30.f });
            thumb->setAnchorPoint({ std::clamp((thumb->getPositionX() + 8.f) / boxW, 0.f, 1.f), 0.5f });
        }
    };

    geode::SliderNode* styledSlider(float width, float min, float max, float value,
        geode::SliderNode::SliderCallback callback = {}) {
        auto* groove = geode::NineSlice::create("synca-slider-groove.png"_spr, {}, { 2.f, 10.f, 2.f, 10.f });
        bool kitSlider = kitOn() && kitArt("fxart-kit-knob.png");
        auto* slider = geode::SliderNode::createCustom(
            kitSlider ? CCSprite::createWithTexture(kitArt("fxart-kit-knob.png")) : CCSprite::create("synca-slider-thumb.png"_spr),
            kitSlider ? CCSprite::createWithTexture(kitArt("fxart-kit-knob.png")) : CCSprite::create("synca-slider-thumb-selected.png"_spr), groove,
            "synca-slider-fill.png"_spr, std::move(callback), { 0.f, 4.f });
        slider->setMin(min);
        slider->setMax(max);
        slider->setSnapStep(1.f);
        slider->setContentSize({ width, 24.f });
        // v1.70.3: the thumb is a bar (a tall pill) and everything takes the theme's colour
        if (kitSlider) slider->getThumb()->setScale(18.f / 28.f);
        else {
            slider->getThumb()->setScaleX(0.95f);
            slider->getThumb()->setScaleY(2.1f);
        }
        slider->getGroove()->setColor(themeColor({ 86, 52, 128 }));
        slider->getBar()->setVisible(false);
        slider->getGroove()->setOpacity(215);
        slider->getGroove()->setZOrder(-10);
        slider->getThumb()->setZOrder(20);
        // v1.81.0 THE ROUNDED SLIDER (asked): a dark glass capsule, a pink capsule filling it up to the value, no knob and no line
        // (the thumb stays, invisible, so dragging works as before; the vector glow fill only if the art is missing)
        float artK = 1.f;
        auto capsule = [&artK](char const* name) -> cocos2d::extension::CCScale9Sprite* {
            auto* s = synca::artNine(synca::kit::fxArt(name), 16.f, 0.f, 16.f, 0.f, 0.5f, artK);   // v1.81.2 slices in picture pixels
            if (s) s->setAnchorPoint({ 0.f, 0.5f });
            return s;
        };
        auto* trackArt = capsule("fxart-slider-track.png");
        auto* fillArt = capsule("fxart-slider-fill.png");
        if (trackArt && fillArt) {
            float y = slider->getThumb()->getPositionY();
            trackArt->setContentSize({ (width + 8.f) / 0.5f * artK, 32.f * artK });
            trackArt->setPosition({ -4.f, y });
            slider->addChild(trackArt, 0);
            fillArt->setPosition({ -4.f, y });
            slider->addChild(fillArt, 1);
            slider->getGroove()->setOpacity(0);
            slider->getThumb()->setCascadeOpacityEnabled(true);
            slider->getThumb()->setOpacity(0);
            // v1.81.1: no knob to aim at, so the (invisible) thumb's touch area covers the whole bar wherever the value is:
            // a press anywhere on the bar grabs it and dragging moves the value
            // (ArtFill keeps that box exactly over the bar, -8 .. width + 8, by moving the thumb's anchor as the value changes)
            slider->getThumb()->setContentSize({ width + 16.f, 30.f });
            if (auto* kids = slider->getThumb()->getChildren()) {
                for (auto* k : CCArrayExt<CCNode*>(kids)) {
                    if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(k)) rgba->setOpacity(0);
                }
            }
            auto* follow = ArtFill::make(slider, fillArt, trackArt, width, artK);
            if (follow) slider->addChild(follow);
        }
        else if (auto* fill = GlowFill::make(slider)) {
            slider->addChild(fill, 1);
        }
        slider->getThumb()->setColor(kitSlider ? ccColor3B { 255, 255, 255 } : themeColor({ 255, 226, 250 }));
        if (kitSlider) {
            // the kit's track under the groove (the glow fill still shows how far it is)
            if (auto* track = kitPiece("fxart-kit-track.png", width, 6.f, 5.f, 5.f, 0.f, 0.f, true, 3.f, 255)) {
                track->setPosition({ width / 2.f, 12.f });
                slider->addChild(track, 0);
                slider->getGroove()->setOpacity(0);
            }
        }
        slider->setTouchPriority(kCCMenuHandlerPriority - 1);
        slider->setValue(std::clamp(value, min, max));
        return slider;
    }

    geode::TextInput* numberInput(float width, char const* placeholder, size_t maxChars = 3) {
        auto* input = geode::TextInput::create(width, placeholder, synca::fontDisplay());
        input->setCommonFilter(geode::CommonFilter::Uint);
        input->setMaxCharCount(maxChars);
        synca::compat::inputAlign(input, true);
        input->setScale(0.96f);

        input->getBGSprite()->setVisible(false);
        auto inputSize = input->getContentSize();
        if (auto* plate = gelPanel(inputSize.width, std::max(25.f, inputSize.height - 4.f), ccc4(24, 14, 36, 255), 8.f, false)) {
            plate->setPosition({ inputSize.width / 2.f, inputSize.height / 2.f });
            input->addChild(plate, -1);
        }
        synca::compat::inputColors(input, synca::kit::numberColor(), { 100, 130, 150 });
        return input;
    }

    // One slider that is either a plain slider (one handle: the window) or an interval slider (two handles: FROM and TO).
    // Same look as styledSlider. Handles are only grabbed on the handle itself, so the page can still be scrolled by dragging
    // anywhere else. Values are whole numbers; the callback is only called for the user's own drags, never for setValues().
    struct RangeSlider : CCNodeRGBA, CCTouchDelegate {
        using Callback = std::function<void(int value, bool isLow)>;

        float m_width = 120.f;
        int m_min = 0;
        int m_max = 120;
        int m_lowMin = 1;
        int m_snap = 1;
        int m_low = 1;
        int m_high = 1;
        bool m_range = false;
        bool m_enabled = true;
        int m_drag = -1;
        float m_dragOffset = 0.f;
        // the scroll view this slider lives in: a handle that is scrolled out of view must not take touches
        CCNode* m_clip = nullptr;
        Callback m_callback;
        geode::NineSlice* m_groove = nullptr;
        CCDrawNode* m_fill = nullptr;
        cocos2d::extension::CCScale9Sprite* m_fillArt = nullptr;   // v1.80.0 the kit's pink capsule (the vector fill is the fallback)
        cocos2d::extension::CCScale9Sprite* m_trackArt = nullptr;  // v1.81.0 the rounded dark track (no knob drawn: the capsules are the slider)
        float m_artK = 1.f;   // the capsules' texture points per picture pixel
        CCSprite* m_thumb[2] = {};
        CCSprite* m_thumbSelected[2] = {};

        static RangeSlider* create(float width, int minValue, int maxValue, Callback callback) {
            auto* ret = new RangeSlider();
            if (ret->setup(width, minValue, maxValue, std::move(callback))) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        bool setup(float width, int minValue, int maxValue, Callback callback) {
            if (!CCNodeRGBA::init()) return false;
            m_width = width;
            m_min = minValue;
            m_max = std::max(minValue + 1, maxValue);
            m_callback = std::move(callback);
            setAnchorPoint({ 0.5f, 0.5f });
            setContentSize({ width, 24.f });

            m_groove = geode::NineSlice::create("synca-slider-groove.png"_spr, {}, { 2.f, 10.f, 2.f, 10.f });
            if (!m_groove) return false;
            m_groove->setContentSize({ width, 24.f });
            m_groove->setPosition({ width / 2.f, 12.f });
            m_groove->setColor({ 86, 52, 128 });
            m_groove->setOpacity(215);
            addChild(m_groove, -10);

            m_fill = CCDrawNode::create();
            addChild(m_fill, 1);
            // v1.81.2: the capsules' slices in picture pixels (artNine), so they show on every texture quality
            m_fillArt = synca::artNine(synca::kit::fxArt("fxart-slider-fill.png"), 16.f, 0.f, 16.f, 0.f, 0.5f, m_artK);
            if (m_fillArt) {
                m_fillArt->setAnchorPoint({ 0.f, 0.5f });
                addChild(m_fillArt, 2);
                float k2 = 1.f;
                m_trackArt = synca::artNine(synca::kit::fxArt("fxart-slider-track.png"), 16.f, 0.f, 16.f, 0.f, 0.5f, k2);
                if (m_trackArt) {
                    m_trackArt->setAnchorPoint({ 0.f, 0.5f });
                    addChild(m_trackArt, 0);
                    m_groove->setOpacity(0);
                }
            }

            // v1.80.0 the kit's knob: a glossy pink ball (the old thumb pictures if the art is missing)
            auto* knob = synca::kit::fxArt("fxart-slider-knob.png");
            for (int i = 0; i < 2; ++i) {
                m_thumb[i] = knob ? CCSprite::createWithTexture(knob) : CCSprite::create("synca-slider-thumb.png"_spr);
                m_thumbSelected[i] = knob ? CCSprite::createWithTexture(knob) : CCSprite::create("synca-slider-thumb-selected.png"_spr);
                if (!m_thumb[i] || !m_thumbSelected[i]) return false;
                m_thumb[i]->setScale(knob ? 30.f / 96.f : 1.45f);
                m_thumbSelected[i]->setScale(knob ? 36.f / 96.f : 1.45f);
                for (auto* sprite : { m_thumb[i], m_thumbSelected[i] }) {
                    addChild(sprite, 20);
                    if (m_trackArt) sprite->setOpacity(0);   // v1.81.0 no round knob (asked): the handles still take the touches
                }
                m_thumbSelected[i]->setVisible(false);
            }
            redraw();
            return true;
        }

        float xOf(int value) const {
            return m_width * static_cast<float>(value - m_min) / static_cast<float>(m_max - m_min);
        }

        int valueAt(float x) const {
            float t = std::clamp(x / m_width, 0.f, 1.f);
            int value = m_min + static_cast<int>(std::lround(t * static_cast<float>(m_max - m_min)));
            if (m_snap > 1) value = m_min + ((value - m_min + m_snap / 2) / m_snap) * m_snap;
            return std::clamp(value, m_min, m_max);
        }

        void setSnap(int step) { m_snap = std::max(1, step); }

        // a longer or shorter track (the layout differs with one or two handles)
        void setTrackWidth(float width) {
            if (std::abs(width - m_width) < 0.5f) return;
            m_width = width;
            setContentSize({ width, 24.f });
            m_groove->setContentSize({ width, 24.f });
            m_groove->setPosition({ width / 2.f, 12.f });
            redraw();
        }
        void setLowMin(int value) { m_lowMin = value; }
        void setEnabled(bool enabled) { m_enabled = enabled; if (!enabled) endDrag(); }

        // range = two handles (FROM and TO); otherwise only the TO handle is shown and it is the plain value
        void setValues(int low, int high, bool range) {
            m_range = range;
            m_high = std::clamp(high, m_min, m_max);
            m_low = std::clamp(low, std::min(m_lowMin, m_high), m_high);
            redraw();
        }

        void endDrag() {
            m_drag = -1;
            redraw();
        }

        void redraw() {
            float y = 12.f;
            float highX = xOf(m_high);
            float lowX = m_range ? xOf(m_low) : 7.f;
            m_thumb[1]->setPosition({ highX, y });
            m_thumbSelected[1]->setPosition({ highX, y });
            m_thumb[0]->setPosition({ lowX, y });
            m_thumbSelected[0]->setPosition({ lowX, y });
            m_thumb[0]->setVisible(m_range && m_drag != 0);
            m_thumbSelected[0]->setVisible(m_range && m_drag == 0);
            m_thumb[1]->setVisible(m_drag != 1);
            m_thumbSelected[1]->setVisible(m_drag == 1);
            m_fill->clear();
            if (m_trackArt) {
                m_trackArt->setContentSize({ (m_width + 8.f) / 0.5f * m_artK, 32.f * m_artK });
                m_trackArt->setPosition({ -4.f, y });
            }
            if (m_fillArt) {
                // v1.81.0: one handle: the pink capsule starts at the track's own left end (rounded, no knob)
                float from = (m_trackArt && !m_range) ? -4.f : lowX - 4.f;
                float w = std::max(0.f, highX + 4.f - from);
                m_fillArt->setVisible(w > 2.f);
                m_fillArt->setContentSize({ std::max(34.f, w / 0.5f) * m_artK, 32.f * m_artK });
                m_fillArt->setPosition({ from, y });
            }
            else if (highX > lowX + 1.f) {
                m_fill->drawSegment({ lowX, y }, { highX, y }, 8.5f, themedGlow({ 178, 92, 255 }, 0.10f));
                m_fill->drawSegment({ lowX, y }, { highX, y }, 6.f, themedGlow({ 184, 102, 255 }, 0.22f));
                m_fill->drawSegment({ lowX, y }, { highX, y }, 3.4f, themedGlow({ 209, 133, 255 }, 1.f));
                m_fill->drawSegment({ lowX, y + 0.8f }, { highX, y + 0.8f }, 1.1f, neonPremul({ 1.f, 1.f, 1.f, 0.55f }));
            }
        }

        bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
            if (!m_enabled || !geode::cocos::nodeIsVisible(this)) return false;
            if (m_clip) {
                auto inside = m_clip->convertToNodeSpace(touch->getLocation());
                auto size = m_clip->getContentSize();
                if (inside.x < 0.f || inside.y < 0.f || inside.x > size.width || inside.y > size.height) return false;
            }
            auto point = convertToNodeSpace(touch->getLocation());
            if (point.y < -8.f || point.y > 32.f) return false;
            float lowX = m_range ? xOf(m_low) : -1000.f;
            float highX = xOf(m_high);
            int pick = 1;
            if (m_range) {
                float dLow = std::abs(point.x - lowX);
                float dHigh = std::abs(point.x - highX);
                pick = dLow < dHigh ? 0 : (dLow > dHigh ? 1 : (point.x < highX ? 0 : 1));
            }
            float handleX = pick == 0 ? lowX : highX;
            if (std::abs(point.x - handleX) > 15.f) {
                // v1.81.1: the slider has no knob to aim at: a press anywhere on the bar moves the nearest end there and drags it
                if (!m_trackArt || point.x < -10.f || point.x > m_width + 10.f) return false;
                m_drag = pick;
                m_dragOffset = 0.f;
                ccTouchMoved(touch, nullptr);
                redraw();
                return true;
            }
            m_drag = pick;
            m_dragOffset = point.x - handleX;
            redraw();
            return true;
        }

        void ccTouchMoved(CCTouch* touch, CCEvent*) override {
            if (m_drag < 0) return;
            int value = valueAt(convertToNodeSpace(touch->getLocation()).x - m_dragOffset);
            if (m_drag == 0) value = std::clamp(value, std::min(m_lowMin, m_high), m_high);
            else value = std::clamp(value, m_range ? m_low : m_min, m_max);
            bool isLow = m_drag == 0;
            if ((isLow ? m_low : m_high) == value) return;
            (isLow ? m_low : m_high) = value;
            redraw();
            if (m_callback) m_callback(value, isLow);
        }

        void ccTouchEnded(CCTouch*, CCEvent*) override {
            m_drag = -1;
            redraw();
        }

        void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
            ccTouchEnded(touch, event);
        }

        void onEnter() override {
            CCNodeRGBA::onEnter();
            CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority - 1, true);
        }

        void onExit() override {
            CCNodeRGBA::onExit();
            CCTouchDispatcher::get()->removeDelegate(this);
        }
    };

    // the parts of one window row (gamemode, orb or release) on the Gamemodes / Orbs pages
    struct WindowRowUi {
        int group = 0;
        int index = 0;
        RangeSlider* slider = nullptr;
        geode::TextInput* lowBox = nullptr;
        geode::TextInput* highBox = nullptr;
        CCLabelBMFont* readout = nullptr;
        // the slider's track is longer with one handle than with two (the FROM box takes the left end)
        float singleW = 185.f;
        float rangeW = 130.f;
        CCPoint singlePos;
        CCPoint rangePos;
    };
    std::vector<WindowRowUi> m_windowRows;

    void colorLabels() {
        for (size_t i = 0; i < m_labels.size() && i < m_rowOptionIndices.size(); ++i) {
            if (!m_labels[i]) continue;
            int option = m_rowOptionIndices[i];
            if (option < 0 || option >= static_cast<int>(std::size(OPTIONS))) continue;
            m_labels[i]->setColor(optionValue(OPTIONS[option]) ? m_t.soft : ccColor3B { 151, 174, 188 });
        }
    }

    void buildOptionRows(int tab) {
        if (!m_scroll) return;
        constexpr float SCROLL_W = 292.f;
        constexpr float ROW_H = 52.f;
        auto normalized = [](std::string value) {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return value;
        };
        std::string query = m_searchMode ? normalized(m_allSearchQuery) : std::string{};
        m_tpsCard = nullptr;
        m_tpsLabel = nullptr;
        m_tpsSlider = nullptr;
        m_tpsInput = nullptr;
        m_scroll->m_contentLayer->removeAllChildrenWithCleanup(true);
        m_labels.clear();
        m_toggles.clear();
        m_rows.clear();
        m_rowOptionIndices.clear();
        for (int i = 0; i < static_cast<int>(std::size(OPTIONS)); ++i) {
            if (!m_searchMode && OPTIONS[i].tab != tab) continue;
            if (!query.empty() && normalized(std::string(OPTIONS[i].label)).find(query) == std::string::npos &&
                (!OPTIONS[i].key || normalized(std::string(OPTIONS[i].key)).find(query) == std::string::npos)) {
                continue;
            }
            auto* row = CCNode::create();
            row->setContentSize({ SCROLL_W - 14.f, ROW_H });
            auto* rowBg = rowDivider(SCROLL_W - 14.f, ROW_H - 4.f);   // v1.81.0 the kit's rows have no box: a faint line under each
            row->addChildAtPosition(rowBg, Anchor::Center);
            auto* label = synca::trLabel(OPTIONS[i].label, synca::fontDisplay());
            label->setAnchorPoint({ 0.f, 0.5f });
            label->limitLabelWidth(SCROLL_W - 118.f, 0.62f, 0.34f);
            label->setColor(optionValue(OPTIONS[i]) ? m_t.soft : ccColor3B { 151, 174, 188 });
            row->addChildAtPosition(label, Anchor::Left, { 13.f, 0.f });
            auto* rowMenu = ClipMenu::make(m_scroll);
            rowMenu->setContentSize(row->getContentSize());
            rowMenu->ignoreAnchorPointForPosition(false);
            rowMenu->setAnchorPoint({ 0.f, 0.f });
            rowMenu->setPosition({ 0.f, 0.f });
            auto* toggler = toggleItem(i, menu_selector(BufferMenu::onToggle), optionValue(OPTIONS[i]), 70.f, 34.f);
            toggler->setPosition({ SCROLL_W - 14.f - 14.f - 35.f, ROW_H / 2.f });
            rowMenu->addChild(toggler);
            row->addChild(rowMenu);
            m_scroll->m_contentLayer->addChild(row);
            m_rows.push_back(row);
            m_labels.push_back(label);
            if (studio.fxLevel >= 1) {
                // each row fades in a moment after the one above it
                float delay = 0.035f * static_cast<float>(m_rows.size() - 1);
                label->setOpacity(0);
                label->runAction(CCSequence::create(CCDelayTime::create(delay), CCFadeTo::create(0.35f, 255), nullptr));
                row->setScale(0.92f);
                row->runAction(CCSequence::create(CCDelayTime::create(delay), CCEaseBackOut::create(CCScaleTo::create(0.32f, 1.f)), nullptr));
            }
            m_toggles.push_back(toggler);
            m_rowOptionIndices.push_back(i);
        }

        if (!query.empty()) {

            static constexpr char const* TAB_LABELS[] = { "Basic", "Smart", "Visuals", "Modes", "Orbs", "Keys", "Graph", "Path", "Studio" };
            for (int jumpIndex = 0; jumpIndex < JUMP_COUNT; ++jumpIndex) {
                char const* jumpLabel = JUMP_LABELS[jumpIndex];
                int jumpTab = JUMP_TABS[jumpIndex];
                if (normalized(std::string(jumpLabel)).find(query) == std::string::npos) continue;
                auto* row = CCNode::create();
                row->setContentSize({ SCROLL_W - 14.f, ROW_H });
                auto* rowBg = gelPanel(SCROLL_W - 14.f, ROW_H - 4.f, ccc4(44, 26, 66, 250), 11.f);
                row->addChildAtPosition(rowBg, Anchor::Center);
                auto* label = synca::trLabel(jumpLabel, synca::fontDisplay());
                label->setAnchorPoint({ 0.f, 0.5f });
                label->limitLabelWidth(SCROLL_W - 118.f, 0.56f, 0.30f);
                label->setColor({ 215, 234, 243 });
                row->addChildAtPosition(label, Anchor::Left, { 13.f, 0.f });
                auto* rowMenu = ClipMenu::make(m_scroll);
                rowMenu->setContentSize(row->getContentSize());
                rowMenu->ignoreAnchorPointForPosition(false);
                rowMenu->setAnchorPoint({ 0.f, 0.f });
                rowMenu->setPosition({ 0.f, 0.f });
                auto* go = actionItem(TAB_LABELS[jumpTab], menu_selector(BufferMenu::onJump), jumpTab, 70.f, 28.f, ccc4(66, 26, 62, 255));
                go->setPosition({ SCROLL_W - 14.f - 14.f - 35.f, ROW_H / 2.f });
                rowMenu->addChild(go);
                row->addChild(rowMenu);
                m_scroll->m_contentLayer->addChild(row);
            }
            // v1.64.1: every other setting of every page (the index): its name, the tab it is on, GO takes you to it
            static constexpr char const* TAB_NAMES[] = { "BUFFER", "PREDICTION", "VISUALS", "GAMEMODES", "ORB TIMING", "KEYBINDS", "CLICK GRAPH", "PATH",
                "ADVANCED", "ALT ASSIST", "STRAIGHT FLIGHT", "FUN", "DISPLAY", "LANGUAGE", "PRESETS", "MACRO", "ENGINE", "PER LEVEL", "EXPERIMENTAL",
                "THEMES", "CLICK SYNC", "STAGE SWITCH", "HOME" };
            int shown = 0;
            for (int h = 0; h < static_cast<int>(s_index.size()) && shown < 60; ++h) {
                auto const& hit = s_index[static_cast<size_t>(h)];
                if (hit.lower.find(query) == std::string::npos) continue;
                ++shown;
                auto* row = CCNode::create();
                row->setContentSize({ SCROLL_W - 14.f, ROW_H });
                auto* rowBg = gelPanel(SCROLL_W - 14.f, ROW_H - 4.f, ccc4(48, 24, 58, 250), 11.f);
                row->addChildAtPosition(rowBg, Anchor::Center);
                auto* label = CCLabelBMFont::create(hit.text.c_str(), synca::fontDisplay());
                label->setAnchorPoint({ 0.f, 0.5f });
                synca::fitLabel(label, SCROLL_W - 120.f, 30.f, 0.5f, 0.3f, false);
                label->setColor({ 235, 225, 245 });
                row->addChildAtPosition(label, Anchor::Left, { 13.f, 5.f });
                auto* where = synca::trLabel(TAB_NAMES[std::clamp(hit.tab, 0, TAB_COUNT - 1)], synca::fontDisplay());
                where->setAnchorPoint({ 0.f, 0.5f });
                where->setScale(0.3f);
                where->setColor(m_t.soft);
                row->addChildAtPosition(where, Anchor::Left, { 13.f, -12.f });
                auto* rowMenu = ClipMenu::make(m_scroll);
                rowMenu->setContentSize(row->getContentSize());
                rowMenu->ignoreAnchorPointForPosition(false);
                rowMenu->setAnchorPoint({ 0.f, 0.f });
                rowMenu->setPosition({ 0.f, 0.f });
                auto* go = actionItem("GO", menu_selector(BufferMenu::onSearchGo), h, 70.f, 28.f, ccc4(204, 56, 172, 255));
                go->setPosition({ SCROLL_W - 14.f - 14.f - 35.f, ROW_H / 2.f });
                rowMenu->addChild(go);
                row->addChild(rowMenu);
                m_scroll->m_contentLayer->addChild(row);
            }
        }

        if (tab == 2) {
            auto* row = CCNode::create();
            row->setContentSize({ SCROLL_W - 14.f, 78.f });
            auto* bg = gelPanel(SCROLL_W - 14.f, 76.f, ccc4(66, 30, 62, 255), 12.f);
            row->addChildAtPosition(bg, Anchor::Center);
            m_tpsLabel = synca::trLabel("PHYSICS RATE", synca::fontDisplay());
            m_tpsLabel->setAnchorPoint({ 0.f, 0.5f });
            m_tpsLabel->setColor(m_t.soft);
            m_tpsLabel->limitLabelWidth(105.f, 0.52f, 0.40f);
            row->addChildAtPosition(m_tpsLabel, Anchor::Left, { 14.f, 20.f });
            m_tpsInput = numberInput(52.f, "TPS", 4);
            m_tpsInput->setString(fmt::format("{}", buf.tps));
            m_tpsSlider = styledSlider(150.f, static_cast<float>(TPS_MIN), static_cast<float>(TPS_MAX),
                static_cast<float>(buf.tps), [this](geode::SliderNode*, float value) { onTpsSlider(value); });
            m_tpsSlider->setSnapStep(10.f);
            m_tpsSlider->linkTextInput(m_tpsInput, 0);
            synca::ui::attachDrag(m_tpsInput, synca::ui::NumberSpec { static_cast<double>(TPS_MIN), static_cast<double>(TPS_MAX), 10.0, 60.0 }, m_scroll);
            row->addChildAtPosition(m_tpsSlider, Anchor::Left, { 14.f + 75.f, -13.f });
            row->addChildAtPosition(m_tpsInput, Anchor::Right, { -14.f - 26.f, -13.f });
            m_tpsCard = row;
            m_scroll->m_contentLayer->addChild(row);
        }
        m_scroll->m_contentLayer->updateLayout();
        themeLabels(m_scroll->m_contentLayer);
    }

    void selectTab(int tab) {
        static constexpr char const* TITLES[] = { "BUFFER", "PREDICTION", "VISUALS",
            "GAMEMODES", "ORB TIMING", "KEYBINDS", "CLICK GRAPH", "PATH", "ADVANCED", "ALT ASSIST", "STRAIGHT FLIGHT",
            "FUN", "DISPLAY", "LANGUAGE", "PRESETS", "MACRO", "ENGINE", "PER LEVEL", "EXPERIMENTAL", "THEMES & INTERFACE", "CLICK SYNC", "STAGE SWITCH", "QUICK SETTINGS" };
        static constexpr char const* HELP[] = {
            R"(THE BUFFER

The ghost checks your next
input. If a nearby tick
looks safer, it delays the
input until then.

4 ticks = 1 frame.

Use Gamemodes to tune
each mode.)",
            R"(SMART OPTIONS

These options help the
ghost understand orbs,
portals, moving hazards
and each gamemode.

If a level behaves
strangely, try switching
off its related option.)",
            R"(VISUAL TOOLS

The heatmap marks places
you died. Performance mode
limits prediction work.

TPS changes the simulation
rate for the buffer.)",
            "Set the custom input delay for each movement mode, and the wave, robot and dash release windows (at the bottom).",
            "Tune each orb.",
            "Click a key, then press its replacement. Escape cancels capture.",
            "The rhythm graph shows the down and up intervals the alternate assist has learned from your spam, and how far its forecast is from what you really do.\n\nManual calibration: press START and tap on every beat. It measures how late or early you click and can set Click bias for you.\n\nThe search box at the top finds any setting; the grey suggestion is a forecast of what you are typing.",
            "Path & Alternate is the home for the long route preview, edge-by-edge timing assist, and optional progress-stage bands. Fast wave spam uses a 12-tick look by default and only delays a real press or release when the ghost finds the minimum gain. Rhythm prediction runs on the ghost only; it never generates wave taps.",
            "Studio holds the colour theme, HUD positions, setup tools, the click catalogue and extra tuning: click bias, orb margin, swing look, the adaptive buffer, and the optional performance guard.",
            "Assist tuning is the alternate wave assist: how it learns your rhythm, how far it may correct, the even-zigzag rule, the two-edge plan and the progress bands. The ASSIST PRESET buttons set the whole group at once.",
            "Straight fly keeps you centred in 1-block gaps, and the ship guard switches the ship at the last safe moment in tight corridors (set the level range, for example 35 to 45 for the ship part of Tidal Wave).",
                        "Fun has on-screen buffer info (stage, assist delay, saves, save rate, why a click got no save), run info (death history, the next busy part), sounds and flashes, and text. Everything is optional and off by default.",
            "Display changes the colours of the whole game.",
            "Language: the menu in 18 languages. AUTO follows your system language."
        };
        (void)HELP;
        if (m_searchMode) {
            m_searchMode = false;
            m_allSearchQuery.clear();
            if (m_allSearchInput) m_allSearchInput->setString("", false);
            updateSearchHint();
        }
        int wanted = std::clamp(tab, 0, TAB_COUNT - 1);
        // v1.66.0 FLOATING SLIDE + FADE: the page you leave is kept as a picture that fades and slides away (up when the new tab is further
        // down the list, down when it is above); the new page rises in under it, row after row
        if (!m_indexing && m_prevTab >= 0 && wanted != m_prevTab && motion::on(motion::settings.transitions) && !motion::settings.reduced) {
            CCNode* page = standardNow() ? static_cast<CCNode*>(m_scroll) : static_cast<CCNode*>(m_customScroll);
            if (page && page->isVisible()) {
                auto rect = synca::theme::screenRect(page);
                if (auto* pic = synca::theme::screenPicture(rect)) {
                    if (auto* scene = CCDirector::get()->getRunningScene()) {
                        pic->setPosition({ rect.getMidX(), rect.getMidY() });
                        scene->addChild(pic, 9999);
                        float dir = positionOfTab(wanted) > positionOfTab(m_prevTab) ? 1.f : -1.f;
                        pic->runAction(CCSequence::create(CCSpawn::create(CCEaseSineIn::create(CCMoveBy::create(motion::dur(0.28f), { 0.f, 30.f * dir })),
                            CCFadeOut::create(motion::dur(0.28f)), nullptr), CCRemoveSelf::create(), nullptr));
                    }
                }
            }
        }
        m_tab = wanted;
        if (positionOfTab(m_tab) == 0 && m_tab != 22) m_tab = 22;   // a tab that is no longer in the list: HOME
        if (!m_indexing) Mod::get()->setSavedValue("studio-last-tab", static_cast<int64_t>(m_tab));
        for (size_t i = 0; i < m_rows.size(); ++i) m_rows[i]->setVisible(true);
        // v1.66.0: ONE highlight glides from the tab you were on to the new one (stretching a little on the way); the names light up
        if (m_navHighlight && m_tab < TAB_COUNT && m_navCenter[m_tab].y > -500.f) {
            m_navHighlight->setVisible(true);
            m_navHighlight->stopAllActions();
            bool glide = m_prevTab >= 0 && m_prevTab != m_tab && m_navCenter[m_prevTab].y > -500.f && motion::on(motion::settings.transitions) && !motion::settings.reduced;
            CCPoint to = m_navCenter[m_tab];
            if (glide) {
                m_navHighlight->setPosition(m_navCenter[m_prevTab]);
                m_navHighlight->runAction(CCEaseExponentialOut::create(CCMoveTo::create(motion::dur(0.38f), to)));
                m_navHighlight->runAction(CCSequence::create(CCEaseSineOut::create(CCScaleTo::create(motion::dur(0.12f), 1.03f, 1.16f)),
                    CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.3f), 1.f, 1.f)), nullptr));
            }
            else {
                m_navHighlight->setPosition(to);
                m_navHighlight->setScale(0.94f);
                m_navHighlight->runAction(CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.2f), 1.f)));
            }
        }
        for (size_t i = 0; i < m_tabLabels.size(); ++i) {
            bool on = static_cast<int>(i) == m_tab;
            if (m_tabLabels[i]) m_tabLabels[i]->setColor(on ? ccColor3B { 255, 255, 255 } : themeColor({ 214, 190, 236 }));
            if (i < m_tabIcons.size() && m_tabIcons[i]) m_tabIcons[i]->setColor(on ? ccColor3B { 255, 255, 255 } : themeColor({ 226, 170, 250 }));
        }
        updateCenterHero(m_tab);        scrollTabIntoView(m_tab);
        m_configTitle->setString(synca::trText(TITLES[m_tab]).c_str());
        synca::fitLabel(m_configTitle, m_tab <= 2 ? 168.f : 262.f, 26.f, 0.66f, 0.28f, false);
        m_configTitle->setAnchorPoint({ 0.f, 0.5f });
        updateTopTabs();
        m_configTitle->stopAllActions();
        if (studio.fxLevel >= 1 && motion::settings.quality > 0 && m_prevTab != m_tab) {
            m_configTitle->setOpacity(0);
            m_configTitle->runAction(CCFadeIn::create(motion::dur(0.25f)));
        }
        bool standardPage = standardNow();
        if (m_status) m_status->setVisible(false);
        if (m_allSearchInput) {
            m_allSearchInput->setVisible(true);
            m_allSearchInput->setEnabled(!m_helpOpen);
        }
        if (m_scroll) {
            m_scroll->setVisible(standardPage);
            if (m_stdScrollbar) m_stdScrollbar->setVisible(standardPage);
            m_scroll->setTouchEnabled(standardPage && !m_helpOpen);
            m_scroll->setPosition(layoutPoint(CONFIG_PANEL_X, LIST_CY));
            if (standardPage) slideIn(m_scroll, layoutPoint(CONFIG_PANEL_X, LIST_CY));
            if (standardPage) buildOptionRows(m_tab);
        }
        if (m_tpsCard) m_tpsCard->setVisible(m_tab == 2);
        if (m_customPage) {
            bool customPage = customNow();
            if (m_customScroll) {
                m_customScroll->setVisible(customPage);
                if (m_customScrollbar) m_customScrollbar->setVisible(customPage);
                m_customScroll->setTouchEnabled(customPage && !m_helpOpen);
            }
            if (m_tab != 5) m_captureKeyIndex = -1;
            if (customPage) {
                if (m_customMenu) m_customMenu->setEnabled(false);
                float pageHeight = pageHeightFor(m_tab);
                m_customScroll->m_contentLayer->setContentSize({ SETTINGS_W, pageHeight });
                m_customPage->setContentSize({ SETTINGS_W, pageHeight });
                m_customSliders.clear();
                m_customInputs.clear();
                m_customPage->removeAllChildrenWithCleanup(true);
                m_customMenu = nullptr;
                m_keyLabels.clear();
                m_specialValues.clear();
                m_specialValueTags.clear();
                m_specialToggles.clear();
                m_bandLabels.clear();
                m_bandInputs.clear();
                m_studioLabels.clear();
                m_statusLines.clear();
                m_windowRows.clear();
                m_captureHint = nullptr;
                m_customMenu = ClipMenu::make(m_customScroll);
                m_customMenu->setContentSize(m_customPage->getContentSize());
                m_customMenu->ignoreAnchorPointForPosition(false);
                m_customMenu->setAnchorPoint({ 0.f, 0.f });
                m_customMenu->setPosition({ 0.f, 0.f });
                m_customPage->addChild(m_customMenu);
                if (m_tab == 3) buildModePage();
                else if (m_tab == 4) buildOrbPage();
                else if (m_tab == 5) buildKeybindPage();
                else if (m_tab == 6) buildGraphPage();
                else if (studioPartsFor(m_tab)) {
                    // v1.54.0: Buffer Tuning, Engine, This Level, Interface: their own rows first, then their sections of the studio page
                    m_genericEndY = 150.f;
                    if (m_tab >= 14) buildGenericPage(m_tab);
                    m_studioStartY = m_tab >= 14 ? m_genericEndY + 16.f : 160.f;
                    m_studioParts = studioPartsFor(m_tab);
                    buildStudioPage();
                }
                else if (m_tab == 11) buildFunPage();
                else if (m_tab == 12) buildDisplayPage();
                else if (m_tab == 13) buildLanguagePage();
                else if (m_tab >= 14 && m_tab != 21) buildGenericPage(m_tab);
                else buildPathAssistPage();   // 7, 9, 10 and 21 (Stage bands)
                m_customPage->reorderChild(m_customMenu, 10);
                themeLabels(m_customPage);
                refreshSpecialPage();
                trimCustomPage(pageHeight);
                if (m_customScroll) m_customScroll->scrollToTop();
                slideIn(m_customScroll, layoutPoint(CONFIG_PANEL_X, LIST_CY));
                if (m_prevTab != m_tab && !m_indexing) synca::theme::cascadeIn(m_customPage, 560.f);
            }
        }
        if (standardPage && m_scroll && m_prevTab != m_tab && !m_indexing) synca::theme::cascadeIn(m_scroll->m_contentLayer, 560.f);
        m_tabMorph = false;   // v1.65.0: tabs have no morph (asked)

        m_prevTab = m_tab;
        bool customControlsEnabled = customNow();
        if (m_customMenu) m_customMenu->setEnabled(customControlsEnabled);
        for (auto* slider : m_customSliders) slider->setEnabled(customControlsEnabled);
        for (auto* input : m_customInputs) input->setEnabled(customControlsEnabled);
        syncWindowControls(customControlsEnabled);
    }

    void themeLabels(CCNode* node) {
        if (!node || studio.themeIndex == 0) return;
        if (auto* label = typeinfo_cast<CCLabelBMFont*>(node)) {
            if (!label->getUserData()) {
                label->setColor(themeColor(label->getColor()));
                label->setUserData(reinterpret_cast<void*>(1));
            }
        }
        if (auto* kids = node->getChildren()) {
            for (auto* child : CCArrayExt<CCNode*>(kids)) themeLabels(child);
        }
    }

    static bool isCustomTab(int tab) {
        return tab >= 3 && tab < TAB_COUNT;
    }

    static int tabAtPosition(int position) {
        // v1.54.0: the alpha's tabs, in the photos' order. The big Tuning page is split into Buffer Tuning, Engine, This Level and Interface
        // (studioPartsFor); every setting lives on one tab only. Releases stays out of the list (after SHOWN_TABS): its windows are on Orbs.
        // v1.61.0: the Macro tab (15) is out of the list: the bot has its own window (F3, MACRO in the topbar and the pause menu)
        // v1.66.0: the new sidebar's order (HOME first; MACRO and MACRO EDITOR are actions between Keybinds and Themes)
        static constexpr int ORDER[TAB_COUNT] = { 22, 0, 1, 2, 3, 4, 5, 19, 8, 9, 7, 10, 6, 20, 21, 16, 17, 18, 11, 12, 14, 13, 15 };
        return ORDER[std::clamp(position, 0, TAB_COUNT - 1)];
    }

    static int positionOfTab(int tab) {
        for (int position = 0; position < SHOWN_TABS; ++position) {
            if (tabAtPosition(position) == tab) return position;
        }
        return 0;
    }

    static constexpr int GROUP_COUNT = 5;
    static int groupStart(int group) {
        static constexpr int START[GROUP_COUNT] = { 0, 4, 8, 12, 15 };
        return START[std::clamp(group, 0, GROUP_COUNT - 1)];
    }

    static int groupOfPosition(int position) {
        int group = 0;
        for (int g = 0; g < GROUP_COUNT; ++g) {
            if (position >= groupStart(g)) group = g;
        }
        return group;
    }

    // v1.66.0: the sidebar's rows (navigation items and section headers) are laid out by buildNav; their centres are kept here
    std::array<CCPoint, 32> m_navCenter {};
    float m_navContentH = 424.f;
    CCNode* m_navHighlight = nullptr;
    float tabContentHeight() const { return m_navContentH; }



    CCPoint tabCenter(int tab) const {
        return tab >= 0 && tab < TAB_COUNT ? m_navCenter[static_cast<size_t>(tab)] : CCPoint(0.f, -1000.f);
    }

    void scrollTabIntoView(int tab) {
        if (!m_tabScroll) return;
        float viewHeight = m_tabScroll->getContentHeight();
        float minY = std::min(0.f, viewHeight - tabContentHeight());
        float wanted = viewHeight / 2.f - tabCenter(tab).y;
        m_tabScroll->m_contentLayer->setPositionY(std::clamp(wanted, minY, 0.f));
    }

    // The highest and lowest point (in the page's own coordinates, y up) that anything visible on a custom page reaches. Only the "leaves" count:
    // a label, a switch, a slider, a panel. Menus and plain holders are walked through, never measured by their own (page-sized) box.
    static bool pageExtent(CCNode* page, CCNode* node, float& top, float& bottom) {
        if (!node || !node->isVisible()) return false;
        bool holder = typeinfo_cast<CCMenu*>(node) != nullptr;
        bool leaf = !holder && (node->getChildrenCount() == 0 || typeinfo_cast<CCLabelBMFont*>(node) || typeinfo_cast<CCMenuItem*>(node));
        if (!leaf) {
            bool any = false;
            if (auto* kids = node->getChildren()) {
                for (auto* child : CCArrayExt<CCNode*>(kids)) any = pageExtent(page, child, top, bottom) || any;
            }
            return any;
        }
        CCSize size = node->getContentSize();
        if (size.width < 0.5f || size.height < 0.5f) return false;
        CCPoint corners[4] = { CCPoint(0.f, 0.f), CCPoint(size.width, 0.f), CCPoint(size.width, size.height), CCPoint(0.f, size.height) };
        for (auto const& corner : corners) {
            CCPoint p = page->convertToNodeSpace(node->convertToWorldSpace(corner));
            top = std::max(top, p.y);
            bottom = std::min(bottom, p.y);
        }
        return true;
    }

    // The custom pages are laid out in window coordinates, so there is an empty band above the first row and empty page under the last one.
    // Cut both: the scrolling area begins a little above the first thing on the page and ends a little under the last, whatever the page holds.
    // The page keeps its own coordinates; only the window onto it moves (the page node slides down, the scrolling area gets shorter).
    void trimCustomPage(float pageHeight) {
        constexpr float MARGIN_TOP = 12.f;
        constexpr float MARGIN_BOTTOM = 24.f;
        if (!m_customPage || !m_customScroll) return;
        m_customPage->setPositionY(0.f);
        float top = -1e9f;
        float bottom = 1e9f;
        if (!m_customPage->getChildrenCount() || !pageExtent(m_customPage, m_customPage, top, bottom)) return;
        float newTop = std::min(pageHeight, top + MARGIN_TOP);
        float newBottom = std::max(0.f, bottom - MARGIN_BOTTOM);
        if (newTop <= newBottom) return;
        float height = std::max(SETTINGS_HEIGHT, newTop - newBottom);
        m_customScroll->m_contentLayer->setContentSize({ SETTINGS_W, height });
        m_customPage->setPositionY(height - newTop);
    }

    void addEdgeFade(ScrollLayer* list, CCNode* parent) {
        if (!list || !parent) return;
        float topFromTop = MENU_HEIGHT - (list->getPositionY() + list->getContentHeight() / 2.f);
        if (auto* fade = ScrollEdgeFade::create(list, topFromTop, MENU_HEIGHT)) parent->addChild(fade, 6);
    }

    static float pageHeightFor(int tab) {
        switch (tab) {
            case 3: return MODE_PAGE_HEIGHT;
            case 4: return ORB_PAGE_HEIGHT;
            case 5: return KEY_PAGE_HEIGHT;
            case 6: return GRAPH_PAGE_HEIGHT;
            case 7: return PATH_PAGE_HEIGHT;
            case 8: return 160.f + studioPartsHeight(studioPartsFor(8)) + 120.f;
            case 9: return ALT_PAGE_HEIGHT;
            case 10: return GAP_PAGE_HEIGHT;
            case 11: return FUN_PAGE_HEIGHT;
            case 12: return DISPLAY_PAGE_HEIGHT;
            case 13: return LANG_PAGE_HEIGHT;
            case 16: case 17: case 19: return genericPageHeight(tab) + studioPartsHeight(studioPartsFor(tab)) + 60.f;
            case 21: return 1000.f;
            case 14: case 15: case 18: case 20: case 22: return genericPageHeight(tab);
            default: return MENU_HEIGHT;
        }
    }

    static bool optionValue(Option const& o) {
        return o.key ? Mod::get()->getSettingValue<bool>(o.key) : buf.showPath;
    }

    static constexpr int KEYBIND_COUNT = 17;
    static constexpr char const* KEYBIND_KEYS[KEYBIND_COUNT] = { "bind-toggle", "bind-panic", "bind-stage", "bind-menu",
        "bind-path", "bind-console", "bind-export", "bind-forget", "bind-wave-direct",
        "bind-macro-stepper", "bind-macro-step", "bind-macro-step5", "bind-macro-step-back", "bind-macro-record", "bind-macro-play",
        "bind-macro-window", "bind-macro-editor" };

    void buildModePage();
    void buildOrbPage();
    void buildKeybindPage();
    void buildLanguagePage();
    void buildGenericPage(int tab);
    void refreshStatusLines();
    static float genericPageHeight(int tab);
    void keepScrollRebuild();
    void onGenericToggle(CCObject* sender);
    void onGenericStep(CCObject* sender);
    void onGenericAction(CCObject* sender);
    void onPickLanguage(CCObject* sender);
    void buildPathAssistPage();
    void refreshSpecialPage();
    void onModeStep(CCObject* sender);
    void onModeSlider(int mode, float value);
    void onModePower(CCObject* sender);
    void onModeP2(CCObject* sender);
    void onRandomToggle(CCObject* sender);
    void onWindowEdit(int group, int index, float value, bool isLow);
    void onWindowText(int group, int index, bool isLow, std::string const& text);
    void addWindowRow(int group, int index, float y, float pageHeight, CCNode* icon, char const* name, float nameX, float nameWidth, float nameScale);
    void syncWindowControls(bool controlsEnabled);
    void onAltToggle(CCObject* sender);
    void onUSKCPreset(CCObject* sender);
    void onA2Toggle(CCObject* sender);
    void onAltEngine(CCObject* sender);
    void rebuildPageLater();
    void onA2Preset(CCObject* sender);
    void onPathToggle(CCObject* sender);
    void onModePreset(CCObject* sender);
    void onModeUseCustom(CCObject* sender);
    void onOrbStep(CCObject* sender);
    void onOrbSlider(int orb, float value);
    void onReleaseSlider(int row, float value);
    void onOrbLink(CCObject* sender);
    void onOrbLinkAll(CCObject* sender);
    void onTpsStep(CCObject* sender);
    void onTpsSlider(float value);
    void onAltSlider(float value);
    void onAltSamplesSlider(float value);
    void onAltToleranceSlider(float value);
    void onAltMarginSlider(float value);
    void onAltBurstGapSlider(float value);
    void onAltWaveHorizonSlider(float value);
    void onAltWaveLookSlider(float value);
    void onAltWaveMinGainSlider(float value);
    void onPathRefreshSlider(float value);
    void onPathHorizonSlider(float value);
    void onBandStep(CCObject* sender);
    void onModeLink(CCObject* sender);
    void onRescan(CCObject* sender);
    void onAssistPreset(CCObject* sender);
    void onMesmerizedPreset(CCObject* sender);
    void onBandInput(int band, int field, std::string const& text);
    void onBuiltinPreset(CCObject* sender);
    void buildStudioPage();
    void onUpdate(CCObject* sender) {
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        auto* scene = CCDirector::get()->getRunningScene();
        int before = scene ? static_cast<int>(scene->getChildrenCount()) : 0;
        geode::openInfoPopup(Mod::get());
        // the popup Geode opens: the button grows into it
        if (scene && static_cast<int>(scene->getChildrenCount()) > before) {
            if (auto* alert = typeinfo_cast<FLAlertLayer*>(scene->getChildren()->lastObject()); alert && alert->m_mainLayer) {
                synca::theme::morphInto({ alert->m_mainLayer }, synca::theme::screenRect(alert->m_mainLayer, 1.f));
            }
        }
    }
    void buildCalibration(float& y);
    void onCalibStop(CCObject* sender);
    // the studio page's sections (studio_ui.inc) and which tab shows which
    enum StudioPart {
        SP_PRESETS = 1, SP_AUTO = 2, SP_THEME = 4, SP_HUD = 8, SP_SETUP_A = 16, SP_SETUP_B = 32, SP_CLICK = 64, SP_KINDS = 128, SP_INTRO = 256,
        SP_SPEED = 512, SP_PATHLIGHT = 1024, SP_ADAPT = 2048, SP_P2 = 4096, SP_STAGES = 8192, SP_WHEEL = 16384, SP_SCAN = 32768, SP_CALIB = 65536
    };
    static int studioPartsFor(int tab) {
        switch (tab) {
            case 8: return SP_CLICK | SP_ADAPT | SP_CALIB | SP_AUTO | SP_STAGES;     // BUFFER TUNING
            case 16: return SP_KINDS | SP_SPEED | SP_PATHLIGHT | SP_P2;               // ENGINE
            case 17: return SP_SCAN;                                                  // THIS LEVEL
            case 19: return SP_THEME | SP_HUD | SP_SETUP_A | SP_INTRO | SP_WHEEL;     // INTERFACE
            default: return 0;
        }
    }
    // the room each section takes (a little more than it needs; the page is trimmed to what is really there)
    static float studioPartsHeight(int parts) {
        struct H { int part; float h; };
        static constexpr H SIZES[] = { { SP_PRESETS, 110.f }, { SP_AUTO, 290.f }, { SP_THEME, 760.f }, { SP_HUD, 420.f }, { SP_SETUP_A, 150.f },
            { SP_SETUP_B, 80.f }, { SP_CLICK, 280.f }, { SP_KINDS, 210.f }, { SP_INTRO, 40.f }, { SP_SPEED, 170.f }, { SP_PATHLIGHT, 40.f },
            { SP_ADAPT, 210.f }, { SP_P2, 90.f }, { SP_STAGES, 130.f }, { SP_WHEEL, 40.f }, { SP_SCAN, 600.f }, { SP_CALIB, 330.f } };
        float h = 0.f;
        for (auto const& s : SIZES) if (parts & s.part) h += s.h;
        return h;
    }
    float m_studioStartY = 160.f;
    int m_studioParts = ~0;
    float m_genericEndY = 150.f;
    void onTheme(CCObject* sender);
    void onThemes(CCObject* sender);
    void onMotionQuality(CCObject* sender);
    void onFontsFolder(CCObject* sender);
    void onFontsReload(CCObject* sender);
public:
    static void applyTheme(int next, CCPoint from);
    void onFxLevel(CCObject* sender);
    void onHudStep(CCObject* sender);
    void onHudReset(CCObject* sender);
    void onPresetSave(CCObject* sender);
    void onPresetLoad(CCObject* sender);
    void onSetupCopy(CCObject* sender);
    void onSetupCheck(CCObject* sender);
    void onClickList(CCObject* sender);
    void onLanguage(CCObject* sender);
    inline static bool s_reopenAfterClose = false;
    void onReplayWelcome(CCObject* sender);
    void onSetupPaste(CCObject* sender);
    void onSetupUndo(CCObject* sender);
    void onTuneStep(CCObject* sender);
    void onStudioSlider(int which, float value);
    void onStudioToggle(CCObject* sender);
    void onBandStage(CCObject* sender);
    void onSfSlider(int which, float value);
    void onMoreSlider(int which, float value);
    void onWaveSetting(int which, float value);
    void buildFunPage();
    void buildDisplayPage();
    void onDisplaySlider(int which, float value);
    void onDisplayReset(CCObject*);
    void buildGraphPage();
    void drawRhythmGraph();
    void onCalibStart(CCObject* sender);
    void onCalibTap(CCObject* sender);
    void onCalibApply(CCObject* sender);
    void onCaptureKey(CCObject* sender);
    void acceptCapturedKey(enumKeyCodes key);

    bool m_searchMode = false;
    CCLabelBMFont* m_searchHint = nullptr;
    CCMenuItemLabel* m_searchHintItem = nullptr;
    std::string m_searchSuggestion;

    bool standardNow() const { return m_searchMode || m_tab <= 2; }
    bool customNow() const { return !m_searchMode && isCustomTab(m_tab); }

    static std::string lowerCase(std::string value) {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    // SEARCH EVERYTHING (v1.64.1): every label of every page (the setting rows, the section titles, the buttons' rows), found by building
    // each page once, out of sight, the first time you search (kept while the game runs; built again after a language change)
    struct SearchHit {
        std::string text;
        std::string lower;
        int tab = 0;
        float y = 0.f;   // where it is on its page (page points from the bottom)
    };
    inline static std::vector<SearchHit> s_index;
    inline static std::string s_indexKey;
    bool m_indexing = false;
    std::string m_jumpText;
    float m_jumpY = -1.f;

    void harvestLabels(CCNode* node, int tab, std::set<std::string>& seen) {
        if (!node) return;
        if (auto* label = typeinfo_cast<CCLabelBMFont*>(node)) {
            std::string text = label->getString();
            int letters = 0;
            for (unsigned char c : text) if (std::isalpha(c) || c >= 0x80) ++letters;
            static const std::set<std::string> SKIP = { "on", "off", "use", "reset", "open", "copy", "paste", "go", "x", "+", "-", "in use" };
            std::string lower = lowerCase(text);
            if (letters >= 3 && text.size() <= 90 && !SKIP.count(lower) && seen.insert(lower).second) {
                CCPoint at = m_customPage->convertToNodeSpace(label->getParent()->convertToWorldSpace(label->getPosition()));
                s_index.push_back({ text, lower, tab, at.y });
            }
            return;
        }
        if (auto* kids = node->getChildren()) {
            for (auto* child : CCArrayExt<CCNode*>(kids)) harvestLabels(child, tab, seen);
        }
    }

    void ensureSearchIndex() {
        std::string key = synca::trText("SEARCH RESULTS");   // changes with the language
        if (!s_index.empty() && s_indexKey == key) return;
        s_index.clear();
        s_indexKey = key;
        int keepTab = m_tab;
        m_searchMode = false;   // (selectTab would clear the search box otherwise)
        m_indexing = true;
        for (int position = 0; position < SHOWN_TABS; ++position) {
            int tab = tabAtPosition(position);
            if (!isCustomTab(tab)) continue;
            m_prevTab = -1;
            selectTab(tab);
            std::set<std::string> seen;
            harvestLabels(m_customPage, tab, seen);
        }
        m_prevTab = -1;
        selectTab(keepTab);
        m_indexing = false;
        m_prevTab = keepTab;
    }

    // a search result's GO: the page opens, scrolls to the setting and lights it up
    void onSearchGo(CCObject* sender) {
        int i = sender->getTag();
        if (i < 0 || i >= static_cast<int>(s_index.size())) return;
        auto hit = s_index[static_cast<size_t>(i)];
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        if (m_allSearchInput) m_allSearchInput->setString("", false);
        m_allSearchQuery.clear();
        m_searchMode = false;
        updateSearchHint();
        m_tabMorph = false;
        selectTab(hit.tab);
        if (!m_customScroll || !m_customPage) return;
        auto* content = m_customScroll->m_contentLayer;
        float viewH = m_customScroll->getContentSize().height, contentH = content->getContentSize().height;
        CCPoint inContent = content->convertToNodeSpace(m_customPage->convertToWorldSpace({ 0.f, hit.y }));
        float y = std::clamp(viewH * 0.62f - inContent.y, std::min(0.f, viewH - contentH), 0.f);
        content->setPositionY(y);
        // the setting lights up: a card flies from GO onto its row, its label pulses
        std::function<CCLabelBMFont*(CCNode*)> find = [&](CCNode* node) -> CCLabelBMFont* {
            if (auto* label = typeinfo_cast<CCLabelBMFont*>(node)) {
                if (label->getString() == hit.text) return label;
                return nullptr;
            }
            if (auto* kids = node->getChildren()) {
                for (auto* child : CCArrayExt<CCNode*>(kids)) if (auto* found = find(child)) return found;
            }
            return nullptr;
        };
        if (auto* label = find(m_customPage)) {
            auto rect = synca::theme::screenRect(label);
            CCRect row(rect.origin.x - 8.f, rect.origin.y - 6.f, std::max(rect.size.width + 16.f, 120.f), rect.size.height + 12.f);
            synca::theme::morphFlash(row, 0.5f);
            float s = label->getScale();
            label->runAction(CCSequence::create(CCDelayTime::create(synca::motion::dur(0.25f)), CCEaseSineOut::create(CCScaleTo::create(0.14f, s * 1.18f)),
                CCEaseBackOut::create(CCScaleTo::create(0.3f, s)), CCEaseSineOut::create(CCScaleTo::create(0.14f, s * 1.12f)),
                CCEaseBackOut::create(CCScaleTo::create(0.3f, s)), nullptr));
            ccColor3B keep = label->getColor();
            label->runAction(CCSequence::create(CCDelayTime::create(synca::motion::dur(0.25f)), CCTintTo::create(0.2f, 255, 230, 120),
                CCDelayTime::create(0.9f), CCTintTo::create(0.5f, keep.r, keep.g, keep.b), nullptr));
        }
    }

    std::string predictSearch(std::string const& typed) {
        std::string q = lowerCase(typed);
        if (q.empty()) return {};
        std::string contains;
        auto consider = [&](char const* name, bool& exact) -> bool {
            std::string n = lowerCase(name);
            if (n.size() > q.size() && n.rfind(q, 0) == 0) { exact = true; return true; }
            if (contains.empty() && n != q && n.find(q) != std::string::npos) contains = name;
            return false;
        };
        for (auto const& option : OPTIONS) {
            bool exact = false;
            if (consider(option.label, exact)) return option.label;
        }
        for (int i = 0; i < JUMP_COUNT; ++i) {
            bool exact = false;
            if (consider(JUMP_LABELS[i], exact)) return JUMP_LABELS[i];
        }
        for (auto const& hit : s_index) {
            bool exact = false;
            if (consider(hit.text.c_str(), exact)) return hit.text;
        }
        return contains;
    }

    void updateSearchHint() {
        m_searchSuggestion = predictSearch(m_allSearchQuery);
        if (!m_searchHintItem) return;
        bool show = !m_searchSuggestion.empty();
        if (m_subtitle) m_subtitle->setVisible(!show);
        m_searchHintItem->setVisible(show);
        m_searchHintItem->setEnabled(show);
        if (show) {
            m_searchHint->setString(fmt::format("> {}", m_searchSuggestion).c_str());
            m_searchHintItem->setContentSize(m_searchHint->getContentSize());
        }
    }

    CCNode* m_infoPanel[2] = { nullptr, nullptr };
    CCNode* m_infoArrow[2] = { nullptr, nullptr };
    float m_infoHeight[2] = { 128.f, 330.f };
    int m_infoOpen = -1;
    // ---- the topbar and the website's effects: secret button, FULL / CALM star, music and sound buttons, flowing lines, click bursts ----
    CCMenu* m_topbarMenu = nullptr;
    CCMenu* m_infoMenu = nullptr;
    CCDrawNode* m_musicIcon = nullptr;
    CCDrawNode* m_soundIcon = nullptr;
    CCSprite* m_musicArt = nullptr;   // v1.80.0 the painted icons (fxart-icon-*.png)
    CCSprite* m_soundArt = nullptr;
    CCDrawNode* m_siteLines[3] = { nullptr, nullptr, nullptr };
    CCSize m_siteLineSize[3] = { { 0.f, 0.f }, { 0.f, 0.f }, { 0.f, 0.f } };
    float m_siteLineAlpha[3] = { 1.f, 0.6f, 0.6f };
    float m_siteTime = 0.f;
    float m_lineRetract = 0.f; // 0 = the lines are out, 1 = drawn back in (the close plays the opening backwards)
    float m_siteClock = 0.f;
    bool m_mouseWasDown = false;
    bool m_uiMouseDown = false;
    ScrollLayer* m_changeScroll = nullptr;
    static constexpr float INFO_X = 512.f;   // CENTER_X
    static constexpr float BOTTOM_Y = 650.f;   // v1.66.0: the bottom bar (from the top)
    static constexpr float STRIP_Y = 616.f;    // v1.81.0: the ornament line over it with CHANGELOG / ONLINE / MACRO on it
    static constexpr float INFO_W = 340.f;

    // v1.66.0: SOCIAL and CHANGELOG open from the bottom bar: they rest just above it and hide below the screen
    float infoRestY(int i) const { return 84.f + m_infoHeight[i] / 2.f; }
    float infoHiddenY(int i) const { return -m_infoHeight[i] / 2.f - 30.f; }

    void showInfo(int i, float delay) {
        auto* panel = m_infoPanel[i];
        if (!panel) return;
        panel->stopAllActions();
        panel->setVisible(true);
        // v1.64.1: the button grows into the panel (MORPH); otherwise it drops down as before
        panel->setPosition({ INFO_X, infoRestY(i) });
        if (!synca::theme::morphInto({ panel }, synca::theme::screenRect(panel))) {
            panel->setPosition({ INFO_X, infoHiddenY(i) });
            panel->runAction(CCSequence::create(CCDelayTime::create(delay),
                CCEaseBackOut::create(CCMoveTo::create(0.45f, CCPoint{ INFO_X, infoRestY(i) })), nullptr));
        }
        m_infoArrow[i]->stopAllActions();
        m_infoArrow[i]->runAction(CCRotateTo::create(0.25f, 180.f));
        if (i == 1 && m_changeScroll) {
            m_changeScroll->setTouchEnabled(true);
            m_changeScroll->scrollToTop();
        }
    }

    void hideInfo(int i) {
        auto* panel = m_infoPanel[i];
        if (!panel) return;
        panel->stopAllActions();
        // v1.65.0: back into its button when the morph brought it out
        if (synca::theme::morphBack(panel)) {
            m_infoArrow[i]->stopAllActions();
            m_infoArrow[i]->runAction(CCRotateTo::create(0.25f, 0.f));
            if (i == 1 && m_changeScroll) m_changeScroll->setTouchEnabled(false);
            return;
        }
        panel->runAction(CCSequence::create(
            CCEaseBackIn::create(CCMoveTo::create(0.35f, CCPoint{ INFO_X, infoHiddenY(i) })), CCHide::create(), nullptr));
        m_infoArrow[i]->stopAllActions();
        m_infoArrow[i]->runAction(CCRotateTo::create(0.25f, 0.f));
        if (i == 1 && m_changeScroll) m_changeScroll->setTouchEnabled(false);
    }

    void onInfoToggle(CCObject* sender) {
        int i = sender->getTag();
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        if (i < 0 || i > 1) return;
        if (m_infoOpen == i) {
            hideInfo(i);
            m_infoOpen = -1;
            return;
        }
        float delay = 0.f;
        if (m_infoOpen >= 0) {
            hideInfo(m_infoOpen);
            delay = 0.3f;
        }
        showInfo(i, delay);
        m_infoOpen = i;
    }


    // v1.72.2 THE TUTORIAL: its steps point at the menu's real elements (their bounds are read every frame, so it follows them)
    static bool worldRect(CCNode* node, CCRect& out) {
        if (!node || !node->getParent() || !node->isVisible()) return false;
        auto size = node->getContentSize();
        auto a = node->convertToWorldSpace({ 0.f, 0.f });
        auto b = node->convertToWorldSpace({ size.width, size.height });
        out = CCRect(std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y));
        return out.size.width > 1.f && out.size.height > 1.f;
    }

    void startTutorial() {
        if (auto* sc = CCDirector::get()->getRunningScene(); sc && sc->getChildByID("synca-tutorial")) return;
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene || scene->getChildByID("synca-tutorial")) return;
        Ref<BufferMenu> self = this;
        auto tab = [self](int t) {
            return [self, t](CCRect& r) { return static_cast<size_t>(t) < self->m_tabs.size() && worldRect(self->m_tabs[static_cast<size_t>(t)], r); };
        };
        auto go = [self](int t) { return [self, t] { if (self->m_tab != t) self->selectTab(t); }; };
        std::vector<SyncaTutorial::Step> steps;
        steps.push_back({ nullptr, nullptr, "The Sora menu",
            "Press 7 to open or close the Sora menu (Keybinds can change the key). Press Next to go on." });
        steps.push_back({ go(22), tab(22), "Home", "HOME is the start page: the big MACRO button, quick shortcuts and the current theme." });
        // v1.78.0: the bottom-bar button is ONLINE now; the Configs step points at the Configs card of HOME
        steps.push_back({ go(22), [self](CCRect& r) {
                auto* card = self->m_mainLayer ? self->m_mainLayer->getChildByIDRecursive("synca-home-configs") : nullptr;
                return worldRect(card ? card : self->m_tutConfigs, r);
            }, "Configs",
            "CONFIGS saves, loads and manages your setups. ONLINE in the bottom bar shares configs, macros and profiles." });
        steps.push_back({ nullptr, [self](CCRect& r) {
                CCRect a, b;
                if (!worldRect(self->m_tutStagePrev, a) || !worldRect(self->m_tutStageNext, b)) return false;
                float minX = std::min(a.getMinX(), b.getMinX()), minY = std::min(a.getMinY(), b.getMinY());
                r = CCRect(minX, minY, std::max(a.getMaxX(), b.getMaxX()) - minX, std::max(a.getMaxY(), b.getMaxY()) - minY);
                return true;
            }, "Buffer stage",
            "These arrows switch the buffer stage: how many frames Sora buffers your clicks. PER MODE uses your Gamemodes values." });
        steps.push_back({ go(3), tab(3), "Gamemodes", "GAMEMODES: how many ticks your clicks are buffered in each gamemode." });
        steps.push_back({ go(4), tab(4), "Orbs", "ORBS: orb timing, how long a press waits for an orb." });
        steps.push_back({ go(9), tab(9), "Alt Assist",
            "ALT ASSIST: Alternate Assist for wave spam (straight and controlled spam) and orbs, with ten one-tap presets." });
        steps.push_back({ go(22), [self](CCRect& r) { return worldRect(self->m_tutMacro, r); }, "Macro",
            "Click MACRO in the bottom bar, or press F3, to open the Macro panel." });
        steps.push_back({ nullptr, nullptr, "You're all set!",
            "Take your time exploring Sora, be careful when changing advanced settings, and enjoy!" });
        if (auto* t = SyncaTutorial::create(std::move(steps), [](bool) {})) {
            t->m_alive = [self] { return self->getParent() != nullptr && !self->m_closing; };
            t->setID("synca-tutorial");
            scene->addChild(t, 10050);
        }
    }

    void onReplayTutorial(CCObject*) {
        Ref<BufferMenu> self = this;
        geode::queueInMainThread([self] {
            if (self->getParent()) self->startTutorial();
        });
    }

    void onConfigsOpen(CCObject* sender) {
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        if (m_infoOpen >= 0) {
            hideInfo(m_infoOpen);
            m_infoOpen = -1;
        }
        playUiSound("synca-ui-on.wav");
        openConfigsWindow();
    }

    void onOnlineOpen(CCObject* sender) {
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        if (m_infoOpen >= 0) {
            hideInfo(m_infoOpen);
            m_infoOpen = -1;
        }
        playUiSound("synca-ui-on.wav");
        synca::openOnlineWindow();
    }

    void onSocialLink(CCObject* sender) {
        static constexpr char const* KEYS[4] = { "social-youtube", "social-tiktok", "social-discord", "social-github" };
        static constexpr char const* NAMES[4] = { "YouTube", "TikTok", "Discord", "GitHub" };
        int index = std::clamp(sender->getTag(), 0, 3);
        std::string url = synca::socialLink(KEYS[index]);
        if (url.empty()) {
            ::synca::notify(fmt::format("The {} link is not set yet (mod settings > Socials).", NAMES[index]), geode::NotificationIcon::Warning, 2.f);
            return;
        }
        geode::utils::web::openLinkInBrowser(url);
    }

    void buildInfoPanels() {

        auto* infoMenu = CCMenu::create();
        infoMenu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(infoMenu, 60);
        m_infoMenu = infoMenu;
        // v1.66.0: SOCIAL / CHANGELOG / CONFIG / MACRO sit in the BOTTOM BAR and rise in with it
        riseUp(infoMenu, 0.30f);
        static constexpr char const* BUTTON_NAMES[2] = { "SOCIALS", "CHANGELOG" };
        for (int i = 0; i < 2; ++i) {
            float w = i == 0 ? 104.f : 120.f;
            if (i == 0) {   // v1.66.2: SOCIAL is not in the bar any more (the links are in the sidebar); its panel stays for the code that opens it
                m_infoArrow[0] = CCDrawNode::create();
                m_infoArrow[0]->setVisible(false);
                m_mainLayer->addChild(m_infoArrow[0]);   // kept alive (hideInfo / showInfo turn it)
                continue;
            }
            auto* body = CCNode::create();
            body->setContentSize({ w, 24.f });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            if (auto* pill = gelPanel(w, 24.f, ccc4(122, 36, 100, 255), 9.f, false)) {
                pill->setPosition({ w / 2.f, 12.f });
                body->addChild(pill);
            }
            auto* arrow = CCDrawNode::create();
            CCPoint tri[3] = { { -5.f, 3.f }, { 5.f, 3.f }, { 0.f, -4.f } };
            arrow->drawPolygon(tri, 3, neonPremul({ 1.f, 0.88f, 0.69f, 1.f }), 0.f, neonPremul({ 0.f, 0.f, 0.f, 0.f }));
            arrow->setPosition({ 16.f, 12.f });
            body->addChild(arrow, 2);
            m_infoArrow[i] = arrow;
            auto* label = synca::trLabel(BUTTON_NAMES[i], synca::fontDisplay());
            label->limitLabelWidth(w - 40.f, 0.42f, 0.25f);
            label->setPosition({ w / 2.f + 8.f, 12.5f });
            body->addChild(label, 2);
            auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(BufferMenu::onInfoToggle));
            item->setTag(i);
            item->setPosition(layoutPoint(CENTER_X - 110.f, STRIP_Y));
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.05f);
            infoMenu->addChild(item);
        }
        // ONLINE (v1.78.0, was CONFIGS): Sora Online opens in a window of its own (src/configs_ui.cpp); CONFIGS stays on the HOME card
        {
            constexpr float W = 104.f;
            auto* body = CCNode::create();
            body->setContentSize({ W, 24.f });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            if (auto* pill = gelPanel(W, 24.f, ccc4(204, 56, 172, 255), 9.f, false)) {
                pill->setPosition({ W / 2.f, 12.f });
                body->addChild(pill);
            }
            auto* label = synca::trLabel("ONLINE", synca::fontDisplay());
            label->limitLabelWidth(W - 20.f, 0.42f, 0.25f);
            label->setPosition({ W / 2.f, 12.5f });
            body->addChild(label, 2);
            auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(BufferMenu::onOnlineOpen));
            item->setID("synca-online-button");
            item->setPosition(layoutPoint(CENTER_X + 14.f, STRIP_Y));
            m_tutConfigs = item;
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.05f);
            infoMenu->addChild(item);
        }

        for (int i = 0; i < 2; ++i) {
            float h = m_infoHeight[i];
            auto* panel = CCNode::create();
            panel->setContentSize({ INFO_W, h });
            panel->ignoreAnchorPointForPosition(false);
            panel->setAnchorPoint({ 0.5f, 0.5f });
            panel->setPosition({ INFO_X, infoHiddenY(i) });
            panel->setVisible(false);
            if (auto* back = gelPanel(INFO_W, h, ccc4(34, 16, 48, 252), 16.f)) {
                back->setPosition({ INFO_W / 2.f, h / 2.f });
                panel->addChild(back);
            }
            if (auto* band = gelPanel(INFO_W - 20.f, 24.f, ccc4(204, 56, 172, 255), 9.f, false)) {
                band->setPosition({ INFO_W / 2.f, h - 20.f });
                panel->addChild(band, 1);
            }
            auto* title = synca::trLabel(i == 0 ? "SOCIALS" : "CHANGELOG", synca::fontDisplay());
            title->setScale(0.5f);
            title->setPosition({ INFO_W / 2.f, h - 19.f });
            panel->addChild(title, 2);
            {
                auto* xMenu = CCMenu::create();
                xMenu->setPosition({ 0.f, 0.f });
                panel->addChild(xMenu, 6);
                auto* x = actionItem("X", menu_selector(BufferMenu::onInfoToggle), i, 26.f, 20.f, ccc4(150, 30, 60, 255));
                x->setPosition({ INFO_W - 26.f, h - 20.f });
                xMenu->addChild(x);
            }
            m_mainLayer->addChild(panel, 250);
            m_infoPanel[i] = panel;
        }

        {
            static constexpr char const* ICONS[4] = { "social-youtube.png", "social-tiktok.png", "social-discord.png", "social-github.png" };
            static constexpr char const* NAMES[4] = { "YouTube", "TikTok", "Discord", "GitHub" };
            auto* menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_infoPanel[0]->addChild(menu, 3);

            static constexpr char const* LINK_KEYS[4] = { "social-youtube", "social-tiktok", "social-discord", "social-github" };
            std::vector<int> shown;
            for (int k = 0; k < 4; ++k) {
                if (!synca::socialLink(LINK_KEYS[k]).empty()) shown.push_back(k);
            }
            for (int j = 0; j < static_cast<int>(shown.size()); ++j) {
                int i = shown[j];
                auto* body = CCNode::create();
                body->setContentSize({ 66.f, 82.f });
                body->ignoreAnchorPointForPosition(false);
                body->setAnchorPoint({ 0.5f, 0.5f });
                // each on its brand's colour (YouTube red, TikTok black, Discord blurple, GitHub grey), painted on the canvas
                static constexpr ccColor4B BRAND[4] = { { 230, 33, 23, 255 }, { 22, 22, 26, 255 }, { 88, 101, 242, 255 }, { 70, 74, 82, 255 } };
                // brand colours are never shifted by the colour theme
                if (auto* tile = synca::paintedPanel(66.f, 82.f, 14.f, GlassKind::Button, BRAND[i], 1.f, false)) {
                    tile->setPosition({ 33.f, 41.f });
                    body->addChild(tile, -1);
                }
                char const* iconName = ICONS[i];
                std::string path = Mod::get()->expandSpriteName(iconName).c_str();
                if (auto* icon = CCSprite::create(path.c_str())) {
                    icon->setScale(54.f / std::max(1.f, icon->getContentSize().width));
                    icon->setPosition({ 33.f, 52.f });
                    body->addChild(icon);
                }
                auto* name = synca::trLabel(NAMES[i], synca::fontDisplay());
                name->limitLabelWidth(64.f, 0.36f, 0.22f);
                name->setPosition({ 33.f, 12.f });
                body->addChild(name);
                auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, menu_selector(BufferMenu::onSocialLink));
                item->setTag(i);
                item->setPosition({ INFO_W / 2.f + (j - (static_cast<int>(shown.size()) - 1) / 2.f) * 82.f, m_infoHeight[0] / 2.f - 18.f });
                menu->addChild(item);
            }
        }

        {
            struct Entry { std::string tag; std::string text; };
            struct Version { std::string name; std::vector<Entry> entries; };
            std::vector<Version> versions;
            auto parsed = Mod::get()->getMetadata().getChangelog();
            if (parsed) {
                std::istringstream lines(*parsed);
                std::string line;
                while (std::getline(lines, line) && versions.size() < 14) {
                    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                    if (line.rfind("# ", 0) == 0) {
                        versions.push_back({ line.substr(2), {} });
                    }
                    else if (line.rfind("- ", 0) == 0 && !versions.empty()) {
                        std::string text = line.substr(2);
                        text.erase(std::remove(text.begin(), text.end(), '`'), text.end());
                        std::string tag = "REWORKED";
                        auto strip = [&](char const* prefix, char const* name) {
                            std::string p = prefix;
                            if (text.rfind(p, 0) == 0) { tag = name; text = text.substr(p.size()); return true; }
                            return false;
                        };
                        if (!strip("New: ", "ADDED") && !strip("New ", "ADDED") && !strip("Fixed: ", "FIXED") && !strip("Fixed ", "FIXED") && !strip("Removed ", "REMOVED")) {
                            tag = "REWORKED";
                        }
                        size_t stop = text.find(". ");
                        if (stop != std::string::npos && stop > 60) text = text.substr(0, stop + 1);
                        if (text.size() > 260) text = text.substr(0, 257) + "...";
                        if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
                        versions.back().entries.push_back({ tag, text });
                    }
                }
            }
            if (versions.empty()) versions = {
                { "v1.15.0", { { "ADDED", "The path is long enough for the whole delay window (up to 320 ticks)." },
                               { "REWORKED", "Long cube / ball delays test every single tick, so a frame-perfect jump is never skipped." },
                               { "REWORKED", "The route search covers a 120 tick window every 1-2 ticks." } } },
                { "v1.14", { { "ADDED", "Menu music: the game's menu music fades out, Sora's fades in, and the other way round." },
                             { "ADDED", "Update popup that installs a new release for you; sounds for the lightning intro." },
                             { "FIXED", "Sounds were missing from the package. The package is much smaller." },
                             { "REWORKED", "Sliders: a glowing purple fill and a white line handle." } } },
                { "v1.13", { { "ADDED", "Graph tab with the learned rhythm and an osu-style manual calibration." },
                             { "ADDED", "Search box with a forecast, mouse wheel scrolling and new scrollbars." },
                             { "ADDED", "Welcome slides and the lightning intro; your own game icons and orbs in the menu." },
                             { "FIXED", "The stage snapped back when Auto switch by level % was on." },
                             { "FIXED", "Path and auto wave release lag in wave and ball." } } },
                { "v1.12", { { "ADDED", "Alternate assist forecast error, real-vs-ghost trail, ghost audit and death-log.txt." } } },
                { "v1.11", { { "ADDED", "Long-delay bypass and a resize handle for the F9 terminal." },
                             { "FIXED", "Stage cycle and the pause menu readout." } } },
                { "v1.10", { { "FIXED", "Per-gamemode delays are used on every stage if you switch that on." },
                             { "REWORKED", "The engine was split into modules." } } },
                { "v1.9", { { "FIXED", "Freeze with auto wave release at 10 CPS; lag with predicted moving hazards." },
                            { "ADDED", "CHECK MY SETUP, a watchdog, orb timings up to 120 ticks." } } },
            };
            float scrollW = INFO_W - 24.f;
            float scrollH = m_infoHeight[1] - 52.f;
            m_changeScroll = ScrollLayer::create({ scrollW, scrollH });
            if (m_changeScroll) {
                m_changeScroll->setStealingTouches(true);
                m_changeScroll->ignoreAnchorPointForPosition(false);
                m_changeScroll->setAnchorPoint({ 0.5f, 0.5f });
                m_changeScroll->setMouseEnabled(false);
                m_changeScroll->setTouchEnabled(false);
                m_changeScroll->setPosition({ INFO_W / 2.f, scrollH / 2.f + 8.f });
                m_infoPanel[1]->addChild(m_changeScroll, 3);
                struct Placed { CCNode* node; float top; float x; };
                std::vector<Placed> placed;
                float cursor = 6.f;
                for (auto const& version : versions) {
                    auto* head = synca::trLabel(version.name.c_str(), synca::fontDisplay());
                    synca::fitLabel(head, scrollW - 20.f, 40.f, 0.56f, 0.3f, false);
                    head->setAnchorPoint({ 0.f, 1.f });
                    head->setColor({ 255, 238, 249 });
                    placed.push_back({ head, cursor, 8.f });
                    m_changeScroll->m_contentLayer->addChild(head);
                    cursor += std::max(26.f, head->getScaledContentSize().height) + 8.f;
                    for (auto const& entry : version.entries) {
                        ccColor3B color = entry.tag == "ADDED" ? ccColor3B{ 140, 230, 160 } : entry.tag == "FIXED" ? ccColor3B{ 255, 184, 110 }
                            : entry.tag == "REWORKED" ? ccColor3B{ 240, 170, 255 } : ccColor3B{ 255, 130, 140 };
                        auto* tagLabel = synca::trLabel(entry.tag.c_str(), synca::fontDisplay());
                        synca::fitLabel(tagLabel, 84.f, 18.f, 0.36f, 0.2f, false);
                        tagLabel->setAnchorPoint({ 0.f, 1.f });
                        tagLabel->setColor(color);
                        placed.push_back({ tagLabel, cursor + 2.f, 8.f });
                        float textScale = 0.66f;
                        std::string wrapped = wrapText(synca::fontBody(), entry.text, textScale, scrollW - 118.f);
                        auto* text = synca::trLabel(wrapped.c_str(), synca::fontBody());
                        text->setScale(textScale);
                        text->setAnchorPoint({ 0.f, 1.f });
                        text->setColor({ 222, 210, 238 });
                        placed.push_back({ text, cursor, 100.f });
                        m_changeScroll->m_contentLayer->addChild(tagLabel);
                        m_changeScroll->m_contentLayer->addChild(text);
                        cursor += std::max(18.f, text->getScaledContentSize().height) + 10.f;
                    }
                    cursor += 8.f;
                }
                float contentH = std::max(scrollH, cursor + 6.f);
                m_changeScroll->m_contentLayer->setContentSize({ scrollW, contentH });
                for (auto const& p : placed) {
                    p.node->setPosition({ p.x, contentH - p.top });
                }
                m_changeScroll->scrollToTop();
                addScrollbar(m_changeScroll, m_infoPanel[1], INFO_W - 8.f, MENU_HEIGHT - (scrollH / 2.f + 8.f), scrollH);
            }
        }
    }

    // ===================== TOPBAR, DOG, WEBSITE EFFECTS =====================
    static bool menuMusicOn() { return Mod::get()->getSavedValue<bool>("studio-menu-music", true); }
    static bool menuSoundOn() { return Mod::get()->getSavedValue<bool>("studio-menu-sfx", true); }

    // concave shapes are drawn as triangles from the centre (a polygon fill assumes a convex shape)
    static void fillFan(CCDrawNode* d, CCPoint centre, std::vector<CCPoint> const& ring, ccColor4F c) {
        for (size_t i = 0; i < ring.size(); ++i) {
            CCPoint tri[3] = { centre, ring[i], ring[(i + 1) % ring.size()] };
            d->drawPolygon(tri, 3, c, 0.f, { 0.f, 0.f, 0.f, 0.f });
        }
    }

    static void drawStarIcon(CCDrawNode* d, float r, ccColor4F c) {
        std::vector<CCPoint> ring;
        for (int i = 0; i < 10; ++i) {
            float a = 1.5707963f + static_cast<float>(i) * 0.6283185f;
            float rr = (i % 2) ? r * 0.44f : r;
            ring.push_back({ std::cos(a) * rr, std::sin(a) * rr });
        }
        fillFan(d, { 0.f, 0.f }, ring, c);
    }

    static void drawNoteIcon(CCDrawNode* d, ccColor4F c) {
        neonDisc(d, { -2.6f, -4.6f }, 3.2f, c, 12);
        d->drawSegment({ 0.2f, -4.2f }, { 0.2f, 7.5f }, 1.1f, c);
        d->drawSegment({ 0.2f, 7.5f }, { 6.2f, 4.2f }, 1.0f, c);
        d->drawSegment({ 6.2f, 4.2f }, { 5.2f, 1.4f }, 1.0f, c);
    }

    static void drawSpeakerIcon(CCDrawNode* d, ccColor4F c, bool on) {
        CCPoint box[4] = { { -8.f, -2.8f }, { -4.2f, -2.8f }, { -4.2f, 2.8f }, { -8.f, 2.8f } };
        d->drawPolygon(box, 4, c, 0.f, { 0.f, 0.f, 0.f, 0.f });
        CCPoint cone[4] = { { -4.2f, -2.8f }, { 0.6f, -6.8f }, { 0.6f, 6.8f }, { -4.2f, 2.8f } };
        d->drawPolygon(cone, 4, c, 0.f, { 0.f, 0.f, 0.f, 0.f });
        if (on) {
            for (int wave = 0; wave < 2; ++wave) {
                float r = 4.2f + static_cast<float>(wave) * 3.6f;
                CCPoint prev { std::cos(-0.7f) * r + 1.2f, std::sin(-0.7f) * r };
                for (int i = 1; i <= 6; ++i) {
                    float a = -0.7f + 1.4f * static_cast<float>(i) / 6.f;
                    CCPoint p { std::cos(a) * r + 1.2f, std::sin(a) * r };
                    d->drawSegment(prev, p, 0.85f, c);
                    prev = p;
                }
            }
        }
        else {
            d->drawSegment({ 3.f, -4.f }, { 8.f, 4.f }, 0.9f, c);
            d->drawSegment({ 3.f, 4.f }, { 8.f, -4.f }, 0.9f, c);
        }
    }

    void paintSiteIcons() {
        ccColor4F on = neonPremul({ 1.f, 0.82f, 0.95f, 1.f });
        ccColor4F off = neonPremul({ 0.8f, 0.52f, 0.7f, 0.7f });
        auto swap = [](CCSprite* s, char const* file, bool lit) {
            if (!s) return;
            if (auto* tex = synca::kit::fxArt(file)) s->setTexture(tex);
            s->setColor(lit ? ccColor3B { 255, 232, 250 } : ccColor3B { 200, 140, 180 });
            s->setOpacity(lit ? 255 : 190);
        };
        swap(m_musicArt, menuMusicOn() ? "fxart-icon-music.png" : "fxart-icon-music-off.png", menuMusicOn());
        swap(m_soundArt, menuSoundOn() ? "fxart-icon-sound.png" : "fxart-icon-sound-off.png", menuSoundOn());
        if (m_musicIcon) {
            m_musicIcon->clear();
            drawNoteIcon(m_musicIcon, menuMusicOn() ? on : off);
            if (!menuMusicOn()) m_musicIcon->drawSegment({ -7.5f, 7.5f }, { 7.5f, -7.5f }, 1.1f, neonPremul({ 1.f, 0.4f, 0.55f, 1.f }));
        }
        if (m_soundIcon) {
            m_soundIcon->clear();
            drawSpeakerIcon(m_soundIcon, menuSoundOn() ? on : off, menuSoundOn());
        }
    }

    // a square picture with rounded corners (the stencil is the shape, the picture only shows inside it)
    static CCNode* roundedPicture(char const* file, float size, float radius) {
        auto* stencil = CCDrawNode::create();
        auto shape = gelShape(-size / 2.f, -size / 2.f, size, size, radius, radius);
        stencil->drawPolygon(shape.data(), static_cast<unsigned int>(shape.size()), { 1.f, 1.f, 1.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f });
        auto* clip = CCClippingNode::create(stencil);
        clip->setAlphaThreshold(0.5f);
        if (auto* picture = CCSprite::create(file)) {
            picture->setScale(size / std::max(1.f, picture->getContentSize().width));
            clip->addChild(picture);
        }
        return clip;
    }

    CCMenuItemSpriteExtra* topbarButton(CCNode* icon, SEL_MenuHandler handler, float x) {
        auto* body = CCNode::create();
        body->setContentSize({ 26.f, 26.f });
        body->ignoreAnchorPointForPosition(false);
        body->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* pill = gelPanel(26.f, 26.f, ccc4(96, 18, 80, 240), 13.f, false)) {   // v1.80.0 round, like the kit
            pill->setPosition({ 13.f, 13.f });
            body->addChild(pill);
        }
        icon->setPosition({ 13.f, 13.f });
        body->addChild(icon, 2);
        auto* item = CCMenuItemSpriteExtra::create(body, nullptr, this, handler);
        item->setPosition(layoutPoint(x, BOTTOM_Y));
        return item;
    }

    // the topbar slides down into place (the website's navigation drops in when the page opens)
    // ================================================================ v1.66.0 THE CENTRE
    // HOME: "Welcome to", the painted SYNCA logo with its swoosh, the tagline, blooming flowers and four cards (macro, editor, settings,
    // themes). Any other tab: its icon in a glowing ring, its name in the title font and what it is for. The old one floats away, the new one
    // rises in.
    CCNode* m_hero = nullptr;
    CCNode* m_tutButton = nullptr;
    int m_heroTab = -1;
    CCLabelBMFont* m_fpsLabel = nullptr;

    static char const* tabBlurb(int tab) {
        switch (tab) {
            case 0: return "The input buffer: when a click would kill you, the ghost finds the nearby tick that saves it.";
            case 1: return "Orbs, pads, portals, moving hazards: how much the ghost understands of the level.";
            case 2: return "What Sora draws: the path, the heatmap, the HUD, and the physics rate.";
            case 3: return "A delay window for every gamemode, and the wave, robot and dash releases.";
            case 4: return "Each orb's own timing window.";
            case 5: return "Every key of Sora: click one, then press its new key.";
            case 6: return "Your spam rhythm and the manual calibration.";
            case 7: return "The long route preview and the edge-by-edge assist.";
            case 8: return "Click bias, orb margin, the adaptive buffer and the stage bands.";
            case 9: return "The alternate wave assist: how it learns your rhythm and how far it may correct.";
            case 10: return "Straight fly and the ship guard for tight corridors.";
            case 11: return "On-screen info, sounds and flashes. Everything optional.";
            case 12: return "The colours of the whole game.";
            case 13: return "The menu in 18 languages.";
            case 14: return "Whole setups in one press, and your saved configs.";
            case 16: return "How deep the ghost looks, and what it assumes.";
            case 17: return "What Sora learned about the level you are in.";
            case 18: return "New things, still being tested.";
            case 19: return "Themes, your own picture and character, fonts, the HUD and how the menu moves.";
            case 20: return "Click sounds that follow your real clicks, for videos.";
            case 21: return "Stages that change with your progress in the level.";
            default: return "";
        }
    }

    static int tabIcon(int tab) {
        using namespace synca::uiart;
        static constexpr int ICONS[23] = { IC_BASIC, IC_SMART, IC_VISUALS, IC_GAMEMODES, IC_ORBS, IC_KEYBINDS, IC_GRAPH, IC_PATH, IC_TUNING, IC_ASSIST,
            IC_FLY, IC_FUN, IC_DISPLAY, IC_LANGUAGE, IC_PRESETS, IC_MACRO, IC_ENGINE, IC_LEVEL, IC_EXPERIMENTAL, IC_THEMES, IC_CLICKSYNC, IC_BANDS, IC_HOME };
        return ICONS[std::clamp(tab, 0, 22)];
    }

    // ---------------------------------------------------------------- v1.82.2: collapse arrows and the eye

    // a small glass tab with a chevron (or a picture) on it
    CCMenuItemSpriteExtra* chromeButton(float w, float h, char const* art, float artW, bool flip, std::function<void()> fn, CCSprite** artOut = nullptr) {
        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        if (auto* p = gelPanel(w, h, ccc4(70, 26, 86, 235), std::min(w, h) / 2.f, false)) {
            p->setPosition({ w / 2.f, h / 2.f });
            body->addChild(p);
        }
        if (auto* a = synca::kit::artSprite(art, artW)) {
            if (flip) a->setScaleX(-a->getScaleX());
            a->setPosition({ w / 2.f, h / 2.f });
            body->addChild(a, 1);
            if (artOut) *artOut = a;
        }
        auto* item = geode::cocos::CCMenuItemExt::createSpriteExtra(body, [fn](CCMenuItemSpriteExtra*) { fn(); });
        item->setUserFlag("synca-fx", true);
        synca::motion::Hover::attach(item, 1.08f);
        return item;
    }

    void buildChrome(float leftEdge) {
        m_chromeMenu = CCMenu::create();
        m_chromeMenu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(m_chromeMenu, 40);
        m_leftArrow = chromeButton(14.f, 40.f, "fxart-icon-chevron.png", 9.f, true, [this] { slidePanel(true); });
        m_leftArrow->setPosition(layoutPoint(leftEdge + 9.f, 340.f));
        m_chromeMenu->addChild(m_leftArrow);
        m_rightArrow = chromeButton(14.f, 40.f, "fxart-icon-chevron.png", 9.f, false, [this] { slidePanel(false); });
        m_rightArrow->setPosition(layoutPoint(SETTINGS_X0 - 9.f, 340.f));
        m_chromeMenu->addChild(m_rightArrow);
        m_eyeMenu = CCMenu::create();
        m_eyeMenu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(m_eyeMenu, 60);
        auto* eye = chromeButton(30.f, 22.f, "fxart-icon-eye.png", 18.f, false, [this] { toggleUi(); }, &m_eyeIcon);
        eye->setPosition(layoutPoint(CENTER_X - 286.f, 34.f));
        m_eyeMenu->addChild(eye);
    }

    // a side panel glides out of view (its arrow stays on the screen edge, pointing back in) or back
    void slidePanel(bool left) {
        bool& collapsed = left ? m_leftCollapsed : m_rightCollapsed;
        collapsed = !collapsed;
        auto* slide = left ? m_leftSlide : m_rightSlide;
        auto* arrow = left ? m_leftArrow : m_rightArrow;
        if (!slide || !arrow) return;
        float away = left ? -(SIDEBAR_WIDTH + 24.f) : (MENU_WIDTH - SETTINGS_X0 + 24.f);
        CCPoint to { collapsed ? away : 0.f, 0.f };
        CCPoint home = left ? layoutPoint(SIDEBAR_WIDTH + 9.f, 340.f) : layoutPoint(SETTINGS_X0 - 9.f, 340.f);
        CCPoint edge = left ? layoutPoint(9.f, 340.f) : layoutPoint(MENU_WIDTH - 9.f, 340.f);
        float d = motion::on(motion::settings.transitions) && !motion::settings.reduced ? 0.2f : 0.f;
        slide->stopAllActions();
        arrow->stopAllActions();
        if (d > 0.f) {
            slide->runAction(CCEaseSineInOut::create(CCMoveTo::create(d, to)));
            arrow->runAction(CCEaseSineInOut::create(CCMoveTo::create(d, collapsed ? edge : home)));
        }
        else {
            slide->setPosition(to);
            arrow->setPosition(collapsed ? edge : home);
        }
        // the chevron turns round: it points the way the panel will go
        if (auto* kids = arrow->getNormalImage() ? arrow->getNormalImage()->getChildren() : nullptr) {
            for (auto* c : CCArrayExt<CCNode*>(kids))
                if (auto* s = typeinfo_cast<CCSprite*>(c)) s->setScaleX(-s->getScaleX());
        }
    }

    // UI off: everything fades out except the background and the eye; UI on: it all comes back as it was (collapsed panels stay collapsed)
    void toggleUi() {
        m_uiHidden = !m_uiHidden;
        float d = motion::on(motion::settings.transitions) ? 0.18f : 0.f;
        if (m_eyeIcon) {
            if (auto* f = synca::kit::artSprite(m_uiHidden ? "fxart-icon-eye-off.png" : "fxart-icon-eye.png", 18.f)) m_eyeIcon->setDisplayFrame(f->displayFrame());
        }
        if (m_uiHidden) {
            m_uiFades.clear();
            m_uiHiddenNodes.clear();
            std::function<void(CCNode*)> collect = [&](CCNode* n) {
                if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(n)) m_uiFades.push_back({ n, rgba->getOpacity() });
                if (auto* kids = n->getChildren()) for (auto* c : CCArrayExt<CCNode*>(kids)) collect(c);
            };
            for (auto* c : CCArrayExt<CCNode*>(m_mainLayer->getChildren())) {
                if (c->getZOrder() <= -11 || c == m_eyeMenu || !c->isVisible()) continue;   // the scene behind and the eye stay
                m_uiHiddenNodes.push_back(c);
                collect(c);
            }
            for (auto& [n, o] : m_uiFades) {
                n->stopActionByTag(0x5EE);
                if (d > 0.f) {
                    auto* a = CCFadeTo::create(d, 0);
                    a->setTag(0x5EE);
                    n->runAction(a);
                }
                else if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(n.data())) rgba->setOpacity(0);
            }
            for (auto& n : m_uiHiddenNodes) {
                auto* a = CCSequence::create(CCDelayTime::create(d), CCHide::create(), nullptr);
                a->setTag(0x5EF);
                n->runAction(a);
            }
        }
        else {
            for (auto& n : m_uiHiddenNodes) {
                n->stopActionByTag(0x5EF);
                n->setVisible(true);
            }
            for (auto& [n, o] : m_uiFades) {
                n->stopActionByTag(0x5EE);
                if (d > 0.f) {
                    auto* a = CCFadeTo::create(d, o);
                    a->setTag(0x5EE);
                    n->runAction(a);
                }
                else if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(n.data())) rgba->setOpacity(o);
            }
            m_uiFades.clear();
            m_uiHiddenNodes.clear();
        }
    }

    CCMenuItemSpriteExtra* heroCard(int tag, int icon, char const* title, char const* sub, float w, float h) {        auto* body = CCNode::create();
        body->setContentSize({ w, h });
        if (auto* plate = gelPanel(w, h, ccc4(52, 24, 80, 255), 14.f)) {
            plate->setPosition({ w / 2.f, h / 2.f });
            body->addChild(plate, 0);
        }
        // v1.74.0 the kit's card: a big icon over the name, nothing else (the name is the only text, so it can be large)
        (void)sub;
        auto* ic = synca::kit::icon(icon, 32.f, themeColor({ 246, 214, 255 }));
        ic->setPosition({ w / 2.f, h * 0.63f });
        body->addChild(ic, 2);
        auto* name = synca::trLabel(title, synca::fontDisplay());
        synca::fitLabel(name, w - 20.f, 26.f, 0.62f, 0.3f);
        name->setColor({ 255, 244, 255 });
        name->setPosition({ w / 2.f, h * 0.25f });
        body->addChild(name, 2);
        // v1.82.2: calmer: no running light round the card (the owner: too much bloom)
        synca::kit::hueGlaze(body, w, h, 14.f, 30);
        // v1.80.0 each card its own corners (round, cut, broken); v1.81.0: some lines stand a little outside the card, some run inside it
        synca::kit::kitFrame(body, w, h, tag % 4, 55, (tag % 2) ? 3.f : -2.f);
        synca::kit::glint(body, { w - 6.f, h - 6.f }, 14.f);
        auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onHeroCard));
        item->setTag(tag);
        item->setUserFlag("synca-fx", true);
        synca::motion::Hover::attach(item, 1.05f);
        return item;
    }

    void onHeroCard(CCObject* sender) {
        switch (sender->getTag()) {
            case 0: onTopbarMacro(sender); break;
            case 1: {
                synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
                if (!GameManager::get()->m_playLayer) {
                    ::synca::notify("Open a level first: the macro editor works on the level you are in.", geode::NotificationIcon::Info, 2.f);
                    break;
                }
                onClose(nullptr);
                geode::queueInMainThread([] { synca::mc::openEditor(); });
                break;
            }
            case 2: {
                // v1.79.0 PRESS -> TRANSFORM -> REVEAL (the reference's strip): the card flies into the settings panel as a plate of light,
                // the panel's border draws itself round, then the page rises in
                auto* node = typeinfo_cast<CCNode*>(sender);
                if (node && m_rightPanel) {
                    synca::theme::morphFlashFrom(synca::theme::screenRect(node), synca::theme::screenRect(m_rightPanel), 0.6f);
                    auto sz = m_rightPanel->getContentSize();
                    synca::kit::revealBorder(m_rightPanel, { sz.width / 2.f, sz.height / 2.f }, sz.width, sz.height, 20.f, motion::dur(0.25f),
                        themeColor({ 255, 160, 240 }));
                }
                selectTab(8);
                break;
            }
            case 4: onConfigsOpen(sender); break;
            case 5: onOnlineOpen(sender); break;
            default:
                synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
                synca::theme::openGallery();
                break;
        }
    }

    void updateCenterHero(int tab) {
        if (m_indexing || !m_mainLayer || tab == m_heroTab) return;
        int from = m_heroTab;
        m_heroTab = tab;
        bool move = motion::on(motion::settings.transitions) && !motion::settings.reduced && from >= 0;
        if (m_hero) {
            auto* old = m_hero;
            if (move) {
                // the old one floats up and away
                old->runAction(CCSequence::create(CCSpawn::create(CCEaseSineIn::create(CCMoveBy::create(motion::dur(0.3f), { 0.f, 26.f })),
                    CCScaleTo::create(motion::dur(0.3f), 0.96f), nullptr), CCRemoveSelf::create(), nullptr));
                std::function<void(CCNode*)> fade = [&](CCNode* n) {
                    if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(n)) n->runAction(CCFadeOut::create(motion::dur(0.25f)));
                    if (typeinfo_cast<CCLabelBMFont*>(n)) return;
                    if (auto* kids = n->getChildren()) for (auto* c : CCArrayExt<CCNode*>(kids)) fade(c);
                };
                fade(old);
            }
            else {
                old->removeFromParent();
            }
        }
        auto* hero = CCNode::create();
        hero->setContentSize({ 660.f, MENU_HEIGHT });
        m_mainLayer->addChild(hero, 1);
        m_hero = hero;
        constexpr float CX = CENTER_X;   // v1.81.0: between the sidebar and the wider settings window
        if (tab == 22) {
            // the light along the bottom (behind everything) and the big logo
            auto* welcome = synca::trLabel("Welcome to", synca::fontDisplay());
            synca::fitLabel(welcome, 300.f, 46.f, 1.1f, 0.4f);
            welcome->setColor({ 255, 240, 255 });
            welcome->setPosition(layoutPoint(CX - 186.f, 160.f));
            hero->addChild(welcome, 3);
            if (auto* logo = synca::kit::logo(400.f, !s_quietOpen)) {
                logo->setPosition(layoutPoint(CX, 214.f));
                hero->addChild(logo, 2);
            }
            auto* tag = synca::trLabel("The ultimate Geometry Dash assistant.", synca::fontBody());
            synca::fitLabel(tag, 460.f, 30.f, 1.0f, 0.5f);
            tag->setColor({ 240, 225, 255 });
            tag->setPosition(layoutPoint(CX, 372.f));
            hero->addChild(tag, 3);
            auto* menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            hero->addChild(menu, 4);
            // v1.75.1 TUTORIAL: shows the tour again any time
            {
                constexpr float TW = 96.f, TH = 24.f;
                auto* body = CCNode::create();
                body->setContentSize({ TW, TH });
                if (auto* plate = gelPanel(TW, TH, ccc4(255, 46, 166, 255), TH / 2.f, false)) {
                    plate->setPosition({ TW / 2.f, TH / 2.f });
                    body->addChild(plate, 0);
                }
                auto* ic = synca::kit::icon(synca::uiart::IC_SPARK, 14.f, { 255, 255, 255 });
                ic->setPosition({ 18.f, TH / 2.f });
                body->addChild(ic, 2);
                auto* name = synca::trLabel("Tutorial", synca::fontDisplay());
                synca::fitLabel(name, TW - 40.f, 20.f, 0.5f, 0.25f);
                name->setPosition({ TW / 2.f + 8.f, TH / 2.f + 1.f });
                body->addChild(name, 2);

                auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onReplayTutorial));
                item->setUserFlag("synca-fx", true);
                synca::motion::Hover::attach(item, 1.06f);
                item->setPosition(layoutPoint(CX + 254.f, 34.f));   // v1.82.2: tucked into the top corner
                menu->addChild(item);
                m_tutButton = item;
            }
            // the big MACRO button (it grows into the macro window), a blossom branch at its corner
            {
                constexpr float BW = 300.f, BH = 66.f;
                auto* body = CCNode::create();
                body->setContentSize({ BW, BH });
                if (auto* plate = gelPanel(BW, BH, ccc4(255, 46, 166, 255), 18.f)) {
                    plate->setPosition({ BW / 2.f, BH / 2.f });
                    body->addChild(plate, 0);
                }
                // v1.79.0 the reference's play disc (fxart-play-disc.png: a white glossy disc, the pink play sign); the painted one if missing
                if (auto* disc = synca::kit::playDisc(62.f)) {
                    disc->setPosition({ 44.f, BH / 2.f });
                    body->addChild(disc, 1);
                }
                else {
                    if (auto* plate = gelPanel(46.f, 46.f, ccc4(255, 246, 252, 255), 23.f, false)) {
                        plate->setPosition({ 44.f, BH / 2.f });
                        body->addChild(plate, 1);
                    }
                    auto* ic = synca::kit::icon(synca::uiart::IC_MACRO, 28.f, { 236, 40, 160 });
                    ic->setPosition({ 44.f, BH / 2.f });
                    body->addChild(ic, 2);
                }
                auto* name = synca::trLabel("Macro", synca::fontDisplay());
                name->setAnchorPoint({ 0.f, 0.5f });
                synca::fitLabel(name, 180.f, 34.f, 1.0f, 0.4f, false);
                name->setAnchorPoint({ 0.f, 0.5f });
                name->setPosition({ 82.f, BH / 2.f + 8.f });
                body->addChild(name, 2);
                auto* sub = synca::trLabel("Open the macro panel!", synca::fontBody());
                sub->setAnchorPoint({ 0.f, 0.5f });
                synca::fitLabel(sub, 190.f, 18.f, 0.7f, 0.35f, false);
                sub->setAnchorPoint({ 0.f, 0.5f });
                sub->setColor({ 255, 225, 250 });
                sub->setPosition({ 84.f, BH / 2.f - 13.f });
                body->addChild(sub, 2);
                synca::kit::shineEvery(body, BW, BH, 18.f, 3.6f, 0.8f);
                // v1.82.2: no white-hot glow round it any more: the glass and its shine do the work
                synca::kit::hueGlaze(body, BW, BH, 18.f, 50);
                auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onHeroCard));
                item->setTag(0);
                item->setUserFlag("synca-fx", true);
                synca::motion::Hover::attach(item, 1.04f);
                item->setPosition(layoutPoint(CX, 438.f));
                menu->addChild(item);
                // v1.79.0: blossom sprays on two of its corners (the reference's pill), on top of the button, never taking its clicks
                {
                    auto* holder = CCNode::create();
                    holder->setPosition(layoutPoint(CX, 438.f) - CCPoint(BW / 2.f, BH / 2.f));
                    hero->addChild(holder, 5);
                    synca::kit::sakuraCorners(holder, BW, BH, 96.f, synca::kit::CORNER_TR | synca::kit::CORNER_BL, 0.9f);
                }
            }
            struct C {
                int tag;
                int icon;
                char const* title;
                char const* sub;
            };
            // v1.74.0 the kit's four: Editor, Settings, Online, Configs (Themes stays in the sidebar)
            C cards[4] = { { 1, synca::uiart::IC_EDITOR, "Editor", "" }, { 2, synca::uiart::IC_SETTINGS, "Settings", "" },
                { 5, synca::uiart::IC_SOCIAL, "Online", "" }, { 4, synca::uiart::IC_CONFIG, "Configs", "" } };
            for (int i = 0; i < 4; ++i) {
                auto* card = heroCard(cards[i].tag, cards[i].icon, cards[i].title, cards[i].sub, 114.f, 78.f);
                card->setPosition(layoutPoint(CX - 186.f + 124.f * i, 530.f));
                if (cards[i].tag == 4) card->setID("synca-home-configs");   // the tutorial's Configs step points here
                menu->addChild(card);
            }
            // blossom branches swaying in from the edges, flowers opening one after another on them
            struct B {
                float x, y, w, d;
                bool flip;
            };
            // their bases hidden behind the side panels: they grow out from under the glass (v1.66.2)
            // v1.81.0: the left ones hang off the sidebar on every page now (buildFrame); the right ones come from under the wider settings window
            B branches[] = { { SETTINGS_X0 + 10.f, 140.f, 200.f, 1.0f, true }, { SETTINGS_X0 + 10.f, 400.f, 160.f, 2.2f, true } };
            for (auto const& b : branches) {
                if (auto* br = synca::kit::blossomBranch(b.w, b.d, b.flip)) {
                    br->setPosition(layoutPoint(b.x, b.y));
                    hero->addChild(br, 1);
                }
            }
        }        else {
            // the tab's own hero: its icon in a glowing ring, its name, what it is for
            if (auto* ring = gelPanel(96.f, 96.f, ccc4(255, 46, 166, 255), 48.f)) {
                ring->setPosition(layoutPoint(CX, 250.f));
                hero->addChild(ring, 1);
                synca::kit::outlineLight(ring, 96.f, 96.f, 48.f, themeColor({ 255, 200, 250 }), 3.5f);
            }
            auto* ic = synca::kit::icon(tabIcon(tab), 50.f, { 255, 255, 255 });
            ic->setPosition(layoutPoint(CX, 250.f));
            hero->addChild(ic, 2);
            static constexpr char const* NAMES[23] = { "BUFFER", "PREDICTION", "VISUALS", "GAMEMODES", "ORB TIMING", "KEYBINDS", "CLICK GRAPH", "PATH",
                "ADVANCED", "ALT ASSIST", "STRAIGHT FLIGHT", "FUN", "DISPLAY", "LANGUAGE", "PRESETS", "MACRO", "ENGINE", "PER LEVEL",
                "EXPERIMENTAL", "THEMES", "CLICK SYNC", "STAGE SWITCH", "HOME" };
            auto* name = synca::trLabel(NAMES[std::clamp(tab, 0, 22)], synca::fontTitle());
            synca::fitLabel(name, 520.f, 70.f, 1.6f, 0.5f);
            name->setColor({ 255, 226, 250 });
            name->setPosition(layoutPoint(CX, 350.f));
            hero->addChild(name, 2);
            auto* blurb = synca::trLabel(tabBlurb(tab), synca::fontBody());
            blurb->setWidth(480.f / 0.8f);
            blurb->setAlignment(kCCTextAlignmentCenter);
            blurb->setScale(0.8f);
            blurb->setColor({ 232, 214, 248 });
            blurb->setPosition(layoutPoint(CX, 420.f));
            hero->addChild(blurb, 2);
            if (auto* fl = synca::kit::flower(34.f, 0.3f, themeColor({ 255, 160, 228 }))) {
                fl->setPosition(layoutPoint(CX + 90.f, 200.f));
                hero->addChild(fl, 3);
            }
            if (auto* fl = synca::kit::flower(24.f, 0.9f, themeColor({ 240, 150, 240 }))) {
                fl->setPosition(layoutPoint(CX - 96.f, 300.f));
                hero->addChild(fl, 3);
            }
        }
        if (move) {
            hero->setPositionY(-24.f);
            hero->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.12f)), CCEaseExponentialOut::create(CCMoveTo::create(motion::dur(0.5f), { 0.f, 0.f })), nullptr));
            hero->setContentSize({ MENU_WIDTH, MENU_HEIGHT });
            synca::theme::cascadeIn(hero, MENU_HEIGHT, 0.35f);
        }
    }

    // the BOTTOM BAR: its glass plate, your social links on the left, the live frame rate and the version on the right (the buttons are
    // placed by buildInfoPanels / buildTopbar)
    void buildBottomBar() {
        constexpr float W = 650.f, H = 40.f;
        // v1.66.3: the light along the bottom stays on every tab: two waves, glow corners on both sides, flowers at the bottom corners
        {
            constexpr float CX = CENTER_X;
            auto* shine = CCNode::create();
            m_mainLayer->addChild(shine, 1);
            if (auto* streak = synca::kit::lightStreak(570.f, 90.f)) {
                streak->setPosition(layoutPoint(CX, 604.f));
                shine->addChild(streak, 0);
            }
            if (auto* streak = synca::kit::lightStreak(470.f, 60.f)) {
                streak->setPosition(layoutPoint(CX + 26.f, 586.f));
                streak->setScaleX(-1.f);
                shine->addChild(streak, 0);
            }
            if (auto* corner = synca::kit::glowCorner(170.f, false, 0.6f)) {
                corner->setPosition(layoutPoint(200.f, 626.f));
                shine->addChild(corner, 1);
            }
            if (auto* corner = synca::kit::glowCorner(170.f, true, 1.1f)) {
                corner->setPosition(layoutPoint(SETTINGS_X0 - 8.f, 626.f));
                shine->addChild(corner, 1);
            }
            if (auto* cl = synca::kit::flowerCluster(60.f, 1.4f)) {
                cl->setPosition(layoutPoint(214.f, 520.f));
                shine->addChild(cl, 2);
            }
            if (auto* cl = synca::kit::flowerCluster(60.f, 1.9f)) {
                cl->setPosition(layoutPoint(SETTINGS_X0 - 30.f, 520.f));
                shine->addChild(cl, 2);
            }
            // v1.69.0: a light along the top too, and petals drifting across the menu (the illustrated petal)
            if (auto* streak = synca::kit::lightStreak(500.f, 46.f)) {
                streak->setPosition(layoutPoint(CX, 18.f));
                shine->addChild(streak, 0);
            }
            if (auto* rain = synca::kit::petalRain(MENU_WIDTH, MENU_HEIGHT, 26)) {
                m_mainLayer->addChild(rain, 2);
            }
            // glints at the corners (more light where the panels meet)
            for (CCPoint p : { CCPoint(152.f, 40.f), CCPoint(20.f, 622.f), CCPoint(152.f, 654.f), CCPoint(SETTINGS_X0 + 4.f, 36.f), CCPoint(SETTINGS_X0 + 4.f, 652.f),
                     CCPoint(1166.f, 664.f), CCPoint(200.f, 640.f), CCPoint(SETTINGS_X0 - 10.f, 640.f) }) {
                synca::kit::glint(m_mainLayer, layoutPoint(p.x, p.y), 26.f);
            }
        }
        (void)W;
        // v1.80.0 THE KIT'S BOTTOM BAR: three glass pills with pointed ends of light and stars (left: CHANGELOG + ONLINE, middle: MACRO,
        // the music volume and the secret, right: the star / music / sound buttons), an ornament line of stars over them with the tagline
        {
            struct Pill {
                float x0, x1;
                float phase;
            };
            // v1.81.0 the kit's order: the tagline | the secret, the music volume and the star / music / sound buttons | the version
            // (CHANGELOG, ONLINE and MACRO sit on the ornament line over the bar)
            Pill pills[3] = { { 199.f, 372.f, 0.f }, { 384.f, 660.f, 1.3f }, { 672.f, 848.f, 2.6f } };
            for (auto const& p : pills) {
                float w = p.x1 - p.x0, cx = (p.x0 + p.x1) / 2.f;
                if (auto* plate = gelPanel(w, 34.f, ccc4(52, 22, 76, 255), 15.f)) {
                    plate->setPosition(layoutPoint(cx, BOTTOM_Y));
                    m_mainLayer->addChild(plate, 55);
                    synca::kit::outlineLight(plate, w, 34.f, 15.f, themeColor({ 255, 160, 240 }), 7.f + p.phase, p.phase * 120.f);
                    synca::kit::edgeGlow(plate, { w / 2.f, 17.f }, w, 34.f, 15.f, p.phase);
                    synca::kit::hueGlaze(plate, w, 34.f, 15.f, 40);
                    synca::kit::liquidSheen(plate, w, 34.f, 15.f);
                    // the pointed ends: a chevron of light with a star on its point, outside each end
                    for (int side = 0; side < 2; ++side) {
                        if (auto* cap = synca::kit::artSprite("fxart-bar-cap.png", 30.f)) {
                            cap->setBlendFunc({ GL_ONE, GL_ONE });
                            cap->setColor(themeColor({ 255, 210, 248 }));
                            float tipOff = (48.f - 30.f) / 96.f * 30.f;   // the point is left of the picture's middle
                            cap->setPosition({ side == 0 ? -8.f + tipOff : w + 8.f - tipOff, 17.f });
                            if (side == 1) cap->setScaleX(-cap->getScaleX());
                            plate->addChild(cap, 60);
                        }
                    }
                    riseUp(plate, 0.30f);
                }
            }
            // the ornament line over the bar, the tagline on it in a small glass pill
            if (auto* line = synca::kit::artSprite("fxart-divider.png", 540.f)) {
                line->setBlendFunc({ GL_ONE, GL_ONE });
                line->setColor(themeColor({ 255, 210, 248 }));
                line->setPosition(layoutPoint(CENTER_X, STRIP_Y));
                m_mainLayer->addChild(line, 54);
                riseUp(line, 0.34f);
            }
            // flowers on both ends of the ornament line (the kit's)
            for (int side = 0; side < 2; ++side) {
                if (auto* fl = synca::kit::flower(side ? 20.f : 24.f, 0.8f + side * 0.5f, themeColor({ 255, 170, 232 }))) {
                    fl->setPosition(layoutPoint(side ? CENTER_X + 262.f : CENTER_X - 262.f, STRIP_Y));
                    m_mainLayer->addChild(fl, 56);
                    riseUp(fl, 0.34f);
                }
            }
            // the tagline in the left pill
            {
                auto* tagline = synca::trLabel("Beautiful. Powerful. SORA.", synca::fontDisplay());
                synca::fitLabel(tagline, 372.f - 199.f - 20.f, 18.f, 0.46f, 0.2f);
                tagline->setColor(themeColor({ 255, 196, 240 }));
                tagline->setPosition(layoutPoint((199.f + 372.f) / 2.f, BOTTOM_Y + 0.5f));
                m_mainLayer->addChild(tagline, 62);
                riseUp(tagline, 0.30f);
            }
            // the version and the game's version in the right pill
            {
                std::string text = fmt::format("{} {}  -  GD 2.2081", synca::trText("Version"), Mod::get()->getVersion().toVString().substr(1));
                auto* ver = synca::trLabel(text.c_str(), synca::fontDisplay());
                synca::fitLabel(ver, 848.f - 672.f - 18.f, 18.f, 0.44f, 0.18f);
                ver->setColor(themeColor({ 240, 222, 255 }));
                ver->setPosition(layoutPoint((672.f + 848.f) / 2.f, BOTTOM_Y + 0.5f));
                m_mainLayer->addChild(ver, 62);
                riseUp(ver, 0.30f);
            }
            // the music volume (the mod setting "menu-music-volume"), the kit's slider in the middle pill
            if (auto* slider = RangeSlider::create(92.f, 0, 100, [](int value, bool) { synca::setMenuMusicVolume(value); })) {
                int v = static_cast<int>(Mod::get()->getSettingValue<int64_t>("menu-music-volume"));
                slider->setValues(v, v, false);
                slider->setPosition(layoutPoint(490.f, BOTTOM_Y));
                m_mainLayer->addChild(slider, 62);
                riseUp(slider, 0.30f);
                if (auto* fl = synca::kit::artSprite("fxart-flower.png", 16.f)) {
                    fl->setPosition(layoutPoint(490.f - 46.f, BOTTOM_Y - 9.f));
                    m_mainLayer->addChild(fl, 63);
                    riseUp(fl, 0.30f);
                }
            }
        }
        // your social links: in the sidebar, under the tabs (v1.66.1)
        auto* links = CCMenu::create();
        links->setPosition({ 0.f, 0.f });
        m_sidebarLayer->addChild(links, 61);
        static constexpr char const* KEYS[4] = { "social-discord", "social-youtube", "social-tiktok", "social-github" };
        static constexpr char const* ICONS[4] = { "social-discord.png", "social-youtube.png", "social-tiktok.png", "social-github.png" };
        static constexpr int TAGS[4] = { 2, 0, 1, 3 };
        float x = 30.f;   // v1.84.5: one even row with more air (the sidebar is slimmer)
        for (int k = 0; k < 4; ++k) {
            if (synca::socialLink(KEYS[k]).empty()) continue;
            std::string path = Mod::get()->expandSpriteName(ICONS[k]).c_str();
            auto* icon = CCSprite::create(path.c_str());
            if (!icon) continue;
            // v1.66.2: each on its brand's colour (Discord blurple, YouTube red, TikTok black, GitHub grey)
            static constexpr ccColor4B BRAND[4] = { { 88, 101, 242, 255 }, { 230, 33, 23, 255 }, { 22, 22, 26, 255 }, { 70, 74, 82, 255 } };
            auto* tile = CCNode::create();
            tile->setContentSize({ 28.f, 28.f });
            if (auto* bg = synca::paintedPanel(28.f, 28.f, 8.f, GlassKind::Button, BRAND[k], 1.f, false)) {
                bg->setPosition({ 14.f, 14.f });
                tile->addChild(bg, 0);
            }
            icon->setScale(19.f / std::max(1.f, icon->getContentSize().width));
            icon->setPosition({ 14.f, 14.f });
            tile->addChild(icon, 1);
            auto* item = CCMenuItemSpriteExtra::create(tile, this, menu_selector(BufferMenu::onSocialLink));
            item->setTag(TAGS[k]);
            item->setPosition(layoutPoint(x, 588.f));
            item->setUserFlag("synca-fx", true);
            synca::motion::Hover::attach(item, 1.12f);
            links->addChild(item);
            x += 35.f;
        }
        updateFps(0.f);

        schedule(schedule_selector(BufferMenu::updateFps), 0.5f);
    }

    void updateFps(float) {
        if (!m_fpsLabel) return;
        float dt = CCDirector::get()->getDeltaTime();
        int fps = dt > 0.f ? static_cast<int>(std::lround(1.f / dt)) : 0;
        m_fpsLabel->setString(fmt::format("FPS: {}    {:.1f} ms    v{}", fps, dt * 1000.f, Mod::get()->getVersion().toVString().substr(1)).c_str());
        synca::fitLabel(m_fpsLabel, 160.f, 18.f, 0.6f, 0.3f);
    }

    static void riseUp(CCNode* node, float delay) {
        if (!node || studio.fxLevel < 1) return;
        node->setPositionY(node->getPositionY() - 46.f);
        node->runAction(CCSequence::create(CCDelayTime::create(delay), CCEaseOut::create(CCMoveBy::create(0.55f, { 0.f, 46.f }), 2.5f), nullptr));
    }

    static void riseIn(CCNode* node, float delay) {
        if (!node || studio.fxLevel < 1) return;
        node->setPositionY(node->getPositionY() + 46.f);
        node->runAction(CCSequence::create(CCDelayTime::create(delay), CCEaseOut::create(CCMoveBy::create(0.55f, { 0.f, -46.f }), 2.5f), nullptr));
    }

    void buildTopbar() {
        // a dark glass bar over the middle of the menu with a pink line under it, like the website's top navigation
        // v1.66.0: the top bar is gone: its buttons (the secret, FULL / CALM, music, sound) sit at the right end of the BOTTOM BAR
        auto* menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(menu, 61);
        m_topbarMenu = menu;
        riseUp(menu, 0.30f);

        // the secret button: a pink-framed picture from the video, tap it and the video plays (src/secret_video.cpp)
        auto* secretBody = CCNode::create();
        secretBody->setContentSize({ 28.f, 28.f });
        secretBody->ignoreAnchorPointForPosition(false);
        secretBody->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* frame = gelPanel(28.f, 28.f, ccc4(255, 80, 190, 255), 9.f, false)) {
            frame->setPosition({ 14.f, 14.f });
            secretBody->addChild(frame);
        }
        if (auto* picture = roundedPicture("synca-secret-thumb.png"_spr, 24.f, 7.f)) {
            picture->setPosition({ 14.f, 14.f });
            secretBody->addChild(picture, 2);
        }
        auto* secretItem = CCMenuItemSpriteExtra::create(secretBody, nullptr, this, menu_selector(BufferMenu::onSecret));
        secretItem->setPosition(layoutPoint(408.f, BOTTOM_Y));
        menu->addChild(secretItem);

        // v1.80.0 the kit's round buttons in the right pill, painted icons (the vector ones only if the art is missing)
        CCNode* star = synca::kit::artSprite("fxart-icon-star.png", 16.f);
        if (star) static_cast<CCSprite*>(star)->setColor(studio.fxLevel >= 2 ? ccColor3B { 255, 236, 150 } : ccColor3B { 200, 170, 190 });
        else {
            auto* d = CCDrawNode::create();
            drawStarIcon(d, 8.f, neonPremul(studio.fxLevel >= 2 ? ccColor4F { 1.f, 0.9f, 0.45f, 1.f } : ccColor4F { 0.75f, 0.6f, 0.45f, 0.8f }));
            star = d;
        }
        menu->addChild(topbarButton(star, menu_selector(BufferMenu::onSiteStar), 580.f));
        m_musicArt = synca::kit::artSprite("fxart-icon-music.png", 16.f);
        if (!m_musicArt) m_musicIcon = CCDrawNode::create();
        menu->addChild(topbarButton(m_musicArt ? static_cast<CCNode*>(m_musicArt) : m_musicIcon, menu_selector(BufferMenu::onSiteMusic), 610.f));
        m_soundArt = synca::kit::artSprite("fxart-icon-sound.png", 16.f);
        if (!m_soundArt) m_soundIcon = CCDrawNode::create();
        menu->addChild(topbarButton(m_soundArt ? static_cast<CCNode*>(m_soundArt) : m_soundIcon, menu_selector(BufferMenu::onSiteSound), 640.f));
        paintSiteIcons();

        // MACRO (v1.62.0: in the free space between the secret button and SOCIALS): the bot's own window grows out of it. A dot says what the
        // bot is doing: green = a macro is loaded, pulsing red = recording, pulsing green = playing
        constexpr float MW = 92.f, MH = 24.f;
        auto* macroBody = CCNode::create();
        macroBody->setContentSize({ MW, MH });
        macroBody->ignoreAnchorPointForPosition(false);
        macroBody->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* pill = gelPanel(MW, MH, ccc4(255, 46, 166, 255), 10.f, false)) {
            pill->setPosition({ MW / 2.f, MH / 2.f });
            macroBody->addChild(pill);
        }
        auto* macroText = synca::trLabel("MACRO", synca::fontDisplay());
        macroText->limitLabelWidth(MW - 26.f, 0.42f, 0.2f);
        macroText->setPosition({ MW / 2.f - 4.f, MH / 2.f + 0.5f });
        macroBody->addChild(macroText, 2);
        auto* badge = synca::motion::StatusDot::create([](ccColor3B& c, bool& pulse) {
            auto s = synca::mc::state();
            if (s == synca::mc::State::Recording) {
                c = { 255, 70, 90 };
                pulse = true;
                return true;
            }
            if (s == synca::mc::State::Playing) {
                c = { 90, 255, 140 };
                pulse = true;
                return true;
            }
            if (!synca::mc::macro().events.empty()) {
                c = { 120, 255, 170 };
                return true;
            }
            return false;   // nothing loaded: no dot
        });
        badge->setPosition({ MW - 12.f, MH / 2.f });
        macroBody->addChild(badge, 3);
        // v1.75.0 the kit's tagline, in the free space of the bar between MACRO (468..560) and the secret button (~690)
        // (v1.80.0: the tagline sits on the ornament line over the bar, buildBottomBar)
        auto* macroItem = CCMenuItemSpriteExtra::create(macroBody, nullptr, this, menu_selector(BufferMenu::onTopbarMacro));
        macroItem->setPosition(layoutPoint(CENTER_X + 124.f, STRIP_Y));
        m_tutMacro = macroItem;
        macroItem->setUserFlag("synca-fx", true);
        (m_infoMenu ? m_infoMenu : menu)->addChild(macroItem);
        synca::motion::Hover::attach(macroItem);
    }

    void onTopbarMacro(CCObject* sender) {
        auto* node = typeinfo_cast<CCNode*>(sender);
        synca::theme::notePress(node);
        auto win = CCDirector::get()->getWinSize();
        CCPoint from = node && node->getParent() ? node->getParent()->convertToWorldSpace(node->getPosition()) : CCPoint(win.width / 2.f, win.height / 2.f);
        onClose(nullptr);
        geode::queueInMainThread([from] { synca::mc::window::open(-1, from); });
    }

    void onSiteStar(CCObject*) {
        int level = studio.fxLevel >= 2 ? 1 : 2;
        int tab = m_tab;
        studio.fxLevel = level;
        Mod::get()->setSavedValue("studio-fx-level", static_cast<int64_t>(level));
        queueInMainThread([tab] {
            if (s_instance) s_instance->finishClose();
            BufferMenu::open();
            if (s_instance) s_instance->selectTab(tab);
        });
    }

    void onUiPoll(float) {
#ifdef GEODE_IS_WINDOWS
        if (m_closing) return;
        bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        if (down && !m_uiMouseDown) playUiSound("synca-ui-click.wav");
        m_uiMouseDown = down;
#endif
    }

    void onSiteMusic(CCObject*) {
        bool on = !menuMusicOn();
        playUiSound(on ? "synca-ui-on.wav" : "synca-ui-off.wav");
        Mod::get()->setSavedValue("studio-menu-music", on);
        if (on) playMenuIntro(); else stopMenuIntro();
        paintSiteIcons();
    }

    void onSiteSound(CCObject*) {
        bool on = !menuSoundOn();
        if (!on) playUiSound("synca-ui-off.wav");
        Mod::get()->setSavedValue("studio-menu-sfx", on);
        if (on) playUiSound("synca-ui-on.wav");
        paintSiteIcons();
    }

    // a heart: the usual parametric curve, drawn from its middle
    static CCNode* makeHeart(float size, ccColor3B color) {
        auto* d = CCDrawNode::create();
        std::vector<CCPoint> ring;
        float k = size / 34.f;
        for (int i = 0; i < 28; ++i) {
            float t = 6.2831853f * static_cast<float>(i) / 28.f;
            float x = 16.f * std::pow(std::sin(t), 3.f);
            float y = 13.f * std::cos(t) - 5.f * std::cos(2.f * t) - 2.f * std::cos(3.f * t) - std::cos(4.f * t);
            ring.push_back({ x * k, y * k });
        }
        fillFan(d, { 0.f, 0.f }, ring, neonPremul(neonF(color, 0.95f)));
        return d;
    }

    void onSecret(CCObject*) {
        playSecretVideo();
    }

    // the website's click burst: pink, white, yellow and violet sparks fly out and fade
    void clickBurst(CCPoint at, int count = 16) {
        if (studio.fxLevel < 2 || !m_mainLayer) return;
        static constexpr ccColor3B COLORS[6] = { { 255, 46, 166 }, { 255, 92, 200 }, { 255, 196, 238 }, { 255, 255, 255 }, { 255, 233, 122 }, { 182, 107, 255 } };
        auto unit = [] { return static_cast<float>(std::rand() % 1000) / 999.f; };
        for (int i = 0; i < count; ++i) {
            CCSprite* spark = nullptr;
            if (i % 3 == 0) spark = CCSprite::create("sparkle.png"_spr);
            else spark = CCSprite::create("synca-dot-glow.png"_spr);
            if (!spark) continue;
            spark->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            spark->setColor(COLORS[std::rand() % 6]);
            float size = 5.f + 9.f * unit();
            float scale = size / std::max(1.f, spark->getContentSize().width);
            spark->setScale(scale);
            spark->setPosition(at);
            float angle = 6.2831853f * unit();
            float speed = 36.f + 80.f * unit();
            float seconds = 0.5f + 0.4f * unit();
            spark->runAction(CCSequence::create(
                CCSpawn::create(CCEaseOut::create(CCMoveBy::create(seconds, { std::cos(angle) * speed, std::sin(angle) * speed - 14.f }), 2.f),
                    CCFadeTo::create(seconds, 0), CCScaleTo::create(seconds, scale * 0.2f), nullptr),
                CCRemoveSelf::create(), nullptr));
            m_mainLayer->addChild(spark, 152);
        }
    }

    // THE FLOWING LINES of the website, drawn in the middle of the menu and over the two panels. They draw themselves when the menu
    // opens and then drift slowly. FULL effects only.
    void buildSiteLines() {
        if (studio.fxLevel < 2) return;
        struct Spot { CCNode* parent; float x, y, w, h; int z; float alpha; };
        Spot spots[3] = {
            { m_mainLayer, 190.f, 16.f, 668.f, MENU_HEIGHT - 32.f, 3, 1.f },
            { m_sidebarLayer, 0.f, 16.f, 164.f, MENU_HEIGHT - 32.f, -6, 0.55f },
            { m_configLayer, 860.f, 16.f, 320.f, MENU_HEIGHT - 32.f, -6, 0.55f },
        };
        for (int i = 0; i < 3; ++i) {
            auto* node = CCDrawNode::create();
            node->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
            node->setPosition({ spots[i].x, spots[i].y });
            spots[i].parent->addChild(node, spots[i].z);
            m_siteLines[i] = node;
            m_siteLineSize[i] = CCSize(spots[i].w, spots[i].h);
            m_siteLineAlpha[i] = spots[i].alpha;
        }
        schedule(schedule_selector(BufferMenu::onSiteFx), 0.05f);
        onSiteFx(0.f);
    }

    void onSiteFx(float dt) {
        // closing: the lines draw themselves back in, last line first, in the time the panels take to slide away (0.34 s); a
        // reopen in the middle lets them grow out again from where they are (v1.44.1, they used to vanish at once)
        m_siteTime += dt;
        m_lineRetract = std::clamp(m_lineRetract + (m_closing ? dt : -dt) / 0.3f, 0.f, 1.f);
        for (int i = 0; i < 3; ++i) {
            if (!m_siteLines[i]) continue;
            m_siteLines[i]->clear();
            synca::drawSwooshes(m_siteLines[i], m_siteLineSize[i].width, m_siteLineSize[i].height, m_siteTime, m_siteLineAlpha[i], m_lineRetract);
        }
    }

    void onSearchHint(CCObject*) {
        if (m_searchSuggestion.empty()) return;
        std::string chosen = m_searchSuggestion;
        if (m_allSearchInput) m_allSearchInput->setString(chosen, false);
        applySearch(chosen);
    }

    void applySearch(std::string const& query) {
        m_allSearchQuery = query;
        if (query.empty()) {
            bool wasSearching = m_searchMode;
            m_searchMode = false;
            updateSearchHint();
            if (wasSearching) selectTab(m_tab);
            return;
        }
        ensureSearchIndex();
        m_allSearchQuery = query;
        m_searchMode = true;
        if (m_configTitle) m_configTitle->setString(synca::trText("SEARCH RESULTS").c_str());
        if (m_customScroll) {
            m_customScroll->setVisible(false);
            m_customScroll->setTouchEnabled(false);
        }
        if (m_customMenu) m_customMenu->setEnabled(false);
        for (auto* slider : m_customSliders) slider->setEnabled(false);
        for (auto* input : m_customInputs) input->setEnabled(false);
        syncWindowControls(false);
        if (m_tpsCard) m_tpsCard = nullptr;
        if (m_scroll) {
            m_scroll->setVisible(!m_helpOpen);
            m_scroll->setTouchEnabled(!m_helpOpen);
            m_scroll->setPosition(layoutPoint(CONFIG_PANEL_X, LIST_CY));
            buildOptionRows(0);
            m_scroll->scrollToTop();
        }
        updateSearchHint();
    }

    // v1.63.0: a scroll bar is two painted capsules (canvas.cpp): a slim dark track and a theme-coloured thumb with a real soft glow
    struct ScrollBar {
        ScrollLayer* target;
        CCNode* draw;          // the bar's place (the touches are measured in it)
        float height;
        CCNode* track = nullptr;
        CCNode* thumb = nullptr;
        float thumbH = -1.f;
        int theme = -1;
    };
    std::vector<ScrollBar> m_bars;
    int m_barDrag = -1;
    float m_barGrab = 0.f;

    void addScrollbar(ScrollLayer* target, CCNode* parent, float x, float y, float height) {
        auto* holder = CCNode::create();
        holder->setPosition(layoutPoint(x, y));
        parent->addChild(holder, 7);
        m_bars.push_back({ target, holder, height });
    }

    bool barGeometry(ScrollBar const& bar, float& thumbH, float& thumbCenter, float& progress) const {
        if (!bar.target || !bar.target->isVisible()) return false;
        float viewH = bar.target->getContentHeight();
        float contentH = bar.target->m_contentLayer->getContentHeight();
        if (contentH <= viewH + 1.f) return false;
        float trackH = bar.height - 8.f;
        thumbH = std::max(30.f, trackH * viewH / contentH);
        float minY = viewH - contentH;
        progress = std::clamp((bar.target->m_contentLayer->getPositionY() - minY) / -minY, 0.f, 1.f);
        thumbCenter = trackH / 2.f - thumbH / 2.f - progress * (trackH - thumbH);
        return true;
    }

    void onScrollbarUpdate(float) {
        for (size_t i = 0; i < m_bars.size(); ++i) {
            auto& bar = m_bars[i];
            float thumbH, thumbCenter, progress;
            bool show = barGeometry(bar, thumbH, thumbCenter, progress);
            if (bar.track) bar.track->setVisible(show);
            if (bar.thumb) bar.thumb->setVisible(show);
            if (!show) continue;
            float trackH = bar.height - 8.f;
            bool themeChanged = bar.theme != studio.themeIndex;
            if (!bar.track || themeChanged) {
                if (bar.track) bar.track->removeFromParent();
                bar.track = synca::paintedCapsule(4.f, trackH, themeColor({ 74, 38, 98 }), themeColor({ 44, 20, 60 }), 0.9f, 0.f);
                bar.draw->addChild(bar.track, 0);
            }
            float roundedH = std::max(12.f, std::round(thumbH / 2.f) * 2.f);
            if (!bar.thumb || themeChanged || std::abs(roundedH - bar.thumbH) > 0.5f) {
                if (bar.thumb) bar.thumb->removeFromParent();
                bar.thumb = synca::paintedCapsule(6.f, roundedH, themeColor({ 255, 150, 225 }), themeColor({ 186, 80, 255 }), 1.f, 7.f);
                bar.draw->addChild(bar.thumb, 1);
                bar.thumbH = roundedH;
            }
            bar.theme = studio.themeIndex;
            bar.thumb->setPosition({ 0.f, thumbCenter });
            // grabbed: a touch wider
            float want = m_barDrag == static_cast<int>(i) ? 1.25f : 1.f;
            bar.thumb->setScaleX(bar.thumb->getScaleX() + (want - bar.thumb->getScaleX()) * 0.35f);
        }
    }

    void setBarProgress(ScrollBar const& bar, float progress) {
        float viewH = bar.target->getContentHeight();
        float contentH = bar.target->m_contentLayer->getContentHeight();
        float minY = viewH - contentH;
        bar.target->m_contentLayer->setPositionY(minY + std::clamp(progress, 0.f, 1.f) * -minY);
    }

    SYNCA_SCROLL_RET scrollWheel(float y, float x) override { wheelBody(y, x); SYNCA_SCROLL_DONE; }
    void wheelBody(float y, float x) {
        if (m_closing) return;
        if (m_helpOpen) {
            // the mouse wheel scrolls the help list
            if (!m_helpScroll || y == 0.f) return;
            float viewH = m_helpScroll->getContentHeight();
            float contentH = m_helpScroll->m_contentLayer->getContentHeight();
            if (contentH <= viewH) return;
            bool invertHelp = Mod::get()->getSavedValue<bool>("studio-wheel-invert", false);
            float stepHelp = (y > 0.f ? 1.f : -1.f) * (invertHelp ? -1.f : 1.f) * 54.f;
            m_helpScroll->m_contentLayer->setPositionY(std::clamp(m_helpScroll->m_contentLayer->getPositionY() + stepHelp, viewH - contentH, 0.f));
            return;
        }
        auto local = m_mainLayer->convertToNodeSpace(geode::cocos::getMousePos());
        ScrollLayer* target = nullptr;
        if (m_infoOpen == 1 && m_changeScroll && m_infoPanel[1] && m_infoPanel[1]->isVisible()) {
            auto panelPoint = m_infoPanel[1]->convertToNodeSpace(geode::cocos::getMousePos());
            auto panelSize = m_infoPanel[1]->getContentSize();
            if (panelPoint.x >= 0.f && panelPoint.x <= panelSize.width && panelPoint.y >= 0.f && panelPoint.y <= panelSize.height) target = m_changeScroll;
        }
        if (target) {}
        else if (local.x < SIDEBAR_WIDTH + 12.f) target = m_tabScroll;
        else if (local.x > MENU_WIDTH - CONFIG_PANEL_W - 12.f) {
            target = (m_scroll && m_scroll->isVisible()) ? m_scroll : (m_customScroll && m_customScroll->isVisible() ? m_customScroll : nullptr);
        }
        if (!target || y == 0.f) return;
        float viewH = target->getContentHeight();
        float contentH = target->m_contentLayer->getContentHeight();
        if (contentH <= viewH) return;
        bool invert = Mod::get()->getSavedValue<bool>("studio-wheel-invert", false);

        float step = (y > 0.f ? 1.f : -1.f) * (invert ? -1.f : 1.f) * 54.f;
        float minY = viewH - contentH;
        target->m_contentLayer->setPositionY(std::clamp(target->m_contentLayer->getPositionY() + step, minY, 0.f));
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        m_barDrag = -1;
        if (m_closing || m_captureKeyIndex >= 0 || m_helpOpen) return true;
#ifndef GEODE_IS_WINDOWS
        clickBurst(m_mainLayer->convertToNodeSpace(touch->getLocation()));
#endif
        for (size_t i = 0; i < m_bars.size(); ++i) {
            float thumbH, thumbCenter, progress;
            if (!barGeometry(m_bars[i], thumbH, thumbCenter, progress)) continue;
            auto local = m_bars[i].draw->convertTouchToNodeSpace(touch);
            if (std::abs(local.x) > 12.f || std::abs(local.y) > m_bars[i].height / 2.f) continue;
            m_barDrag = static_cast<int>(i);
            m_barGrab = std::abs(local.y - thumbCenter) <= thumbH / 2.f ? local.y - thumbCenter : 0.f;
            ccTouchMoved(touch, nullptr);
            return true;
        }
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (m_barDrag < 0 || m_barDrag >= static_cast<int>(m_bars.size())) return;
        auto const& bar = m_bars[m_barDrag];
        float thumbH, thumbCenter, progress;
        if (!barGeometry(bar, thumbH, thumbCenter, progress)) return;
        float trackH = bar.height - 8.f;
        float localY = bar.draw->convertTouchToNodeSpace(touch).y - m_barGrab;
        setBarProgress(bar, (trackH / 2.f - thumbH / 2.f - localY) / std::max(1.f, trackH - thumbH));
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override {
        m_barDrag = -1;
    }

    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        m_barDrag = -1;
    }

    void refresh() {
        std::string stageLabel = !buf.enabled ? "OFF"
            : STAGES[buf.stage].custom ? "PER MODE"
            : fmt::format("{:g}F", STAGES[buf.stage].ticksAll * TICK);
        m_stage->setString(stageLabel.c_str());
        m_stage->limitLabelWidth(82.f, 0.54f, 0.42f);
        float dt = buf.tickLength > 0.001f ? buf.tickLength : TICK;
        m_status->setString(fmt::format("{:.0f} TPS / {}", 60.f / dt, cbfStatusText()).c_str());
        if (m_cfgStage) {
            std::string bufferValue = !buf.enabled ? "OFF" : STAGES[buf.stage].custom
                ? "PER MODE"
                : fmt::format("{:g}f / {:g}f", buf.ticksAll * TICK, buf.ticksWave * TICK);
            m_cfgStage->setString(bufferValue.c_str());
            m_cfgStage->limitLabelWidth(92.f, 0.46f, 0.36f);
        }
        if (m_cfgTiming) {
            m_cfgTiming->setString(fmt::format("CUBE {}t   WAVE {}t   SHIP {}t",
                studio.modeTicks[SM_CUBE], studio.modeTicks[SM_WAVE], studio.modeTicks[SM_SHIP]).c_str());
            m_cfgTiming->limitLabelWidth(266.f, 0.46f, 0.34f);
        }
        if (m_cfgTps) {
            m_cfgTps->setString(fmt::format("TPS {}   {}   MEMORY {}   HEAT {}", buf.tps,
                cbfStatusText(), buf.learn ? "ON" : "OFF", buf.heatmap ? "ON" : "OFF").c_str());
            m_cfgTps->limitLabelWidth(266.f, 0.42f, 0.30f);
        }
        if (m_cfgTelemetry) {
            auto telemetry = sessionTelemetry();
            if (telemetry.altEdges > 0) {
                m_cfgTelemetry->setString(fmt::format("ALT {}/{}  |  {} saves / {} spots",
                    telemetry.altAdjusted, telemetry.altEdges, telemetry.saves, telemetry.spots).c_str());
            }
            else {
                m_cfgTelemetry->setString(fmt::format("{} saves / {} spots", telemetry.saves, telemetry.spots).c_str());
            }
            m_cfgTelemetry->limitLabelWidth(266.f, 0.42f, 0.32f);
        }
        if (m_tpsLabel) m_tpsLabel->setString(fmt::format("PHYSICS TPS  {}", buf.tps).c_str());
        if (m_tpsSlider && m_tpsInput && !m_syncingSlider) {
            m_syncingSlider = true;
            m_tpsSlider->setValue(static_cast<float>(buf.tps));
            m_tpsInput->setString(fmt::format("{}", buf.tps));
            m_syncingSlider = false;
        }
        colorLabels();
        for (size_t i = 0; i < m_toggles.size() && i < m_rowOptionIndices.size(); ++i) {
            updateToggleVisual(m_toggles[i], optionValue(OPTIONS[m_rowOptionIndices[i]]));
        }
    }

    void onFastRefresh(float) {
        if (m_closing) return;
        refresh();
        refreshStatusLines();
        if (m_tab == 6 && !m_searchMode) drawRhythmGraph();
    }

    void onCalibFrame(float);

    void onPeriodicUpdate(float) {
        if (m_closing) return;

        readSettings();
        studioReadSettings();
        if (studio.orbTicksLinked) {
            int canonical = studio.orbTicks[SO_YELLOW];
            bool changed = false;
            for (int i = 0; i < SO_COUNT; ++i) {
                if (studio.orbTicks[i] == canonical) continue;
                Mod::get()->setSettingValue<int64_t>(STUDIO_ORBS[i].key, canonical);
                changed = true;
            }
            if (changed) studioReadSettings();
        }

        refresh();
        refreshSpecialPage();
    }

    void onTab(CCObject* sender) {
        selectTab(sender->getTag());
    }

    // ================================================================ v1.75.0 THE KIT'S SETTINGS HEADER
    // Five icon tabs (Basic, Smart, Visuals, Gamemodes, More), the page title with "Customize your experience." under it, and
    // Reset to Default on the toggle pages (press twice: the first press asks)
    static constexpr int TOP_TAB_IDS[5] = { 0, 1, 2, 3, 8 };
    CCNode* m_topTabOn[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };
    CCLabelBMFont* m_topTabName[5] = { nullptr, nullptr, nullptr, nullptr, nullptr };
    CCLabelBMFont* m_subtitle = nullptr;
    CCMenuItemSpriteExtra* m_resetItem = nullptr;
    CCLabelBMFont* m_resetLabel = nullptr;
    float m_resetArmedAt = -100.f;

    void buildTopTabs() {
        using namespace synca::uiart;
        static constexpr int ICONS[5] = { IC_BASIC, IC_SMART, IC_VISUALS, IC_GAMEMODES, IC_SPARK };
        static constexpr char const* NAMES[5] = { "Basic", "Smart", "Visuals", "Gamemodes", "More" };
        constexpr float TW = 56.f, TH = 40.f;
        for (int k = 0; k < 0; ++k) {
            auto* body = CCNode::create();
            body->setContentSize({ TW, TH });
            if (auto* off = gelPanel(TW, TH, ccc4(46, 20, 58, 235), 11.f, false)) {
                off->setPosition({ TW / 2.f, TH / 2.f });
                body->addChild(off, 0);
            }
            if (auto* on = gelPanel(TW, TH, ccc4(255, 60, 180, 255), 11.f, false)) {
                on->setPosition({ TW / 2.f, TH / 2.f });
                on->setVisible(false);
                body->addChild(on, 1);
                m_topTabOn[k] = on;
            }
            auto* ic = synca::kit::icon(ICONS[k], 16.f, { 255, 240, 255 });
            ic->setPosition({ TW / 2.f, TH - 14.f });
            body->addChild(ic, 2);
            auto* name = synca::trLabel(NAMES[k], synca::fontBody());
            synca::fitLabel(name, TW - 6.f, 12.f, 0.5f, 0.2f);
            name->setColor({ 236, 214, 248 });
            name->setPosition({ TW / 2.f, 9.f });
            body->addChild(name, 2);
            m_topTabName[k] = name;
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onTab));
            item->setTag(TOP_TAB_IDS[k]);
            item->setUserFlag("synca-fx", true);
            item->setPosition(layoutPoint(CONFIG_PANEL_X + static_cast<float>(k - 2) * (TW + 4.f), 80.f));
            m_configButtonMenu->addChild(item);
            synca::motion::Hover::attach(item, 1.05f);
        }
        m_subtitle = synca::trLabel("Customize your experience.", synca::fontBody());
        m_subtitle->setAnchorPoint({ 0.f, 0.5f });
        synca::fitLabel(m_subtitle, 180.f, 14.f, 0.6f, 0.3f, false);
        m_subtitle->setAnchorPoint({ 0.f, 0.5f });
        m_subtitle->setColor(themeColor({ 255, 150, 220 }));
        m_subtitle->setPosition(layoutPoint(890.f, 106.f));
        m_configLayer->addChild(m_subtitle, 3);
        // Reset to Default
        // v1.81.1 (asked): shorter, with bigger text, inside the header card next to the title
        constexpr float RW = 64.f, RH = 22.f;
        auto* body = CCNode::create();
        body->setContentSize({ RW, RH });
        if (auto* plate = gelPanel(RW, RH, ccc4(70, 26, 84, 255), 11.f, false)) {
            plate->setPosition({ RW / 2.f, RH / 2.f });
            body->addChild(plate, 0);
        }
        m_resetLabel = synca::trLabel("Reset", synca::fontDisplay());
        synca::fitLabel(m_resetLabel, RW - 12.f, 16.f, 0.42f, 0.24f);
        m_resetLabel->setPosition({ RW / 2.f, RH / 2.f });
        body->addChild(m_resetLabel, 2);
        m_resetItem = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onResetTab));
        m_resetItem->setPosition(layoutPoint(1128.f, 87.f));
        m_configButtonMenu->addChild(m_resetItem);
    }

    void updateTopTabs() {
        for (int k = 0; k < 5; ++k) {
            bool on = k < 4 ? m_tab == TOP_TAB_IDS[k] : (m_tab > 3 && m_tab != 22);
            if (m_topTabOn[k]) m_topTabOn[k]->setVisible(on);
            if (m_topTabName[k]) m_topTabName[k]->setColor(on ? ccColor3B { 255, 255, 255 } : ccColor3B { 236, 214, 248 });
        }
        if (m_resetItem) m_resetItem->setVisible(m_tab <= 2);
        m_resetArmedAt = -100.f;
        if (m_resetLabel) {
            m_resetLabel->setString(synca::trText("Reset").c_str());
            synca::fitLabel(m_resetLabel, 52.f, 16.f, 0.42f, 0.24f);
        }
    }

    // the switches of this page back to the mod's defaults (the toggle pages only; press twice)
    void onResetTab(CCObject*) {
        if (m_tab > 2) return;
        float now = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (now - m_resetArmedAt > 3.f) {
            m_resetArmedAt = now;
            if (m_resetLabel) {
                m_resetLabel->setString(synca::trText("Press again").c_str());
                synca::fitLabel(m_resetLabel, 52.f, 16.f, 0.42f, 0.2f);
            }
            return;
        }
        m_resetArmedAt = -100.f;
        for (auto const& o : OPTIONS) {
            if (o.tab != m_tab || !o.key) continue;
            if (auto setting = Mod::get()->getSetting(o.key)) setting->reset();
        }
        readSettings();
        saveProfile();
        refreshHeatmap();
        refreshWatermark();
        refreshAutoTag();
        playUiSound("synca-ui-on.wav");
        ::synca::notify("Settings Applied! This page is back to its defaults.", geode::NotificationIcon::Success, 2.f);
        say("reset tab {}", m_tab);
        selectTab(m_tab);
        refresh();
    }

    void onNavTab(CCObject* sender) {
        int tag = sender->getTag();
        if (tag == 200) {   // MACRO: its window grows out of the row
            onTopbarMacro(sender);
            return;
        }
        if (tag == 201) {   // MACRO EDITOR
            synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
            if (!GameManager::get()->m_playLayer) {
                ::synca::notify("Open a level first: the macro editor works on the level you are in.", geode::NotificationIcon::Info, 2.f);
                return;
            }
            onClose(nullptr);
            geode::queueInMainThread([] { synca::mc::openEditor(); });
            return;
        }
        selectTab(tag);
    }

    void onJump(CCObject* sender) {
        selectTab(sender->getTag());
    }

    // Builds the scrollable list of the HELP screen: "1. NAME" in pink and, under it, a short explanation, for every setting
    // of the tab (the text is in help_text.hpp). Lines are wrapped here by measuring, so every line fits the panel.
    void fillHelp(int tab) {
        if (!m_helpScroll) return;
        constexpr float VIEW_W = 760.f;
        constexpr float TEXT_W = 700.f;
        constexpr float BODY_SCALE = 0.7f;
        constexpr float NAME_SCALE = 0.55f;
        auto* content = m_helpScroll->m_contentLayer;
        content->removeAllChildrenWithCleanup(true);

        auto* measure = synca::trLabel("", synca::fontBody());
        auto wrap = [&](std::string const& text) {
            std::string out;
            std::string line;
            size_t pos = 0;
            while (true) {
                size_t next = text.find(' ', pos);
                std::string word = text.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
                std::string candidate = line.empty() ? word : line + " " + word;
                measure->setString(candidate.c_str());
                if (!line.empty() && measure->getContentSize().width * BODY_SCALE > TEXT_W) {
                    out += line + "\n";
                    line = word;
                }
                else {
                    line = candidate;
                }
                if (next == std::string::npos) break;
                pos = next + 1;
            }
            return out + line;
        };

        struct Built {
            CCLabelBMFont* name;
            CCLabelBMFont* body;
            float nameH;
            float bodyH;
        };
        std::vector<Built> built;
        float total = 16.f;
        int number = 0;
        for (auto const& entry : helpEntries(tab)) {
            ++number;
            auto* name = synca::trLabel(fmt::format("{}. {}", number, entry.name).c_str(), synca::fontDisplay());
            name->setAnchorPoint({ 0.f, 1.f });
            name->setColor({ 255, 157, 220 });
            name->limitLabelWidth(TEXT_W, NAME_SCALE, 0.3f);
            auto* body = synca::trLabel(wrap(entry.text).c_str(), synca::fontBody());
            body->setAnchorPoint({ 0.f, 1.f });
            body->setColor({ 244, 222, 238 });
            body->setScale(BODY_SCALE);
            float nameH = name->getContentSize().height * name->getScale();
            float bodyH = body->getContentSize().height * BODY_SCALE;
            built.push_back({ name, body, nameH, bodyH });
            total += nameH + 6.f + bodyH + 18.f;
        }

        float contentH = std::max(total, m_helpScroll->getContentHeight());
        content->setContentSize({ VIEW_W, contentH });
        float cursor = contentH - 10.f;
        for (auto& item : built) {
            item.name->setPosition({ 20.f, cursor });
            content->addChild(item.name);
            cursor -= item.nameH + 6.f;
            item.body->setPosition({ 20.f, cursor });
            content->addChild(item.body);
            cursor -= item.bodyH + 18.f;
        }
        themeLabels(content);
        m_helpScroll->scrollToTop();
    }

    void onHelp(CCObject* sender) {
        if (!m_helpOverlay || !m_helpTitle || !m_helpScroll) return;
        synca::theme::notePress(typeinfo_cast<CCNode*>(sender));
        m_helpTitle->setString(helpTitle(m_tab));
        fillHelp(m_tab);
        m_helpOpen = true;
        m_helpOverlay->setVisible(true);
        m_helpScroll->setTouchEnabled(true);
        setInputEnabled(false);
        // v1.64.1: HELP grows into the help card; the dark veil fades in under it
        if (m_helpPanel && synca::theme::morphInto({ m_helpPanel, m_helpTitle, m_helpScroll, m_helpMenu }, synca::theme::screenRect(m_helpPanel))) {
            m_helpOverlay->setOpacity(0);
            m_helpOverlay->runAction(CCFadeTo::create(synca::motion::dur(0.3f), 248));
        }

        if (m_customScroll) {
            m_customScroll->setVisible(false);
            m_customScroll->setTouchEnabled(false);
        }
        if (m_allSearchInput) m_allSearchInput->setVisible(false);
        if (m_scroll) {
            m_scroll->setTouchEnabled(false);
            m_scroll->setVisible(false);
        }
    }

    void onHelpClose(CCObject*) {
        if (!m_helpOpen) return;
        m_helpOpen = false;
        if (m_helpPanel) synca::theme::morphBack(m_helpPanel);   // back into HELP
        if (m_helpPanel) m_helpPanel->setVisible(true);          // (shown again for the next open; the overlay hides it)
        m_helpOverlay->setVisible(false);
        if (m_helpScroll) m_helpScroll->setTouchEnabled(false);
        setInputEnabled(true);
        if (m_customScroll) {
            bool customPage = customNow();
            m_customScroll->setVisible(customPage);
            m_customScroll->setTouchEnabled(customPage);
        }
        if (m_allSearchInput) m_allSearchInput->setVisible(true);
        if (m_scroll) {
            bool standardPage = standardNow();
            m_scroll->setVisible(standardPage);
            m_scroll->setTouchEnabled(standardPage);
        }
    }

    void onToggle(CCObject* sender) {
        auto const& o = OPTIONS[sender->getTag()];
        bool value = !optionValue(o);
        playUiSound(value ? "synca-ui-on.wav" : "synca-ui-off.wav");
        if (o.key) {
            Mod::get()->setSettingValue<bool>(o.key, value);
            readSettings();
            saveProfile();
            refreshHeatmap();
            refreshWatermark();
            refreshAutoTag();
        }
        else {
            buf.showPath = value;
            if (buf.pathNode) {
                buf.pathNode->clear();
            }
        }
        updateToggleVisual(static_cast<CCMenuItemSpriteExtra*>(sender), value);
        say("{} {}", o.label, value ? "on" : "off");
        refresh();
    }

    void onStage(CCObject* sender) {
        cycleStage(sender->getTag());
        refresh();
    }

    void onTps(CCObject* sender) {
        float value = static_cast<SliderThumb*>(sender)->getValue();
        int tps = TPS_MIN + static_cast<int>(std::lround(value * (TPS_MAX - TPS_MIN) / 10.f)) * 10;
        Mod::get()->setSettingValue<int64_t>("tps", tps);
        readSettings();
        refreshWatermark();
        if (m_tpsLabel) m_tpsLabel->setString(fmt::format("PHYSICS TPS  {}{}", tps, tps == 240 ? " (normal)" : "").c_str());
    }

    void onCopyLog(CCObject*) {
        exportConsole();
    }

    void onConsole(CCObject*) {
        buf.panelOpen = !buf.panelOpen;
        refreshPanel();
        say("console {}", buf.panelOpen ? "shown" : "hidden");
    }

    void onPreset(CCObject* sender) {
        auto* mod = Mod::get();
        int which = sender->getTag();
        int stage = which == 0 ? 2 : which == 1 ? 3 : 5;
        mod->setSettingValue<bool>("robust-saves", true);
        mod->setSettingValue<bool>("wave-safety-margin", which != 2);
        mod->setSettingValue<bool>("more-time-death-spots", which != 0);
        mod->setSettingValue<bool>("low-latency", false);
        buf.stage = stage;
        mod->setSavedValue("stage", buf.stage);
        if (studio.progressStageBands) {
            studio.progressBaseStage = buf.stage;
            mod->setSavedValue("studio-progress-base-stage", static_cast<int64_t>(buf.stage));
        }
        resetPending();
        applyStage();
        readSettings();
        refreshWatermark();
        refreshPanel();
        say("preset: {} -> {}", which == 0 ? "Safe" : which == 1 ? "Balanced" : "Aggressive", stageText());
        refresh();
    }

    void onRunCheck(CCObject*) {
        requestRunCheck();
        FLAlertLayer::create("Run check",
            "Restart the level from the beginning: your longest recorded run is replayed on the hidden player and the "
            "result shows in the console (F9) and in Stats.",
            "OK")->show();
    }

    void onStats(CCObject*) {
        FLAlertLayer::create("Practice stats", statsText(), "OK")->show();
    }

    void onForget(CCObject*) {
        forgetLevelMemory();
        refresh();
    }

    CCMenuItemSpriteExtra* stepButton(char const* text, SEL_MenuHandler handler, int tag, float x, float y) {
        constexpr float BUTTON_W = 44.f;
        constexpr float BUTTON_H = 30.f;
        auto makeSprite = [&](ccColor4B color) -> CCNode* {
            auto* background = roundedPanel(BUTTON_W, BUTTON_H, color);
            if (!background) return nullptr;
            auto* label = synca::trLabel(text, synca::fontDisplay());
            label->limitLabelWidth(BUTTON_W - 5.f, 0.58f, 0.42f);
            label->setColor({ 255, 250, 255 });
            label->setPosition({ BUTTON_W / 2.f, BUTTON_H / 2.f });
            background->addChild(label);
            return background;
        };
        auto* item = CCMenuItemSpriteExtra::create(
            makeSprite(ccc4(18, 53, 70, 245)), makeSprite(ccc4(40, 112, 137, 255)),
            this, handler);
        disableMenuItemAnimation(item);
        item->setTag(tag);
        item->setContentSize({ BUTTON_W, BUTTON_H });
        item->setPosition(customPoint(x, y));
        m_customMenu->addChild(item);
        return item;
    }

    void updateToggleVisual(CCMenuItemSpriteExtra* item, bool value) {
        if (!item) return;
        auto hitSize = item->getContentSize();
        item->setNormalImage(toggleVisual(value, hitSize.width, hitSize.height));
        item->setSelectedImage(toggleVisual(value, hitSize.width, hitSize.height));
        item->setContentSize(hitSize);
    }

    void finishClose() {
        if (s_instance == this) s_instance = nullptr;
        this->removeFromParentAndCleanup(true);
        if (s_reopenAfterClose) {
            s_reopenAfterClose = false;
            geode::queueInMainThread([] { synca::openMenu(); });
        }
    }

    void onExit() override {
        if (s_instance == this) s_instance = nullptr;
        unscheduleAllSelectors();
        if (m_configLayer) m_configLayer->stopAllActions();
        // Write the settings to disk now. They otherwise reach the file only when the game exits normally, so a crash or a killed
        // game gave the OLD values back (the windows jumping back to the BALANCED numbers after you had set 32).
        (void)Mod::get()->saveData();
        CCLayer::onExit();
    }

    void setInputEnabled(bool enabled) {
        bool active = enabled && !m_closing && !m_helpOpen && !s_inputBlocked;
        if (m_buttonMenu) m_buttonMenu->setEnabled(active);
        if (m_tabMenu) m_tabMenu->setEnabled(active);
        if (m_tabScroll) m_tabScroll->setTouchEnabled(active);
        if (m_configButtonMenu) m_configButtonMenu->setEnabled(active);
        if (m_topbarMenu) m_topbarMenu->setEnabled(active);
        if (m_infoMenu) m_infoMenu->setEnabled(active);
        bool customPage = customNow();
        bool standardPage = standardNow();
        if (m_customMenu) m_customMenu->setEnabled(active && customPage);
        for (auto* slider : m_customSliders) slider->setEnabled(active && customPage);
        for (auto* input : m_customInputs) input->setEnabled(active && customPage);
        syncWindowControls(active && customPage);
        if (m_scroll) m_scroll->setTouchEnabled(active && standardPage);
        if (m_customScroll) m_customScroll->setTouchEnabled(active && customPage);
        if (m_allSearchInput) m_allSearchInput->setEnabled(active);
    }

    void reopen() {
        if (!m_configLayer) return;
        playMenuIntro();
        playUiSound("synca-ui-whoosh.wav");
        m_configLayer->stopAllActions();
        m_closing = false;
        synca::theme::setBackdropShown(m_themeBackdrop, true);
        staggerTabs();
        if (m_siteLines[0]) schedule(schedule_selector(BufferMenu::onSiteFx), 0.f);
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
        applyPanelScales(false);
        if (m_sidebarLayer) {
            m_sidebarLayer->stopAllActions();
            m_sidebarLayer->setPosition({ -SIDEBAR_WIDTH * m_leftScale, m_sidebarHome.y });
            m_sidebarLayer->runAction(CCEaseBackOut::create(
                CCMoveTo::create(0.38f, m_sidebarHome)));
        }
        m_configLayer->runAction(CCEaseInOut::create(
            CCMoveTo::create(0.34f, m_configOpenPosition), 3.f));
    }

protected:
    bool init() {
        constexpr float WIDTH = MENU_WIDTH;
        constexpr float HEIGHT = MENU_HEIGHT;
        if (!CCLayer::init()) {
            return false;
        }
        auto win = CCDirector::get()->getWinSize();
        this->setContentSize(win);
        this->setPosition({ 0.f, 0.f });
        this->setTouchEnabled(true);
        this->setKeyboardEnabled(true);
        this->setKeypadEnabled(true);
        this->setTouchPriority(kCCMenuHandlerPriority + 1);

        m_mainLayer = CCNode::create();
        m_mainLayer->setContentSize({ WIDTH, HEIGHT });
        m_mainLayer->setAnchorPoint({ 0.f, 0.f });
        m_mainLayer->setPosition({ 0.f, 0.f });
        this->addChild(m_mainLayer);
        // v1.64.0: a ring of light from each click (over everything, never taking the click)
        if (auto* ripple = synca::theme::makeRippleLayer()) this->addChild(ripple, 500);

        m_sidebarLayer = CCNode::create();
        m_sidebarLayer->setContentSize({ WIDTH, HEIGHT });
        m_sidebarLayer->setAnchorPoint({ 0.f, 0.f });
        m_sidebarLayer->setPosition({ 0.f, 0.f });
        m_leftSlide = CCNode::create();
        m_mainLayer->addChild(m_leftSlide, 4);
        m_leftSlide->addChild(m_sidebarLayer);

        m_configLayer = CCNode::create();
        m_configLayer->setContentSize({ WIDTH, HEIGHT });
        m_configLayer->setAnchorPoint({ 0.f, 0.f });
        m_configLayer->setPosition({ 0.f, 0.f });
        m_rightSlide = CCNode::create();
        m_mainLayer->addChild(m_rightSlide, 5);
        m_rightSlide->addChild(m_configLayer);

        m_buttonMenu = CCMenu::create();
        m_buttonMenu->setContentSize({ WIDTH, HEIGHT });
        m_buttonMenu->ignoreAnchorPointForPosition(false);
        m_buttonMenu->setAnchorPoint({ 0.f, 0.f });
        m_buttonMenu->setPosition({ 0.f, 0.f });
        m_sidebarLayer->addChild(m_buttonMenu, 100);

        m_configButtonMenu = CCMenu::create();
        m_configButtonMenu->setContentSize({ WIDTH, HEIGHT });
        m_configButtonMenu->ignoreAnchorPointForPosition(false);
        m_configButtonMenu->setAnchorPoint({ 0.f, 0.f });
        m_configButtonMenu->setPosition({ 0.f, 0.f });
        m_configLayer->addChild(m_configButtonMenu, 100);

        auto addPlate = [&](float x, float y, float width, float height, ccColor4B color, int z = 0) {
            auto* plate = CCLayerColor::create(color, width, height);
            plate->ignoreAnchorPointForPosition(false);
            plate->setPosition(layoutPoint(x, y));
            m_sidebarLayer->addChild(plate, z);
            return plate;
        };
        auto addRoundedPlate = [&](CCNode* parent, float x, float y, float width, float height, ccColor4B color, int z = 0) {
            auto* plate = roundedPanel(width, height, color);
            if (!plate) return static_cast<CCNode*>(nullptr);
            plate->setPosition(layoutPoint(x, y));
            parent->addChild(plate, z);
            return plate;
        };
        auto addLabel = [&](char const* text, float x, float y, float width, float scale,
                            ccColor3B color, bool left = false) {
            auto* label = synca::trLabel(text, synca::fontDisplay());
            if (left) label->setAnchorPoint({ 0.f, 0.5f });
            label->limitLabelWidth(width, scale, scale * 0.68f);
            label->setColor(color);
            label->setPosition(layoutPoint(x, y));
            m_sidebarLayer->addChild(label, 3);
            return label;
        };
        auto addConfigLabel = [&](char const* text, float x, float y, float width, float scale,
                                  ccColor3B color, bool left = false) {
            auto* label = synca::trLabel(text, synca::fontDisplay());
            if (left) label->setAnchorPoint({ 0.f, 0.5f });
            label->limitLabelWidth(width, scale, scale * 0.68f);
            label->setColor(color);
            label->setPosition(layoutPoint(x, y));
            m_configLayer->addChild(label, 3);
            return label;
        };
        auto addRightLabel = [&](char const* text, float x, float y, float width, float scale,
                                 ccColor3B color) {
            auto* label = synca::trLabel(text, synca::fontDisplay());
            label->setAnchorPoint({ 1.f, 0.5f });
            label->limitLabelWidth(width, scale, scale * 0.68f);
            label->setColor(color);
            label->setPosition(layoutPoint(x, y));
            m_configLayer->addChild(label, 3);
            return label;
        };

        // the website's page colours behind the whole menu: magenta at the top, black at the bottom (the game shows through a little)
        auto* dimmer = CCDrawNode::create();
        dimmer->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        synca::drawSiteGradient(dimmer, WIDTH, HEIGHT, 0.64f);
        m_mainLayer->addChild(dimmer, -12);
        // v1.64.0: the theme's painted scene (or THORFINN's page, or your picture) behind the panels, with its moving layer
        if (auto* backdrop = synca::theme::makeBackdrop(WIDTH, HEIGHT, studio.themeIndex, s_quietOpen)) {
            m_themeBackdrop = backdrop;
            backdrop->setPosition({ WIDTH / 2.f, HEIGHT / 2.f });
            m_mainLayer->addChild(backdrop, -11);
        }
        constexpr float LEFT_EDGE = 164.f;   // v1.84.5: slimmer (was 188): more room in the middle
        constexpr float RIGHT_X = CONFIG_PANEL_X;
        constexpr float RIGHT_W = CONFIG_PANEL_W;
        constexpr float WIN_W = MENU_WIDTH - SETTINGS_X0;          // v1.81.0 the whole settings window (section list + rows)
        constexpr float WIN_X = SETTINGS_X0 + WIN_W / 2.f;
        // v1.81.1 THE KIT'S STEPPED EDGES (asked, the owner's marks on the settings panel): both edges of both side panels stand out a little
        // beside the header and near the bottom, and are cut in a little under the header and along the middle
        std::vector<synca::EdgeStep> edgeSteps;
        {
            float k = (HEIGHT - 32.f) / 648.f;
            for (int side : { -1, 1 }) {
                edgeSteps.push_back({ side, 518.f * k, 630.f * k, 12.f });
                edgeSteps.push_back({ side, 470.f * k, 500.f * k, -12.f });
                edgeSteps.push_back({ side, 190.f * k, 310.f * k, -12.f });
                edgeSteps.push_back({ side, 124.f * k, 150.f * k, 12.f });
            }
        }
        if (auto* panel = NeonPanel::create(LEFT_EDGE, HEIGHT - 32.f, 1, edgeSteps)) {
            panel->setPosition(layoutPoint(82.f, 340.f));
            m_sidebarLayer->addChild(panel, -8);
            m_leftPanel = panel;
            // v1.81.1: no straight glow / running light over the glass: its own painted border and glow follow the stepped edges
            synca::kit::liquidSheen(panel, LEFT_EDGE, HEIGHT - 32.f, 20.f);
            // v1.81.0: the line stands a little off the glass, a fainter one runs inside it (the kit's outlines that go in and out)
            // v1.81.3: no straight kit frame here: it hid the curved edges (the glass's own border follows them)
        }
        if (auto* panel = NeonPanel::create(WIN_W, HEIGHT - 32.f, -1, edgeSteps)) {
            panel->setPosition(layoutPoint(WIN_X, 340.f));
            m_configLayer->addChild(panel, -8);
            m_rightPanel = panel;
            synca::kit::liquidSheen(panel, WIN_W, HEIGHT - 32.f, 20.f);
        }
        buildChrome(LEFT_EDGE);
        if (auto* space = synca::makeSpaceBackdrop(WIN_W, HEIGHT - 32.f)) {
            space->setPosition(layoutPoint(WIN_X, 340.f));
            m_configLayer->addChild(space, -7);
        }
        if (auto* space = synca::makeSpaceBackdrop(LEFT_EDGE, HEIGHT - 32.f)) {
            space->setPosition(layoutPoint(82.f, 340.f));
            m_sidebarLayer->addChild(space, -7);
        }
        addRoundedPlate(m_sidebarLayer, 82.f, 92.f, LEFT_EDGE - 16.f, 100.f, ccc4(43, 19, 44, 255), -6);
        {
            auto* holder = CCNode::create();
            holder->setPosition(layoutPoint(82.f - (LEFT_EDGE - 16.f) / 2.f, 92.f + 50.f));
            m_sidebarLayer->addChild(holder, -5);
            synca::kit::hueGlaze(holder, LEFT_EDGE - 16.f, 100.f, 12.f, 55);
        }
        addRoundedPlate(m_configLayer, RIGHT_X, 108.f, RIGHT_W - 24.f, 92.f, ccc4(64, 27, 63, 255), -6);
        {
            auto* holder = CCNode::create();
            holder->setPosition(layoutPoint(RIGHT_X - (RIGHT_W - 24.f) / 2.f, 108.f + 46.f));
            m_configLayer->addChild(holder, -5);
            synca::kit::hueGlaze(holder, RIGHT_W - 24.f, 92.f, 12.f, 55);
        }

        // v1.66.0: the painted SYNCA logo (brush glow, its swoosh, sparkles) and a blooming flower at the top of the sidebar
        if (auto* mark = synca::kit::logo(160.f, !s_quietOpen)) {
            mark->setPosition(layoutPoint(82.f, 94.f));
            m_sidebarLayer->addChild(mark, 3);
        }
        // v1.79.0 SAKURA GLASS: cherry-blossom sprays on the corners of the two big panels (twigs along the edges, flowers on them)
        {
            auto corners = [](CCNode* panel, CCNode* layer, int mask, float delay) {
                if (!panel || !layer) return;
                auto box = panel->boundingBox();
                auto* holder = CCNode::create();
                holder->setPosition(box.origin);
                layer->addChild(holder, 8);
                synca::kit::sakuraCorners(holder, box.size.width, box.size.height, 132.f, mask, delay);
            };
            corners(m_leftPanel, m_sidebarLayer, synca::kit::CORNER_TL | synca::kit::CORNER_BL, 0.5f);
            // v1.81.0: + the bottom left of the settings window (the kit's flowers outside its corner)
            corners(m_rightPanel, m_configLayer, synca::kit::CORNER_TR | synca::kit::CORNER_BR | synca::kit::CORNER_BL, 0.8f);
            // v1.81.0 the kit's branches hanging off the sidebar's right side (one at its top, one half way down), on every page
            struct SB {
                float x, y, w, d, rot;
            };
            for (SB b : { SB { 152.f, 70.f, 150.f, 0.7f, -6.f }, SB { 156.f, 352.f, 124.f, 1.5f, 10.f } }) {
                if (auto* br = synca::kit::blossomBranch(b.w, b.d, false)) {
                    br->setPosition(layoutPoint(b.x, b.y));
                    br->setRotation(b.rot);
                    m_sidebarLayer->addChild(br, 9);
                }
            }
        }
        if (auto* cl = synca::kit::flowerCluster(40.f, 1.4f)) {
            cl->setPosition(layoutPoint(130.f, 140.f));
            m_sidebarLayer->addChild(cl, 4);
        }

        // the frame rate and the version, top left (the reference's FPS pill)
        if (auto* pill = gelPanel(LEFT_EDGE - 20.f, 20.f, ccc4(40, 18, 64, 255), 10.f)) {
            pill->setPosition(layoutPoint(82.f, 30.f));
            m_sidebarLayer->addChild(pill, 2);
        }
        m_fpsLabel = synca::trLabel("", synca::fontBody());
        m_fpsLabel->setColor({ 240, 225, 255 });
        m_fpsLabel->setPosition(layoutPoint(82.f, 30.f));
        m_sidebarLayer->addChild(m_fpsLabel, 3);

        addConfigLabel("STAGE", 880.f, 38.f, 48.f, 0.42f, { 214, 171, 201 }, true);
        addRoundedPlate(m_configLayer, 1020.f, 38.f, 96.f, 34.f, ccc4(76, 28, 66, 255), 1);
        m_stage = synca::trLabel("", synca::fontDisplay());
        m_stage->setColor({ 255, 238, 249 });
        m_stage->limitLabelWidth(82.f, 0.54f, 0.42f);
        m_stage->setPosition(layoutPoint(1020.f, 38.f));
        m_configLayer->addChild(m_stage, 3);

        auto* prev = actionItem("<", menu_selector(BufferMenu::onStage), -1, 32.f, 32.f, ccc4(98, 34, 78, 255));
        auto* next = actionItem(">", menu_selector(BufferMenu::onStage), 1, 32.f, 32.f, ccc4(98, 34, 78, 255));
        prev->setPosition(layoutPoint(940.f, 38.f));
        next->setPosition(layoutPoint(1100.f, 38.f));
        m_tutStagePrev = prev;
        m_tutStageNext = next;
        m_configButtonMenu->addChild(prev);
        m_configButtonMenu->addChild(next);

        auto makeScrollbar = [&](ScrollLayer* target, CCNode* parent, float x, float y) -> CCNode* {
#if SYNCA_HAS_SCROLLBAR
            auto* bar = Scrollbar::create(target);
            if (!bar) return nullptr;
            bar->ignoreAnchorPointForPosition(false);
            bar->setAnchorPoint({ 0.5f, 0.5f });
            bar->setPosition(layoutPoint(x, y));
            parent->addChild(bar, 6);
            return bar;
#else
            (void)target; (void)parent; (void)x; (void)y;
            return nullptr;
#endif
        };
        m_makeScrollbar = makeScrollbar;

        // v1.66.0 THE NEW SIDEBAR: icon + name rows on glass, ONE glowing purple highlight that glides to the tab you pick, MACRO and MACRO
        // EDITOR open their windows, the remaining tabs under SETTINGS
        struct NavRow {
            int kind;   // 0 tab, 1 action (200 macro window, 201 macro editor), 2 header
            int id;
            char const* name;
            int icon;
        };
        static const NavRow NAV[] = {
            { 0, 22, "Home", synca::uiart::IC_HOME }, { 0, 0, "Buffer", synca::uiart::IC_BASIC }, { 0, 1, "Prediction", synca::uiart::IC_SMART },
            { 0, 2, "Visuals", synca::uiart::IC_VISUALS }, { 0, 3, "Gamemodes", synca::uiart::IC_GAMEMODES }, { 0, 4, "Orb Timing", synca::uiart::IC_ORBS },
            { 0, 5, "Keybinds", synca::uiart::IC_KEYBINDS }, { 1, 200, "Macro", synca::uiart::IC_MACRO }, { 1, 201, "Macro Editor", synca::uiart::IC_EDITOR },
            { 0, 19, "Themes", synca::uiart::IC_THEMES },
            { 2, 0, "SETTINGS", 0 },
            { 0, 8, "Advanced", synca::uiart::IC_TUNING }, { 0, 9, "Alt Assist", synca::uiart::IC_ASSIST }, { 0, 7, "Path", synca::uiart::IC_PATH },
            { 0, 10, "Straight Flight", synca::uiart::IC_FLY }, { 0, 6, "Click Graph", synca::uiart::IC_GRAPH }, { 0, 20, "Click Sync", synca::uiart::IC_CLICKSYNC },
            { 0, 21, "Stage Switch", synca::uiart::IC_BANDS }, { 0, 16, "Engine", synca::uiart::IC_ENGINE }, { 0, 17, "Per Level", synca::uiart::IC_LEVEL },
            { 0, 18, "Experimental", synca::uiart::IC_EXPERIMENTAL }, { 0, 11, "Fun", synca::uiart::IC_FUN }, { 0, 12, "Display", synca::uiart::IC_DISPLAY },
            { 0, 14, "Presets", synca::uiart::IC_PRESETS }, { 0, 13, "Language", synca::uiart::IC_LANGUAGE },
        };
        constexpr float ITEM_H = 34.f, ITEM_PITCH = 39.f, HEAD_H = 30.f;
        constexpr float ITEM_W = TAB_VIEW_W - 6.f;
        float navH = 10.f;
        for (auto const& r : NAV) navH += r.kind == 2 ? HEAD_H : ITEM_PITCH;
        m_navContentH = std::max(TAB_VIEW_H, navH);
        for (auto& c : m_navCenter) c = CCPoint(0.f, -1000.f);

        m_tabScroll = ScrollLayer::create({ TAB_VIEW_W, TAB_VIEW_H });
        if (!m_tabScroll) {
            return false;
        }
        m_tabScroll->setStealingTouches(true);
        m_tabScroll->ignoreAnchorPointForPosition(false);
        m_tabScroll->setAnchorPoint({ 0.5f, 0.5f });
        m_tabScroll->m_contentLayer->setContentSize({ TAB_VIEW_W, m_navContentH });
        m_tabScroll->setPosition(layoutPoint(82.f, 356.f));
        m_sidebarLayer->addChild(m_tabScroll, 5);
        auto* tabContent = m_tabScroll->m_contentLayer;
        m_tabMenu = ClipMenu::make(m_tabScroll);
        m_tabMenu->setContentSize(tabContent->getContentSize());
        m_tabMenu->ignoreAnchorPointForPosition(false);
        m_tabMenu->setAnchorPoint({ 0.f, 0.f });
        m_tabMenu->setPosition({ 0.f, 0.f });
        tabContent->addChild(m_tabMenu, 10);
        m_tabs.assign(TAB_COUNT, nullptr);
        m_tabHighlights.assign(TAB_COUNT, nullptr);
        m_tabIcons.assign(TAB_COUNT, nullptr);
        m_tabLabels.assign(TAB_COUNT, nullptr);
        // the glowing purple highlight (one for all, it glides)
        m_navHighlight = gelPanel(ITEM_W + 2.f, ITEM_H + 2.f, ccc4(255, 46, 166, 255), 11.f);
        m_navHighlight->setVisible(false);
        tabContent->addChild(m_navHighlight, 2);
        synca::kit::hueGlaze(m_navHighlight, ITEM_W + 2.f, ITEM_H + 2.f, 11.f, 80);
        synca::kit::shineEvery(m_navHighlight, ITEM_W, ITEM_H, 10.f, 4.2f, 1.f);
        float y = m_navContentH - 8.f;
        int index = 0;
        for (auto const& r : NAV) {
            if (r.kind == 2) {
                y -= HEAD_H;
                auto* name = synca::trLabel(r.name, synca::fontTitle());
                name->setAnchorPoint({ 0.f, 0.5f });
                synca::fitLabel(name, 90.f, 18.f, 0.36f, 0.2f, false);
                name->setAnchorPoint({ 0.f, 0.5f });
                name->setColor(themeColor({ 255, 170, 236 }));
                name->setPosition({ 10.f, y + HEAD_H / 2.f - 2.f });
                tabContent->addChild(name, 3);
                auto* rule = CCLayerColor::create(ccc4(255, 176, 235, 60), ITEM_W - 24.f - std::min(92.f, name->getScaledContentSize().width), 1.f);
                rule->setPosition({ 18.f + std::min(92.f, name->getScaledContentSize().width), y + HEAD_H / 2.f - 2.f });
                tabContent->addChild(rule, 3);
                continue;
            }
            y -= ITEM_PITCH;
            CCPoint center { TAB_VIEW_W / 2.f, y + ITEM_PITCH / 2.f };
            if (r.kind == 0 && r.id >= 0 && r.id < TAB_COUNT) m_navCenter[static_cast<size_t>(r.id)] = center;
            // the glass row
            if (auto* plate = gelPanel(ITEM_W, ITEM_H, ccc4(44, 22, 66, 255), 10.f)) {
                plate->setPosition(center);
                tabContent->addChild(plate, 1);
            }
            auto* body = CCNode::create();
            body->setContentSize({ ITEM_W, ITEM_H });
            auto* ic = synca::kit::icon(r.icon, 19.f, themeColor({ 226, 170, 250 }));
            ic->setPosition({ 17.f, ITEM_H / 2.f });
            body->addChild(ic, 2);
            auto* label = synca::trLabel(r.name, synca::fontDisplay());
            label->setAnchorPoint({ 0.f, 0.5f });
            synca::fitLabel(label, ITEM_W - 44.f, ITEM_H - 8.f, 0.5f, 0.28f, false);
            label->setAnchorPoint({ 0.f, 0.5f });
            label->setColor(themeColor({ 214, 190, 236 }));
            label->setPosition({ 34.f, ITEM_H / 2.f + 1.f });
            body->addChild(label, 2);
            if (r.kind == 1) {
                // MACRO's live dot (green loaded, pulsing red recording, pulsing green playing)
                if (r.id == 200) {
                    auto* dot = synca::motion::StatusDot::create([](ccColor3B& c, bool& pulse) {
                        auto s = synca::mc::state();
                        if (s == synca::mc::State::Recording) { c = { 255, 70, 90 }; pulse = true; return true; }
                        if (s == synca::mc::State::Playing) { c = { 90, 255, 140 }; pulse = true; return true; }
                        if (!synca::mc::macro().events.empty()) { c = { 120, 255, 170 }; return true; }
                        return false;
                    }, 3.f);
                    dot->setPosition({ ITEM_W - 12.f, ITEM_H / 2.f });
                    body->addChild(dot, 3);
                }
            }
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(BufferMenu::onNavTab));
            item->setTag(r.kind == 1 ? r.id : r.id);
            item->setUserFlag("synca-fx", true);
            item->setPosition(center);
            m_tabMenu->addChild(item);
            synca::motion::Hover::attach(item, 1.035f);
            if (r.kind == 0) {
                m_tabs[static_cast<size_t>(r.id)] = item;
                m_tabIcons[static_cast<size_t>(r.id)] = ic;
                m_tabLabels[static_cast<size_t>(r.id)] = label;
            }
            ++index;
        }
        m_tabScroll->scrollToTop();
        addScrollbar(m_tabScroll, m_sidebarLayer, 157.f, 356.f, TAB_VIEW_H);
        addEdgeFade(m_tabScroll, m_sidebarLayer);
        m_configTitle = synca::trLabel("", synca::fontTitle());   // v1.66.0: the title font
        m_configTitle->setAnchorPoint({ 0.f, 0.5f });
        m_configTitle->setColor({ 255, 238, 249 });
        m_configTitle->limitLabelWidth(RIGHT_W - 64.f, 0.66f, 0.46f);
        m_configTitle->setPosition(layoutPoint(904.f, 86.f));
        {
            auto* spark = synca::kit::icon(synca::uiart::IC_SPARK, 16.f, themeColor({ 255, 210, 250 }));
            spark->setPosition(layoutPoint(890.f, 86.f));
            m_configLayer->addChild(spark, 3);
        }
        m_configLayer->addChild(m_configTitle, 3);
        buildTopTabs();   // v1.75.1: only the subtitle and Reset (the icon tabs confused: the sidebar has the tabs)
        m_status = synca::trLabel("", synca::fontBody());
        m_status->setAnchorPoint({ 0.f, 0.5f });
        m_status->limitLabelWidth(RIGHT_W - 64.f, 0.62f, 0.44f);   // v1.84.5: crisper, readable
        m_status->setColor({ 204, 157, 192 });
        m_status->setPosition(layoutPoint(888.f, 106.f));
        m_configLayer->addChild(m_status, 3);

        auto addConfigCaption = [&](char const* text, float x, float y, float width, float scale = 0.38f) {
            return addConfigLabel(text, x, y, width, scale, { 189, 150, 179 }, true);
        };
        auto addConfigValue = [&](char const* text, float x, float y, float width, float scale = 0.46f) {
            return addRightLabel(text, x, y, width, scale, { 255, 225, 244 });
        };
        addRoundedPlate(m_configLayer, RIGHT_X, 598.f, RIGHT_W - 24.f, 90.f, ccc4(50, 23, 52, 255), 2);
        addConfigCaption("LIVE STATUS", 888.f, 570.f, 130.f, 0.42f);
        addConfigCaption("BUFFER", 888.f, 589.f, 56.f, 0.36f);
        m_cfgStage = addConfigValue("PER MODE", 1152.f, 589.f, 94.f, 0.42f);
        m_cfgTiming = addConfigLabel("WAVE 6t   ROBOT 6t   DASH 6t", 888.f, 609.f,
            280.f, 0.46f, { 215, 234, 243 }, true);
        m_cfgTps = addConfigLabel("TPS 240   CBF ON   MEMORY ON   HEAT ON", 888.f, 628.f,
            280.f, 0.42f, { 189, 212, 225 }, true);
        m_cfgTelemetry = addConfigLabel("0 saves / 0 spots", 888.f, 646.f, 270.f, 0.42f,
            { 169, 199, 214 }, true);
        // v1.66.1: this card is now CURRENT THEME (the live status lines stay, hidden: they are still updated)
        for (CCNode* n : { static_cast<CCNode*>(m_cfgStage), static_cast<CCNode*>(m_cfgTiming), static_cast<CCNode*>(m_cfgTps),
                 static_cast<CCNode*>(m_cfgTelemetry) }) {
            if (n) n->setVisible(false);
        }
        if (auto* kids = m_configLayer->getChildren()) {
            for (auto* n : CCArrayExt<CCNode*>(kids)) {
                if (auto* l = typeinfo_cast<CCLabelBMFont*>(n)) {
                    std::string s = l->getString();
                    if (s == synca::trText("LIVE STATUS") || s == synca::trText("BUFFER")) l->setVisible(false);
                }
            }
        }
        {
            auto* spark = synca::kit::icon(synca::uiart::IC_SPARK, 14.f, themeColor({ 255, 200, 250 }));
            spark->setPosition(layoutPoint(890.f, 566.f));
            m_configLayer->addChild(spark, 3);
            addConfigCaption("CURRENT THEME", 902.f, 566.f, 160.f, 0.42f);
            if (auto* thumb = synca::theme::makeThumbnail(studio.themeIndex, 74.f, 44.f, 7.f)) {
                thumb->setPosition(layoutPoint(926.f, 604.f));
                m_configLayer->addChild(thumb, 3);
            }
            auto* name = synca::trLabel(STUDIO_THEMES[std::clamp(studio.themeIndex, 0, THEME_COUNT - 1)].name, synca::fontDisplay());
            name->setAnchorPoint({ 0.f, 0.5f });
            synca::fitLabel(name, 130.f, 22.f, 0.55f, 0.3f, false);
            name->setAnchorPoint({ 0.f, 0.5f });
            name->setPosition(layoutPoint(972.f, 595.f));
            m_configLayer->addChild(name, 3);
            static constexpr char const* CATS[5] = { "SORA", "Anime", "Romance", "Premium", "Yours" };
            auto* cat = synca::trLabel(CATS[std::clamp(STUDIO_THEMES[std::clamp(studio.themeIndex, 0, THEME_COUNT - 1)].category, 0, 4)], synca::fontBody());
            cat->setAnchorPoint({ 0.f, 0.5f });
            synca::fitLabel(cat, 110.f, 18.f, 0.6f, 0.3f, false);
            cat->setAnchorPoint({ 0.f, 0.5f });
            cat->setColor({ 214, 190, 236 });
            cat->setPosition(layoutPoint(972.f, 615.f));
            m_configLayer->addChild(cat, 3);
            auto* prevTheme = actionItem("<", menu_selector(BufferMenu::onTheme), 0, 26.f, 26.f, ccc4(98, 34, 120, 255));
            auto* nextTheme = actionItem(">", menu_selector(BufferMenu::onTheme), 1, 26.f, 26.f, ccc4(98, 34, 120, 255));
            prevTheme->setPosition(layoutPoint(1106.f, 604.f));
            nextTheme->setPosition(layoutPoint(1140.f, 604.f));
            m_configButtonMenu->addChild(prevTheme);
            m_configButtonMenu->addChild(nextTheme);
            if (auto* cl = synca::kit::flowerCluster(44.f, 1.2f)) {
                cl->setPosition(layoutPoint(1128.f, 668.f));
                m_configLayer->addChild(cl, 7);
            }
        }

        m_scroll = ScrollLayer::create({ SETTINGS_W, SETTINGS_HEIGHT });
        if (!m_scroll) {
            return false;
        }
        m_scroll->setStealingTouches(true);
        m_scroll->ignoreAnchorPointForPosition(false);
        m_scroll->setAnchorPoint({ 0.5f, 0.5f });
        m_scroll->m_contentLayer->setLayout(ColumnLayout::create()
                ->setGap(9.f)
                ->setAxisReverse(true)
                ->setAxisAlignment(AxisAlignment::End)
                ->setAutoGrowAxis(m_scroll->getContentHeight()));
        m_scroll->setPosition(layoutPoint(CONFIG_PANEL_X, LIST_CY));
        m_configLayer->addChild(m_scroll, 5);

        m_customScroll = ScrollLayer::create({ SETTINGS_W, SETTINGS_HEIGHT });
        if (!m_customScroll) {
            return false;
        }
        m_customScroll->setStealingTouches(true);
        m_customScroll->ignoreAnchorPointForPosition(false);
        m_customScroll->setAnchorPoint({ 0.5f, 0.5f });
        m_customScroll->m_contentLayer->setContentSize({ SETTINGS_W, MENU_HEIGHT });
        m_customScroll->setPosition(layoutPoint(CONFIG_PANEL_X, LIST_CY));
        m_configLayer->addChild(m_customScroll, 5);
        addScrollbar(m_scroll, m_configLayer, 1172.f, LIST_CY, SETTINGS_HEIGHT);
        addScrollbar(m_customScroll, m_configLayer, 1172.f, LIST_CY, SETTINGS_HEIGHT);
        // the rows melt into the panel at the top and bottom of the lists instead of being cut off
        addEdgeFade(m_scroll, m_configLayer);
        addEdgeFade(m_customScroll, m_configLayer);
        setMouseEnabled(true);
        synca::ui::claimWheel(this);   // v1.63.0: the wheel over the menu scrolls it alone (a zoom mod never zooms the game under it)
        for (auto* list : { m_tabScroll, m_scroll, m_customScroll }) {
            if (list) list->setMouseEnabled(false);
        }
        schedule(schedule_selector(BufferMenu::onScrollbarUpdate));

        m_allSearchInput = geode::TextInput::create(SETTINGS_W - 16.f, "Search settings...", synca::fontDisplay());
        m_allSearchInput->setCommonFilter(geode::CommonFilter::Any);
        m_allSearchInput->setMaxCharCount(48);
        synca::compat::inputAlign(m_allSearchInput, false);
        m_allSearchInput->setScale(0.96f);
        m_allSearchInput->getBGSprite()->setVisible(false);
        {
            auto inputSize = m_allSearchInput->getContentSize();
            if (auto* plate = gelPanel(inputSize.width, std::max(25.f, inputSize.height - 4.f), ccc4(24, 14, 36, 255), 8.f, false)) {
                plate->setPosition({ inputSize.width / 2.f, inputSize.height / 2.f });
                m_allSearchInput->addChild(plate, -1);
            }
        }
        synca::compat::inputColors(m_allSearchInput, { 240, 225, 255 }, { 150, 120, 185 });
        m_allSearchInput->setPosition(layoutPoint(CONFIG_PANEL_X, 134.f));
        m_allSearchInput->setVisible(true);
        m_allSearchInput->setEnabled(true);
        m_allSearchInput->setCallback([this](std::string const& query) {
            applySearch(query);
        });
        m_configLayer->addChild(m_allSearchInput, 6);

        m_searchHint = synca::trLabel("", synca::fontBody());
        m_searchHint->setColor({ 214, 168, 255 });
        m_searchHintItem = CCMenuItemLabel::create(m_searchHint, this, menu_selector(BufferMenu::onSearchHint));
        m_searchHintItem->setAnchorPoint({ 1.f, 0.5f });
        m_searchHintItem->setPosition(layoutPoint(1150.f, 106.f));
        m_searchHintItem->setScale(0.62f);
        m_searchHintItem->setVisible(false);
        m_configButtonMenu->addChild(m_searchHintItem);

        m_customPage = CCNode::create();
        m_customPage->setContentSize({ SETTINGS_W, MENU_HEIGHT });
        m_customPage->setAnchorPoint({ 0.f, 0.f });
        m_customPage->setPosition({ 0.f, 0.f });
        m_customScroll->m_contentLayer->addChild(m_customPage);

        auto* helpButton = actionItem("HELP", menu_selector(BufferMenu::onHelp), 0,
            62.f, 26.f, ccc4(74, 33, 67, 255));
        helpButton->setPosition(layoutPoint(46.f, 630.f));
        m_buttonMenu->addChild(helpButton);
        // UPDATE (the alpha's): Synca's page in Geode, where a newer version shows its Update button
        auto* updateButton = actionItem("UPDATE", menu_selector(BufferMenu::onUpdate), 0, 72.f, 26.f, ccc4(60, 110, 255, 255));
        updateButton->setPosition(layoutPoint(120.f, 630.f));
        m_buttonMenu->addChild(updateButton);

        auto* close = actionItem("X", menu_selector(BufferMenu::onClose), 0, 38.f, 34.f, ccc4(71, 33, 57, 255));
        close->setPosition(layoutPoint(1150.f, 38.f));
        m_configButtonMenu->addChild(close);

        m_helpOverlay = CCLayerColor::create(ccc4(12, 6, 20, 248), WIDTH, HEIGHT);
        m_helpOverlay->ignoreAnchorPointForPosition(false);
        m_helpOverlay->setAnchorPoint({ 0.f, 0.f });
        m_helpOverlay->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(m_helpOverlay, 200);

        auto* helpPanel = roundedPanel(840.f, 520.f, ccc4(34, 16, 39, 255));
        m_helpPanel = helpPanel;
        helpPanel->setPosition(layoutPoint(WIDTH / 2.f, HEIGHT / 2.f));
        m_helpOverlay->addChild(helpPanel);

        m_helpTitle = synca::trLabel("TAB HELP", synca::fontDisplay());
        m_helpTitle->setColor({ 255, 238, 249 });
        m_helpTitle->setScale(0.90f);
        m_helpTitle->setPosition(layoutPoint(WIDTH / 2.f, 128.f));
        m_helpOverlay->addChild(m_helpTitle);

        // the help list: one short entry per setting, scrollable (filled by fillHelp when HELP is pressed)
        m_helpScroll = ScrollLayer::create({ 760.f, 392.f });
        if (m_helpScroll) {
            m_helpScroll->setStealingTouches(true);
            m_helpScroll->ignoreAnchorPointForPosition(false);
            m_helpScroll->setAnchorPoint({ 0.5f, 0.5f });
            m_helpScroll->setPosition(layoutPoint(WIDTH / 2.f, 190.f + 196.f));
            m_helpScroll->setMouseEnabled(false);
            m_helpScroll->setTouchEnabled(false);
            m_helpOverlay->addChild(m_helpScroll, 1);
            addScrollbar(m_helpScroll, m_helpOverlay, WIDTH / 2.f + 394.f, 190.f + 196.f, 392.f);
        }

        m_helpMenu = CCMenu::create();
        m_helpMenu->setContentSize({ WIDTH, HEIGHT });
        m_helpMenu->ignoreAnchorPointForPosition(false);
        m_helpMenu->setAnchorPoint({ 0.f, 0.f });
        m_helpMenu->setPosition({ 0.f, 0.f });
        m_helpOverlay->addChild(m_helpMenu, 1);
        auto* helpX = actionItem("X", menu_selector(BufferMenu::onHelpClose), 0, 42.f, 42.f, ccc4(71, 33, 57, 255));
        helpX->setPosition(layoutPoint(950.f, 112.f));
        m_helpMenu->addChild(helpX);
        m_helpOverlay->setVisible(false);

        selectTab(static_cast<int>(Mod::get()->getSavedValue<int64_t>("studio-last-tab", 0)));
        buildInfoPanels();
        buildTopbar();
        buildBottomBar();
        buildSiteLines();
        themeLabels(m_mainLayer);
        refresh();
        schedule(schedule_selector(BufferMenu::onPeriodicUpdate), 1.f);
        schedule(schedule_selector(BufferMenu::onFastRefresh), 0.15f);
        playUiSound("synca-ui-whoosh.wav");
#ifdef GEODE_IS_WINDOWS
        schedule(schedule_selector(BufferMenu::onUiPoll), 0.f);
#endif
#ifndef GEODE_IS_MOBILE
        if (studio.fxLevel >= 2) {
            // FULL effects on a PC: a glow follows the mouse and sparkles trail behind it
            m_cursorGlow = CCSprite::create("sparkle.png"_spr);
            if (m_cursorGlow) {
                m_cursorGlow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                m_cursorGlow->setColor(themeColor({ 255, 110, 210 }));
                m_cursorGlow->setOpacity(60);
                m_cursorGlow->setScale(2.8f);
                m_cursorGlow->setPosition({ -400.f, -400.f });
                m_mainLayer->addChild(m_cursorGlow, 150);
                for (int i = 0; i < 36; ++i) {
                    auto* spark = CCSprite::create("sparkle.png"_spr);
                    if (!spark) break;
                    spark->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                    spark->setOpacity(0);
                    m_mainLayer->addChild(spark, 151);
                    m_trail.push_back(spark);
                }
                schedule(schedule_selector(BufferMenu::onCursorFx), 0.f);
            }
        }
#endif
        // v1.72.2 the first time the menu opens: the tutorial
        if (!Mod::get()->getSavedValue<bool>("tutorial-done", false)) {
            Ref<BufferMenu> self = this;
            geode::queueInMainThread([self] {
                if (self->getParent()) self->startTutorial();
            });
        }
        return true;
    }

    void onCursorFx(float dt) {
        if (!m_cursorGlow || m_closing || !m_mainLayer) return;
        CCPoint mouse = m_mainLayer->convertToNodeSpace(geode::cocos::getMousePos());
#ifdef GEODE_IS_WINDOWS
        {
            // the website bursts sparks at every click; the buttons swallow the touch, so the mouse button is read here instead
            bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
            if (down && !m_mouseWasDown) clickBurst(mouse);
            m_mouseWasDown = down;
        }
#endif
        if (!m_mouseSeen) {
            m_mouseSeen = true;
            m_lastMouse = mouse;
            m_cursorGlow->setPosition(mouse);
        }
        CCPoint at = m_cursorGlow->getPosition();
        float ease = std::min(1.f, dt * 9.f);
        m_cursorGlow->setPosition({ at.x + (mouse.x - at.x) * ease, at.y + (mouse.y - at.y) * ease });
        m_trailClock += dt;
        float moved = std::hypot(mouse.x - m_lastMouse.x, mouse.y - m_lastMouse.y);
        if (moved > 4.f && m_trailClock >= 0.03f && !m_trail.empty()) {
            m_trailClock = 0.f;
            m_lastMouse = mouse;
            auto* spark = m_trail[m_trailNext];
            m_trailNext = (m_trailNext + 1) % m_trail.size();
            auto unit = [] { return static_cast<float>(std::rand() % 1000) / 1000.f; };
            float size = 0.10f + 0.09f * unit();
            spark->stopAllActions();
            spark->setPosition(mouse);
            spark->setScale(size);
            spark->setOpacity(215);
            spark->setColor(unit() < 0.5f ? ccColor3B { 255, 112, 204 } : ccColor3B { 255, 214, 244 });
            spark->runAction(CCSpawn::create(CCFadeTo::create(0.55f, 0), CCScaleTo::create(0.55f, size * 0.2f),
                CCMoveBy::create(0.55f, { (unit() - 0.5f) * 14.f, -6.f - unit() * 10.f }), nullptr));
        }
    }

    void keyDown(enumKeyCodes key, double p1) override {
        if (m_captureKeyIndex >= 0) {
            acceptCapturedKey(key);
            return;
        }
        if (key == KEY_Tab && !m_searchSuggestion.empty() && m_searchMode) {
            onSearchHint(nullptr);   // v1.64.1: Tab takes the grey suggestion
            return;
        }
        if (key == KEY_F1) {   // v1.82.2: the eye button's key
            toggleUi();
            return;
        }
        if (key == KEY_Escape) {
            if (m_helpOpen) onHelpClose(nullptr);
            else onClose(nullptr);
            return;
        }
        CCLayer::keyDown(key, p1);
    }

    void applyPanelScales(bool place) {
        if (!m_sidebarLayer || !m_configLayer) return;
        m_sidebarLayer->setScale(m_leftScale);
        m_configLayer->setScale(m_rightScale);

        m_sidebarHome = CCPoint{ 0.f, 0.f };
        m_configOpenPosition = CCPoint{ MENU_WIDTH * (1.f - m_rightScale), 0.f };
        if (place && !m_closing) {
            m_sidebarLayer->setPosition(m_sidebarHome);
            m_configLayer->setPosition(m_configOpenPosition);
        }
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 1, true);
    }

public:
    void show() {
        m_mainLayer->stopAllActions();
        m_buttonMenu->stopAllActions();
        if (m_sidebarLayer) m_sidebarLayer->stopAllActions();
        m_configLayer->stopAllActions();
        auto win = CCDirector::get()->getWinSize();
        float scale = std::min(win.width / MENU_WIDTH, win.height / MENU_HEIGHT);
        m_scaleX = scale;
        m_scaleY = scale;
        m_mainLayer->setScaleX(m_scaleX);
        m_mainLayer->setScaleY(m_scaleY);
        m_openPosition = CCPoint{ (win.width - MENU_WIDTH * scale) / 2.f,
            (win.height - MENU_HEIGHT * scale) / 2.f };
        m_mainLayer->setPosition(m_openPosition);
        applyPanelScales(false);
        if (m_sidebarLayer) {
            m_sidebarLayer->setPosition({ -SIDEBAR_WIDTH * m_leftScale, m_sidebarHome.y });
            m_sidebarLayer->runAction(CCEaseBackOut::create(
                CCMoveTo::create(0.42f, m_sidebarHome)));
        }
        m_configLayer->setPosition({ m_configOpenPosition.x + CONFIG_SLIDE_DISTANCE, m_configOpenPosition.y });
        m_configLayer->runAction(CCEaseInOut::create(
            CCMoveTo::create(0.36f, m_configOpenPosition), 3.f));
    }

    // v1.66.0 GLASS REVEAL: the outlines of the two panels draw themselves round them as they slide in, glow, then settle
    void revealPanels() {
        auto color = themeColor({ 230, 140, 255 });
        if (m_leftPanel) synca::kit::revealBorder(m_leftPanel, { m_leftPanel->getContentSize().width / 2.f, m_leftPanel->getContentSize().height / 2.f },
            m_leftPanel->getContentSize().width, m_leftPanel->getContentSize().height, 20.f, motion::dur(0.3f), color);
        if (m_rightPanel) synca::kit::revealBorder(m_rightPanel, { m_rightPanel->getContentSize().width / 2.f, m_rightPanel->getContentSize().height / 2.f },
            m_rightPanel->getContentSize().width, m_rightPanel->getContentSize().height, 20.f, motion::dur(0.4f), color);
    }

    // v1.64.0: the tab names arrive one after another as the side panel slides in
    void staggerTabs() {
        if (studio.fxLevel < 1 || motion::settings.quality == 0) return;
        if (m_tabLabelHome.size() != m_tabLabels.size()) {
            m_tabLabelHome.clear();
            for (auto* label : m_tabLabels) m_tabLabelHome.push_back(label ? label->getPosition() : CCPoint {});
        }
        for (size_t i = 0; i < m_tabLabels.size(); ++i) {
            auto* label = m_tabLabels[i];
            if (!label || !label->isVisible()) continue;
            label->stopAllActions();
            label->setPosition(m_tabLabelHome[i]);
            float delay = motion::dur(0.14f + 0.022f * static_cast<float>(i));
            label->setOpacity(0);
            label->runAction(CCSequence::create(CCDelayTime::create(delay), CCFadeIn::create(motion::dur(0.28f)), nullptr));
            if (!motion::settings.reduced) {
                CCPoint home = label->getPosition();
                label->setPosition(home + CCPoint(-18.f, 0.f));
                label->runAction(CCSequence::create(CCDelayTime::create(delay), CCEaseExponentialOut::create(CCMoveTo::create(motion::dur(0.45f), home)), nullptr));
            }
        }
    }

    void onClose(CCObject*) {
        if (m_closing) {
            return;
        }
        m_closing = true;
        stopMenuIntro();
        synca::theme::setBackdropShown(m_themeBackdrop, false);
        if (m_siteLines[0]) schedule(schedule_selector(BufferMenu::onSiteFx), 0.f); // every frame while the lines draw back in
        playUiSound("synca-ui-whoosh.wav");
        setInputEnabled(false);
        if (m_helpOverlay) m_helpOverlay->setVisible(false);
        if (m_helpScroll) m_helpScroll->setTouchEnabled(false);
        m_helpOpen = false;
        m_configLayer->stopAllActions();
        if (m_sidebarLayer) {
            m_sidebarLayer->stopAllActions();
            m_sidebarLayer->runAction(CCEaseInOut::create(
                CCMoveTo::create(0.34f, { -SIDEBAR_WIDTH * m_leftScale, m_sidebarHome.y }), 3.f));
        }
        m_configLayer->runAction(CCSequence::create(
            CCEaseInOut::create(CCMoveTo::create(0.34f,
                { m_configOpenPosition.x + CONFIG_SLIDE_DISTANCE, m_configOpenPosition.y }), 3.f),
            CCCallFunc::create(this, callfunc_selector(BufferMenu::finishClose)), nullptr));
    }

    static constexpr float MENU_WIDTH = 1180.f;
    static constexpr float MENU_HEIGHT = 680.f;
    static constexpr float PATH_PAGE_HEIGHT = 636.f;
    static constexpr float STUDIO_PAGE_HEIGHT = 3458.f;
    static constexpr float MODE_PAGE_HEIGHT = 1610.f;   // v1.63.0: + the release ticks (moved here from the orb page)
    static constexpr float KEY_PAGE_HEIGHT = 1390.f;
    static constexpr float LANG_PAGE_HEIGHT = 1100.f;
    static constexpr float ORB_PAGE_HEIGHT = 1290.f;
    static constexpr float ALT_PAGE_HEIGHT = 4600.f;   // three more WAVE SPAM sliders and three notes (the blank space under the page is cut off anyway)
    static constexpr float GAP_PAGE_HEIGHT = 700.f;
    static constexpr float FUN_PAGE_HEIGHT = 1120.f;
    static constexpr float DISPLAY_PAGE_HEIGHT = 860.f;
    static constexpr float GRAPH_PAGE_HEIGHT = 760.f;
    static constexpr int TAB_COUNT = 23;   // v1.66.0: + HOME (22)
    static constexpr int SHOWN_TABS = 22;
    static constexpr float TAB_PITCH = 58.f;
    static constexpr float TAB_HEADER = 26.f;
    static constexpr float TAB_VIEW_W = 140.f;
    static constexpr float TAB_VIEW_H = 408.f;
    static constexpr float SIDEBAR_WIDTH = 164.f;
    static constexpr float CONFIG_PANEL_X = 1020.f;
    static constexpr float CONFIG_PANEL_W = 320.f;
    static constexpr float CONFIG_SLIDE_DISTANCE = 330.f;
    static constexpr float SETTINGS_X0 = 860.f;   // the settings window's left edge
    static constexpr float CENTER_X = 512.f;      // the middle of the free space between the sidebar and the settings window
    static constexpr float SETTINGS_W = 292.f;
    static constexpr float SETTINGS_HEIGHT = 380.f;   // v1.75.1: the icon tabs are gone, the list has its room back
    static constexpr float LIST_CY = 355.f;           // the lists' centre (from the top): 165..545

    static BufferMenu* create() {
        auto* ret = new BufferMenu();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    static bool isOpen() {
        return s_instance && !s_instance->m_closing;
    }

    // while the CONFIGS window is on top, nothing of the menu may react to a click (the scrolling lists would take them before the window)
    inline static bool s_inputBlocked = false;

    // a setup was applied from the CONFIGS window: show the new values
    static void refreshNow() {
        if (!s_instance || s_instance->m_closing) return;
        int tab = s_instance->m_tab;
        s_instance->selectTab(tab);
        s_instance->setInputEnabled(true);   // selectTab switches the lists on again; the block, if any, switches them off
    }

    static void blockInput(bool blocked) {
        s_inputBlocked = blocked;
        if (!s_instance || s_instance->m_closing) return;
        s_instance->setInputEnabled(true);
    }

    static void open(int retries = 0) {
        if (s_instance) {
            if (s_instance->m_closing) s_instance->reopen();
            else s_instance->onClose(nullptr);
            return;
        }
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene) return;
        // During a scene change the running scene is the transition: a menu added there is thrown away with it (the key then seemed to do
        // nothing). Try again on the next frames, for up to about a second.
        if (typeinfo_cast<CCTransitionScene*>(scene) && retries < 60) {
            queueInMainThread([retries] { open(retries + 1); });
            return;
        }
        if (auto* menu = create()) {
            s_instance = menu;
            scene->addChild(menu, 9999);
            if (s_quietOpen) {
                // built again for a theme change: in place at once (the reveal over it is the animation), no intro music
                menu->show();
                if (menu->m_sidebarLayer) {
                    menu->m_sidebarLayer->stopAllActions();
                    menu->m_sidebarLayer->setPosition(menu->m_sidebarHome);
                }
                menu->m_configLayer->stopAllActions();
                menu->m_configLayer->setPosition(menu->m_configOpenPosition);
            }
            else {
                playMenuIntro();
                menu->show();
                menu->staggerTabs();
                menu->revealPanels();
            }
            s_quietOpen = false;
        }
    }

    // opened on a given tab, or switched to it when the menu is already open (the Macro tab's F3 key and pause-menu button)
    static void closeNow() {
        if (s_instance && !s_instance->m_closing) s_instance->onClose(nullptr);
    }

    static void openAt(int tab) {
        if (s_instance && !s_instance->m_closing) {
            s_instance->selectTab(tab);
            return;
        }
        open();
        if (s_instance) s_instance->selectTab(tab);
    }
};

#include "studio_ui.inc"
#include "graph_ui.inc"
#include "pages_ui.inc"

void openMenu() {
#ifdef GEODE_IS_MOBILE
    openMobileMenu();
    return;
#endif
    BufferMenu::open();
}

void openMenuTab(int tab) {
#ifdef GEODE_IS_MOBILE
    (void)tab;
    openMobileMenu();
    return;
#else
    BufferMenu::openAt(tab);
#endif
}

void closeMenu() {
#ifndef GEODE_IS_MOBILE
    BufferMenu::closeNow();
#endif
}

bool menuIsOpen() {
#ifdef GEODE_IS_MOBILE
    return false;
#else
    return BufferMenu::isOpen();
#endif
}

void refreshMenuPages() {
#ifndef GEODE_IS_MOBILE
    BufferMenu::refreshNow();
#endif
}

void menuApplyTheme(int index, CCPoint from) {
#ifndef GEODE_IS_MOBILE
    BufferMenu::applyTheme(std::clamp(index, 0, THEME_COUNT - 1), from);
#else
    studio.themeIndex = std::clamp(index, 0, THEME_COUNT - 1);
    Mod::get()->setSavedValue("studio-theme-id", std::string(STUDIO_THEMES[studio.themeIndex].id));
#endif
}

void menuBlockInput(bool blocked) {
#ifndef GEODE_IS_MOBILE
    BufferMenu::blockInput(blocked);
#else
    (void)blocked;
#endif
}

MenuTheme currentMenuTheme() {
    auto theme = BufferMenu::currentTheme();
    return { theme.main, theme.soft, theme.accent, theme.bg };
}

}
