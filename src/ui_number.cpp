#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "ui_number.hpp"
#include "synca.hpp"
#include "ui_motion.hpp"
#include "energy.hpp"
#include "sora_scene.hpp"
#include "canvas_core.hpp"

#include <Geode/utils/Keyboard.hpp>
#include <cmath>
#include <cstdlib>

// NUMBERS YOU CAN TYPE OR DRAG (v1.63.0). See ui_number.hpp.

using namespace geode::prelude;

namespace synca::ui {

    namespace {
        void* s_owner = nullptr;   // the field or box that is dragging or being typed in (one at a time)
        bool s_editing = false;    // typing (not dragging)
        bool s_escape = false;     // Escape was pressed for it

#ifdef _WIN32
        bool keyDown(int vk) {
            return (GetAsyncKeyState(vk) & 0x8000) != 0;
        }
        bool shiftDown() {
            return keyDown(VK_SHIFT);
        }
        // Ctrl only: Alt alone opens the window's system menu on Windows (the game would lose the keys)
        bool fineDown() {
            return keyDown(VK_CONTROL);
        }
        bool buttonDown() {
            return keyDown(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON);
        }
#else
        bool shiftDown() {
            auto* kb = CCKeyboardDispatcher::get();
            return kb && kb->getShiftKeyPressed();
        }
        bool fineDown() {
            auto* kb = CCKeyboardDispatcher::get();
            return kb && kb->getControlKeyPressed();
        }
#endif

        bool inside(CCNode* node, CCPoint world, float grow = 0.f) {
            if (!node) return false;
            auto p = node->convertToNodeSpace(world);
            auto size = node->getContentSize();
            return p.x >= -grow && p.y >= -grow && p.x <= size.width + grow && p.y <= size.height + grow;
        }

        std::string trimmed(std::string const& s) {
            size_t a = s.find_first_not_of(" \t");
            if (a == std::string::npos) return {};
            size_t b = s.find_last_not_of(" \t");
            return s.substr(a, b - a + 1);
        }

        ccColor4F premul(float r, float g, float b, float a) {
            return { r * a, g * a, b * a, a };
        }

        // the drag itself (shared by the field and the box)
        struct Drag {
            bool pressed = false;
            bool dragging = false;
            double origin = 0.0;   // the value before the press (Escape puts it back)
            double base = 0.0;     // the value the steps count from (moves when a modifier changes or an end is reached)
            double value = 0.0;
            double pixels = 0.0;   // mouse movement since base
            int mods = 0;          // 1 = Shift (big), 2 = Ctrl (fine)
            int upFrames = 0;
            CCPoint startTouch, lastTouch;
#ifdef _WIN32
            POINT anchor {};
            HWND window = nullptr;
            int hidden = 0;

            void hideCursor() {
                if (hidden) return;
                int n = 0;
                do {
                    ++n;
                } while (ShowCursor(FALSE) >= 0 && n < 8);
                hidden = n;
            }

            void showCursor() {
                while (hidden > 0) {
                    ShowCursor(TRUE);
                    --hidden;
                }
            }
#endif

            int currentMods() const {
                return (shiftDown() ? 1 : 0) | (fineDown() ? 2 : 0);
            }

            void press(double v, CCPoint touch) {
                pressed = true;
                dragging = false;
                origin = base = value = v;
                pixels = 0.0;
                mods = currentMods();
                upFrames = 0;
                startTouch = lastTouch = touch;
#ifdef _WIN32
                GetCursorPos(&anchor);
                window = GetForegroundWindow();
#endif
            }

            // Windows: the real mouse; once dragging it is put back where the press was every frame (relative movement, never the edge)
            void poll() {
#ifdef _WIN32
                POINT p;
                if (!GetCursorPos(&p)) return;
                int dx = p.x - anchor.x;
                if (!dragging) {
                    if (std::abs(dx) >= 4) {
                        dragging = true;
                        hideCursor();
                        SetCursorPos(anchor.x, anchor.y);
                    }
                    return;
                }
                if (p.x != anchor.x || p.y != anchor.y) {
                    pixels += dx;
                    SetCursorPos(anchor.x, anchor.y);
                }
#endif
            }

