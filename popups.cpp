#ifdef GEODE_IS_WINDOWS
#include "ui_kit.hpp"
#include <Windows.h>
#endif
#include "synca.hpp"
#include "site_fx.hpp"
#include <filesystem>
#include <fstream>
#include <thread>
#include <Geode/modify/MenuLayer.hpp>
#include <chrono>
#include <cmath>
#include <random>
#include <string>

using namespace geode::prelude;

namespace {

constexpr char const* SOCIAL_KEYS[4] = { "social-github", "social-youtube", "social-tiktok", "social-discord" };
constexpr char const* SOCIAL_NAMES[4] = { "GITHUB", "YOUTUBE", "TIKTOK", "DISCORD" };

CCMenuItemSpriteExtra* makeButton(char const* text, float w, float h, bool primary, CCObject* target, SEL_MenuHandler selector, int tag = 0) {
    auto* body = CCNode::create();
    body->setContentSize({ w, h });
    body->ignoreAnchorPointForPosition(false);
    body->setAnchorPoint({ 0.5f, 0.5f });
    if (auto* panel = synca::gelPanel(w, h, primary ? ccc4(204, 56, 172, 255) : ccc4(70, 26, 66, 255), h * 0.36f, false)) {
        panel->setPosition({ w / 2.f, h / 2.f });
        body->addChild(panel);
    }
    auto* label = synca::trLabel(text, synca::fontDisplay());
    label->limitLabelWidth(w - 12.f, std::min(0.5f, h / 52.f), 0.2f);
    label->setPosition({ w / 2.f, h / 2.f + 1.f });
    body->addChild(label, 2);
    auto* item = CCMenuItemSpriteExtra::create(body, nullptr, target, selector);
    item->setTag(tag);
    return item;
}

void playSyncaSound(char const* file) {
    if (!Mod::get()->getSavedValue<bool>("studio-menu-sfx", true)) return;
#ifdef GEODE_IS_MOBILE
    (void)file;
    return;
#endif
    FMODAudioEngine::sharedEngine()->playEffect(Mod::get()->expandSpriteName(file).c_str());
}

// The startup intro, built like the intro of the Synca website: flowing lines draw themselves, the hexagon of the logo draws itself,
// real lightning strikes from the top (growing, flickering, forking), the last bolt hits the logo, which lands with a flare and a
// burst, dots circle it, and the name and the tagline rise in. A tap skips to the end.
class LightningIntro : public CCLayerColor {
    static constexpr float STRIKE_AT[3] = { 0.55f, 1.00f, 1.45f };
    static constexpr float WORDMARK_AT = 1.75f;
    static constexpr float TAGLINE_AT = 1.95f;
    static constexpr float OPEN_AT = 2.85f;

    struct LiveBolt {
        synca::BoltTree tree;
        float born = 0.f;
        bool reflashed = false;
        bool last = false;
    };

    CCDrawNode* m_bg = nullptr;
    CCDrawNode* m_lines = nullptr;
    CCDrawNode* m_hex = nullptr;
    CCDrawNode* m_bolts = nullptr;
    CCDrawNode* m_ring = nullptr;
    CCLayerColor* m_flash = nullptr;
    CCSprite* m_mark = nullptr;
    CCSprite* m_wordmark = nullptr;
    CCNode* m_orbit = nullptr;
    std::vector<CCLabelBMFont*> m_tagline;
    std::vector<LiveBolt> m_live;
    CCPoint m_centre { 0.f, 0.f };
    float m_markScale = 1.f;
    float m_logoSize = 100.f;
    float m_time = 0.f;
    float m_ringAge = -1.f;
    float m_alpha = 1.f;
    int m_strike = 0;
    bool m_popped = false;
    bool m_wordShown = false;
    bool m_tagShown = false;
    bool m_opened = false;
    bool m_fading = false;
    bool m_openAfter = true;
    std::mt19937 m_rng { std::random_device{}() };

    float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(m_rng); }

    void flash(int opacity, float seconds) {
        m_flash->stopAllActions();
        m_flash->setOpacity(static_cast<GLubyte>(opacity));
        m_flash->runAction(CCFadeTo::create(seconds, 0));
    }

    // a soft glow where a bolt lands
    void impactGlow(CCPoint at, float size, float seconds) {
        auto* glow = CCSprite::create("sparkle.png"_spr);
        if (!glow) return;
        glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        glow->setColor({ 255, 170, 235 });
        glow->setPosition(at);
        float scale = size / std::max(1.f, glow->getContentSize().width);
        glow->setScale(scale * 0.4f);
        glow->setOpacity(220);
        glow->runAction(CCSequence::create(
            CCSpawn::create(CCEaseOut::create(CCScaleTo::create(seconds, scale), 2.f), CCFadeTo::create(seconds, 0), nullptr),
            CCRemoveSelf::create(), nullptr));
        this->addChild(glow, 5);
    }

    // sparks that fly out when the logo lands
    void sparks(CCPoint at, int count, float reach) {
        for (int i = 0; i < count; ++i) {
            auto* dot = CCSprite::create("synca-dot-glow.png"_spr);
            if (!dot) return;
            dot->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            dot->setColor(rnd(0.f, 1.f) < 0.5f ? ccColor3B { 255, 92, 200 } : ccColor3B { 255, 224, 246 });
            float scale = rnd(0.5f, 1.3f) * m_logoSize * 0.05f / std::max(1.f, dot->getContentSize().width);
            dot->setScale(scale);
            dot->setPosition(at);
            float angle = rnd(0.f, 6.2831853f);
            float dist = reach * rnd(0.35f, 1.f);
            float seconds = rnd(0.55f, 1.1f);
            dot->runAction(CCSequence::create(
                CCSpawn::create(CCEaseOut::create(CCMoveBy::create(seconds, { std::cos(angle) * dist, std::sin(angle) * dist }), 2.2f),
                    CCSequence::create(CCDelayTime::create(seconds * 0.35f), CCFadeTo::create(seconds * 0.65f, 0), nullptr), nullptr),
                CCRemoveSelf::create(), nullptr));
            this->addChild(dot, 6);
        }
    }

