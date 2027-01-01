#include "brand.hpp"
#include "cat_dots.hpp"
#include "synca.hpp"
#include "ui_motion.hpp"
#ifdef SYNCA_GD2091
#include <Geode/ui/GeodeUI.hpp>
#endif

using namespace geode::prelude;

namespace synca::brand {

namespace {
    constexpr float TAU = 6.2831853f;
    // seconds since the start, for the travelling gradient (one way round takes 14 s); it stands still with the animations off
    float clock() {
        static auto from = std::chrono::steady_clock::now();
        if (motion::settings.reduced || motion::settings.quality == 0) return 0.f;
        double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count() * motion::settings.speed;
        return static_cast<float>(std::fmod(t, 1400.0));
    }

    ccColor3B turned(ccColor3B c, float degrees) {
        float r = c.r / 255.f, g = c.g / 255.f, b = c.b / 255.f;
        float most = std::max({ r, g, b }), least = std::min({ r, g, b }), d = most - least, h = 0.f;
        if (d < 0.06f) return { static_cast<GLubyte>(c.r * 0.55f), static_cast<GLubyte>(c.g * 0.55f), static_cast<GLubyte>(c.b * 0.55f) };   // (grey: light and dark)
        if (most == r) h = std::fmod((g - b) / d + 6.f, 6.f);
        else if (most == g) h = (b - r) / d + 2.f;
        else h = (r - g) / d + 4.f;
        h = std::fmod(h * 60.f + degrees + 360.f, 360.f) / 60.f;
        float x = d * (1.f - std::abs(std::fmod(h, 2.f) - 1.f));
        float v[6][3] = { { d, x, 0 }, { x, d, 0 }, { 0, d, x }, { 0, x, d }, { x, 0, d }, { d, 0, x } };
        auto const& p = v[std::clamp(static_cast<int>(h), 0, 5)];
        return { static_cast<GLubyte>((p[0] + least) * 255.f), static_cast<GLubyte>((p[1] + least) * 255.f), static_cast<GLubyte>((p[2] + least) * 255.f) };
    }

    struct Tones {
        float a[3], b[3], shift;
        Tones() {
            // the theme's own colour and its neighbour on the colour wheel (magenta: purple, blue: turquoise ...)
            auto two = themeColor({ 255, 78, 196 });
            auto one = turned(two, -46.f);
            // a dark theme's colours are lifted: the name must be readable on everything
            auto put = [](ccColor3B c, float* out) {
                float most = std::max({ c.r, c.g, c.b, static_cast<GLubyte>(1) }), up = most < 215.f ? 215.f / most : 1.f;
                out[0] = std::min(255.f, c.r * up);
                out[1] = std::min(255.f, c.g * up);
                out[2] = std::min(255.f, c.b * up);
                // (pure blue and purple are dark to the eye: a little white in them)
                float seen = 0.3f * out[0] + 0.59f * out[1] + 0.11f * out[2], white = std::clamp((150.f - seen) / 255.f, 0.f, 0.36f);
                for (int i = 0; i < 3; ++i) out[i] += (255.f - out[i]) * white;
            };
            put(one, a);
            put(two, b);
            shift = clock() / 14.f;
        }
        void at(float u, float* rgb) const {
            float k = 0.5f - 0.5f * std::cos((u - shift) * TAU);
            for (int i = 0; i < 3; ++i) rgb[i] = a[i] + (b[i] - a[i]) * k;
        }
    };

    struct Corner {
        float x, y, u, v;
        GLubyte c[4];
    };

    // textured quads with their own colours
    class Glyphs : public CCNodeRGBA {
        Ref<CCTexture2D> m_tex;
        std::vector<Corner> m_v;
        std::vector<CCPoint> m_from;     // the dots' places before they flew together
        float m_w = 0.f, m_h = 0.f, m_t = 0.f, m_wait = 0.f;
        bool m_fly = false, m_light = false;

        void quad(float x0, float y0, float x1, float y1, float u0, float u1) {
            Corner a { x0, y0, u0, 1.f, {} }, b { x1, y0, u1, 1.f, {} }, c { x1, y1, u1, 0.f, {} }, d { x0, y1, u0, 0.f, {} };
            for (auto const& p : { a, b, c, a, c, d }) m_v.push_back(p);
        }

        bool setup(char const* file, float w, float h) {
            if (!CCNodeRGBA::init()) return false;
            m_tex = CCTextureCache::get()->addImage(file, false);
            if (!m_tex) return false;
            m_w = w;
            m_h = h;
            setContentSize({ w, h });
            setAnchorPoint({ 0.5f, 0.5f });
            setCascadeOpacityEnabled(true);
            setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionTextureColor));
            return true;
        }

