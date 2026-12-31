#pragma once

// NUMBERS YOU CAN TYPE OR DRAG (v1.63.0). Every number setting in the menus:
//  - CLICK it: type a value (Enter or a click elsewhere keeps it, Escape goes back). Units are shown, not typed; a value past the range is
//    set to the nearest end (the field flashes amber); text that is not a number is refused (red flash).
//  - DRAG it left / right: right = more, left = less. Shift = big steps, Ctrl (or Alt) = fine (4 times slower). Escape puts back the value
//    it had before the drag. The mouse is held in place while dragging (the pointer hides and never reaches the screen's edge) and is
//    always given back: when the button is let go, when the game loses the focus, when the menu closes.
//  - Pixels per step: the "num-drag-px" setting (macro window > SETTINGS).
// Choices that are not numbers (codec, size, sound, ...) keep their - / + buttons only.

#include <Geode/Geode.hpp>
#include <functional>
#include <string>

namespace synca::ui {
    struct NumberSpec {
        double min = 0.0;
        double max = 100.0;
        double step = 1.0;      // one step of a drag and of - / +
        double big = 10.0;      // a step with Shift
        int decimals = 0;
        std::string unit;       // shown after the value: "ms", "x", "Mb"
        std::function<std::string(double)> text;   // optional: how the value reads (0 = "off", ...)
    };

    std::string formatNumber(NumberSpec const& spec, double value);
    double clampNumber(NumberSpec const& spec, double value);    // min..max, rounded to the decimals
    bool parseNumber(std::string const& text, double& out);      // the leading number ("40 Mb" = 40); false if there is none

    // a number on its own (the value of a - value + row): click to type, drag to change
    class NumberField : public cocos2d::CCNode, public cocos2d::CCTouchDelegate {
    public:
        static NumberField* create(NumberSpec spec, std::function<double()> get, std::function<void(double)> set, float width, float height,
            int touchPriority, cocos2d::ccColor3B color);

        void refresh();            // shows the current value (another control changed it)
        void setClip(cocos2d::CCNode* clip);   // the scrolling view it lives in: scrolled out of it, it takes no touch
        void setFont(char const* font, float maxScale);   // the menu's own font for the value
        bool busy() const;         // a drag or a typed edit is going on

        void onEnter() override;
        void onExit() override;
        void update(float dt) override;
        bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) override;
        void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) override;
        void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) override;
        void ccTouchCancelled(cocos2d::CCTouch* touch, cocos2d::CCEvent* event) override;

        ~NumberField() override;

    private:
        struct State;
        State* m_s = nullptr;
        void beginEdit();
        void pollEdit();
        void endEdit(bool commit);
        void endDrag(bool keep);
        void flash(cocos2d::ccColor3B color);
        void redraw(float dt);
    };

    // drag-to-change on a text box that already takes typed numbers (the Synca menu's boxes): pressing and moving left / right changes
    // it, a click without moving types as before. clip = the scrolling view it lives in (a box scrolled out of view takes nothing)
    void attachDrag(geode::TextInput* input, NumberSpec spec, cocos2d::CCNode* clip = nullptr);

    bool numberBusy();      // a drag or a typed edit is going on somewhere (Escape and stray keys belong to it)
    int dragPixels();       // mouse movement per step, in pixels (setting num-drag-px, 2..40, default 6)
    void initNumbers();     // the keyboard listener (once; called by the first field)
}