    void popLogo() {
        if (m_popped) return;
        m_popped = true;
        if (m_mark) {
            m_mark->setVisible(true);
            m_mark->setScale(m_markScale * 0.12f);
            m_mark->runAction(CCEaseBackOut::create(CCScaleTo::create(0.5f, m_markScale)));
        }
        m_ringAge = 0.f;
        sparks(m_centre, 34, m_logoSize * 0.85f);
        impactGlow(m_centre, m_logoSize * 1.9f, 0.9f);
    }

    void strike(bool last) {
        auto win = CCDirector::get()->getWinSize();
        CCPoint target = last ? m_centre : CCPoint { win.width * 0.5f + win.width * rnd(-0.3f, 0.3f), win.height * rnd(0.3f, 0.6f) };
        CCPoint from { (last ? win.width * 0.5f : target.x) + rnd(-win.width * 0.06f, win.width * 0.06f), win.height + 8.f };
        LiveBolt bolt;
        bolt.tree = synca::makeBoltTree(from, target, win.height * (last ? 0.0125f : 0.0095f), 2, m_rng);
        bolt.born = m_time;
        bolt.last = last;
        m_live.push_back(std::move(bolt));
        flash(last ? 235 : 150, last ? 0.55f : 0.3f);
        impactGlow(target, win.height * (last ? 0.7f : 0.45f), last ? 0.7f : 0.45f);
        if (last) {
            playSyncaSound("synca-appearing.ogg");
            popLogo();
        }
        else {
            playSyncaSound("synca-lightning.ogg");
        }
    }

    void showWordmark() {
        if (m_wordShown) return;
        m_wordShown = true;
        if (!m_wordmark) return;
        CCPoint base = m_wordmark->getPosition();
        m_wordmark->setPosition({ base.x, base.y - m_logoSize * 0.06f });
        m_wordmark->runAction(CCSpawn::create(CCFadeIn::create(0.55f), CCEaseOut::create(CCMoveTo::create(0.55f, base), 2.5f), nullptr));
    }

    void showTagline() {
        if (m_tagShown) return;
        m_tagShown = true;
        float delay = 0.f;
        for (auto* word : m_tagline) {
            CCPoint base = word->getPosition();
            word->setPosition({ base.x, base.y - m_logoSize * 0.05f });
            word->runAction(CCSequence::create(CCDelayTime::create(delay),
                CCSpawn::create(CCFadeIn::create(0.45f), CCEaseOut::create(CCMoveTo::create(0.45f, base), 2.5f), nullptr), nullptr));
            delay += 0.1f;
        }
        if (m_orbit && m_orbit->getChildren()) for (auto* child : CCArrayExt<CCNode*>(m_orbit->getChildren())) {
            if (auto* rgba = typeinfo_cast<CCNodeRGBA*>(child)) rgba->runAction(CCFadeTo::create(0.6f, 235));
        }
    }

    void redraw() {
        auto win = CCDirector::get()->getWinSize();
        float t = m_time;
        float intro = std::clamp(t / 0.5f, 0.f, 1.f);
        m_bg->clear();
        synca::drawSiteGradient(m_bg, win.width, win.height, std::clamp(t / 0.35f, 0.f, 1.f) * m_alpha);
        m_lines->clear();
        synca::drawSwooshes(m_lines, win.width, win.height, t, intro * m_alpha);
        m_hex->clear();
        // the hexagon draws itself, then gives way to the logo that lands on it
        float hexAlpha = t < 1.9f ? 1.f : std::clamp(1.f - (t - 1.9f) / 0.45f, 0.f, 1.f);
        synca::drawHexStrokes(m_hex, m_centre, m_logoSize, t, hexAlpha * m_alpha);
        m_bolts->clear();
        for (auto it = m_live.begin(); it != m_live.end();) {
            float age = m_time - it->born;
            if (age > 0.9f) {
                it = m_live.erase(it);
                continue;
            }
            if (!it->reflashed && age >= 0.165f) {
                it->reflashed = true;
                flash(it->last ? 150 : 90, 0.22f);
            }
            synca::drawBoltTree(m_bolts, it->tree, std::min(1.f, age / 0.11f), synca::boltBrightness(age) * m_alpha);
            ++it;
        }
        m_ring->clear();
        if (m_ringAge >= 0.f) {
            float k = std::clamp(m_ringAge / 0.95f, 0.f, 1.f);
            float eased = 1.f - std::pow(1.f - k, 3.f);
            synca::drawRing(m_ring, m_centre, m_logoSize * (0.35f + 0.8f * eased), std::max(0.6f, m_logoSize * 0.012f), (1.f - k) * m_alpha);
        }
    }

