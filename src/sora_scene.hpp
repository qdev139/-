#pragma once

// SORA'S 3D (the hexagon redesign): the live backgrounds, the cards that turn towards the cursor and the page-change tunnel.
//  1. LiveScene: a moving 3D picture drawn by the graphics card (the shaders of sora_shaders.hpp) into a texture, shown as a sprite.
//  2. Tilt: a node whose whole content is drawn in perspective, turning a few degrees towards the cursor.
//  3. tunnel(): the hexagon tunnel that closes and opens again over the page while it changes.
//  4. hexGem / hexLine / cardPanel: the painted hexagons and the glass card every page is made of.
// Only the menus use them: nothing here runs while you play without a menu open.

#include <Geode/Geode.hpp>
#include <functional>

namespace synca::live {

    // the scenes, in the order of STUDIO_THEMES' `live` numbers
    enum Scene { S_HEX, S_HOLE, S_GALAXY, S_TIDE, S_CODE, S_FIRE, S_HYPER, S_HALL, S_HEAVEN, S_CHINA, S_PRISM, S_RAIN,
        S_BLOOM, S_ECHO, S_FLOW, S_STAR, S_COUNT };

    // false once a shader did not compile on this graphics card (the painted scenes are used instead)
    bool supported();

    // the moving picture of a scene, `width` x `height` pixels, as a sprite (null when it cannot be made). It draws itself while visible.
    cocos2d::CCSprite* makeScene(int scene, int width, int height);
    // one still frame of a scene (a gallery card): drawn on one of the next frames, never several at once
    cocos2d::CCSprite* makeStill(int scene, int width, int height);

    // the page change of the theme now (theme_fx.hpp) over the whole screen: `middle` runs when the page is covered. Without shaders or with
    // animations off `middle` runs at once.
    void tunnel(std::function<void()> middle);
    bool tunnelRunning();
    // the shaders the theme now needs are made ready (the first page change is then smooth)
    void prepare();

    // THE PANELS: 0 as painted, 1 liquid glass (what is behind bends at the rim), 2 frosted like ice, with fine cracks
    enum PanelStyle { P_NORMAL, P_LIQUID, P_FROSTED };
    inline int g_panels = P_NORMAL;
    void loadPanels();
    void setPanels(int style);
    // a w x h pane in the chosen style (null for the normal ones and where the graphics card cannot do it)
    cocos2d::CCNode* glassPane(float w, float h);
    // stands right above the background and keeps its picture for the panes (nothing to do for normal panels)
    cocos2d::CCNode* glassSource();

    // multiplies the matrix now so that what follows is turned round `c`, seen in perspective (push before, pop after)
    void turnMatrix(cocos2d::CCPoint const& c, float degreesX, float degreesY, float scale);

    class Tilt : public cocos2d::CCNode {
        float m_max = 4.f;
        float m_ax = 0.f, m_ay = 0.f, m_t = 0.f, m_phase = 0.f, m_lift = 0.f;
        // the swing: the card turns in (or out) like a door, `m_swing` = its angle now
        float m_swing = 0.f, m_swingFrom = 0.f, m_swingTo = 0.f, m_swingT = 0.f, m_swingDelay = 0.f, m_swingDur = 0.f;
        float m_base = 0.f;   // how it stands when nothing moves it (the COCKPIT layout)
        cocos2d::CCNode* m_clip = nullptr;
        // the flight: a window comes out of a place on the screen and goes back into it, m_fly = how much of it is there
        float m_fly = 1.f, m_flyFrom = 1.f, m_flyTo = 1.f, m_flyT = 0.f, m_flyDelay = 0.f, m_flyDur = 0.f;
        cocos2d::CCPoint m_home { 0.f, 0.f };
        std::function<void()> m_done;
        // the light under the cursor, inside the card's shape
        cocos2d::CCNode* m_shine = nullptr;
        cocos2d::CCSprite* m_spot = nullptr;
        void drawTurned();
        void moveShine(float k);
    public:
        // a w x h box (anchor in the middle); `degrees` = how far it turns at most
        static Tilt* create(float w, float h, float degrees = 4.f);
        // the list it scrolls in: a card scrolled out of it is not drawn at all (the list must outlive the card)
        void setClip(cocos2d::CCNode* clip) { m_clip = clip; }
        void setBase(float degrees) { m_base = degrees; }
        // turns in from `degrees` (not seen until `delay` is over); swingOut turns it away again
        void swingIn(float degrees, float delay, float seconds);
        void swingOut(float degrees, float delay, float seconds);
        // a window: it flies out of from (a place on the screen) turning and fading in; flyOut() goes back there, then runs done
        void flyIn(cocos2d::CCPoint const& from, float delay, float seconds);
        void flyOut(float seconds, std::function<void()> done = nullptr);
        bool leaving() const { return m_flyTo == 0.f && m_fly < 1.f; }
        void update(float dt) override;
        void visit() override;
    };

