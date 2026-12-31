#pragma once

// THE THEME RING (v1.0.9): every theme as a big card on a ring seen in 3D. The wheel or a drag turns it, a click on a card or on its small
// icon below chooses that theme.

#include <Geode/Geode.hpp>
#include <functional>

namespace synca {

    class ThemeRing : public cocos2d::CCNode, public cocos2d::CCTouchDelegate {
        struct Card;
        struct Icon {
            cocos2d::CCNode* node = nullptr;
            float x = 0.f, swell = 0.f;
        };
        std::vector<Card*> m_cards;
        std::vector<Icon> m_icons;
        cocos2d::CCNode* m_stage = nullptr;
        cocos2d::CCNode* m_lit = nullptr;
        cocos2d::CCLabelBMFont* m_name = nullptr;
        cocos2d::CCLabelBMFont* m_line = nullptr;
        float m_w = 0.f, m_h = 0.f, m_k = 1.f;
        float m_pos = 0.f, m_want = 0.f, m_speed = 0.f, m_litX = 0.f;
        int m_shown = -1, m_hover = -1;
        bool m_enabled = true, m_held = false, m_dragged = false;
        float m_startX = 0.f, m_grab = 0.f, m_lastX = 0.f;
        std::chrono::steady_clock::time_point m_lastMove {};

        bool setup(float w, float h);
        void place(float dt);
        void caption(int theme);
        int iconAt(cocos2d::CCPoint const& p) const;
        int cardAt(cocos2d::CCPoint const& p) const;
        void choose(int theme, cocos2d::CCPoint const& world);
        float barY() const { return 25.f; }

    public:
        // a theme was chosen (`from` = where, on the screen); the one in use was pressed again: `again`
        std::function<void(int, cocos2d::CCPoint)> m_pick;
        std::function<void()> m_again;

        static ThemeRing* create(float w, float h);
        ~ThemeRing() override;
        // one card on (1) or back (-1)
        void turn(int by);
        void setEnabled(bool on);
        void update(float dt) override;
        void onEnter() override;
        void onExit() override;
        bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override;
        void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override;
        void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override;
        void ccTouchCancelled(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override;
    };
}