    void skipToEnd() {
        if (m_opened || m_fading) return;
        m_strike = 3;
        if (!m_popped) popLogo();
        m_time = std::max(m_time, OPEN_AT);
    }

public:
    static void play(bool openAfter = true) {
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene || Mod::get()->getSettingValue<bool>("skip-intro")) {
            if (!openAfter) return;
            synca::openMenu();
            return;
        }
        auto* layer = new LightningIntro();
        if (layer->initWithColor(ccc4(12, 2, 14, 0))) {
            layer->m_openAfter = openAfter;
            layer->autorelease();
            layer->setID("synca-intro");
            scene->addChild(layer, 9500);
            layer->build();
        }
        else {
            delete layer;
            synca::openMenu();
        }
    }

    void build() {
        auto win = CCDirector::get()->getWinSize();
        float W = win.width, H = win.height;
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);

        // the website's page colours: magenta at the top, black at the bottom
        m_bg = CCDrawNode::create();
        m_bg->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        this->addChild(m_bg, 0);

        // slow drifting dots, like the particles behind the website
        for (int i = 0; i < 30; ++i) {
            auto* dot = CCSprite::create("synca-dot-glow.png"_spr);
            if (!dot) break;
            dot->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            dot->setColor({ 255, 150, 220 });
            dot->setOpacity(static_cast<GLubyte>(rnd(40.f, 150.f)));
            dot->setScale(rnd(0.5f, 1.4f) * H * 0.018f / std::max(1.f, dot->getContentSize().width));
            float x = rnd(0.f, W), y = rnd(0.f, H);
            dot->setPosition({ x, y });
            float rise = rnd(0.06f, 0.14f) * H;
            float seconds = rnd(7.f, 13.f);
            dot->runAction(CCRepeatForever::create(CCSequence::create(CCMoveBy::create(seconds, { rnd(-10.f, 10.f), rise }),
                CCMoveBy::create(seconds, { rnd(-10.f, 10.f), -rise }), nullptr)));
            this->addChild(dot, 1);
        }

        m_lines = CCDrawNode::create();
        m_lines->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        this->addChild(m_lines, 1);
        m_hex = CCDrawNode::create();
        m_hex->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        this->addChild(m_hex, 2);
        m_bolts = CCDrawNode::create();
        m_bolts->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        this->addChild(m_bolts, 4);
        m_ring = CCDrawNode::create();
        m_ring->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        this->addChild(m_ring, 5);
        m_flash = CCLayerColor::create(ccc4(255, 215, 245, 0), W, H);
        this->addChild(m_flash, 8);

        m_logoSize = H * 0.36f;   // v1.69.1: smaller
        m_centre = CCPoint(W * 0.5f, H * 0.58f);
        // v1.69.1: the new illustrated emblem (the old M hexagon when the file is missing)
        if (auto* em = synca::kit::fxArt("fxart-emblem.png")) m_mark = CCSprite::createWithTexture(em);
        else m_mark = CCSprite::create("synca-logo-2k.png"_spr);
        if (m_mark) {
            m_markScale = m_logoSize / std::max(1.f, m_mark->getContentSize().height);
            m_mark->setPosition(m_centre);
            m_mark->setVisible(false);
            this->addChild(m_mark, 3);
        }

        // seven dots circle the logo once it has landed
        m_orbit = CCNode::create();
        m_orbit->setPosition(m_centre);
        for (int i = 0; i < 7; ++i) {
            auto* dot = CCSprite::create("synca-dot-glow.png"_spr);
            if (!dot) break;
            float angle = 6.2831853f * static_cast<float>(i) / 7.f;
            dot->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            dot->setColor({ 255, 214, 244 });
            dot->setOpacity(0);
            dot->setScale(m_logoSize * 0.045f / std::max(1.f, dot->getContentSize().width));
            dot->setPosition({ std::cos(angle) * m_logoSize * 0.58f, std::sin(angle) * m_logoSize * 0.58f });
            m_orbit->addChild(dot);
        }
        m_orbit->runAction(CCRepeatForever::create(CCRotateBy::create(60.f, 360.f)));
        this->addChild(m_orbit, 4);

        if (auto* wm = synca::kit::fxArt("fxart-logo.png")) m_wordmark = CCSprite::createWithTexture(wm);
        else m_wordmark = CCSprite::create("synca-wordmark.png"_spr);
        if (m_wordmark) {
            CCSize wordSize = m_wordmark->getContentSize();
            m_wordmark->setScale(std::min(H * 0.15f / std::max(1.f, wordSize.height), W * 0.36f / std::max(1.f, wordSize.width)));
            m_wordmark->setPosition({ W * 0.5f, H * 0.215f });
            m_wordmark->setOpacity(0);
            this->addChild(m_wordmark, 3);
        }

        // "INPUT BUFFER FOR GEOMETRY DASH", word by word, in the website's pink
        static constexpr char const* WORDS[5] = { "INPUT", "BUFFER", "FOR", "GEOMETRY", "DASH" };
        std::vector<CCLabelBMFont*> words;
        float total = 0.f;
        float gap = H * 0.022f;
        for (auto* text : WORDS) {
            auto* word = synca::trLabel(text, synca::fontDisplay());
            float size = std::max(1.f, word->getContentSize().height);
            word->setScale(H * 0.042f / size);
            word->setColor({ 255, 196, 238 });
            word->setOpacity(0);
            total += word->getScaledContentSize().width + gap;
            words.push_back(word);
        }
        total -= gap;
        float x = W * 0.5f - total * 0.5f;
        for (auto* word : words) {
            word->setAnchorPoint({ 0.f, 0.5f });
            word->setPosition({ x, H * 0.075f });
            x += word->getScaledContentSize().width + gap;
            this->addChild(word, 3);
            m_tagline.push_back(word);
        }
        this->scheduleUpdate();
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 2, true);
    }

    bool ccTouchBegan(CCTouch*, CCEvent*) override {
        skipToEnd();
        return true;
    }

    // Esc / back skips the intro too: nothing of Synca may ever trap the game behind a screen you cannot leave
    void keyBackClicked() override {
        skipToEnd();
    }

    void update(float dt) override {
        m_time += dt;
        if (m_ringAge >= 0.f) m_ringAge += dt;
        while (m_strike < 3 && m_time >= STRIKE_AT[m_strike]) {
            strike(m_strike == 2);
            ++m_strike;
        }
        if (m_time >= WORDMARK_AT) showWordmark();
        if (m_time >= TAGLINE_AT) showTagline();
        if (m_opened && m_fading) {
            m_alpha = std::max(0.f, m_alpha - dt / 0.55f);
        }
        if (!m_opened && m_time >= OPEN_AT) {
            m_opened = true;
            if (m_openAfter) synca::openMenu();
        }
        if (m_opened && !m_fading && m_time >= OPEN_AT + 0.12f) {
            m_fading = true;
            if (m_mark) m_mark->runAction(CCFadeTo::create(0.5f, 0));
            if (m_wordmark) m_wordmark->runAction(CCFadeTo::create(0.5f, 0));
            for (auto* word : m_tagline) word->runAction(CCFadeTo::create(0.5f, 0));
            if (m_orbit) m_orbit->runAction(CCFadeTo::create(0.5f, 0));
            this->runAction(CCSequence::create(CCDelayTime::create(0.6f), CCCallFunc::create(this, callfunc_selector(LightningIntro::finish)), nullptr));
        }
        redraw();
    }

    void finish() {
        this->unscheduleUpdate();
        this->removeFromParentAndCleanup(true);
    }
};

