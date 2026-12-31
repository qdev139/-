#pragma once

// THEMES ON SCREEN (v1.64.0): the painted scene behind the menu, its moving layer (petals, snow, rain, fireflies, lotus flowers ...), the
// user's own picture, and the THEMES gallery. The pictures come from theme_art.cpp; they are painted on a worker thread and kept (in memory
// and as files in the save folder), so a theme paints once.

#include <Geode/Geode.hpp>
#include <string>

namespace synca::theme {

    struct View {
        int opacity = 100;      // the scene / picture, % (below 100 the game shows through)
        int dim = 100;          // % of the theme's own dimming under the menu (light scenes are dimmed more so text stays readable)
        int blur = 0;           // softens the scene or picture, 0..24
        int density = 100;      // the number of particles, %
        bool parallax = true;   // the background follows the mouse a little
        bool interact = true;   // particles move away from the mouse
        // MY PICTURE
        std::string picture;    // the image file
        int picFit = 0;         // 0 cover the menu, 1 the whole image
        float picZoom = 1.f;    // 1..4
        float picX = 0.f;       // -1..1 (the part of the image shown)
        float picY = 0.f;
        // CHARACTER (v1.64.1): a picture of your own (a character with a see-through background) standing in every theme
        std::string character;
        int charSize = 85;      // % of the menu's height
        float charX = 0.72f;    // 0 left .. 1 right (where its middle stands)
        float charY = 0.f;      // -1 .. 1 (up / down)
        bool charFlip = false;
        int charOpacity = 100;
        bool charFloat = true;  // it breathes and floats a little
    };
    inline View view;
    void load();
    void save();

    // the scene (or picture) with its veil and moving layer, w x h points, anchor at the middle; a theme without a scene returns nullptr
    cocos2d::CCNode* makeBackdrop(float w, float h, int themeIndex, bool instant = false);
    // the menu closing (false) or opening again (true): the backdrop and its particles fade out / in
    void setBackdropShown(cocos2d::CCNode* backdrop, bool shown);
    // the theme's picture in small (cards of the gallery), w x h points with rounded corners
    cocos2d::CCNode* makeThumbnail(int themeIndex, float w, float h, float radius);
    // just the moving layer of a theme, w x h points (the gallery's big preview)
    cocos2d::CCNode* makeAmbient(float w, float h, int themeIndex, float densityMul = 1.f);
    // paints the current theme in the background (the first menu open is then immediate)
    void prewarm();
    // forget painted scenes (the blur changed) / the picture (a new file)
    void forgetPainted();

    // MOTION (v1.64.0)
    // a page just built: its rows rise and fade in one after another from the top (nothing when animations are off)
    void cascadeIn(cocos2d::CCNode* page, float visibleHeight, float maxDelay = 0.32f);
    // a ring of light from every click inside the menu (it never takes the click)
    cocos2d::CCNode* makeRippleLayer();

    // MORPH (v1.64.1): the button you pressed grows into the panel it opens. notePress() remembers the button (its place on screen);
    // morphInto() then flies a plate from it to the panel's place and the panel appears out of it (false = no press noted / animations off:
    // the caller plays its own entrance). morphFlash() does the flight alone (a tab: the plate flies into the page and fades).
    void notePress(cocos2d::CCNode* button);
// the middle of the button pressed last (used up by this call); false and `at` untouched = nothing was pressed just now
bool pressedAt(cocos2d::CCPoint& at);
    bool morphInto(std::vector<cocos2d::CCNode*> const& reveal, cocos2d::CCRect target);
    bool morphFlash(cocos2d::CCRect target, float alpha = 0.55f);
    // closing a panel a morph opened: it folds back into its button (false = no button to go back to: close it your own way)
    bool morphBack(cocos2d::CCNode* panel);
    void forgetOrigin(cocos2d::CCNode* panel);
    bool morphFlashFrom(cocos2d::CCRect from, cocos2d::CCRect target, float alpha = 0.55f);
    // a node's rectangle on screen; `scale` = the scale it will have (a panel that is still growing)
    cocos2d::CCRect screenRect(cocos2d::CCNode* node, float scale = -1.f);

    // the particle pictures (theme_art's sprites, painted once) for other parts of the menu
    cocos2d::CCTexture2D* particleTexture(int sprite);
    // a picture of what is on screen inside rect (world space), as a sprite at its size (null when it cannot be taken)
    cocos2d::CCSprite* screenPicture(cocos2d::CCRect rect);
    // the stretchable rounded card the morph flies (nine slices; tint and size it)
    cocos2d::CCNode* glowPlate(float w, float h);

    void openGallery();
    void refreshGallery();     // after a theme change: the gallery is built again in the new colours
    bool galleryOpen();
}

namespace synca {
    // menu.cpp: the theme change with the reveal (from = where the new colours start, world space)
    void menuApplyTheme(int index, cocos2d::CCPoint from);
}
