#pragma once
// THE CAT AND THE NAME (v1.0.9). The cat is the owner's picture made of characters, rebuilt as 803 round dots; the name is one white picture. Both
// are drawn with a colour for every corner, so a gradient in the theme's two colours (purple theme: purple to magenta) travels through them,
// slowly and without a seam. The labels' fonts have no Japanese letters: wherever the name is seen, it is this picture.
#include <Geode/Geode.hpp>

namespace synca::brand {
    // the cat, `height` points high (anchor in the middle)
    cocos2d::CCNode* cat(float height);
    // only the light of its dots, the same size (its opacity = how strong)
    cocos2d::CCNode* catGlow(float height);
    // the name, `width` points wide (anchor in the middle)
    cocos2d::CCNode* word(float width);
    // the cat over the name, in a box `width` wide (the welcome); `intro`: the dots fly together first
    cocos2d::CCNode* lockup(float width, bool intro);
    // the theme's colour at `u` (any number, it goes round every 1.0) in the moving gradient at this moment
    cocos2d::ccColor3B tone(float u);
}