class OnboardingLayer : public CCLayerColor {
    static constexpr int SLIDES = 4;
    int m_slide = 0;
    int m_fx = 1;
    // BALANCED for a first start; OWN (keep my settings) when the slides were seen before, so a replay never overwrites a tuned setup
    int m_preset = Mod::get()->getSavedValue<bool>("studio-welcome-seen", false) ? 4 : 1;
    CCNode* m_content = nullptr;
    CCDrawNode* m_dots = nullptr;
    CCSprite* m_dotGlow = nullptr;
    CCMenu* m_menu = nullptr;
    CCMenu* m_slideMenu = nullptr;
    std::vector<CCMenuItemSpriteExtra*> m_choices;
    CCNode* m_choiceGlow = nullptr;
    CCDrawNode* m_lines = nullptr;
    float m_lineTime = 0.f;

public:
    static OnboardingLayer* create() {
        auto* ret = new OnboardingLayer();
        if (ret->initWithColor(ccc4(18, 7, 20, 255)) && ret->setup()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority + 1, true);
    }

    bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }

    void tickLines(float dt) {
        m_lineTime += dt;
        auto win = CCDirector::get()->getWinSize();
        m_lines->clear();
        synca::drawSwooshes(m_lines, win.width, win.height, m_lineTime, 0.9f);
    }

    bool setup() {
        auto win = CCDirector::get()->getWinSize();
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);
        m_fx = std::clamp(synca::studio.fxLevel, 0, 2);

        // the website's page: magenta to black, with its flowing lines drawing themselves
        auto* page = CCDrawNode::create();
        page->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        synca::drawSiteGradient(page, win.width, win.height, 1.f);
        this->addChild(page, 0);
        m_lines = CCDrawNode::create();
        m_lines->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        this->addChild(m_lines, 0);
        this->schedule(schedule_selector(OnboardingLayer::tickLines), 0.05f);
        tickLines(0.f);
        m_dots = CCDrawNode::create();
        this->addChild(m_dots, 3);
        m_dotGlow = CCSprite::create("synca-dot-glow.png"_spr);
        if (m_dotGlow) {
            m_dotGlow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            m_dotGlow->setColor({ 255, 120, 220 });
            m_dotGlow->setScale(54.f / std::max(1.f, m_dotGlow->getContentSize().width));
            m_dotGlow->runAction(CCRepeatForever::create(CCSequence::create(CCFadeTo::create(0.9f, 255), CCFadeTo::create(0.9f, 150), nullptr)));
            this->addChild(m_dotGlow, 2);
        }
        m_content = CCNode::create();
        this->addChild(m_content, 2);
        {
            CCPoint at { win.width * 0.25f, win.height * 0.50f };
            if (auto* halo = CCSprite::create("synca-star-2k.png"_spr)) {
                float base = win.height * 0.98f / std::max(1.f, halo->getContentSize().height);
                halo->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                halo->setColor({ 255, 130, 226 });
                halo->setOpacity(170);
                halo->setPosition(at);
                halo->setScale(base);
                halo->runAction(CCRepeatForever::create(CCSequence::create(
                    CCSpawn::create(CCFadeTo::create(1.1f, 240), CCEaseSineInOut::create(CCScaleTo::create(1.1f, base * 1.08f)), nullptr),
                    CCSpawn::create(CCFadeTo::create(1.1f, 120), CCEaseSineInOut::create(CCScaleTo::create(1.1f, base * 0.93f)), nullptr), nullptr)));
                this->addChild(halo, 1);
            }
            if (auto* logo = synca::kit::fxArt("fxart-emblem.png") ? CCSprite::createWithTexture(synca::kit::fxArt("fxart-emblem.png")) : CCSprite::create("synca-logo-2k.png"_spr)) {
                float base = win.height * 0.42f / std::max(1.f, logo->getContentSize().height);
                logo->setScale(base);
                logo->setPosition(at);
                logo->runAction(CCRepeatForever::create(CCSequence::create(
                    CCEaseSineInOut::create(CCScaleTo::create(0.9f, base * 1.08f)),
                    CCEaseSineInOut::create(CCScaleTo::create(0.9f, base * 0.96f)), nullptr)));
                this->addChild(logo, 2);
            }
        }

        m_menu = CCMenu::create();
        m_menu->setPosition({ 0.f, 0.f });
        this->addChild(m_menu, 10);
        auto* skip = makeButton("SKIP", 52.f, 18.f, false, this, menu_selector(OnboardingLayer::onSkip));
        skip->setPosition({ win.width - 38.f, win.height - 20.f });
        m_menu->addChild(skip);
        m_next = makeButton("NEXT", 100.f, 26.f, true, this, menu_selector(OnboardingLayer::onNext));
        m_next->setPosition({ win.width - 64.f, 26.f });
        m_menu->addChild(m_next);
        m_back = makeButton("BACK", 64.f, 20.f, false, this, menu_selector(OnboardingLayer::onBack));
        m_back->setPosition({ 44.f, 26.f });
        m_menu->addChild(m_back);

        showSlide(0);
        return true;
    }

    CCMenuItemSpriteExtra* m_next = nullptr;
    CCMenuItemSpriteExtra* m_back = nullptr;

    // Esc / back skips the welcome slides. They swallow every click, so a first start where the buttons could not be reached (a small or
    // scaled window, another mod's popup on top) used to leave the whole game unclickable: only the menu key still worked.
    void keyBackClicked() override {
        finish(false);
    }

    void drawDots() {
        auto win = CCDirector::get()->getWinSize();
        m_dots->clear();
        for (int i = 0; i < SLIDES; ++i) {
            bool on = i == m_slide;
            CCPoint at = { win.width / 2.f + (i - (SLIDES - 1) / 2.f) * 12.f, win.height - 20.f };
            if (on && m_dotGlow) m_dotGlow->setPosition(at);
            synca::neonDisc(m_dots, at, on ? 2.8f : 2.f, synca::neonPremul(on ? ccColor4F { 1.f, 1.f, 1.f, 1.f } : ccColor4F { 1.f, 1.f, 1.f, 0.28f }), 24);
        }
    }

    CCLabelBMFont* text(char const* value, float x, float y, float scale, ccColor3B color, bool big, float width = 0.f, bool center = false) {
        char const* font = big ? synca::fontDisplay() : synca::fontBody();
        std::string shown = width > 0.f ? synca::wrapText(font, value, scale, width) : std::string(value);
        CCLabelBMFont* label = synca::trLabel(shown.c_str(), font);
        if (center) label->setAlignment(kCCTextAlignmentCenter);
        label->setScale(scale);
        label->setColor(color);
        label->setAnchorPoint({ center ? 0.5f : 0.f, 1.f });
        label->setPosition({ x, y });
        m_content->addChild(label, 2);
        return label;
    }

    void illustration(float cx, float cy) {
        auto* art = CCDrawNode::create();
        constexpr int STEPS = 60;
        struct Ribbon { float phase, amp, yOff, width; ccColor4F color; };
        Ribbon ribbons[] = {
            { 0.0f, 26.f, 10.f, 2.6f, { 0.72f, 0.40f, 1.f, 1.f } },
            { 1.1f, 20.f, -8.f, 2.0f, { 0.55f, 0.32f, 0.95f, 1.f } },
            { 2.2f, 30.f, -26.f, 1.5f, { 0.85f, 0.55f, 1.f, 1.f } },
            { 3.3f, 16.f, 28.f, 1.2f, { 0.5f, 0.3f, 0.9f, 1.f } },
        };
        float halfWidth = 125.f;
        std::vector<CCPoint> beadSpots;
        for (auto const& ribbon : ribbons) {
            CCPoint previous {};
            for (int i = 0; i <= STEPS; ++i) {
                float t = static_cast<float>(i) / STEPS;
                CCPoint point = { cx - halfWidth + t * halfWidth * 2.f,
                    cy + ribbon.yOff + std::sin(t * 6.2831f * 0.9f + ribbon.phase) * ribbon.amp * (0.55f + 0.45f * std::sin(t * 3.14159f)) };
                float fade = std::pow(std::sin(t * 3.14159f), 0.8f);
                if (i > 0) {
                    art->drawSegment({ previous.x + 5.f, previous.y - 6.f }, { point.x + 5.f, point.y - 6.f }, ribbon.width * 1.6f,
                        synca::neonPremul({ 0.12f, 0.04f, 0.28f, 0.7f * fade }));
                    art->drawSegment(previous, point, ribbon.width * 3.2f, synca::neonPremul({ ribbon.color.r, ribbon.color.g, ribbon.color.b, 0.16f * fade }));
                    art->drawSegment(previous, point, ribbon.width, synca::neonPremul({ ribbon.color.r, ribbon.color.g, ribbon.color.b, 0.95f * fade }));
                }
                if (i == 14 || i == 31 || i == 46) beadSpots.push_back(point);
                previous = point;
            }
        }
        for (auto const& spot : beadSpots) {
            synca::neonDisc(art, { spot.x + 3.f, spot.y - 4.f }, 6.f, synca::neonPremul({ 0.1f, 0.03f, 0.24f, 0.6f }), 14);
            synca::neonDisc(art, spot, 6.f, synca::neonPremul({ 0.65f, 0.35f, 1.f, 1.f }), 14);
            synca::neonDisc(art, { spot.x - 1.8f, spot.y + 2.f }, 2.4f, synca::neonPremul({ 1.f, 1.f, 1.f, 0.9f }), 10);
        }
        for (int row = 0; row < 3; ++row) {
            for (int piece = 0; piece < 6; ++piece) {
                float x0 = cx - 100.f + row * 16.f + piece * 17.f;
                float alpha = std::max(0.f, 1.f - piece / 6.f) * (row == 1 ? 0.5f : 0.95f);
                art->drawSegment({ x0 + 2.f, cy - 74.f - row * 9.f - 3.f }, { x0 + 11.f, cy - 74.f - row * 9.f - 3.f }, 1.8f, synca::neonPremul({ 0.1f, 0.03f, 0.24f, 0.6f * alpha }));
                art->drawSegment({ x0, cy - 74.f - row * 9.f }, { x0 + 9.f, cy - 74.f - row * 9.f }, 1.8f,
                    synca::neonPremul(row == 1 ? ccColor4F { 0.6f, 0.6f, 0.7f, alpha } : ccColor4F { 1.f, 0.42f, 0.85f, alpha }));
            }
        }
        m_content->addChild(art, 1);
    }

    void refreshChoices()
 {
        for (size_t i = 0; i < m_choices.size(); ++i) {
            int selected = m_slide == 1 ? m_fx : m_preset;
            auto* item = m_choices[i];
            item->setScale(static_cast<int>(i) == selected ? 1.08f : 0.92f);
        }
    }

    void onChoice(CCObject* sender) {
        int index = sender->getTag();
        if (m_slide == 1) m_fx = index;
        else m_preset = index;
        refreshChoices();
    }

    void onSocial(CCObject* sender) {
        int index = sender->getTag();
        std::string url = synca::socialLink(SOCIAL_KEYS[index]);
        if (url.empty()) {
            ::synca::notify(fmt::format("The {} link is not set yet (mod settings > Socials).", SOCIAL_NAMES[index]), NotificationIcon::Warning, 2.f);
            return;
        }
        geode::utils::web::openLinkInBrowser(url);
    }

    void showSlide(int index) {
        auto win = CCDirector::get()->getWinSize();
        m_slide = std::clamp(index, 0, SLIDES - 1);
        m_content->removeAllChildrenWithCleanup(true);
        if (m_slideMenu) m_slideMenu->removeFromParentAndCleanup(true);
        m_slideMenu = CCMenu::create();
        m_slideMenu->setPosition({ 0.f, 0.f });
        m_content->addChild(m_slideMenu, 5);
        m_choices.clear();
        drawDots();
        m_back->setVisible(m_slide > 0);
        m_back->setEnabled(m_slide > 0);
        float tx = win.width * 0.53f;
        float top = win.height * 0.80f;
        float textW = win.width * 0.40f;
        float rowA = win.height * 0.30f;
        float rowB = rowA - 30.f;
        ccColor3B white { 255, 255, 255 };
        ccColor3B soft { 224, 176, 208 };
        if (m_slide == 0) {
            text("WELCOME", tx, top, 0.7f, white, true);
            text("TO SORA", tx, top - 30.f, 0.7f, white, true);
            auto* body = text("Sora is an input buffer for Geometry Dash. A hidden ghost of your icon tests every click, finds the safest moment for it, and shows you the route. Tune it for each gamemode, then let the assists handle the rest.",
                tx, top - 70.f, 0.55f, soft, false, textW);
            text("It is an assist tool: do not use it where assists are not allowed.", tx, top - 70.f - body->getScaledContentSize().height - 12.f, 0.46f, { 200, 140, 180 }, false, textW);
        }
        else if (m_slide == 1) {

            text("PICK YOUR", tx, top, 0.7f, white, true);
            text("MENU LOOK", tx, top - 30.f, 0.7f, white, true);
            text("Full adds glow, light rays and animation. The lightning intro plays whichever you choose. You can change this later in Studio.",
                tx, top - 70.f, 0.55f, soft, false, textW);
            static constexpr char const* NAMES[3] = { "CLEAN", "NORMAL", "FULL" };
            for (int i = 0; i < 3; ++i) {
                auto* item = makeButton(NAMES[i], 72.f, 24.f, true, this, menu_selector(OnboardingLayer::onChoice), i);
                item->setPosition({ tx + 36.f + i * 80.f, rowA });
                m_slideMenu->addChild(item);
                m_choices.push_back(item);
            }
            refreshChoices();
        }
        else if (m_slide == 2) {
            text("CHOOSE YOUR", tx, top, 0.7f, white, true);
            text("PRESET", tx, top - 30.f, 0.7f, white, true);
            text("Safe is careful, Balanced suits most levels, Aggressive uses the biggest delays, Performance is cheap to run. Own keeps the settings you have now.",
                tx, top - 70.f, 0.55f, soft, false, textW);
            static constexpr char const* NAMES[5] = { "SAFE", "BALANCED", "AGGRESSIVE", "PERFORMANCE", "OWN" };
            static constexpr float WIDTHS[5] = { 64.f, 78.f, 86.f, 92.f, 64.f };
            static constexpr float XS[5] = { 32.f, 110.f, 198.f, 46.f, 136.f };
            for (int i = 0; i < 5; ++i) {
                auto* item = makeButton(NAMES[i], WIDTHS[i], 24.f, true, this, menu_selector(OnboardingLayer::onChoice), i);
                item->setPosition({ tx + XS[i], i < 3 ? rowA : rowB });
                m_slideMenu->addChild(item);
                m_choices.push_back(item);
            }
            refreshChoices();
        }
        else {
            text("STAY IN", tx, top, 0.7f, white, true);
            text("TOUCH", tx, top - 30.f, 0.7f, white, true);
            text("Updates, tips and the people who make Sora better. Follow along or say hi.", tx, top - 70.f, 0.55f, soft, false, textW);
            int shownCount = 0;
            for (int i = 0; i < 4; ++i) {
                if (synca::socialLink(SOCIAL_KEYS[i]).empty()) continue;
                auto* item = makeButton(SOCIAL_NAMES[i], 84.f, 24.f, true, this, menu_selector(OnboardingLayer::onSocial), i);
                item->setPosition({ tx + 42.f + (shownCount % 2) * 94.f, shownCount < 2 ? rowA : rowB });
                ++shownCount;
                m_slideMenu->addChild(item);
            }
        }
        if (auto* label = typeinfo_cast<CCLabelBMFont*>(findLabel(m_next))) label->setString(m_slide == SLIDES - 1 ? "GET STARTED" : "NEXT");
        m_content->setPositionX(24.f);
        m_content->runAction(CCEaseSineOut::create(CCMoveTo::create(0.28f, { 0.f, 0.f })));
    }

    static CCNode* findLabel(CCNode* node) {
        if (!node) return nullptr;
        if (typeinfo_cast<CCLabelBMFont*>(node)) return node;
        if (auto* kids = node->getChildren()) {
            for (auto* child : CCArrayExt<CCNode*>(kids)) {
                if (auto* found = findLabel(child)) return found;
            }
        }
        return nullptr;
    }

    void onNext(CCObject*) {
        if (m_slide >= SLIDES - 1) finish(true);
        else showSlide(m_slide + 1);
    }

    void onBack(CCObject*) { showSlide(m_slide - 1); }
    void onSkip(CCObject*) { finish(false); }

    void finish(bool applyChoices) {
        auto* mod = Mod::get();
        if (applyChoices) {
            mod->setSavedValue("studio-fx-level", static_cast<int64_t>(m_fx));
            if (m_preset < 4) {
                synca::studioPresetApply(synca::studioBuiltinPreset(m_preset));
                synca::studioSetStage(synca::STUDIO_STAGE_CUSTOM);
            }
            synca::studioReadSettings();
        }
        mod->setSavedValue("studio-onboarded", true);
        mod->setSavedValue("studio-welcome-seen", true);
        mod->setSavedValue("studio-last-seen-version", mod->getVersion().toVString());
        this->removeFromParentAndCleanup(true);
        LightningIntro::play();
    }
};

