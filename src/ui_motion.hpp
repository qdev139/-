#pragma once

// UI MOTION (v1.62.0): small shared pieces for the menus' movement. HOVER: a button's picture grows a little while the mouse is over it
// (its press animation stays the game's own, on the button itself). The settings (speed, reduced motion, particles) are read here so every
// panel moves the same way.

#include <Geode/Geode.hpp>
#include <functional>
#include "theme_view.hpp"

namespace synca::motion {

    struct Settings {
        float speed = 1.f;          // 0.5 = twice as slow, 2 = twice as fast
        bool reduced = false;       // reduced motion: fades only, nothing slides or bounces
        bool particles = true;      // the floating petals / sparkles of the themes
        int quality = 2;            // 0 off, 1 simple, 2 full
        // v1.66.0: each effect on its own, and how strong they are
        float intensity = 1.f;      // 0.2 .. 1 (glows, shines, particles)
        bool sakura = true;         // the blooming flowers
        bool outlines = true;       // light travelling round the panels
        bool buttons = true;        // press, flash and shine on buttons
        bool transitions = true;    // tabs sliding, buttons turning into panels
        bool gradients = true;      // moving gradients and shines
        bool bloom = true;          // glow on the logo and the selected tab
        bool live = true;           // the 3D background goes on moving (also with the menus' own animations off)
    };
    inline Settings settings;

