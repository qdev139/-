#include "synca.hpp"
#include "canvas_core.hpp"

#include <cmath>
#include <unordered_map>

// THE CANVAS (v1.48.0): every panel, row, button and switch of Synca's menus is painted pixel by pixel into a picture and shown as ONE
// sprite. Smooth anti-aliased corners, real gradients (no stacked see-through bands with seams), a soft drop shadow, a soft glow around
// buttons, a gloss on top. Painted once per size, colour and theme, then kept (a cache), so a menu full of rows costs nothing per frame.
//
// The size counts GD's texture quality: the picture is painted at the content scale factor (4 with high textures), so it is sharp, and a
// very big panel is painted a little coarser so it never needs more than 2048 pixels a side.

namespace synca {

namespace {

constexpr float PAD = canvas_core::PAD;   // room around the shape for the shadow and the glow (points)

std::unordered_map<std::string, CCTexture2D*>& cache() {
    static std::unordered_map<std::string, CCTexture2D*> textures;
    return textures;
}

CCTexture2D* paint(float w, float h, float r, GlassKind kind, ccColor4B base, float alphaMul, float& pixelScale, bool themed,
    std::vector<canvas_core::Step> const* steps = nullptr, float pad = PAD) {
    float csf = CCDirector::get()->getContentScaleFactor();
    float s = std::min({ csf, 2048.f / (w + 2.f * pad), 2048.f / (h + 2.f * pad) });
    s = std::max(0.5f, s);
    int W = std::max(2, static_cast<int>(std::ceil((w + 2.f * pad) * s)));
    int H = std::max(2, static_cast<int>(std::ceil((h + 2.f * pad) * s)));
    pixelScale = s;
    std::string key = fmt::format("{}x{}:{:.1f}:{}:{},{},{},{}:{:.2f}:{}:{:.2f}", W, H, r, static_cast<int>(kind), base.r, base.g, base.b, base.a,
        alphaMul, themed ? studio.themeIndex : -1, s);
    if (steps) {
        for (auto const& st : *steps) key += fmt::format("|{}:{:.0f}:{:.0f}:{:.1f}", st.side, st.y0, st.y1, st.dx);
    }
    auto& textures = cache();
    if (auto it = textures.find(key); it != textures.end()) return it->second;
    std::vector<uint8_t> pixels;
    uint8_t b[4] = { base.r, base.g, base.b, base.a };
    auto kindCore = kind == GlassKind::Button ? canvas_core::BUTTON : kind == GlassKind::Pink ? canvas_core::PINK : canvas_core::DARK;
    canvas_core::paint(pixels, W, H, s, w, h, r, kindCore, b, alphaMul, [themed](canvas_core::C3 c) {
        if (!themed) return c;
        auto t = themeColor({ c.r, c.g, c.b });
        return canvas_core::C3 { t.r, t.g, t.b };
    }, steps, pad);
    auto* texture = new CCTexture2D();
    if (!texture->initWithData(pixels.data(), kCCTexture2DPixelFormat_RGBA8888, W, H, CCSize(static_cast<float>(W), static_cast<float>(H)))) {
        texture->release();
        return nullptr;
    }
    texture->setAntiAliasTexParameters();
    textures[key] = texture;   // kept by the cache (one reference)
    return texture;
}
} // namespace

CCNode* paintedPanel(float w, float h, float r, GlassKind kind, ccColor4B base, float alphaMul, bool themed) {
    auto* holder = CCNode::create();
    holder->setContentSize({ w, h });
    holder->ignoreAnchorPointForPosition(false);
    holder->setAnchorPoint({ 0.5f, 0.5f });
    if (w < 2.f || h < 2.f) return holder;
    r = std::clamp(r, 0.f, std::min(w, h) * 0.5f);
    float s = 1.f;
    auto* texture = paint(w, h, r, kind, base, alphaMul, s, themed);
    if (!texture) return holder;
    auto* sprite = CCSprite::createWithTexture(texture);
    if (!sprite) return holder;
    // the texture is s pixels per point; the sprite shows it at that size whatever GD's texture quality is
    float csf = CCDirector::get()->getContentScaleFactor();
    sprite->setScale(csf / s);
    sprite->setAnchorPoint({ 0.f, 0.f });
    sprite->setPosition({ -PAD, -PAD });
    holder->addChild(sprite);
    return holder;
}

// v1.81.1 a panel whose left / right edges step out and in (canvas_core::Step); the picture has room round it for the steps that stand out
CCNode* paintedPanelSteps(float w, float h, float r, GlassKind kind, ccColor4B base, std::vector<EdgeStep> const& edge) {
    if (edge.empty()) return paintedPanel(w, h, r, kind, base);
    auto* holder = CCNode::create();
    holder->setContentSize({ w, h });
    holder->ignoreAnchorPointForPosition(false);
    holder->setAnchorPoint({ 0.5f, 0.5f });
    if (w < 2.f || h < 2.f) return holder;
    r = std::clamp(r, 0.f, std::min(w, h) * 0.5f);
    std::vector<canvas_core::Step> steps;
    float out = 0.f;
    for (auto const& e : edge) {
        steps.push_back({ e.side, e.y0, e.y1, e.dx });
        out = std::max(out, e.dx);
    }
    float pad = PAD + out;
    float s = 1.f;
    auto* texture = paint(w, h, r, kind, base, 1.f, s, true, &steps, pad);
    if (!texture) return holder;
    auto* sprite = CCSprite::createWithTexture(texture);
    if (!sprite) return holder;
    float csf = CCDirector::get()->getContentScaleFactor();
    sprite->setScale(csf / s);
    sprite->setAnchorPoint({ 0.f, 0.f });
    sprite->setPosition({ -pad, -pad });
    holder->addChild(sprite);
    return holder;
}

// A PAINTED CAPSULE (v1.63.0, the menus' scroll bars): a rounded bar w x h (radius w / 2) with a vertical gradient, a REAL soft glow
// around it (a smooth falloff painted pixel by pixel, not see-through bands stacked on each other) and a thin light edge. Cached per
// size and colours, so a scroll bar costs nothing per frame; a new thumb height paints once.
CCNode* paintedCapsule(float w, float h, ccColor3B top, ccColor3B bottom, float alpha, float glow) {
    auto* holder = CCNode::create();
    holder->setContentSize({ w, h });
    holder->ignoreAnchorPointForPosition(false);
    holder->setAnchorPoint({ 0.5f, 0.5f });
    if (w < 1.f || h < 1.f) return holder;
    float csf = CCDirector::get()->getContentScaleFactor();
    float s = std::clamp(csf, 1.f, 4.f);
    float pad = std::max(1.f, glow);
    int W = std::max(2, static_cast<int>(std::ceil((w + 2.f * pad) * s)));
    int H = std::max(2, static_cast<int>(std::ceil((h + 2.f * pad) * s)));
    std::string key = fmt::format("capsule{}x{}:{:.1f}:{},{},{}:{},{},{}:{:.2f}:{:.1f}", W, H, w, top.r, top.g, top.b, bottom.r, bottom.g, bottom.b, alpha, glow);
    static std::unordered_map<std::string, CCTexture2D*> capsules;
    CCTexture2D* texture = nullptr;
    if (auto it = capsules.find(key); it != capsules.end()) texture = it->second;
    if (!texture) {
        std::vector<uint8_t> px(static_cast<size_t>(W) * static_cast<size_t>(H) * 4, 0);
        float r = w * 0.5f;
        float sigma = std::max(0.5f, glow * 0.42f);
        ccColor3B mid { static_cast<GLubyte>((top.r + bottom.r) / 2), static_cast<GLubyte>((top.g + bottom.g) / 2), static_cast<GLubyte>((top.b + bottom.b) / 2) };
        for (int py = 0; py < H; ++py) {
            float y = (static_cast<float>(H - py) - 0.5f) / s - pad;   // points, 0 = the capsule's bottom
            float t = std::clamp(y / std::max(1.f, h), 0.f, 1.f);
            for (int pxl = 0; pxl < W; ++pxl) {
                float x = (static_cast<float>(pxl) + 0.5f) / s - pad;
                float d = canvas_core::sdRound(x, y, 0.f, 0.f, w, h, r);
                // premultiplied: the glow under, the body over it
                float gr = 0.f, gg = 0.f, gb = 0.f, ga = 0.f;
                if (glow > 0.f && d > 0.f) {
                    float g = std::exp(-(d * d) / (2.f * sigma * sigma)) * 0.55f * alpha;
                    gr = mid.r / 255.f * g;
                    gg = mid.g / 255.f * g;
                    gb = mid.b / 255.f * g;
                    ga = g;
                }
                float cover = std::clamp(0.5f - d * s, 0.f, 1.f);
                float br = 0.f, bg = 0.f, bb = 0.f, ba = 0.f;
                if (cover > 0.f) {
                    float cr = (bottom.r + (top.r - bottom.r) * t) / 255.f;
                    float cg = (bottom.g + (top.g - bottom.g) * t) / 255.f;
                    float cb = (bottom.b + (top.b - bottom.b) * t) / 255.f;
                    // a thin light edge on the left side, fading inwards
                    float edge = std::clamp(1.f - x / std::max(0.5f, w * 0.38f), 0.f, 1.f) * 0.32f;
                    cr = cr + (1.f - cr) * edge;
                    cg = cg + (1.f - cg) * edge;
                    cb = cb + (1.f - cb) * edge;
                    ba = cover * alpha;
                    br = cr * ba;
                    bg = cg * ba;
                    bb = cb * ba;
                }
                float k = 1.f - ba;
                float outR = br + gr * k, outG = bg + gg * k, outB = bb + gb * k, outA = ba + ga * k;
                uint8_t* q = &px[(static_cast<size_t>(py) * static_cast<size_t>(W) + static_cast<size_t>(pxl)) * 4];
                float inv = outA > 1e-4f ? 1.f / outA : 0.f;
                q[0] = static_cast<uint8_t>(std::clamp(outR * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[1] = static_cast<uint8_t>(std::clamp(outG * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[2] = static_cast<uint8_t>(std::clamp(outB * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[3] = static_cast<uint8_t>(std::clamp(outA, 0.f, 1.f) * 255.f + 0.5f);
            }
        }
        texture = new CCTexture2D();
        if (!texture->initWithData(px.data(), kCCTexture2DPixelFormat_RGBA8888, W, H, CCSize(static_cast<float>(W), static_cast<float>(H)))) {
            texture->release();
            texture = nullptr;
        }
        else {
            texture->setAntiAliasTexParameters();
            capsules[key] = texture;
        }
    }
    if (texture) {
        auto* sprite = CCSprite::createWithTexture(texture);
        sprite->setScale(csf / s);
        sprite->setAnchorPoint({ 0.f, 0.f });
        sprite->setPosition({ -pad, -pad });
        holder->addChild(sprite);
    }
    return holder;
}

// PAINTED ICONS: a few rounded strokes and circles, anti-aliased, in a 24 x 24 box (the macro window's dock)
CCNode* paintedIcon(int which, float size, ccColor3B color) {
    struct Prim {
        int kind;   // 0 stroke (capsule), 1 ring, 2 disc
        float a, b, c, d, w;
    };
    std::vector<Prim> prims;
    auto line = [&](float ax, float ay, float bx, float by) { prims.push_back({ 0, ax, ay, bx, by, 1.8f }); };
    switch (which) {
        case 0:   // record: a ring with a dot
            prims.push_back({ 1, 12.f, 12.f, 8.f, 0.f, 1.8f });
            prims.push_back({ 2, 12.f, 12.f, 4.f, 0.f, 0.f });
            break;
        case 1:   // assists: a pulse
            line(3.f, 12.f, 8.f, 12.f); line(8.f, 12.f, 10.5f, 18.f); line(10.5f, 18.f, 14.f, 5.f); line(14.f, 5.f, 16.5f, 12.f);
            line(16.5f, 12.f, 21.f, 12.f);
            break;
        case 2: {   // visuals: an eye
            CCPoint prev { 2.f, 12.f };
            for (int k = 1; k <= 12; ++k) {
                float t = k / 12.f;
                CCPoint p { 2.f + 20.f * t, 12.f + 6.5f * std::sin(3.14159f * t) };
                line(prev.x, prev.y, p.x, p.y);
                prev = p;
            }
            prev = CCPoint(2.f, 12.f);
            for (int k = 1; k <= 12; ++k) {
                float t = k / 12.f;
                CCPoint p { 2.f + 20.f * t, 12.f - 6.5f * std::sin(3.14159f * t) };
                line(prev.x, prev.y, p.x, p.y);
                prev = p;
            }
            prims.push_back({ 2, 12.f, 12.f, 3.2f, 0.f, 0.f });
            break;
        }
        case 3:   // library: books
            line(5.f, 4.f, 5.f, 20.f); line(9.5f, 4.f, 9.5f, 20.f); line(14.f, 4.f, 14.f, 20.f); line(17.5f, 4.5f, 21.f, 19.5f);
            break;
        case 4:   // render: a camera
            line(3.f, 6.f, 15.f, 6.f); line(15.f, 6.f, 15.f, 18.f); line(15.f, 18.f, 3.f, 18.f); line(3.f, 18.f, 3.f, 6.f);
            line(15.f, 12.f, 21.f, 7.5f); line(21.f, 7.5f, 21.f, 16.5f); line(21.f, 16.5f, 15.f, 12.f);
            break;
        default:   // settings: a gear
            prims.push_back({ 1, 12.f, 12.f, 5.f, 0.f, 1.8f });
            for (int k = 0; k < 8; ++k) {
                float a = 6.2831853f * k / 8.f;
                line(12.f + 7.f * std::cos(a), 12.f + 7.f * std::sin(a), 12.f + 9.5f * std::cos(a), 12.f + 9.5f * std::sin(a));
            }
            break;
    }
    float csf = CCDirector::get()->getContentScaleFactor();
    float s = csf * size / 24.f;   // pixels per icon unit
    int P = std::max(4, static_cast<int>(std::ceil(24.f * s)));
    auto tint = themeColor(color);
    std::string key = fmt::format("icon{}:{}:{},{},{}", which, P, tint.r, tint.g, tint.b);
    static std::unordered_map<std::string, CCTexture2D*> icons;
    CCTexture2D* texture = nullptr;
    if (auto it = icons.find(key); it != icons.end()) texture = it->second;
    if (!texture) {
        std::vector<uint8_t> px(static_cast<size_t>(P) * P * 4, 0);
        for (int y = 0; y < P; ++y) {
            for (int x = 0; x < P; ++x) {
                float ux = (x + 0.5f) / s, uy = 24.f - (y + 0.5f) / s;
                float cover = 0.f;
                for (auto const& p : prims) {
                    float d;
                    if (p.kind == 0) {
                        float dx = p.c - p.a, dy = p.d - p.b;
                        float t = std::clamp(((ux - p.a) * dx + (uy - p.b) * dy) / std::max(1e-4f, dx * dx + dy * dy), 0.f, 1.f);
                        d = std::hypot(p.a + dx * t - ux, p.b + dy * t - uy) - p.w * 0.5f;
                    }
                    else if (p.kind == 1) d = std::abs(std::hypot(ux - p.a, uy - p.b) - p.c) - p.w * 0.5f;
                    else d = std::hypot(ux - p.a, uy - p.b) - p.c;
                    cover = std::max(cover, std::clamp(0.5f - d * s, 0.f, 1.f));
                }
                uint8_t* q = &px[(static_cast<size_t>(y) * P + x) * 4];
                q[0] = tint.r; q[1] = tint.g; q[2] = tint.b;
                q[3] = static_cast<uint8_t>(cover * 255.f + 0.5f);
            }
        }
        texture = new CCTexture2D();
        if (!texture->initWithData(px.data(), kCCTexture2DPixelFormat_RGBA8888, P, P, CCSize(static_cast<float>(P), static_cast<float>(P)))) {
            texture->release();
            texture = nullptr;
        }
        else {
            texture->setAntiAliasTexParameters();
            icons[key] = texture;
        }
    }
    auto* holder = CCNode::create();
    holder->setContentSize({ size, size });
    holder->ignoreAnchorPointForPosition(false);
    holder->setAnchorPoint({ 0.5f, 0.5f });
    if (texture) {
        auto* sprite = CCSprite::createWithTexture(texture);
        sprite->setScale(csf * size / static_cast<float>(P));
        sprite->setPosition({ size / 2.f, size / 2.f });
        holder->addChild(sprite);
    }
    return holder;
}

// a theme's swatch: the pink button painted in THAT theme's colours (not the current one)
CCNode* themeSwatch(int index, float size, bool selected) {
    int keep = studio.themeIndex;
    studio.themeIndex = std::clamp(index, 0, THEME_COUNT - 1);
    auto* node = paintedPanel(size, size, size * 0.26f, GlassKind::Button, ccc4(255, 46, 166, 255));
    // a second, darker half: the panel colour of the theme, so each swatch shows its pair of colours
    if (auto* half = paintedPanel(size * 0.46f, size * 0.46f, size * 0.12f, GlassKind::Dark, ccc4(24, 3, 20, 255))) {
        half->setPosition({ size * 0.70f, size * 0.30f });
        node->addChild(half, 2);
    }
    studio.themeIndex = keep;
    if (selected) {
        auto* ring = CCDrawNode::create();
        auto shape = gelShape(-3.f, -3.f, size + 6.f, size + 6.f, size * 0.3f, size * 0.3f);
        ring->drawPolygon(shape.data(), static_cast<unsigned>(shape.size()), { 0.f, 0.f, 0.f, 0.f }, 1.2f, { 1.f, 1.f, 1.f, 0.95f });
        node->addChild(ring, 3);
    }
    return node;
}

// THE THEME BURST: a shockwave, a flash, crystal stars and sparkles flying out of the swatch you pressed, in the new theme's colour.
// It sits over everything, so the menu can be rebuilt in the new colours under it.
void themeBurst(CCPoint at, int themeIndex) {
    auto* scene = CCDirector::get()->getRunningScene();
    if (!scene) return;
    int keep = studio.themeIndex;
    studio.themeIndex = std::clamp(themeIndex, 0, THEME_COUNT - 1);
    ccColor3B c = themeColor({ 255, 70, 190 });
    ccColor3B c2 = themeColor({ 190, 120, 255 });
    studio.themeIndex = keep;
    auto win = CCDirector::get()->getWinSize();
    auto* layer = CCNode::create();
    layer->setID("synca-theme-burst");
    scene->addChild(layer, 30000);

    auto* flash = CCLayerColor::create(ccc4(c.r, c.g, c.b, 0), win.width, win.height);
    layer->addChild(flash, 0);
    flash->runAction(CCSequence::create(CCFadeTo::create(0.08f, 110), CCFadeTo::create(0.45f, 0), nullptr));

    // two shockwaves
    for (int k = 0; k < 2; ++k) {
        auto* wave = CCDrawNode::create();
        std::vector<CCPoint> ring;
        for (int i = 0; i < 48; ++i) {
            float a = 6.2831853f * i / 48.f;
            ring.push_back({ 40.f * std::cos(a), 40.f * std::sin(a) });
        }
        wave->drawPolygon(ring.data(), static_cast<unsigned>(ring.size()), { 0.f, 0.f, 0.f, 0.f }, k == 0 ? 3.f : 1.5f,
            { (k ? c2 : c).r / 255.f, (k ? c2 : c).g / 255.f, (k ? c2 : c).b / 255.f, 1.f });
        wave->setPosition(at);
        wave->setScale(0.1f);
        wave->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        layer->addChild(wave, 2);
        wave->runAction(CCSequence::create(CCDelayTime::create(0.07f * k),
            CCSpawn::create(CCEaseExponentialOut::create(CCScaleTo::create(0.7f, 9.f + 4.f * k)), CCFadeOut::create(0.7f), nullptr), nullptr));
    }

    uint32_t seed = static_cast<uint32_t>(at.x * 13.f + at.y * 7.f + themeIndex * 101);
    auto rnd = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / 16777216.f;
    };
    // crystal stars: four-pointed, spinning out and fading
    for (int i = 0; i < 22; ++i) {
        auto* star = CCDrawNode::create();
        float size = 4.f + rnd() * 9.f;
        CCPoint pts[8];
        for (int k = 0; k < 8; ++k) {
            float a = 6.2831853f * k / 8.f;
            float r = k % 2 == 0 ? size : size * 0.28f;
            pts[k] = CCPoint(r * std::cos(a), r * std::sin(a));
        }
        ccColor3B tint = rnd() < 0.5f ? c : c2;
        star->drawPolygon(pts, 8, { tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, 0.95f }, 0.6f, { 1.f, 1.f, 1.f, 0.8f });
        star->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        star->setPosition(at);
        layer->addChild(star, 3);
        float ang = rnd() * 6.2831853f;
        float dist = 120.f + rnd() * 340.f;
        CCPoint to = at + CCPoint(std::cos(ang) * dist, std::sin(ang) * dist);
        float time = 0.55f + rnd() * 0.55f;
        star->setScale(0.3f);
        star->runAction(CCSpawn::create(CCEaseExponentialOut::create(CCMoveTo::create(time, to)), CCRotateBy::create(time, (rnd() - 0.5f) * 540.f),
            CCSequence::create(CCScaleTo::create(time * 0.25f, 1.2f), CCSpawn::create(CCScaleTo::create(time * 0.75f, 0.2f), CCFadeOut::create(time * 0.75f), nullptr),
                nullptr), nullptr));
    }
    // sparkles
    for (int i = 0; i < 36; ++i) {
        auto* spark = CCSprite::create("sparkle.png"_spr);
        if (!spark) break;
        spark->setColor(rnd() < 0.6f ? c : ccColor3B { 255, 255, 255 });
        spark->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        spark->setPosition(at);
        spark->setScale(0.1f + rnd() * 0.25f);
        layer->addChild(spark, 4);
        float ang = rnd() * 6.2831853f;
        float dist = 60.f + rnd() * 260.f;
        float time = 0.4f + rnd() * 0.5f;
        spark->runAction(CCSpawn::create(CCEaseSineOut::create(CCMoveBy::create(time, { std::cos(ang) * dist, std::sin(ang) * dist - 30.f })),
            CCFadeOut::create(time), CCRotateBy::create(time, 360.f), nullptr));
    }
    layer->runAction(CCSequence::create(CCDelayTime::create(1.3f), CCRemoveSelf::create(), nullptr));
}

// THE THEME CHANGE (v1.63.0): the new colours spread out of the swatch you pressed. A picture of the screen as it was lies over the menu
// (already built again in the new colours under it) and a circle cut out of it grows from the swatch to the farthest corner, with a soft
// painted ring riding its edge in the new theme's colour. Replaces the burst (a full-screen flash and two huge rings).
namespace {
    // a soft ring (radius RING_R points, a smooth falloff across its width), painted once per colour
    constexpr float RING_R = 400.f;
    CCTexture2D* ringTexture(ccColor3B c) {
        static std::unordered_map<int, CCTexture2D*> rings;
        int key = (c.r << 16) | (c.g << 8) | c.b;
        if (auto it = rings.find(key); it != rings.end()) return it->second;
        float pad = 14.f;
        int N = static_cast<int>(std::ceil((RING_R + pad) * 2.f));
        std::vector<uint8_t> px(static_cast<size_t>(N) * static_cast<size_t>(N) * 4, 0);
        float centre = N / 2.f;
        for (int y = 0; y < N; ++y) {
            for (int x = 0; x < N; ++x) {
                float d = std::hypot(x + 0.5f - centre, y + 0.5f - centre) - RING_R;
                // a bright thin core and a soft halo (more of it inside the circle, where the new colours are)
                float core = std::exp(-(d * d) / (2.f * 1.6f * 1.6f));
                float halo = std::exp(-(d * d) / (2.f * (d < 0.f ? 7.f : 4.f) * (d < 0.f ? 7.f : 4.f))) * 0.45f;
                float a = std::clamp(core * 0.95f + halo, 0.f, 1.f);
                float white = core * 0.55f;
                uint8_t* q = &px[(static_cast<size_t>(y) * static_cast<size_t>(N) + static_cast<size_t>(x)) * 4];
                q[0] = static_cast<uint8_t>(std::clamp(c.r + (255 - c.r) * white, 0.f, 255.f));
                q[1] = static_cast<uint8_t>(std::clamp(c.g + (255 - c.g) * white, 0.f, 255.f));
                q[2] = static_cast<uint8_t>(std::clamp(c.b + (255 - c.b) * white, 0.f, 255.f));
                q[3] = static_cast<uint8_t>(a * 255.f + 0.5f);
            }
        }
        auto* texture = new CCTexture2D();
        if (!texture->initWithData(px.data(), kCCTexture2DPixelFormat_RGBA8888, N, N, CCSize(static_cast<float>(N), static_cast<float>(N)))) {
            texture->release();
            return nullptr;
        }
        texture->setAntiAliasTexParameters();
        rings[key] = texture;
        return texture;
    }
}

CCNode* screenSnapshot() {
    auto* scene = CCDirector::get()->getRunningScene();
    if (!scene) return nullptr;
    auto win = CCDirector::get()->getWinSize();
    auto* rt = CCRenderTexture::create(static_cast<int>(win.width), static_cast<int>(win.height));
    if (!rt) return nullptr;
    rt->begin();
    scene->visit();
    rt->end();
    rt->setPosition({ win.width / 2.f, win.height / 2.f });
    return rt;
}

void themeReveal(CCNode* snapshot, CCPoint from, int themeIndex) {
    auto* scene = CCDirector::get()->getRunningScene();
    if (!scene || !snapshot) return;
    auto win = CCDirector::get()->getWinSize();
    int keep = studio.themeIndex;
    studio.themeIndex = std::clamp(themeIndex, 0, THEME_COUNT - 1);
    ccColor3B accent = themeColor({ 255, 110, 210 });
    studio.themeIndex = keep;

    auto* holder = CCNode::create();
    holder->setID("synca-theme-reveal");
    scene->addChild(holder, 30000);
    // the old picture, with a circle cut out of it (the new menu shows through the circle)
    auto* stencil = CCDrawNode::create();
    std::vector<CCPoint> disc;
    for (int i = 0; i < 96; ++i) {
        float a = 6.2831853f * static_cast<float>(i) / 96.f;
        disc.push_back({ std::cos(a), std::sin(a) });
    }
    stencil->drawPolygon(disc.data(), static_cast<unsigned>(disc.size()), { 1.f, 1.f, 1.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f });
    stencil->setPosition(from);
    stencil->setScale(0.5f);
    auto* clip = CCClippingNode::create(stencil);
    clip->setInverted(true);
    clip->addChild(snapshot);
    holder->addChild(clip, 0);
    // as far as the farthest corner
    float reach = 0.f;
    for (CCPoint corner : { CCPoint(0.f, 0.f), CCPoint(win.width, 0.f), CCPoint(0.f, win.height), CCPoint(win.width, win.height) }) {
        reach = std::max(reach, ccpDistance(from, corner));
    }
    reach += 24.f;
    constexpr float TIME = 0.62f;
    stencil->runAction(CCEaseSineInOut::create(CCScaleTo::create(TIME, reach)));
    if (auto* tex = ringTexture(accent)) {
        auto* ring = CCSprite::createWithTexture(tex);
        float csf = CCDirector::get()->getContentScaleFactor();
        float base = csf;   // the texture is 1 pixel per point: shown at its size in points at scale 1
        ring->setPosition(from);
        ring->setScale(base * 0.5f / RING_R);
        holder->addChild(ring, 1);
        ring->runAction(CCSpawn::create(CCEaseSineInOut::create(CCScaleTo::create(TIME, base * reach / RING_R)),
            CCSequence::create(CCDelayTime::create(TIME * 0.6f), CCFadeOut::create(TIME * 0.4f), nullptr), nullptr));
    }
    holder->runAction(CCSequence::create(CCDelayTime::create(TIME + 0.03f), CCRemoveSelf::create(), nullptr));
}

void clearPaintCache() {
    for (auto& [key, texture] : cache()) {
        if (texture) texture->release();
    }
    cache().clear();
}

}