bool onboardingQueued = false;

void showOnboardingIfNeeded() {
    auto* mod = Mod::get();
    if (!mod->getSavedValue<bool>("onboarding-layout-v7", false)) {
        mod->setSavedValue("onboarding-layout-v7", true);
        mod->setSavedValue("studio-onboarded", false);
    }
    if (onboardingQueued || mod->getSavedValue<bool>("studio-onboarded", false)) return;
    // v1.72.2: the first launch opens the menu with its spotlight tutorial (it replaces the welcome slides)
    if (!mod->getSavedValue<bool>("tutorial-done", false)) {
        mod->setSavedValue("studio-onboarded", true);
        mod->setSavedValue("studio-welcome-seen", true);
        onboardingQueued = true;
        queueInMainThread([] { synca::openMenu(); });
        return;
    }
    onboardingQueued = true;
    queueInMainThread([] {
        auto* scene = CCScene::get();
        if (!scene || !scene->getChildByID("MenuLayer")) {
            onboardingQueued = false;
            return;
        }
        if (auto* layer = OnboardingLayer::create()) {
            layer->setID("synca-onboarding");
            scene->addChild(layer, 9400);
        }
    });
}

}

namespace synca {

// The menu key always gets you out of Synca's own full-screen screens (welcome slides, startup intro): they are removed, the welcome
// counts as seen, and the menu opens. Returns true when something was removed.
bool dismissSyncaOverlays() {
    auto* scene = CCScene::get();
    if (!scene) return false;
    bool any = false;
    if (auto* slides = scene->getChildByID("synca-onboarding")) {
        auto* mod = Mod::get();
        mod->setSavedValue("studio-onboarded", true);
        mod->setSavedValue("studio-welcome-seen", true);
        mod->setSavedValue("studio-last-seen-version", mod->getVersion().toVString());
        slides->removeFromParentAndCleanup(true);
        any = true;
    }
    if (auto* intro = scene->getChildByID("synca-intro")) {
        intro->removeFromParentAndCleanup(true);
        any = true;
    }
    return any;
}

}