    inline void load() {
        auto* mod = geode::Mod::get();
        // the hexagon menu opens once with its animations on (a save of the old menu may have them off); every switch works as before after that
        if (!mod->getSavedValue<bool>("motion-hex-default", false)) {
            mod->setSavedValue("motion-hex-default", true);
            mod->setSavedValue<int64_t>("motion-quality", 2);
            mod->setSavedValue("motion-reduced", false);
            mod->setSavedValue("motion-transitions", true);
        }
        settings.live = mod->getSavedValue<bool>("motion-live", true);
        settings.speed = std::clamp(static_cast<float>(mod->getSavedValue<double>("motion-speed", 1.0)), 0.25f, 3.f);
        settings.reduced = mod->getSavedValue<bool>("motion-reduced", false);
        settings.particles = mod->getSavedValue<bool>("motion-particles", true);
        settings.quality = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("motion-quality", 2)), 0, 2);
        settings.intensity = std::clamp(static_cast<float>(mod->getSavedValue<int64_t>("motion-intensity", 100)) / 100.f, 0.2f, 1.f);
        settings.sakura = mod->getSavedValue<bool>("motion-sakura", true);
        settings.outlines = mod->getSavedValue<bool>("motion-outlines", true);
        settings.buttons = mod->getSavedValue<bool>("motion-buttons", true);
        settings.transitions = mod->getSavedValue<bool>("motion-transitions", true);
        settings.gradients = mod->getSavedValue<bool>("motion-gradients", true);
        settings.bloom = mod->getSavedValue<bool>("motion-bloom", true);
    }

    // an effect is on (animations on, its own switch on)
    inline bool on(bool which) { return settings.quality > 0 && which; }

    // a duration scaled by the speed setting (0 when animations are off)
    inline float dur(float seconds) {
        if (settings.quality == 0) return 0.0001f;
        return seconds / std::max(0.25f, settings.speed);
    }

    // the mouse over a node (world space), PC only
    inline bool mouseOver(cocos2d::CCNode* node, float grow = 0.f) {
        if (!node || !node->getParent() || !node->isVisible()) return false;
#ifdef GEODE_IS_WINDOWS
        auto box = node->boundingBox();
        auto origin = node->getParent()->convertToWorldSpace(box.origin);
        auto corner = node->getParent()->convertToWorldSpace(box.origin + cocos2d::CCPoint(box.size.width, box.size.height));
        cocos2d::CCRect world(origin.x - grow, origin.y - grow, corner.x - origin.x + 2.f * grow, corner.y - origin.y + 2.f * grow);
        return world.containsPoint(geode::cocos::getMousePos());
#else
        return false;
#endif
    }

    // a status dot that asks "what colour now, pulsing?" every frame (nothing to show = no dot).
    // v1.66.0: two sprites (a dot and its glow) whose colour and opacity change; it no longer redraws polygons every frame
    class StatusDot : public cocos2d::CCNode {
    public:
        using Query = std::function<bool(cocos2d::ccColor3B&, bool&)>;

        static StatusDot* create(Query query, float radius = 3.2f) {
            auto* d = new StatusDot();
            if (!d->init()) {
                delete d;
                return nullptr;
            }
            d->autorelease();
            d->m_query = std::move(query);
            d->m_radius = radius;
            if (auto* tex = synca::theme::particleTexture(3 /* SPR_FIREFLY */)) {
                d->m_glow = cocos2d::CCSprite::createWithTexture(tex);
                d->m_glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                d->m_glow->setScale(radius * 4.f / std::max(1.f, d->m_glow->getContentSize().width));
                d->addChild(d->m_glow, 0);
            }
            if (auto* tex = synca::theme::particleTexture(1 /* SPR_SNOW: a soft disc */)) {
                d->m_dot = cocos2d::CCSprite::createWithTexture(tex);
                d->m_dot->setScale(radius * 2.6f / std::max(1.f, d->m_dot->getContentSize().width));
                d->addChild(d->m_dot, 1);
            }
            d->scheduleUpdate();
            return d;
        }

        void update(float dt) override {
            m_phase += dt;
            cocos2d::ccColor3B c { 255, 255, 255 };
            bool pulse = false;
            bool show = m_query && m_query(c, pulse);
            if (m_dot) m_dot->setVisible(show);
            if (m_glow) m_glow->setVisible(show);
            if (!show) return;
            float a = pulse ? 0.55f + 0.45f * std::sin(m_phase * 7.f) : 1.f;
            if (m_dot) {
                m_dot->setColor(c);
                m_dot->setOpacity(static_cast<GLubyte>(255.f * a));
            }
            if (m_glow) {
                m_glow->setColor(c);
                m_glow->setOpacity(static_cast<GLubyte>(170.f * a));
            }
        }

    private:
        Query m_query;
        float m_radius = 3.2f;
        float m_phase = 0.f;
        cocos2d::CCSprite* m_dot = nullptr;
        cocos2d::CCSprite* m_glow = nullptr;
    };
    // HOVER: the picture of a menu button (its normal image) grows smoothly while the mouse is over the button
    class Hover : public cocos2d::CCNode {
    public:
        static Hover* attach(CCMenuItemSpriteExtra* item, float scale = 1.07f) {
            if (!item || !item->getNormalImage()) return nullptr;
            auto* h = new Hover();
            if (!h->init()) {
                delete h;
                return nullptr;
            }
            h->autorelease();
            h->m_item = item;
            h->m_scale = scale;
            h->m_base = item->getNormalImage()->getScale();
            item->addChild(h);   // it ticks only while on screen (onEnter / onExit): a card thrown away never ticks on a freed button
            return h;
        }

        void onEnter() override {
            CCNode::onEnter();
            scheduleUpdate();
        }
        void onExit() override {
            unscheduleUpdate();
            CCNode::onExit();
        }
        ~Hover() override { unscheduleUpdate(); }

        void update(float dt) override {
            if (getParent() != m_item) return;
            auto* body = m_item ? m_item->getNormalImage() : nullptr;
            if (!body) return;
            bool over = mouseOver(m_item);
            float target = m_base * (over ? m_scale : 1.f);
            float k = std::min(1.f, dt * 16.f * std::max(0.25f, settings.speed));
            float now = body->getScale();
            if (std::abs(now - target) < 0.0005f) return;
            body->setScale(now + (target - now) * k);
        }

    private:
        CCMenuItemSpriteExtra* m_item = nullptr;   // the parent (this node dies with it)
        float m_scale = 1.07f;
        float m_base = 1.f;
    };
}