            // other systems: the touch's own movement
            void moved(CCPoint at) {
#ifndef _WIN32
                if (!dragging && std::abs(at.x - startTouch.x) >= 6.f) dragging = true;
                if (dragging) pixels += (at.x - lastTouch.x) * 2.0;
                lastTouch = at;
#else
                (void)at;
#endif
            }

            // the value for the movement so far: true when it changed
            bool step(NumberSpec const& spec) {
                int now = currentMods();
                if (now != mods) {
                    base = value;
                    pixels = 0.0;
                    mods = now;
                }
                double per = static_cast<double>(dragPixels()) * ((mods & 2) ? 4.0 : 1.0);
                double size = (mods & 1) ? spec.big : spec.step;
                double steps = std::trunc(pixels / per);
                double raw = base + steps * size;
                double v = clampNumber(spec, raw);
                if (std::abs(v - raw) > 1e-9 && (raw < spec.min || raw > spec.max)) {
                    base = v;   // at an end: moving back answers at once
                    pixels = 0.0;
                }
                if (std::abs(v - value) < 1e-12) return false;
                value = v;
                return true;
            }

            void release() {
#ifdef _WIN32
                showCursor();
#endif
                pressed = false;
                dragging = false;
            }
        };

        // drag-to-change on a text box (the Synca menu's)
        // THE BOX (v1.0.33): the menu's glass hexagon. How far the value is in its range shines inside it, two lights run round its edge under the
        // mouse, and two chevrons say that it can be pulled left and right
        class BoxLight : public CCNode {
            energy::Mesh m_mesh;
            CCPoint m_corner[7], m_side[7];
            float m_w = 50.f, m_h = 16.f, m_end = 5.f, m_time = 0.f;

        public:
            static BoxLight* create(float w, float h) {
                auto* b = new BoxLight();
                if (!b->init()) {
                    delete b;
                    return nullptr;
                }
                b->autorelease();
                b->m_w = w;
                b->m_h = h;
                b->m_end = canvas_core::hexEnd(w, h);
                CCPoint c[6] = { { 0.f, h / 2.f }, { b->m_end, h }, { w - b->m_end, h }, { w, h / 2.f }, { w - b->m_end, 0.f }, { b->m_end, 0.f } };
                for (int i = 0; i < 7; ++i) {
                    b->m_corner[i] = c[i % 6];
                    // the way out at a corner, as long as it must be for both of its sides to move out by 1
                    CCPoint a = (c[i % 6] - c[(i + 5) % 6]).normalize(), n = (c[(i + 1) % 6] - c[i % 6]).normalize();
                    CCPoint out = CCPoint(-a.y - n.y, a.x + n.x).normalize();
                    b->m_side[i] = out * (1.f / std::max(0.3f, out.x * -a.y + out.y * a.x));
                }
                b->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
                return b;
            }