    public:
        static Glyphs* cat(float height, bool intro, bool light = false) {
            auto* g = new Glyphs();
            float k = height / CAT_H;
            if (!g->setup(light ? "synca-dot-glow.png"_spr : "synca-dot-solid.png"_spr, CAT_W * k, height)) {
                delete g;
                return nullptr;
            }
            g->autorelease();
            float r = height < 80.f ? 2.75f : 1.95f;   // (a small cat needs thicker dots)
            if ((g->m_light = light)) r = 58.f;
            for (auto const& d : CAT) g->quad((d[0] - r) * k, (d[1] - r) * k, (d[0] + r) * k, (d[1] + r) * k, 0.f, 1.f);
            if (intro) {
                g->m_fly = true;
                for (int i = 0; i < CAT_DOTS; ++i) {
                    float a = static_cast<float>(i) * 2.39996f, away = height * (0.7f + 0.5f * std::fmod(static_cast<float>(i) * 0.618f, 1.f));
                    g->m_from.push_back(CCPoint(std::cos(a) * away, std::sin(a) * away));
                }
                g->scheduleUpdate();
            }
            return g;
        }

        static Glyphs* word(float width) {
            auto* g = new Glyphs();
            if (!g->setup("synca-word.png"_spr, width, width)) {
                delete g;
                return nullptr;
            }
            g->autorelease();
            auto size = g->m_tex->getContentSize();
            g->m_h = width * size.height / std::max(1.f, size.width);
            g->setContentSize({ width, g->m_h });
            constexpr int CUTS = 24;
            for (int i = 0; i < CUTS; ++i) {
                float a = static_cast<float>(i) / CUTS, b = static_cast<float>(i + 1) / CUTS;
                g->quad(a * width, 0.f, b * width, g->m_h, a, b);
            }
            return g;
        }

        void update(float dt) override {
            m_t += std::min(dt, 0.05f) * motion::settings.speed;
            if (m_t > 2.2f) {
                m_fly = false;
                unscheduleUpdate();
            }
        }

        void draw() override {
            if (m_v.empty() || !m_tex) return;
            Tones tones;
            float alpha = static_cast<float>(getDisplayedOpacity()) / 255.f;
            // the gradient runs from the top left to the bottom right, a little less than one way round
            float span = 0.62f / std::max(1.f, m_w + m_h * 0.6f);
            static std::vector<Corner> moved;
            auto* use = &m_v;
            if (m_fly) {
                moved = m_v;
                use = &moved;
            }
            for (size_t i = 0; i < use->size(); ++i) {
                auto& p = (*use)[i];
                float rgb[3], a = alpha;
                tones.at((p.x + (m_h - p.y) * 0.6f) * span, rgb);
                if (m_fly && i / 6 < m_from.size()) {
                    float late = 0.5f * std::fmod(static_cast<float>(i / 6) * 0.7549f, 1.f);
                    float k = std::clamp((m_t - late) / 1.4f, 0.f, 1.f), away = std::pow(1.f - k, 3.f);
                    p.x += m_from[i / 6].x * away;
                    p.y += m_from[i / 6].y * away;
                    a *= k;
                }
                for (int j = 0; j < 3; ++j) p.c[j] = static_cast<GLubyte>(rgb[j] * a * (m_light ? 0.13f : 1.f));   // (many dots lie over each other)
                p.c[3] = m_light ? 0 : static_cast<GLubyte>(255.f * a);   // (light is added)
            }
            getShaderProgram()->use();
            getShaderProgram()->setUniformsForBuiltins();
            ccGLBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            ccGLBindTexture2D(m_tex->getName());
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            ccGLEnableVertexAttribs(kCCVertexAttribFlag_PosColorTex);
            auto const* at = reinterpret_cast<char const*>(use->data());
            constexpr GLsizei STEP = sizeof(Corner);
            glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, STEP, at);
            glVertexAttribPointer(kCCVertexAttrib_TexCoords, 2, GL_FLOAT, GL_FALSE, STEP, at + offsetof(Corner, u));
            glVertexAttribPointer(kCCVertexAttrib_Color, 4, GL_UNSIGNED_BYTE, GL_TRUE, STEP, at + offsetof(Corner, c));
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(use->size()));
        }
    };
}

ccColor3B tone(float u) {
    float rgb[3];
    Tones().at(u, rgb);
    return { static_cast<GLubyte>(rgb[0]), static_cast<GLubyte>(rgb[1]), static_cast<GLubyte>(rgb[2]) };
}

CCNode* cat(float height) { return Glyphs::cat(height, false); }
CCNode* catGlow(float height) { return Glyphs::cat(height, false, true); }
CCNode* word(float width) { return Glyphs::word(width); }

CCNode* lockup(float width, bool intro) {
    auto* box = CCNodeRGBA::create();
    box->setCascadeOpacityEnabled(true);
    float high = width * 0.56f;
    box->setContentSize({ width, high });
    box->setAnchorPoint({ 0.5f, 0.5f });
    intro = intro && motion::settings.quality > 0 && !motion::settings.reduced;
    if (auto* c = Glyphs::cat(high * 0.66f, intro)) {
        c->setPosition({ width / 2.f, high * 0.67f });
        box->addChild(c);
    }
    if (auto* w = Glyphs::word(width * 0.72f)) {
        w->setPosition({ width / 2.f, w->getContentSize().height / 2.f });
        box->addChild(w);
        if (intro) {
            w->setOpacity(0);
            w->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.7f)), CCFadeIn::create(motion::dur(0.8f)), nullptr));
        }
    }
    return box;
}

}