namespace {

int startupIntroTries = 0;
bool startupIntroDone = false;

// the intro plays once when the game starts (the main menu), over everything, and leaves the game's menu behind it
void startupIntroIfNeeded() {
    if (startupIntroDone || startupIntroTries >= 3) return;
    ++startupIntroTries;
    queueInMainThread([] {
        auto* scene = CCScene::get();
        if (startupIntroDone || !scene || !scene->getChildByID("MenuLayer")) return;
        startupIntroDone = true;
        LightningIntro::play(false);
        synca::kit::playWelcome();   // v1.66.0: the painted SYNCA logo draws itself in over the main menu
    });
}


}

namespace synca {

// fontDisplay / fontBody / fontTitle: ui_fonts.cpp (v1.66.0: your own fonts)


CCNode* makeSpaceBackdrop(float w, float h) {
    auto* root = CCNode::create();
    root->setContentSize({ w, h });
    root->ignoreAnchorPointForPosition(false);
    root->setAnchorPoint({ 0.5f, 0.5f });
    int level = std::clamp(studio.fxLevel, 0, 2);
    if (level == 0) {
        return root;
    }
    auto rnd = [](float lo, float hi) { return lo + (hi - lo) * (static_cast<float>(std::rand() % 1000) / 999.f); };
    ccBlendFunc additive = { GL_SRC_ALPHA, GL_ONE };

    for (int i = 0; i < 3; ++i) {
        if (auto* glow = CCSprite::create("synca-dot-glow.png"_spr)) {
            glow->setBlendFunc(additive);
            glow->setColor(themeColor(i == 1 ? ccColor3B { 255, 120, 220 } : ccColor3B { 226, 60, 190 }));
            glow->setScale(std::max(w, h) * (0.55f + 0.18f * i) / std::max(1.f, glow->getContentSize().width));
            glow->setPosition({ w * (0.16f + 0.34f * i), h * (i == 1 ? 0.72f : 0.30f) });
            glow->setOpacity(static_cast<GLubyte>(54 - i * 8));
            float period = 5.f + 1.7f * i;
            glow->runAction(CCRepeatForever::create(CCSequence::create(
                CCFadeTo::create(period, static_cast<GLubyte>(22)), CCFadeTo::create(period, static_cast<GLubyte>(70)), nullptr)));
            glow->runAction(CCRepeatForever::create(CCSequence::create(
                CCMoveBy::create(period * 1.6f, { w * 0.05f, h * 0.04f }), CCMoveBy::create(period * 1.6f, { -w * 0.05f, -h * 0.04f }), nullptr)));
            root->addChild(glow, 0);
        }
    }


    int count = level == 1 ? 22 : 46;
    for (int i = 0; i < count; ++i) {
        if (auto* star = CCSprite::create("sparkle.png"_spr)) {
            star->setBlendFunc(additive);
            star->setColor(i % 4 == 0 ? ccColor3B { 255, 238, 250 } : themeColor({ 255, 130, 225 }));
            star->setScale(rnd(0.06f, 0.20f));
            star->setPosition({ rnd(0.f, w), rnd(0.f, h) });
            star->setOpacity(static_cast<GLubyte>(rnd(50.f, 200.f)));
            float twinkle = rnd(0.8f, 2.6f);
            star->runAction(CCRepeatForever::create(CCSequence::create(
                CCFadeTo::create(twinkle, static_cast<GLubyte>(30)), CCFadeTo::create(twinkle, static_cast<GLubyte>(230)), nullptr)));
            float dx = rnd(-14.f, 14.f);
            float dy = rnd(-18.f, 18.f);
            float drift = rnd(6.f, 14.f);
            star->runAction(CCRepeatForever::create(CCSequence::create(
                CCMoveBy::create(drift, { dx, dy }), CCMoveBy::create(drift, { -dx, -dy }), nullptr)));
            root->addChild(star, 1);
        }
    }
    return root;
}

void replayWelcome() {
    struct Replayer : CCObject {
        void fire(float) {
            if (auto* scene = CCDirector::get()->getRunningScene()) {
                if (auto* layer = OnboardingLayer::create()) scene->addChild(layer, 9400);
            }
        }
    };
    static Replayer* replayer = new Replayer();
    openMenu();
    CCDirector::get()->getScheduler()->scheduleSelector(schedule_selector(Replayer::fire), replayer, 0.f, 0, 0.55f, false);
}

namespace {
struct MenuMusic : CCObject {
    enum class State { Idle, In, Playing, Out } state = State::Idle;
    float level = 0.f;
    int channelId = -1;
    float gdVolume = 1.f;
    bool gdSaved = false;
    bool scheduled = false;