            void redraw(float dt, float part, float hover, float held) {
                m_time += std::min(dt, 0.05f);
                m_mesh.v.clear();
                auto a = themeColor({ 255, 74, 178 }), b = themeColor({ 150, 74, 255 }), hot = themeColor({ 255, 214, 244 });
                static std::vector<float> ts;
                // the value's part of the range: light inside the hexagon
                float to = std::clamp(part, 0.f, 1.f) * m_w, power = 0.40f * hover + 0.34f * held;
                if (to > 1.f && power > 0.01f) {
                    ts.clear();
                    for (float x : { 0.f, m_end * 0.5f, m_end, m_w * 0.35f, m_w * 0.65f, m_w - m_end, m_w - m_end * 0.5f, m_w }) if (x < to) ts.push_back(x);
                    ts.push_back(to);
                    m_mesh.band(ts, [&](float x, float off) { return CCPoint(x, m_h / 2.f + off); },
                        [&](float x) { return std::max(0.f, (m_h / 2.f - 1.2f) * std::min({ 1.f, x / m_end, (m_w - x) / m_end })); },
                        [&](float x) { return energy::col(energy::mix(a, b, x / m_w), power, 0.35f); }, 0.8f);
                }
                if (hover > 0.01f) {
                    auto at = [&](float t, float off) {
                        float u = std::clamp(t, 0.f, 1.f) * 6.f;
                        int i = std::min(5, static_cast<int>(u));
                        u -= static_cast<float>(i);
                        return m_corner[i] + (m_corner[i + 1] - m_corner[i]) * u + (m_side[i] + (m_side[i + 1] - m_side[i]) * u) * off;
                    };
                    energy::steps(ts, 0.f, 1.f, 48, true);
                    bool alive = energy::on();
                    auto heat = [&](float t) { return alive ? std::pow(0.5f + 0.5f * std::cos(6.2831853f * (2.f * t - m_time * 0.8f)), 5.f) : 0.4f; };
                    m_mesh.band(ts, at, [](float) { return 0.5f; }, [&](float t) { return energy::col(energy::mix(a, b, 0.5f - 0.5f * std::cos(6.2831853f * t)), (0.22f + 0.4f * heat(t)) * hover, 1.f); }, 5.f + 2.f * held);
                    m_mesh.band(ts, at, [&](float t) { return 0.35f + 0.45f * heat(t); }, [&](float t) { return energy::col(energy::mix(a, hot, 0.35f + 0.65f * heat(t)), hover); }, 0.7f);
                    // the chevrons, a little further out while it is pulled
                    float r = std::min(3.f, m_h * 0.17f), way = 1.4f * held;
                    for (int side : { -1, 1 }) {
                        CCPoint tip(m_w / 2.f + static_cast<float>(side) * (m_w / 2.f - m_end * 0.55f - 1.6f + way), m_h / 2.f);
                        float s = static_cast<float>(side);
                        ts = { 0.f, 0.5f, 1.f };
                        m_mesh.band(ts, [&](float t, float off) { return tip + CCPoint(-s * r * std::abs(2.f * t - 1.f) + s * off, r * (2.f * t - 1.f)); },
                            [](float) { return 0.55f; }, [&](float) { return energy::col(hot, (0.65f + 0.35f * held) * hover); }, 0.7f);
                    }
                }
            }
            void draw() override { m_mesh.draw(this); }
        };

        class InputDrag : public CCNode, public CCTouchDelegate {
        public:
            static InputDrag* create(geode::TextInput* input, NumberSpec spec, CCNode* clip) {
                auto* d = new InputDrag();
                if (!d->init()) {
                    delete d;
                    return nullptr;
                }
                d->autorelease();
                d->m_input = input;
                d->m_spec = std::move(spec);
                d->m_clip = clip;
                // (menu.cpp, numberInput: the plate it lies on)
                auto size = input->getContentSize();
                float h = std::max(25.f, size.height - 4.f);
                if ((d->m_light = BoxLight::create(size.width, h))) {
                    d->m_light->setPosition({ 0.f, (size.height - h) / 2.f });
                    input->addChild(d->m_light, 0);
                }
                return d;
            }

            void onEnter() override {
                CCNode::onEnter();
                this->scheduleUpdate();
            }

            void onExit() override {
                if (m_drag.pressed) end(true);
                unregister();
                CCNode::onExit();
            }

            ~InputDrag() override {
                if (s_owner == this) {
                    s_owner = nullptr;
                    s_escape = false;
                }
                if (m_drag.pressed) m_drag.release();
            }

            void update(float dt) override {
                glow(dt);
                // just above the box's own touch handler (the menu can sort its touch order again at any time)
                auto* node = m_input ? synca::compat::inputTouchNode(m_input) : nullptr;
                auto* handler = node ? CCTouchDispatcher::get()->findHandler(node) : nullptr;
                if (!handler) {
                    unregister();
                }
                else {
                    int want = handler->getPriority() - 1;
                    if (!m_registered || want != m_priority) {
                        unregister();
                        CCTouchDispatcher::get()->addTargetedDelegate(this, want, true);
                        m_priority = want;
                        m_registered = true;
                    }
                }
                if (!m_drag.pressed) return;
                if (s_escape) {
                    end(false);
                    return;
                }
#ifdef _WIN32
                if (!buttonDown()) {
                    if (m_drag.dragging || ++m_drag.upFrames > 10) end(true);   // let go (even outside the window)
                    return;
                }
                if (GetForegroundWindow() != m_drag.window) {
                    end(true);
                    return;
                }
                m_drag.poll();
#endif
                if (m_drag.dragging && m_drag.step(m_spec)) write(m_drag.value);
            }

            bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
                if (s_owner || !m_input || !geode::cocos::nodeIsVisible(m_input)) return false;
                if (m_clip && !inside(m_clip, touch->getLocation())) return false;
                if (!inside(m_input, touch->getLocation())) return false;
                if (synca::compat::inputFocused(m_input)) return false;   // already typing in it: the box takes its own clicks
                m_drag.press(read(), touch->getLocation());
                s_owner = this;
                s_editing = false;
                s_escape = false;
                return true;
            }

            void ccTouchMoved(CCTouch* touch, CCEvent*) override {
                if (m_drag.pressed) m_drag.moved(touch->getLocation());
            }

            void ccTouchEnded(CCTouch*, CCEvent*) override {
                if (!m_drag.pressed) return;
                if (m_drag.dragging) {
                    end(true);
                    return;
                }
                // a click without moving: type in it as before
                m_drag.release();
                if (s_owner == this) s_owner = nullptr;
                if (m_input) m_input->focus();
            }

            void ccTouchCancelled(CCTouch*, CCEvent*) override {
                if (m_drag.pressed) end(true);
            }

        private:
            // the light in its hexagon: under the mouse, while it is pulled and while you type in it
            void glow(float dt) {
                if (!m_input || !m_light) return;
                bool typing = synca::compat::inputFocused(m_input);
                bool over = typing || m_drag.dragging || (motion::mouseOver(m_input) && !(m_clip && !inside(m_clip, geode::cocos::getMousePos())));
                m_hover += ((over ? 1.f : 0.f) - m_hover) * std::min(1.f, dt * 14.f);
                m_held += ((m_drag.dragging ? 1.f : 0.f) - m_held) * std::min(1.f, dt * 12.f);
                if (geode::cocos::nodeIsVisible(m_input)) m_light->redraw(dt, static_cast<float>((read() - m_spec.min) / std::max(1e-9, m_spec.max - m_spec.min)), m_hover, m_held);
            }

            BoxLight* m_light = nullptr;
            float m_hover = 0.f, m_held = 0.f;

            double read() const {
                double v = 0.0;
                if (m_input && parseNumber(m_input->getString(), v)) return clampNumber(m_spec, v);
                return m_spec.min;
            }

            void write(double v) {
                if (m_input) m_input->setString(fmt::format("{:.{}f}", v, std::max(0, m_spec.decimals)), true);
            }

            void end(bool keep) {
                bool was = m_drag.dragging;
                double origin = m_drag.origin;
                m_drag.release();
                if (s_owner == this) s_owner = nullptr;
                s_escape = false;
                if (was && !keep) write(origin);
            }

            void unregister() {
                if (!m_registered) return;
                CCTouchDispatcher::get()->removeDelegate(this);
                m_registered = false;
            }