#ifdef SYNCA_GD2091
// Geode's own list writes a mod's name in a font without Japanese letters: the name as a picture stands there instead
namespace {
    void nameIn(CCNode* root, float tall) {
        auto* label = root ? root->getChildByIDRecursive("title-label") : nullptr;
        if (!label || !label->getParent() || label->getChildByID("synca-name")) return;
        auto* word = CCSprite::create("fxart-logo.png"_spr);
        if (!word) return;
        auto size = word->getContentSize();
        float k = tall / std::max(1.f, size.height);
        if (auto* text = typeinfo_cast<CCLabelBMFont*>(label)) text->setString("");
        label->setScale(1.f);
        label->setContentSize({ size.width * k, tall });
        word->setID("synca-name");
        word->setScale(k);
        word->setPosition({ size.width * k / 2.f, tall / 2.f });
        label->addChild(word);
        label->getParent()->updateLayout();
    }
}
// HIDE FROM GEODE'S MOD LIST: a small node on the mod's own entry follows the switch every frame. Geode's lists keep a gap for a hidden entry and
// count it in the height (the hole, and the list standing too low under the search bar), so the list is laid out again without it, at the
// scroll position it had. Only the entry on the screen goes: Geode and other mods still see the mod.
namespace {
    struct HideWatch : public CCNode {
        static bool hidden() { return Mod::get()->getSavedValue<bool>("hide-from-modlist", false); }
        static void on(CCNode* item) {
            // (Geode sends the same event for the mod's logo, which stands inside the entry)
            if (!item->getChildByIDRecursive("title-label")) return;
            if (hidden()) item->setVisible(false);   // (before it is drawn once)
            if (item->getChildByID("synca-hide-watch")) return;
            auto* watch = new HideWatch();
            watch->init();
            watch->autorelease();
            watch->setID("synca-hide-watch");
            item->addChild(watch);
            watch->scheduleUpdate();
        }
        static void closeUp(CCNode* list, bool on) {
            if (auto* row = typeinfo_cast<SimpleAxisLayout*>(list->getLayout())) row->ignoreInvisibleChildren(on);
            else if (auto* grid = typeinfo_cast<AxisLayout*>(list->getLayout())) grid->ignoreInvisibleChildren(on);
        }
        static constexpr float AWAY = -9000.f;
        bool m_away = false;
        void update(float) override {
            auto* item = this->getParent();
            auto* list = item ? item->getParent() : nullptr;
            CCNode* view = list ? list->getParent() : nullptr;   // (a clipping node may stand between the two)
            if (view && !typeinfo_cast<ScrollLayer*>(view)) view = view->getParent();
            if (!view || !typeinfo_cast<ScrollLayer*>(view)) return;
            bool hide = hidden();
            // Geode laid the list out again (another view, a search, a page): the entry has a place again
            bool placed = item->getPositionY() > AWAY / 2.f;
            if (hide ? !placed : !m_away) return;
            m_away = hide;
            float tall = view->getContentHeight();
            float down = list->getPositionY() + list->getContentHeight() - tall;   // how far it is scrolled (0 = at the top)
            // Geode makes the entries outside the view invisible: for this one layout all count but ours
            for (auto* child : CCArrayExt<CCNode*>(list->getChildren())) child->setVisible(child != item || !hide);
            closeUp(list, true);
            list->updateLayout();
            closeUp(list, false);
            float missing = tall - list->getContentHeight();
            if (missing > 0.f) {   // a short list stands at the top, as Geode does it
                list->setContentHeight(tall);
                for (auto* child : CCArrayExt<CCNode*>(list->getChildren())) child->setPositionY(child->getPositionY() + missing);
            }
            if (hide) item->setPositionY(AWAY);   // (nothing of it can be pressed)
            float top = tall - list->getContentHeight();
            list->setPositionY(std::clamp(top + down, top, std::max(top, 0.f)));
            if (hide) item->setVisible(false);
        }
    };
}

$on_mod(Loaded) {
    static auto inList = ModItemUIEvent().listen([](CCNode* item, std::string_view id, std::optional<Mod*>) {
        if (id == Mod::get()->getID()) {
            nameIn(item, 24.f);
            HideWatch::on(item);
        }
        return false;
    });
    static auto inPopup = ModPopupUIEvent().listen([](FLAlertLayer* popup, std::string_view id, std::optional<Mod*>) {
        if (id == Mod::get()->getID()) nameIn(popup, 20.f);
        return false;
    });
    (void)inList;
    (void)inPopup;
}
#endif