    static MenuMusic& get() {
        static MenuMusic* instance = new MenuMusic();
        return *instance;
    }

    FMOD::Channel* channel() {
        return channelId >= 0 ? FMODAudioEngine::sharedEngine()->channelForChannelID(channelId) : nullptr;
    }

    void apply() {
        if (auto* c = channel()) c->setVolume(level * static_cast<float>(Mod::get()->getSettingValue<int64_t>("menu-music-volume")) / 100.f);
        auto* group = FMODAudioEngine::sharedEngine()->m_backgroundMusicChannel;
        if (group && gdSaved) group->setVolume(gdVolume * (1.f - level));
    }

    void update(float dt) override {
        if (state == State::In) {
            level = std::min(1.f, level + dt / 0.8f);
            if (level >= 1.f) state = State::Playing;
        }
        else if (state == State::Out) {
            level = std::max(0.f, level - dt / 0.8f);
            if (level <= 0.f) {
                if (auto* c = channel()) c->setPaused(true);
                state = State::Idle;
                level = 0.f;
                auto* group = FMODAudioEngine::sharedEngine()->m_backgroundMusicChannel;
                if (group && gdSaved) group->setVolume(gdVolume);
                gdSaved = false;
                CCDirector::get()->getScheduler()->unscheduleUpdateForTarget(this);
                scheduled = false;
                return;
            }
        }
        apply();
    }

