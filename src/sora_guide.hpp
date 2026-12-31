#pragma once

// THE GUIDE (the owner's drawing "tutorial redesign"): the screen goes dark except a long hexagon with a dotted border round the thing being
// explained, a curly arrow drawn by hand points at it, and the title (underlined, with a small hook) and the text stand free beside it.
// The hexagon, the arrow and the text glide from one step to the next and change their size. The menu's tutorial and the path editor's tour
// both use it: they say what to show, the guide finds the places.

#include <Geode/Geode.hpp>
#include <functional>
#include <string>
#include <vector>

namespace synca::live {
    class Guide : public cocos2d::CCNode {
    public:
        enum Press { BACK = 0, NEXT = 1, SKIP = 2 };
        static Guide* create(std::function<void(int)> press);

        // a step: its title and text, step `index` of `count`
        void page(std::string const& title, std::string const& text, int index, int count);
        // what the hexagon stands round (world space), asked for every frame; has = false: the text itself is framed
        void aim(bool has, cocos2d::CCRect const& world);
        // how dark the rest gets, 0..1 (a light one lets you work under it: the text then has a dark cloud of its own)
        void shade(float strength) { m_dimTo = strength; }
        // the small line beside the step hexagons ("" = the step's number)
        void status(std::string const& text, cocos2d::ccColor3B color);
        // the hexagon opens over the whole screen, everything fades, then `done`
        void leave(std::function<void()> done);
        bool leaving() const { return m_leaving; }
        // a press at this place on the screen was for one of its buttons (used where the menu below would take it first)
        bool press(cocos2d::CCPoint const& world);

        void update(float dt) override;
        void draw() override;

    private:
        struct Shape { float x = 0.f, y = 0.f, a = 0.f, b = 0.f, tx = 0.f, ty = 0.f; };   // middle, half sizes of the box, the points at its sides
        struct Arrow { float x = 0.f, y = 0.f, angle = 0.f, len = 90.f, side = 1.f; };     // its tip (from the hexagon's middle), direction, size

        std::function<void(int)> m_press;
        std::function<void()> m_done;
        float m_k = 0.47f;                       // menu units -> the game's points
        cocos2d::CCNode* m_block = nullptr;      // the text block, its top left corner is its place
        cocos2d::CCNode* m_page = nullptr;
        cocos2d::CCNode* m_old = nullptr;
        cocos2d::CCMenu* m_menu = nullptr;
        cocos2d::CCNode* m_dots = nullptr;
        cocos2d::CCNode* m_gem = nullptr;
        cocos2d::CCLabelBMFont* m_status = nullptr;
        cocos2d::CCLabelBMFont* m_nextText = nullptr;
        CCMenuItemSpriteExtra* m_items[3] {};
        std::string m_stepText;
        int m_index = 0, m_count = 0;
        float m_t = 0.f, m_pageT = 0.f, m_dir = 1.f, m_show = 0.f, m_backShow = 0.f;
        float m_height = 200.f, m_width = 300.f, m_rowY = -200.f, m_line = 0.f, m_lineTo = 100.f, m_lineDraw = 0.f;
        cocos2d::CCPoint m_at { 0.f, 0.f }, m_atTo { 0.f, 0.f };
        Shape m_now, m_want;
        bool m_has = false, m_placed = false, m_first = true, m_solved = false, m_leaving = false, m_arrowOn = false;
        float m_open = 0.f, m_dim = 0.f, m_dimTo = 0.8f, m_still = 0.f, m_arrowDraw = 0.f;
        Arrow m_arrow, m_arrowTo;

        bool build();
        CCMenuItemSpriteExtra* button(int what, char const* name, float w, float h, int style);
        void fillDots();
        cocos2d::CCRect textRect() const;        // where the text will stand (world space)
        void placeText();
        void placeArrow();
    };
}