    // a window comes out of the button pressed last (theme::notePress), or up from under the screen; windowOut() sends it back there and runs
    // `done` (at once with the animations off)
    void windowIn(Tilt* panel, float delay = 0.f);
    void windowOut(Tilt* panel, std::function<void()> done);
    // a small explosion of hexagons: something was switched on (in the theme's colours) or off (grey)
    void burst(cocos2d::CCNode* parent, cocos2d::CCPoint const& at, float size, bool on = true);
    // the mouse over a button: `light` fades in, `gem` turns round
    void hoverLight(cocos2d::CCNode* item, cocos2d::CCSprite* light, cocos2d::CCNode* gem = nullptr);

    // THE SWITCH: the light runs into the dark track while the white hexagon rolls to the other end
    class Switch : public cocos2d::CCNode {
        cocos2d::CCSprite* m_lit = nullptr;
        cocos2d::CCSprite* m_glow = nullptr;
        cocos2d::CCSprite* m_gem = nullptr;
        cocos2d::CCSprite* m_ring = nullptr;
        cocos2d::CCNode* m_knob = nullptr;
        cocos2d::CCNode* m_flow = nullptr;   // the light that streams through the track while it is on
        float m_run = 0.f, m_mid = 0.f, m_t = 0.f, m_to = 0.f, m_burst = 0.f, m_spin = 0.f, m_wait = 0.f;
        void place();
    public:
        static Switch* create(float w, float h, bool on);
        void set(bool on, bool instant = false);
        void update(float dt) override;
    };

    // a painted picture that never stands still: its air flows, its lights shimmer and a soft band of light crosses it (a plain sprite where the
    // graphics card cannot do it; still while "Moving background" is off)
    cocos2d::CCSprite* movingPicture(cocos2d::CCTexture2D* texture);

    // a painted 3D hexagon `size` points wide in the theme's colours (left light -> right dark)
    cocos2d::CCSprite* hexGem(float size, cocos2d::ccColor3B left = { 255, 84, 184 }, cocos2d::ccColor3B right = { 146, 70, 255 });
    // the stand of a gamemode: a hexagon seen from the front and above, with walls, a rim and a ring; `lit` = in the theme's colours, with a beam.
    // Its top face is centred on the node, STAND_R points from its middle to its left and right point, STAND_FLAT times as deep as it is wide
    constexpr float STAND_R = 35.f, STAND_FLAT = 0.34f;
    cocos2d::CCSprite* hexStand(bool lit);
    // light that runs round a hexagon for ever; it is as strong as the picture `follow` is opaque, so it comes and goes with it.
    // GEM = round a painted hexagon (points left and right); POWER = round one that stands on its point, with the power sign in it;
    // STAND = round the top of a stand, with sparks that rise from it
    enum FlowStyle { FLOW_GEM = 0, FLOW_POWER = 1, FLOW_STAND = 2 };
    cocos2d::CCNode* hexFlow(float radius, FlowStyle style, cocos2d::CCSprite* follow);
    // a bar whose two ends come to a point, `w` x `h` points, painted at that size (one sprite: fade it, stretch it, move it).
    // PILL = a bright gradient left -> right with a glow; GLASS = dark glass with a thin bright line; FADED = glass that melts away at both ends
    enum BarStyle { PILL = 0, GLASS = 1, FADED = 2 };
    cocos2d::CCSprite* hexBar(float w, float h, BarStyle style = GLASS, cocos2d::ccColor3B left = { 255, 74, 178 }, cocos2d::ccColor3B right = { 158, 74, 255 });
    // a thin hexagon outline, white (tint it), `line` = its thickness in points at that size
    cocos2d::CCSprite* hexLine(float size, float line = 1.4f);
    // the glass card: cut corners, a thin bright line, the two small hexagons on its cut corners
    cocos2d::CCNode* cardPanel(float w, float h, bool gems = true);
    // one of the painted control pictures (resources/fxart-*.png, tools/make-hex-art.ps1) in the colours of the theme now
    cocos2d::CCTexture2D* themedArt(char const* file);
    // a cluster of turning hexagons (the corner decoration of windows and panels)
    cocos2d::CCNode* hexCluster(float size, float delay = 0.f);
}