    void open() {
        if (!Mod::get()->getSettingValue<bool>("menu-intro-sound") || GameManager::get()->m_playLayer) return;
        auto* engine = FMODAudioEngine::sharedEngine();
        if (!gdSaved) {
            if (auto* group = engine->m_backgroundMusicChannel) group->getVolume(&gdVolume);
            gdSaved = true;
        }
        if (auto* paused = channel()) paused->setPaused(false);
        if (channel() == nullptr) {
            channelId = engine->playEffect(Mod::get()->expandSpriteName("synca-intro.ogg").c_str(), 1.f, 0.f, 0.01f);
            if (auto* c = channel()) {
                c->setMode(FMOD_LOOP_NORMAL);
                c->setLoopCount(-1);
            }
        }
        state = State::In;
        if (!scheduled) {
            scheduled = true;
            CCDirector::get()->getScheduler()->scheduleUpdateForTarget(this, 0, false);
        }
    }

    void close() {
        if (state == State::In || state == State::Playing) state = State::Out;
    }
};
}

void playMenuIntro() {
    if (!Mod::get()->getSavedValue<bool>("studio-menu-music", true)) return;
#ifdef GEODE_IS_MOBILE
    return;
#endif
    MenuMusic::get().open();
}

void stopMenuIntro() {
#ifdef GEODE_IS_MOBILE
    return;
#endif
    MenuMusic::get().close();
}

// v1.80.0 the bottom bar's volume slider: the mod setting changes and the music playing now follows at once
void setMenuMusicVolume(int percent) {
    Mod::get()->setSettingValue<int64_t>("menu-music-volume", std::clamp(percent, 0, 100));
    MenuMusic::get().apply();
}

}

namespace synca {

static void startFabFade(CCNode* sprite) {
    if (!sprite) return;
    sprite->stopAllActions();
    if (auto* rgba = typeinfo_cast<CCNodeRGBA*>(sprite)) rgba->setOpacity(255);
    sprite->runAction(CCSequence::create(CCDelayTime::create(3.f), CCFadeTo::create(0.5f, 0), nullptr));
}

CCMenu* makeSyncaFab(CCObject* target, SEL_MenuHandler selector) {
    auto* mark = CCSprite::create("synca-mark.png"_spr);
    if (!mark) return nullptr;
    mark->setScale(46.f / std::max(1.f, mark->getContentSize().height));
    auto* item = CCMenuItemSpriteExtra::create(mark, target, selector);
    auto* menu = CCMenu::create();
    menu->addChild(item);
    menu->setID("synca-fab");
    startFabFade(mark);
    return menu;
}

void wakeSyncaButton() {
    auto* scene = CCDirector::get()->getRunningScene();
    if (!scene) return;
    if (auto* fab = scene->getChildByIDRecursive("synca-fab")) {
        if (auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(fab->getChildren() ? fab->getChildren()->objectAtIndex(0) : nullptr)) {
            startFabFade(item->getNormalImage());
        }
    }
}

}

class $modify(BufMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) {
            return false;
        }
        showOnboardingIfNeeded();
        startupIntroIfNeeded();
        return true;
    }

    void onSyncaMobile(CCObject*) {
        synca::openMenu();
    }
};

namespace synca {

void playUiSound(char const* file) {
#ifdef GEODE_IS_MOBILE
    (void)file;
    return;
#endif
    if (!file || !Mod::get()->getSavedValue<bool>("studio-menu-sfx", true)) return;
    FMODAudioEngine::sharedEngine()->playEffect(Mod::get()->expandSpriteName(file).c_str());
}

}