            geode::TextInput* m_input = nullptr;   // the parent (this node dies with it)
            NumberSpec m_spec;
            CCNode* m_clip = nullptr;              // the menu's scroll view (lives longer than the box)
            Drag m_drag;
            int m_priority = 0;
            bool m_registered = false;
        };
    }

    // ---------------------------------------------------------------- values

    double clampNumber(NumberSpec const& spec, double value) {
        if (!std::isfinite(value)) value = spec.min;
        value = std::clamp(value, spec.min, spec.max);
        double k = std::pow(10.0, std::clamp(spec.decimals, 0, 6));
        value = std::round(value * k) / k;
        return std::clamp(value, spec.min, spec.max);
    }

    std::string formatNumber(NumberSpec const& spec, double value) {
        if (spec.text) return spec.text(value);
        std::string n = fmt::format("{:.{}f}", value, std::clamp(spec.decimals, 0, 6));
        if (spec.unit.empty()) return n;
        return spec.unit == "x" || spec.unit == "%" ? n + spec.unit : n + " " + spec.unit;
    }

    bool parseNumber(std::string const& text, double& out) {
        std::string t;
        for (char c : text) t.push_back(c == ',' ? '.' : c);   // a comma works as the decimal point too
        t = trimmed(t);
        if (t.empty()) return false;
        char* end = nullptr;
        double v = std::strtod(t.c_str(), &end);
        if (end == t.c_str() || !std::isfinite(v)) return false;
        out = v;
        return true;
    }

    int dragPixels() {
        return std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("num-drag-px", 6)), 2, 40);
    }

    bool numberBusy() {
        return s_owner != nullptr;
    }

    void initNumbers() {
        static bool done = false;
        if (done) return;
        done = true;
        // Escape belongs to the drag / the typing (it never closes the menu under it then); while typing, other keys do not reach the
        // game's hotkeys (the typed characters come another way, and Backspace, arrows, Enter, Ctrl+V go through)
        geode::KeyboardInputEvent().listen([](geode::KeyboardInputData& data) -> bool {
            if (!s_owner) return false;
            if (data.key == cocos2d::KEY_Escape) {
                if (data.action == geode::KeyboardInputData::Action::Press) s_escape = true;
                return true;
            }
            if (!s_editing) return false;
            switch (data.key) {
                case cocos2d::KEY_Backspace:
                case cocos2d::KEY_Delete:
                case cocos2d::KEY_Left:
                case cocos2d::KEY_Right:
                case cocos2d::KEY_Home:
                case cocos2d::KEY_End:
                case cocos2d::KEY_Enter:
                case cocos2d::KEY_LeftShift:
                case cocos2d::KEY_RightShift:
                case cocos2d::KEY_LeftControl:
                case cocos2d::KEY_RightContol:
                    return false;
                case cocos2d::KEY_V:
                    return !(data.modifiers & geode::KeyboardModifier::Control);
                default:
                    return true;
            }
        }, -100).leak();
    }

    void attachDrag(geode::TextInput* input, NumberSpec spec, CCNode* clip) {
        if (!input) return;
        initNumbers();
        if (auto* d = InputDrag::create(input, std::move(spec), clip)) input->addChild(d);
    }

    // ---------------------------------------------------------------- the field

    struct NumberField::State {
        NumberSpec spec;
        std::function<double()> get;
        std::function<void(double)> set;
        float w = 50.f, h = 16.f;
        int priority = -520;
        ccColor3B color { 255, 214, 120 };
        CCLabelBMFont* label = nullptr;
        BoxLight* light = nullptr;
        float held = 0.f;
        std::string font = synca::fontBody();
        geode::TextInput* input = nullptr;
        bool editing = false;
        bool wasSelected = false;
        int editFrames = 0;
        bool registered = false;
        float hover = 0.f;
        float flashT = 0.f;
        ccColor3B flashColor { 255, 255, 255 };
        Drag drag;
        std::string shown;
        CCNode* clip = nullptr;
        float maxScale = 0.7f;
    };

    NumberField* NumberField::create(NumberSpec spec, std::function<double()> get, std::function<void(double)> set, float width, float height,
        int touchPriority, ccColor3B color) {
        auto* f = new NumberField();
        if (!f->init()) {
            delete f;
            return nullptr;
        }
        f->autorelease();
        f->m_s = new State();
        auto& s = *f->m_s;
        s.spec = std::move(spec);
        s.get = std::move(get);
        s.set = std::move(set);
        s.w = width;
        s.h = height;
        s.priority = touchPriority;
        s.color = color;
        f->setContentSize({ width, height });
        f->ignoreAnchorPointForPosition(false);
        f->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* plate = live::hexBar(width, height)) {
            plate->setPosition({ width / 2.f, height / 2.f });
            f->addChild(plate, -1);
        }
        s.light = BoxLight::create(width, height);
        f->addChild(s.light, 0);
        s.label = CCLabelBMFont::create("", synca::fontBody());
        s.label->setPosition({ width / 2.f, height / 2.f });
        s.label->setColor(color);
        f->addChild(s.label, 2);
        f->refresh();
        initNumbers();
        return f;
    }

    NumberField::~NumberField() {
        // never leave the keyboard held by a field that is gone (Escape and typing would stay swallowed)
        if (s_owner == this) {
            s_owner = nullptr;
            s_editing = false;
            s_escape = false;
        }
        if (m_s && m_s->drag.pressed) m_s->drag.release();
        delete m_s;
    }

    void NumberField::setClip(CCNode* clip) {
        m_s->clip = clip;
    }

    void NumberField::setFont(char const* font, float maxScale) {
        m_s->label->setFntFile(font);
        m_s->font = font;
        m_s->maxScale = maxScale;
        m_s->shown.clear();
        refresh();
    }

    bool NumberField::busy() const {
        return m_s && (m_s->editing || m_s->drag.pressed);
    }

    void NumberField::refresh() {
        auto& s = *m_s;
        double v = s.drag.dragging ? s.drag.value : (s.get ? s.get() : 0.0);
        std::string t = formatNumber(s.spec, v);
        if (t == s.shown) return;
        s.shown = t;
        s.label->setString(t.c_str());
        s.label->limitLabelWidth(std::max(10.f, s.w - 0.8f * s.h), s.maxScale, 0.2f);   // (its pointed ends stay free)
    }

    void NumberField::onEnter() {
        CCNode::onEnter();
        if (!m_s->registered) {
            CCTouchDispatcher::get()->addTargetedDelegate(this, m_s->priority, true);
            m_s->registered = true;
        }
        this->scheduleUpdate();
    }

    void NumberField::onExit() {
        auto& s = *m_s;
        if (s.editing) endEdit(true);
        if (s.drag.pressed) endDrag(true);
        if (s.registered) {
            CCTouchDispatcher::get()->removeDelegate(this);
            s.registered = false;
        }
        CCNode::onExit();
    }

    bool NumberField::ccTouchBegan(CCTouch* touch, CCEvent*) {
        auto& s = *m_s;
        if (s.editing || s_owner || !geode::cocos::nodeIsVisible(this)) return false;
        if (s.clip && !inside(s.clip, touch->getLocation())) return false;
        if (!inside(this, touch->getLocation(), 2.f)) return false;
        s.drag.press(s.get ? s.get() : 0.0, touch->getLocation());
        s_owner = this;
        s_editing = false;
        s_escape = false;
        return true;
    }

    void NumberField::ccTouchMoved(CCTouch* touch, CCEvent*) {
        if (m_s->drag.pressed) m_s->drag.moved(touch->getLocation());
    }

    void NumberField::ccTouchEnded(CCTouch*, CCEvent*) {
        auto& s = *m_s;
        if (!s.drag.pressed) return;
        if (s.drag.dragging) {
            endDrag(true);
            return;
        }
        // a click without moving: type a value
        s.drag.release();
        if (s_owner == this) s_owner = nullptr;
        beginEdit();
    }

    void NumberField::ccTouchCancelled(CCTouch*, CCEvent*) {
        if (m_s->drag.pressed) endDrag(true);
    }

    void NumberField::update(float dt) {
        auto& s = *m_s;
        if (s.editing) {
            pollEdit();
        }
        else if (s.drag.pressed) {
            if (s_escape) {
                endDrag(false);
            }
            else {
#ifdef _WIN32
                if (!buttonDown()) {
                    if (s.drag.dragging || ++s.drag.upFrames > 10) endDrag(true);
                }
                else if (GetForegroundWindow() != s.drag.window) {
                    endDrag(true);
                }
                else {
                    s.drag.poll();
                    if (s.drag.dragging && s.drag.step(s.spec) && s.set) s.set(s.drag.value);
                }
#else
                if (s.drag.dragging && s.drag.step(s.spec) && s.set) s.set(s.drag.value);
#endif
            }
        }
        bool over = !s.editing && (s.drag.dragging || motion::mouseOver(this));
        s.hover += ((over ? 1.f : 0.f) - s.hover) * std::min(1.f, dt * 14.f);
        if (s.flashT > 0.f) s.flashT = std::max(0.f, s.flashT - dt);
        s.held += ((s.drag.dragging ? 1.f : 0.f) - s.held) * std::min(1.f, dt * 12.f);
        refresh();
        redraw(dt);
    }

    void NumberField::redraw(float dt) {
        auto& s = *m_s;
        // the value's colour: white while it is pulled, a flash after typing (green kept, amber set to the nearest end, red refused)
        ccColor3B c = energy::mix(s.color, { 255, 255, 255 }, s.held);
        if (s.flashT > 0.f) c = energy::mix(c, s.flashColor, s.flashT / 0.6f);
        s.label->setColor(c);
        if (!geode::cocos::nodeIsVisible(this)) return;
        double v = s.drag.dragging ? s.drag.value : (s.get ? s.get() : 0.0);
        s.light->redraw(dt, static_cast<float>((v - s.spec.min) / std::max(1e-9, s.spec.max - s.spec.min)), s.editing ? 1.f : s.hover, s.held);
    }
    void NumberField::flash(ccColor3B color) {
        m_s->flashColor = color;
        m_s->flashT = 0.6f;
    }

    void NumberField::endDrag(bool keep) {
        auto& s = *m_s;
        bool was = s.drag.dragging;
        double origin = s.drag.origin;
        s.drag.release();
        if (s_owner == this) s_owner = nullptr;
        s_escape = false;
        if (was && !keep && s.set) {
            s.set(origin);   // Escape: the value before the drag
            flash({ 200, 200, 210 });
        }
        s.shown.clear();
        refresh();
    }

    void NumberField::beginEdit() {
        auto& s = *m_s;
        if (s.editing) return;
        double v = s.get ? s.get() : 0.0;
        float scale = std::clamp((s.h + 6.f) / 30.f, 0.4f, 1.f);
        auto* input = geode::TextInput::create((s.w + 16.f) / scale, fmt::format("{:.{}f}", v, std::clamp(s.spec.decimals, 0, 6)), s.font);
        if (!input) return;
        input->setCommonFilter(s.spec.decimals > 0 ? geode::CommonFilter::Float : s.spec.min < 0.0 ? geode::CommonFilter::Int : geode::CommonFilter::Uint);
        input->setMaxCharCount(12);
        synca::compat::inputAlign(input, true);
        input->getBGSprite()->setVisible(false);   // (the box itself is its plate)
        synca::compat::inputColors(input, { 255, 246, 255 }, { 190, 150, 210 });
        input->setScale(scale);
        input->setAnchorPoint({ 0.5f, 0.5f });
        input->setPosition({ s.w / 2.f, s.h / 2.f });
        this->addChild(input, 10);
        s.label->setVisible(false);
        s.input = input;
        s.editing = true;
        s.wasSelected = false;
        s.editFrames = 0;
        s_owner = this;
        s_editing = true;
        s_escape = false;
        input->focus();
    }

    void NumberField::pollEdit() {
        auto& s = *m_s;
        if (!s.input) {
            s.editing = false;
            return;
        }
        ++s.editFrames;
        bool selected = synca::compat::inputFocused(s.input);
        if (selected) s.wasSelected = true;
        if (s_escape) {
            endEdit(false);
            return;
        }
        bool closed = s.wasSelected && !selected;          // Enter, or the box let the keyboard go
        bool never = !s.wasSelected && s.editFrames > 20;  // it never took the keyboard
        bool outside = false;
#ifdef _WIN32
        if (buttonDown() && s.editFrames > 3) outside = !inside(s.input, geode::cocos::getMousePos());   // a click anywhere else keeps it
#endif
        if (closed || never || outside) endEdit(true);
    }

    void NumberField::endEdit(bool commit) {
        auto& s = *m_s;
        if (!s.input) return;
        std::string text = s.input->getString();
        if (synca::compat::inputFocused(s.input)) synca::compat::inputUnfocus(s.input);
        s.input->removeFromParentAndCleanup(true);
        s.input = nullptr;
        s.editing = false;
        s.label->setVisible(true);
        if (s_owner == this) {
            s_owner = nullptr;
            s_editing = false;
        }
        s_escape = false;
        if (commit && !trimmed(text).empty()) {
            double v = 0.0;
            if (!parseNumber(text, v)) {
                flash({ 255, 90, 110 });
            }
            else {
                double c = clampNumber(s.spec, v);
                if (s.set) s.set(c);
                flash(std::abs(c - v) > 1e-9 ? ccColor3B { 255, 190, 90 } : ccColor3B { 120, 255, 170 });
            }
        }
        s.shown.clear();
        refresh();
    }
}
