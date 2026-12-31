#include "ui_kit.hpp"
#include "brand.hpp"

#include "synca.hpp"
#include "theme_view.hpp"
#include "ui_art.hpp"
#include "ui_motion.hpp"
#include "canvas_core.hpp"
#include "sora_scene.hpp"

#include <Geode/modify/CCMenuItemSpriteExtra.hpp>

#include <memory>
#include <thread>
#include <unordered_map>

using namespace geode::prelude;

// THE MENU KIT (v1.66.0): see ui_kit.hpp.

namespace synca::kit {

namespace {
    // v1.66.4 SPEED: a rectangular SCISSOR (one GL state change) instead of a stencil clipping node (a full extra stencil pass per frame each:
    // with a dozen of them the menu fell to 30-45 FPS)
    class ScissorNode : public CCNode {
    public:
        CCSize m_box;
        static ScissorNode* make(float w, float h) {
            auto* n = new ScissorNode();
            if (!n->init()) {
                delete n;
                return nullptr;
            }
            n->autorelease();
            n->m_box = CCSize(w, h);
            return n;
        }
        void visit() override {
            if (!isVisible()) return;
            CCPoint a = convertToWorldSpace({ 0.f, 0.f }), b = convertToWorldSpace({ m_box.width, m_box.height });
            bool was = glIsEnabled(GL_SCISSOR_TEST);
            GLint prev[4];
            glGetIntegerv(GL_SCISSOR_BOX, prev);
            glEnable(GL_SCISSOR_TEST);
            CCEGLView::sharedOpenGLView()->setScissorInPoints(std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y));
            CCNode::visit();
            if (was) glScissor(prev[0], prev[1], prev[2], prev[3]);
            else glDisable(GL_SCISSOR_TEST);
        }
    };

    constexpr float PI = 3.14159265f;

    CCTexture2D* upload(int w, int h, std::vector<uint8_t> const& px) {
        auto* t = new CCTexture2D();
        if (!t->initWithData(px.data(), kCCTexture2DPixelFormat_RGBA8888, w, h, CCSize(static_cast<float>(w), static_cast<float>(h)))) {
            t->release();
            return nullptr;
        }
        t->setAntiAliasTexParameters();
        return t;   // kept by the caller's cache
    }

    float rnd(float a, float b) {
        static uint32_t s = 0x2545F491u;
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return a + (b - a) * (static_cast<float>(s >> 8) / 16777216.f);
    }

    // the hexagon redesign: the decorations are hexagons; only the blossom themes keep their flowers
    bool blossoms() {
        static constexpr char const* IDS[] = { "sakura-dream", "sakura", "sakura-promise", "floral", "floral-dawn" };
        std::string id = STUDIO_THEMES[std::clamp(studio.themeIndex, 0, THEME_COUNT - 1)].id;
        for (auto const* k : IDS) {
            if (id == k) return true;
        }
        return false;
    }

    CCTexture2D* iconTexture(int which) {
        static std::unordered_map<int, CCTexture2D*> map;
        if (auto it = map.find(which); it != map.end()) return it->second;
        // (128 points wide with every smaller size made from it, so a small icon is as smooth as a big one; white to the last pixel: a
        // transparent edge that is black inside gave the small ones a dark rim)
        constexpr int N = 128;
        art::Canvas c(N, N);
        uiart::paintIcon(c, which);
        auto px = c.rgba8();
        for (size_t i = 0; i < px.size(); i += 4) px[i] = px[i + 1] = px[i + 2] = 255;
        auto* t = upload(N, N, px);
        if (t) {
            t->generateMipmap();
            ccTexParams soft = { GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE };
            t->setTexParameters(&soft);
        }
        map[which] = t;
        return t;
    }

    CCTexture2D* shineTexture() {
        static CCTexture2D* t = nullptr;
        if (t) return t;
        art::Canvas c(64, 128);
        uiart::paintShine(c);
        t = upload(64, 128, c.rgba8());
        return t;
    }

    std::unordered_map<std::string, CCTexture2D*>& outlineCache() {
        static std::unordered_map<std::string, CCTexture2D*> map;
        return map;
    }

    CCTexture2D* outlineTexture(float w, float h, float r, float& scaleOut, float pad) {
        float csf = CCDirector::get()->getContentScaleFactor();
        float s = std::min({ csf, 1600.f / (w + 2.f * pad), 1600.f / (h + 2.f * pad) });
        scaleOut = s;
        bool hexed = canvas_core::isHexed(w, h, false);
        std::string key = fmt::format("hex{:.0f}x{:.0f}r{:.0f}s{:.2f}", w, h, r, s);
        auto& map = outlineCache();
        if (auto it = map.find(key); it != map.end()) return it->second;
        int W = static_cast<int>(std::ceil((w + 2.f * pad) * s)), H = static_cast<int>(std::ceil((h + 2.f * pad) * s));
        art::Canvas c(W, H);
        // a bright thin line with a soft light on both sides, along the hexagon shape of the panel it belongs to
        for (int py = 0; py < H; ++py) {
            float y = (static_cast<float>(H - py) - 0.5f) / s - pad;
            for (int px = 0; px < W; ++px) {
                float x = (static_cast<float>(px) + 0.5f) / s - pad;
                float d = std::abs(canvas_core::shapeDist(x, y, w, h, r, hexed) + 0.6f);
                if (d > pad) continue;
                float a = std::exp(-d / 0.9f) * 0.95f + std::exp(-d / 3.6f) * 0.42f;
                a *= std::clamp((pad - d) / 2.f, 0.f, 1.f);
                c.put(px, py, art::rgb(255, 255, 255), std::min(1.f, a));
            }
        }
        auto* t = upload(W, H, c.rgba8());
        map[key] = t;
        return t;
    }

    // ---- the logo: painted once on a worker from the title font, then kept
    struct LogoArt {
        CCTexture2D* logo = nullptr;
        CCTexture2D* swoosh = nullptr;
        CCTexture2D* emblem = nullptr;
        bool started = false;
        std::vector<std::function<void()>> waiting;
    };
    LogoArt g_logo;

    void requestLogo(std::function<void()> ready) {
        if (g_logo.logo) {
            if (ready) ready();
            return;
        }
        if (ready) g_logo.waiting.push_back(std::move(ready));
        if (g_logo.started) return;
        g_logo.started = true;
        auto file = titleFontFile();
        std::thread([file] {
            constexpr int W = 1100, H = 420;
            auto logoPx = std::make_shared<std::vector<uint8_t>>();
            auto swooshPx = std::make_shared<std::vector<uint8_t>>();
            auto emblemPx = std::make_shared<std::vector<uint8_t>>();
            {
                art::Canvas em(400, 400);
                uiart::paintMark(em);   // Synca's mark, remade in the new style
                *emblemPx = em.rgba8();
            }
            fontgen::Result font;
            std::string error;
            std::vector<std::pair<uint32_t, uint32_t>> ranges = { { 65, 90 } };
            if (!file.empty() && fontgen::render(file, 220, ranges, font, error)) {
                art::Canvas c(W, H);
                uiart::paintLogo(c, font, "NEON", true);   // the crest as its A
                *logoPx = c.rgba8();
            }
            art::Canvas sw(W, H);
            uiart::paintSwoosh(sw);
            *swooshPx = sw.rgba8();
            geode::queueInMainThread([logoPx, swooshPx, emblemPx] {
                if (!g_logo.emblem && !emblemPx->empty()) {
                    g_logo.emblem = upload(400, 400, *emblemPx);
                    if (g_logo.emblem) g_logo.emblem->retain();
                }
                if (!logoPx->empty()) {
                    g_logo.logo = upload(W, H, *logoPx);
                    if (g_logo.logo) g_logo.logo->retain();
                }
                g_logo.swoosh = upload(W, H, *swooshPx);
                if (g_logo.swoosh) g_logo.swoosh->retain();
                if (!g_logo.logo) g_logo.started = false;   // no title font: the fallback label stays; tried again later
                auto list = std::move(g_logo.waiting);
                for (auto& f : list) f();
            });
        }).detach();
    }

    class Twinkle : public CCNode {
        std::vector<CCSprite*> m_s;
        std::vector<float> m_ph;
        float m_t = 0.f;

    public:
        static Twinkle* create(std::vector<CCPoint> const& at) {
            auto* n = new Twinkle();
            if (!n->init()) {
                delete n;
                return nullptr;
            }
            n->autorelease();
            auto* tex = theme::particleTexture(art::SPR_SPARK);
            for (auto const& p : at) {
                if (!tex) break;
                auto* s = CCSprite::createWithTexture(tex);
                s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                s->setPosition(p);
                n->addChild(s);
                n->m_s.push_back(s);
                n->m_ph.push_back(rnd(0.f, 6.28f));
            }
            n->scheduleUpdate();
            return n;
        }
        void update(float dt) override {
            m_t += dt * motion::settings.speed;
            bool on = motion::on(motion::settings.particles);
            for (size_t i = 0; i < m_s.size(); ++i) {
                float a = std::pow(0.5f + 0.5f * std::sin(m_t * 2.2f + m_ph[i]), 3.f);
                m_s[i]->setVisible(on);
                m_s[i]->setOpacity(static_cast<GLubyte>(255.f * a * motion::settings.intensity));
                m_s[i]->setScale(0.25f + 0.25f * a);
                m_s[i]->setRotation(m_t * 40.f + m_ph[i] * 30.f);
            }
        }
    };
    // v1.69.0: the illustrated art (made with the owner's design tools, cut out and kept in the mod's resources as plain files)
    CCTexture2D* fxArtFile(char const* name) {
        // the switches, sliders and the play hexagon take the colour of the theme
        for (char const* own : { "fxart-toggle-on.png", "fxart-toggle-off.png", "fxart-slider-track.png", "fxart-slider-fill.png", "fxart-slider-knob.png", "fxart-play-disc.png" }) {
            if (std::string_view(own) == name) return synca::live::themedArt(name);
        }
        static std::unordered_map<std::string, CCTexture2D*> cache;
        if (auto it = cache.find(name); it != cache.end()) return it->second;
        auto path = synca::compat::resourcesDir() / name;
        std::error_code ec;
        CCTexture2D* t = nullptr;
        if (std::filesystem::exists(path, ec)) {
            t = CCTextureCache::get()->addImage(path.generic_string().c_str(), false);
            if (t) t->retain();   // kept for the whole game (the cache may be purged on a scene change)
        }
        cache[name] = t;
        return t;
    }
    // THE EMBLEM (v1.66.4): the owner's neon sakura hexagon as live layers, all painted on the canvas:
    // a breathing halo, a vertical beam of light, two orbit rings (one behind, one in front) that draw themselves in and sway, the hexagon
    // with its wave and dots (it floats and breathes), sakura flowers that open on two of its corners, sparkles, petals drifting by
    class Emblem : public CCNode {
        float m_s = 100.f, m_t = 0.f;
        CCSprite* m_halo = nullptr;
        CCSprite* m_beam = nullptr;
        CCSprite* m_beamH = nullptr;
        CCNode* m_ringBack = nullptr;
        CCNode* m_ringFront = nullptr;
        CCSprite* m_mark = nullptr;
        CCSprite* m_markGlow = nullptr;
        float m_markScale = 1.f;
        float m_tiltX = 0.f, m_tiltY = 0.f;   // v1.70.2: the 3D tilt toward the cursor (degrees)
        std::vector<CCSprite*> m_petals;
        std::vector<float> m_petalPhase;

    public:
        static Emblem* create(float size, bool intro) {
            auto* e = new Emblem();
            if (!e->init()) {
                delete e;
                return nullptr;
            }
            e->autorelease();
            e->m_s = size;
            e->setContentSize({ size, size });
            e->ignoreAnchorPointForPosition(false);
            e->setAnchorPoint({ 0.5f, 0.5f });
            e->build(intro);
            e->scheduleUpdate();
            return e;
        }

        void build(bool intro) {
            float S = m_s;
            CCPoint c { S / 2.f, S / 2.f };
            auto* orb = theme::particleTexture(art::SPR_ORB);
            if (orb) {
                m_halo = CCSprite::createWithTexture(orb);
                m_halo->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                m_halo->setScale(S * 1.5f / std::max(1.f, m_halo->getContentSize().width));
                m_halo->setPosition(c);
                this->addChild(m_halo, 0);
            }
            if (auto* sh = shineTexture()) {
                m_beam = CCSprite::createWithTexture(sh);
                m_beam->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                m_beam->setScaleX(S * 0.06f / std::max(1.f, m_beam->getContentSize().width));
                m_beam->setScaleY(S * 2.1f / std::max(1.f, m_beam->getContentSize().height));
                m_beam->setPosition(c);
                this->addChild(m_beam, 1);
                m_beamH = CCSprite::createWithTexture(sh);
                m_beamH->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                m_beamH->setRotation(90.f);
                m_beamH->setScaleX(S * 0.04f / std::max(1.f, m_beamH->getContentSize().width));
                m_beamH->setScaleY(S * 1.8f / std::max(1.f, m_beamH->getContentSize().height));
                m_beamH->setPosition(c);
                this->addChild(m_beamH, 1);
            }
            // the orbit rings: the logo's own swoosh, wide and tilted
            // v1.70.1: the owner's emblem picture has its own rings and flowers: the painted ones only without it
            bool ownArt = fxArtFile("fxart-emblem.png") != nullptr;
            auto ring = [&](float width, float rot, bool flip, int z, float delay) -> CCNode* {
                if (!g_logo.swoosh || ownArt) return nullptr;
                auto* s = CCSprite::createWithTexture(g_logo.swoosh);
                s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                auto* timer = CCProgressTimer::create(s);
                timer->setType(kCCProgressTimerTypeRadial);
                timer->setScaleX((flip ? -1.f : 1.f) * width / std::max(1.f, s->getContentSize().width));
                timer->setScaleY(width * 0.8f / std::max(1.f, s->getContentSize().width));
                timer->setRotation(rot);
                timer->setPosition(c);
                timer->setColor(themeColor({ 255, 170, 245 }));
                timer->setPercentage(intro ? 0.f : 100.f);
                this->addChild(timer, z);
                if (intro) timer->runAction(CCSequence::create(CCDelayTime::create(motion::dur(delay)), CCEaseSineInOut::create(CCProgressFromTo::create(motion::dur(1.f), 0.f, 100.f)), nullptr));
                return timer;
            };
            m_ringBack = ring(S * 1.55f, -14.f, false, 2, 0.5f);
            // the hexagon with its wave and dots, and a bloom copy over it
            if (auto* markTex = fxArtFile("fxart-emblem.png") ? fxArtFile("fxart-emblem.png") : g_logo.emblem) {
                m_mark = CCSprite::createWithTexture(markTex);
                m_markScale = S * (ownArt ? 1.25f : 0.86f) / std::max(1.f, m_mark->getContentSize().width);
                m_mark->setPosition(c);
                this->addChild(m_mark, 3);
                m_markGlow = CCSprite::createWithTexture(markTex);
                m_markGlow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                m_markGlow->setPosition(c);
                m_markGlow->setScale(m_markScale * 1.03f);
                m_markGlow->setOpacity(0);
                this->addChild(m_markGlow, 4);
                if (intro) {
                    m_mark->setScale(0.01f);
                    m_mark->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.3f)), CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.6f), m_markScale)), nullptr));
                }
                else m_mark->setScale(m_markScale);
            }
            m_ringFront = ring(S * 1.25f, 168.f, true, 5, 0.8f);
            // sakura on two corners, opening in turn
            struct F {
                float x, y, s, d;
            };
            F flowers[] = { { -0.30f, 0.30f, 0.30f, 0.9f }, { 0.33f, -0.27f, 0.28f, 1.3f }, { -0.42f, 0.14f, 0.13f, 1.6f }, { 0.20f, -0.40f, 0.12f, 1.9f } };
            for (auto const& f : flowers) {
                if (ownArt) break;
                if (auto* fl = flower(S * f.s, motion::dur(f.d), themeColor({ 255, 175, 235 }))) {
                    fl->setPosition(c + CCPoint(S * f.x, S * f.y));
                    this->addChild(fl, 6);
                }
            }
            // sparkles round it
            if (auto* tw = Twinkle::create({ c + CCPoint(-S * 0.36f, S * 0.42f), c + CCPoint(S * 0.42f, S * 0.36f), c + CCPoint(S * 0.47f, -S * 0.05f),
                    c + CCPoint(-S * 0.46f, -S * 0.12f), c + CCPoint(S * 0.05f, S * 0.52f), c + CCPoint(-S * 0.1f, -S * 0.5f) })) {
                tw->setScale(std::max(0.35f, S / 240.f));
                tw->setPosition(c - c * tw->getScale());
                this->addChild(tw, 7);
            }
            // petals drifting by
            auto* petalArt = blossoms() ? fxArtFile("fxart-petal-white.png") : synca::live::hexGem(12.f)->getTexture();
            if (auto* pt = petalArt ? petalArt : theme::particleTexture(art::SPR_PETAL)) {
                for (int i = 0; i < 6; ++i) {
                    auto* p = CCSprite::createWithTexture(pt);
                    p->setColor(themeColor({ 255, 170, 230 }));
                    p->setScale(S * rnd(0.04f, 0.07f) / std::max(1.f, p->getContentSize().width) * 2.f);
                    this->addChild(p, 8);
                    m_petals.push_back(p);
                    m_petalPhase.push_back(rnd(0.f, 1.f));
                }
            }
            if (intro) {
                // a flash as it appears
                if (orb) {
                    auto* flash = CCSprite::createWithTexture(orb);
                    flash->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                    flash->setColor({ 255, 220, 255 });
                    flash->setPosition(c);
                    flash->setScale(0.1f);
                    flash->setOpacity(0);
                    this->addChild(flash, 9);
                    flash->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.35f)),
                        CCSpawn::create(CCSequence::create(CCFadeTo::create(0.1f, 230), CCFadeOut::create(motion::dur(0.6f)), nullptr),
                            CCEaseOut::create(CCScaleTo::create(motion::dur(0.7f), S * 2.f / std::max(1.f, flash->getContentSize().width)), 2.f), nullptr),
                        CCRemoveSelf::create(), nullptr));
                }
            }
        }

        void update(float dt) override {
            m_t += dt * motion::settings.speed;
            bool moving = motion::settings.quality > 0 && !motion::settings.reduced;
            float S = m_s;
            CCPoint c { S / 2.f, S / 2.f };
            float pulse = 0.5f + 0.5f * std::sin(m_t * 1.6f);
            if (m_halo) {
                m_halo->setOpacity(static_cast<GLubyte>((90.f + 70.f * pulse) * motion::settings.intensity));
                m_halo->setColor(motion::on(motion::settings.gradients) ? hueCycle(m_t, 0.f) : themeColor({ 230, 90, 240 }));
            }
            if (m_beam) m_beam->setOpacity(static_cast<GLubyte>((120.f + 100.f * pulse) * motion::settings.intensity));
            if (m_beamH) m_beamH->setOpacity(static_cast<GLubyte>((60.f + 60.f * (1.f - pulse)) * motion::settings.intensity));
            if (moving) {
                if (m_ringBack) m_ringBack->setRotation(-14.f + std::sin(m_t * 0.5f) * 5.f);
                if (m_ringFront) m_ringFront->setRotation(168.f + std::sin(m_t * 0.6f + 1.f) * 5.f);
                if (m_mark && m_mark->numberOfRunningActions() == 0) {
                    // v1.70.2 3D: it stays in place and turns toward the cursor like a card in space (up to 22 degrees), easing smoothly;
                    // the turn squeezes it on that axis, a skew gives the perspective, and the light shifts to the near side
                    CCPoint mouse = geode::cocos::getMousePos();
                    CCPoint mid = this->convertToWorldSpace(c);
                    auto win = CCDirector::get()->getWinSize();
                    float nx = std::clamp((mouse.x - mid.x) / (win.width * 0.5f), -1.f, 1.f);
                    float ny = std::clamp((mouse.y - mid.y) / (win.height * 0.5f), -1.f, 1.f);
                    float k = std::min(1.f, dt * 7.f);
                    m_tiltY += (nx * 22.f - m_tiltY) * k;
                    m_tiltX += (ny * 22.f - m_tiltX) * k;
                    float ry = m_tiltY * 0.0174533f, rx = m_tiltX * 0.0174533f;
                    float breathe = 1.f + 0.015f * std::sin(m_t * 1.3f);
                    m_mark->setScaleX(m_markScale * breathe * (0.82f + 0.18f * std::cos(ry)));
                    m_mark->setScaleY(m_markScale * breathe * (0.82f + 0.18f * std::cos(rx)));
                    m_mark->setSkewX(-m_tiltX * 0.18f * (m_tiltY >= 0.f ? 1.f : -1.f) * std::abs(m_tiltY) / 22.f);
                    m_mark->setSkewY(m_tiltY * 0.22f * m_tiltX / 22.f);
                    m_mark->setRotation(0.f);
                    m_mark->setPosition(c + CCPoint(std::sin(ry) * S * 0.03f, std::sin(m_t * 0.9f) * S * 0.012f + std::sin(rx) * S * 0.03f));
                }
            }
            if (m_markGlow && m_mark) {
                m_markGlow->setPosition(m_mark->getPosition() + CCPoint(std::sin(m_tiltY * 0.0174533f) * S * 0.02f, std::sin(m_tiltX * 0.0174533f) * S * 0.02f));
                m_markGlow->setScaleX(m_mark->getScaleX() * 1.03f);
                m_markGlow->setScaleY(m_mark->getScaleY() * 1.03f);
                m_markGlow->setSkewX(m_mark->getSkewX());
                m_markGlow->setSkewY(m_mark->getSkewY());
                float k = motion::on(motion::settings.bloom) ? (0.25f + 0.35f * pulse) * motion::settings.intensity : 0.f;
                m_markGlow->setOpacity(static_cast<GLubyte>(255.f * k));
                if (motion::on(motion::settings.gradients)) m_markGlow->setColor(hueCycle(m_t, 0.25f));
            }
            // petals: each drifts down-left across the emblem and starts again
            for (size_t i = 0; i < m_petals.size(); ++i) {
                auto* p = m_petals[i];
                p->setVisible(motion::on(motion::settings.particles));
                float u = std::fmod(m_t * 0.12f + m_petalPhase[i], 1.f);
                p->setPosition({ S * (0.95f - u * 1.1f) + std::sin(m_t * 1.5f + i) * S * 0.04f, S * (1.05f - u * 1.1f) });
                p->setRotation(m_t * 60.f + i * 40.f);
                p->setOpacity(static_cast<GLubyte>(220.f * std::sin(u * 3.14159f)));
            }
        }
    };
    class Logo : public CCNode {
        float m_w = 0.f, m_t = 0.f;
        bool m_intro = false;
        CCSprite* m_art = nullptr;
        CCSprite* m_glow = nullptr;
        CCProgressTimer* m_swoosh = nullptr;
        CCLabelBMFont* m_fallback = nullptr;
        CCSprite* m_emblem = nullptr;
        CCSprite* m_emblemGlow = nullptr;
        CCNode* m_emblemNode = nullptr;
        float m_wordH = 0.f, m_emblemSize = 0.f;
        std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

    public:
        static Logo* create(float width, bool intro) {
            auto* l = new Logo();
            if (!l->init()) {
                delete l;
                return nullptr;
            }
            l->autorelease();
            l->m_w = width;
            l->m_intro = intro && motion::settings.quality > 0;
            float h = width * 420.f / 1100.f;
            l->m_wordH = h;
            l->m_emblemSize = width * 0.36f;   // v1.69.1: smaller next to the new wordmark
            l->setContentSize({ width, h + l->m_emblemSize * 0.72f });
            l->ignoreAnchorPointForPosition(false);
            l->setAnchorPoint({ 0.5f, 0.5f });
            // until the painted logo is ready (or without a title font): the name in the title font
            l->m_fallback = synca::trLabel("NEON", synca::fontTitle());
            synca::fitLabel(l->m_fallback, width * 0.7f, h * 0.6f, 3.f, 0.5f);
            l->m_fallback->setColor({ 255, 214, 248 });
            l->m_fallback->setPosition({ width / 2.f, h / 2.f });   // (the word part: the emblem is above it)
            l->addChild(l->m_fallback, 2);
            auto alive = l->m_alive;
            Ref<Logo> self = l;
            requestLogo([alive, self] {
                if (*alive) self->showArt();
            });
            l->scheduleUpdate();
            return l;
        }

        ~Logo() override { *m_alive = false; }

        void showArt() {
            if (m_art || !g_logo.swoosh) return;
            float h = m_wordH;
            // v1.66.4 THE EMBLEM, IN CANVAS: the owner's neon sakura hexagon rebuilt in painted layers that move on their own (no picture)
            if (!m_emblemNode) {
                m_emblemNode = Emblem::create(m_emblemSize, m_intro);
                if (m_emblemNode) {
                    // v1.85.4: the word sits in front of the hexagon's lower half
                    m_emblemNode->setPosition({ m_w / 2.f, h * 0.62f + m_emblemSize * 0.30f });
                    this->addChild(m_emblemNode, 1);
                }
            }            float k = m_w / 1100.f;
            // the swoosh draws itself round (a radial reveal round the ring's middle)
            if (auto* s = CCSprite::createWithTexture(g_logo.swoosh)) {
                s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                m_swoosh = CCProgressTimer::create(s);
                m_swoosh->setType(kCCProgressTimerTypeRadial);
                m_swoosh->setScale(k);
                m_swoosh->setPosition({ m_w / 2.f, h / 2.f });
                m_swoosh->setPercentage(m_intro ? 0.f : 100.f);
                m_swoosh->setColor(themeColor({ 255, 190, 250 }));
                this->addChild(m_swoosh, 1);
                if (m_intro) {
                    m_swoosh->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.35f)),
                        CCEaseSineInOut::create(CCProgressFromTo::create(motion::dur(1.1f), 0.f, 100.f)), nullptr));
                }
            }
            // v1.69.0: the illustrated SYNCA wordmark (the painted one when the file is missing)
            CCTexture2D* word = fxArtFile("fxart-logo.png");
            if (word) k = std::min(m_w * 0.80f / std::max(1.f, word->getContentSize().width), h * 1.1f / std::max(1.f, word->getContentSize().height));
            else word = g_logo.logo;
            if (!word) return;
            m_fallback->setVisible(false);
            m_art = CCSprite::createWithTexture(word);
            m_art->setScale(k);
            m_art->setPosition({ m_w / 2.f, h / 2.f });
            this->addChild(m_art, 6);
            m_art->setCascadeOpacityEnabled(true);
            // v1.85.4: brighter: a steady added copy over the word
            if (auto* boost = CCSprite::createWithTexture(word)) {
                boost->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                boost->setScale(k);
                boost->setPosition({ m_w / 2.f, h / 2.f });
                boost->setOpacity(150);
                m_art->addChild(boost, 1);
                boost->setScale(1.f);
                boost->setPosition({ word->getContentSize().width / 2.f, word->getContentSize().height / 2.f });
            }
            // a second copy, added, breathing: the bloom
            m_glow = CCSprite::createWithTexture(word);
            m_glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            m_glow->setScale(k * 1.02f);
            m_glow->setPosition({ m_w / 2.f, h / 2.f });
            m_glow->setColor(themeColor({ 255, 120, 230 }));
            m_glow->setOpacity(0);
            this->addChild(m_glow, 5);
            if (m_intro) {
                // the word wipes in from the left with a flash, then settles
                m_art->setOpacity(0);
                m_art->setScale(k * 1.12f);
                m_art->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.15f)),
                    CCSpawn::create(CCFadeIn::create(motion::dur(0.45f)), CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.6f), k)), nullptr), nullptr));
                if (auto* flash = CCSprite::createWithTexture(theme::particleTexture(art::SPR_ORB))) {
                    flash->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                    flash->setColor({ 255, 220, 255 });
                    flash->setPosition({ m_w / 2.f, h / 2.f });
                    flash->setScale(0.2f);
                    flash->setOpacity(0);
                    this->addChild(flash, 4);
                    flash->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.2f)),
                        CCSpawn::create(CCSequence::create(CCFadeTo::create(0.1f, 220), CCFadeOut::create(motion::dur(0.7f)), nullptr),
                            CCEaseOut::create(CCScaleTo::create(motion::dur(0.8f), m_w / 60.f), 2.f), nullptr),
                        CCRemoveSelf::create(), nullptr));
                }
                burst(14, motion::dur(0.5f));
            }
            if (motion::on(motion::settings.gradients)) shineEvery(this, m_w * 0.7f, h * 0.5f, h * 0.1f, 5.5f, motion::dur(1.4f));
        }

        // sparkles thrown out of the word
        void burst(int n, float delay) {
            auto* tex = theme::particleTexture(art::SPR_SPARK);
            if (!tex || !motion::on(motion::settings.particles)) return;
            float h = getContentSize().height;
            for (int i = 0; i < n; ++i) {
                auto* s = CCSprite::createWithTexture(tex);
                s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                s->setColor(i % 3 ? themeColor({ 255, 160, 240 }) : ccColor3B { 255, 255, 255 });
                CCPoint from { m_w * rnd(0.25f, 0.75f), h * rnd(0.35f, 0.65f) };
                s->setPosition(from);
                s->setScale(0.f);
                this->addChild(s, 5);
                float a = rnd(0.f, 2.f * PI), d = rnd(40.f, 120.f) * (m_w / 520.f);
                float t = motion::dur(rnd(0.6f, 1.1f));
                s->runAction(CCSequence::create(CCDelayTime::create(delay + rnd(0.f, 0.3f)),
                    CCSpawn::create(CCEaseExponentialOut::create(CCMoveBy::create(t, { std::cos(a) * d, std::sin(a) * d * 0.6f })),
                        CCSequence::create(CCScaleTo::create(t * 0.2f, rnd(0.3f, 0.6f)), CCScaleTo::create(t * 0.8f, 0.f), nullptr),
                        CCRotateBy::create(t, 180.f), nullptr),
                    CCRemoveSelf::create(), nullptr));
            }
        }

        void update(float dt) override {
            m_t += dt * motion::settings.speed;
            if (m_glow) {
                float k = motion::on(motion::settings.bloom) ? (0.35f + 0.25f * std::sin(m_t * 1.6f)) * motion::settings.intensity : 0.f;
                m_glow->setOpacity(static_cast<GLubyte>(255.f * std::clamp(k, 0.f, 1.f)));
            }
            if (m_art && !motion::settings.reduced && motion::settings.quality > 0) {
                // a slow float
                m_art->setPositionY(m_wordH / 2.f + std::sin(m_t * 0.9f) * 2.f);
                if (m_emblem) {
                    m_emblem->setPositionY(m_wordH * 0.80f + m_emblemSize * 0.30f + std::sin(m_t * 0.9f + 0.6f) * 2.5f);
                    m_emblem->setRotation(std::sin(m_t * 0.5f) * 2.f);
                    if (m_emblemGlow) {
                        m_emblemGlow->setPosition(m_emblem->getPosition());
                        m_emblemGlow->setRotation(m_emblem->getRotation());
                        float k = motion::on(motion::settings.bloom) ? (0.25f + 0.25f * std::sin(m_t * 1.8f)) * motion::settings.intensity : 0.f;
                        m_emblemGlow->setOpacity(static_cast<GLubyte>(255.f * k));
                        if (motion::on(motion::settings.gradients)) m_emblemGlow->setColor(hueCycle(m_t, 0.f));
                    }
                }
                if (m_glow) m_glow->setPositionY(m_art->getPositionY());
            }
            // a sparkle now and then
            if (m_art && motion::on(motion::settings.particles) && rnd(0.f, 1.f) < dt * 0.8f) burst(1, 0.f);
        }
    };

    // ---- the flower
    class Flower : public CCNode {
        static constexpr int PETALS = 5;
        CCSprite* m_petals[PETALS] {};
        CCSprite* m_core = nullptr;
        CCSprite* m_glow = nullptr;
        CCSprite* m_bloom = nullptr;   // v1.69.0: the illustrated flower (opens by growing and turning)
        float m_size = 40.f, m_t = 0.f, m_open = 0.f, m_target = 1.f, m_wait = 0.f, m_speed = 1.f, m_phase = 0.f;

    public:
        static Flower* create(float size, float delay, ccColor3B tint) {
            auto* f = new Flower();
            if (!f->init()) {
                delete f;
                return nullptr;
            }
            f->autorelease();
            f->m_size = size;
            f->m_wait = delay;
            f->m_speed = rnd(0.7f, 1.3f);
            f->m_phase = rnd(0.f, 6.28f);
            f->setContentSize({ size, size });
            f->ignoreAnchorPointForPosition(false);
            f->setAnchorPoint({ 0.5f, 0.5f });
            CCPoint c { size / 2.f, size / 2.f };
            if (auto* st = theme::particleTexture(art::SPR_ORB)) {   // v1.66.2: its shadow
                auto* shadow = CCSprite::createWithTexture(st);
                shadow->setColor({ 0, 0, 0 });
                shadow->setOpacity(110);
                shadow->setScale(size * 1.0f / std::max(1.f, shadow->getContentSize().width));
                shadow->setPosition(c + CCPoint(size * 0.08f, -size * 0.12f));
                f->addChild(shadow, -1);
            }
            if (auto* gt = theme::particleTexture(art::SPR_ORB)) {
                f->m_glow = CCSprite::createWithTexture(gt);
                f->m_glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                f->m_glow->setColor(tint);
                f->m_glow->setScale(size * 1.3f / std::max(1.f, f->m_glow->getContentSize().width));
                f->m_glow->setPosition(c);
                f->m_glow->setOpacity(0);
                f->addChild(f->m_glow, 0);
            }
            if (auto* ft = fxArtFile("fxart-flower-white.png")) {
                f->m_bloom = CCSprite::createWithTexture(ft);
                f->m_bloom->setPosition(c);
                // the theme tints it lightly (the art is already pink)
                f->m_bloom->setColor(tint);   // v1.69.2: the theme's colour
                f->addChild(f->m_bloom, 1);
            }
            auto* pt = f->m_bloom ? nullptr : theme::particleTexture(art::SPR_PETAL);
            for (int i = 0; i < PETALS && pt; ++i) {
                auto* p = CCSprite::createWithTexture(pt);
                p->setAnchorPoint({ 0.5f, 0.05f });   // its base at the middle of the flower
                p->setPosition(c);
                p->setColor(i % 2 ? tint : ccColor3B { static_cast<GLubyte>(std::min(255, tint.r + 20)), static_cast<GLubyte>(std::min(255, tint.g + 30)),
                                                       static_cast<GLubyte>(std::min(255, tint.b + 20)) });
                f->addChild(p, 1);
                f->m_petals[i] = p;
            }
            if (auto* ct = f->m_bloom ? nullptr : theme::particleTexture(art::SPR_FIREFLY)) {
                f->m_core = CCSprite::createWithTexture(ct);
                f->m_core->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                f->m_core->setColor({ 255, 240, 180 });
                f->m_core->setScale(size * 0.5f / std::max(1.f, f->m_core->getContentSize().width));
                f->m_core->setPosition(c);
                f->addChild(f->m_core, 2);
            }
            f->m_open = 0.f;
            f->apply();
            f->scheduleUpdate();
            return f;
        }

        void apply() {
            float o = m_open;
            float e = o * o * (3.f - 2.f * o);
            for (int i = 0; i < PETALS; ++i) {
                auto* p = m_petals[i];
                if (!p) continue;
                float base = 360.f * i / PETALS;
                float tw = p->getContentSize().width;
                float len = m_size * 0.5f / std::max(1.f, p->getContentSize().height);
                p->setRotation(base + (1.f - e) * 40.f);
                p->setScaleY(len * (0.25f + 0.75f * e));
                p->setScaleX(m_size * 0.42f / std::max(1.f, tw) * (0.35f + 0.65f * e));
                p->setOpacity(static_cast<GLubyte>(255.f * std::min(1.f, 0.25f + e)));
            }
            if (m_core) m_core->setOpacity(static_cast<GLubyte>(255.f * e));
            if (m_bloom) {
                m_bloom->setScale(m_size * 1.15f / std::max(1.f, m_bloom->getContentSize().width) * (0.25f + 0.75f * e));
                m_bloom->setRotation((1.f - e) * 70.f);
                m_bloom->setOpacity(static_cast<GLubyte>(255.f * std::min(1.f, 0.2f + e)));
            }
            if (m_glow) m_glow->setOpacity(static_cast<GLubyte>(110.f * e * motion::settings.intensity));
        }

        void update(float dt) override {
            if (!motion::on(motion::settings.sakura)) {
                if (m_open != 1.f) {
                    m_open = 1.f;
                    apply();
                }
                return;
            }
            dt *= motion::settings.speed * m_speed;
            m_t += dt;
            if (m_wait > 0.f) {
                m_wait -= dt;
                return;
            }
            // open over ~1.2 s, stay 6..12 s, close half way, open again
            float rate = dt / (m_target > m_open ? 1.2f : 1.6f);
            m_open = m_target > m_open ? std::min(m_target, m_open + rate) : std::max(m_target, m_open - rate);
            if (m_open == m_target) {
                if (m_target >= 1.f) {
                    m_wait = rnd(6.f, 12.f);
                    m_target = 0.15f;
                }
                else {
                    m_wait = rnd(0.4f, 1.2f);
                    m_target = 1.f;
                }
            }
            apply();
            if (!motion::settings.reduced) this->setRotation(std::sin(m_t * 0.5f + m_phase) * 8.f + m_t * 4.f);
        }
    };

    // ---- the light running round a box
    class OutlineLight : public CCNode {
        static constexpr int TRAIL = 7;
        CCSprite* m_dots[TRAIL] {};
        float m_w = 0, m_h = 0, m_r = 0, m_lap = 6.f, m_s = 0.f;

    public:
        static OutlineLight* create(float w, float h, float r, ccColor3B color, float lap, float startAt) {
            auto* o = new OutlineLight();
            if (!o->init()) {
                delete o;
                return nullptr;
            }
            o->autorelease();
            o->m_w = w;
            o->m_h = h;
            o->m_r = std::min(r, std::min(w, h) * 0.5f);
            o->m_lap = lap;
            o->m_s = startAt;
            auto* tex = theme::particleTexture(art::SPR_FIREFLY);
            for (int i = 0; i < TRAIL && tex; ++i) {
                auto* d = CCSprite::createWithTexture(tex);
                d->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                d->setColor(i == 0 ? ccColor3B { 255, 255, 255 } : color);
                float k = (1.f - i / static_cast<float>(TRAIL));
                d->setScale((i == 0 ? 0.55f : 0.45f * k + 0.1f));
                d->setOpacity(static_cast<GLubyte>(230.f * k));
                o->addChild(d);
                o->m_dots[i] = d;
            }
            o->scheduleUpdate();
            return o;
        }

        float perimeter() const { return 2.f * (m_w + m_h) - 8.f * m_r + 2.f * PI * m_r; }

        // the point at distance s along the outline (clockwise from the top left straight)
        CCPoint at(float s) const {
            float L = perimeter();
            s = std::fmod(s, L);
            if (s < 0.f) s += L;
            float top = m_w - 2.f * m_r, side = m_h - 2.f * m_r, arc = PI * m_r * 0.5f;
            float segs[8] = { top, arc, side, arc, top, arc, side, arc };
            int k = 0;
            while (k < 7 && s > segs[k]) {
                s -= segs[k];
                ++k;
            }
            float u = segs[k] > 0.f ? s / segs[k] : 0.f;
            // the cut corners (top left, bottom right) are straight, the two others go round their point
            auto corner = [&](float cx, float cy, float a0) {
                float a1 = a0 - PI * 0.5f;
                CCPoint p0(cx + std::cos(a0) * m_r, cy + std::sin(a0) * m_r), p1(cx + std::cos(a1) * m_r, cy + std::sin(a1) * m_r);
                if (k == 3 || k == 7) return p0 + (p1 - p0) * u;
                CCPoint tip(k == 1 ? m_w : 0.f, k == 1 ? m_h : 0.f);
                return u < 0.5f ? p0 + (tip - p0) * (u * 2.f) : tip + (p1 - tip) * (u * 2.f - 1.f);
            };
            switch (k) {
                case 0: return { m_r + u * top, m_h };
                case 1: return corner(m_w - m_r, m_h - m_r, PI * 0.5f);
                case 2: return { m_w, m_h - m_r - u * side };
                case 3: return CCPoint(m_w, m_r) + (CCPoint(m_w - m_r, 0.f) - CCPoint(m_w, m_r)) * u;
                case 4: return { m_w - m_r - u * top, 0.f };
                case 5: return corner(m_r, m_r, -PI * 0.5f);
                case 6: return { 0.f, m_r + u * side };
                default: return CCPoint(0.f, m_h - m_r) + (CCPoint(m_r, m_h) - CCPoint(0.f, m_h - m_r)) * u;
            }
        }

        void update(float dt) override {
            bool show = motion::on(motion::settings.outlines);
            this->setVisible(show);
            if (!show) return;
            float L = perimeter();
            m_s += dt * motion::settings.speed * L / std::max(1.f, m_lap);
            for (int i = 0; i < TRAIL; ++i) {
                if (!m_dots[i]) continue;
                m_dots[i]->setPosition(at(m_s - i * 7.f));
                float k = 1.f - i / static_cast<float>(TRAIL);
                m_dots[i]->setOpacity(static_cast<GLubyte>(230.f * k * motion::settings.intensity));
                if (i > 0 && motion::on(motion::settings.gradients)) m_dots[i]->setColor(hueCycle(m_s / std::max(1.f, L) * m_lap, i * 0.04f));
            }
        }
    };
}

std::filesystem::path titleFontFile() {
    auto name = Mod::get()->getSavedValue<std::string>("font-title", "Bizantheum.otf");
    if (name.empty()) return {};
    auto path = synca::fontsFolder() / name;
    std::error_code ec;
    return std::filesystem::exists(path, ec) ? path : std::filesystem::path();
}

namespace {
    // the ship keeps its own colours whatever the menu tints its icons with
    class ShipIcon : public CCSprite {
    public:
        void setColor(ccColor3B const&) override {}
        void setOpacity(GLubyte opacity) override {
            CCSprite::setOpacity(opacity);
            for (auto* seat : CCArrayExt<CCNode*>(this->getChildren())) for (auto* icon : CCArrayExt<CCNode*>(seat->getChildren())) {
                if (auto* rgba = typeinfo_cast<CCSprite*>(icon)) {
                    rgba->setCascadeOpacityEnabled(true);
                    rgba->setOpacity(opacity);
                }
            }
        }
        static ShipIcon* create(float size) {
            auto* s = new ShipIcon();
            if (!s->init()) {
                delete s;
                return nullptr;
            }
            s->autorelease();
            s->setContentSize({ size, size });
            auto* ship = synca::shipIconNode();
            ship->setScale(size / 34.f);
            ship->setPosition({ size / 2.f, size / 2.f });
            s->addChild(ship);
            return s;
        }
    };
}

CCSprite* icon(int which, float size, ccColor3B color) {
    if (which == uiart::IC_FLY) if (auto* ship = ShipIcon::create(size * 1.25f)) return ship;   // (the drawn ship did not look like the game's)
    auto* t = iconTexture(which);
    if (!t) return CCSprite::create();
    auto* s = CCSprite::createWithTexture(t);
    s->setScale(size / std::max(1.f, s->getContentSize().width));
    s->setColor(color);
    return s;
}

CCNode* logo(float width, bool intro) {
    return synca::brand::lockup(width, intro);
}

namespace {
    CCTexture2D* paintedOnce(int which, int w, int h) {
        static std::unordered_map<int, CCTexture2D*> map;
        if (auto it = map.find(which); it != map.end()) return it->second;
        art::Canvas c(w, h);
        if (which == 0) uiart::paintBranch(c);
        else uiart::paintLightStreak(c);
        auto* t = upload(w, h, c.rgba8());
        map[which] = t;
        return t;
    }

    class Branch : public CCNode {
        float m_t = 0.f, m_phase = 0.f;
        CCNode* m_twig = nullptr;

    public:
        static Branch* create(float width, float delay, bool flip) {
            auto* b = new Branch();
            if (!b->init()) {
                delete b;
                return nullptr;
            }
            b->autorelease();
            b->m_phase = rnd(0.f, 6.28f);
            // v1.69.0: the illustrated blossom branch (blossoms painted on it); the painted twig when the file is missing
            auto* art = fxArtFile("fxart-branch-white.png");   // v1.69.2: white, tinted by the theme
            auto* tex = art ? art : paintedOnce(0, 320, 200);
            float h = art ? width * art->getContentSize().height / std::max(1.f, art->getContentSize().width) : width * 200.f / 320.f;
            b->setContentSize({ width, h });
            // the twig rotates round its base (its lower left corner)
            b->m_twig = CCNode::create();
            b->m_twig->setContentSize({ width, h });
            b->m_twig->setAnchorPoint({ 0.02f, 0.05f });
            b->m_twig->ignoreAnchorPointForPosition(false);
            b->m_twig->setPosition({ width * 0.02f, h * 0.05f });
            b->addChild(b->m_twig);
            if (tex) {
                auto* shadow = CCSprite::createWithTexture(tex);   // v1.66.2: its shadow
                shadow->setScale(width / std::max(1.f, shadow->getContentSize().width));
                shadow->setPosition({ width / 2.f + width * 0.03f, h / 2.f - width * 0.04f });
                shadow->setColor({ 0, 0, 0 });
                shadow->setOpacity(120);
                b->m_twig->addChild(shadow, -1);
                auto* s = CCSprite::createWithTexture(tex);
                s->setScale(width / std::max(1.f, s->getContentSize().width));
                s->setPosition({ width / 2.f, h / 2.f });
                s->setColor(art ? themeColor({ 255, 170, 225 }) : themeColor({ 255, 200, 255 }));
                b->m_twig->addChild(s, 0);
            }
            // flowers at the twig ends (painted coordinates from the top left), opening one after another
            struct P {
                float x, y, s;
            };
            P tips[3] = { { 0.62f, 0.22f, 0.30f }, { 0.88f, 0.48f, 0.24f }, { 0.33f, 0.42f, 0.20f } };
            if (art) {   // the illustrated branch has its blossoms: two bigger flowers open on it (the tip, the middle)
                tips[0] = { 0.94f, 0.06f, 0.16f };
                tips[1] = { 0.55f, 0.36f, 0.14f };
            }
            for (int i = 0; i < (art ? 2 : 3); ++i) {
                if (auto* fl = flower(width * tips[i].s, delay + 0.5f * i, themeColor({ 255, 160, 228 }))) {
                    fl->setPosition({ width * tips[i].x, h * (1.f - tips[i].y) });
                    b->m_twig->addChild(fl, 1);
                }
            }
            if (flip) b->setScaleX(-1.f);
            b->scheduleUpdate();
            return b;
        }

        void update(float dt) override {
            if (!motion::on(motion::settings.sakura) || motion::settings.reduced) return;
            m_t += dt * motion::settings.speed;
            // a breeze: a slow sway with a quicker flutter on top
            m_twig->setRotation(std::sin(m_t * 0.7f + m_phase) * 3.5f + std::sin(m_t * 2.3f + m_phase * 2.f) * 0.8f);
        }
    };

    class Streak : public CCNode {
        CCSprite* m_s = nullptr;
        float m_t = 0.f;

    public:
        static Streak* create(float w, float h) {
            auto* n = new Streak();
            if (!n->init()) {
                delete n;
                return nullptr;
            }
            n->autorelease();
            n->setContentSize({ w, h });
            n->ignoreAnchorPointForPosition(false);
            n->setAnchorPoint({ 0.5f, 0.5f });
            if (auto* tex = fxArtFile("fxart-streak.png") ? fxArtFile("fxart-streak.png") : paintedOnce(1, 1000, 160)) {
                n->m_s = CCSprite::createWithTexture(tex);
                n->m_s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                n->m_s->setScaleX(w / std::max(1.f, n->m_s->getContentSize().width));
                n->m_s->setScaleY(h / std::max(1.f, n->m_s->getContentSize().height));
                n->m_s->setPosition({ w / 2.f, h / 2.f });
                n->m_s->setColor(themeColor({ 255, 190, 250 }));
                n->addChild(n->m_s);
            }
            shineEvery(n, w, h, h * 0.3f, 4.f, 0.6f);
            n->scheduleUpdate();
            return n;
        }

        void update(float dt) override {
            if (!m_s) return;
            m_t += dt * motion::settings.speed;
            float k = motion::on(motion::settings.gradients) ? 0.75f + 0.25f * std::sin(m_t * 1.2f) : 0.8f;
            m_s->setOpacity(static_cast<GLubyte>(255.f * k * motion::settings.intensity));
            if (motion::on(motion::settings.gradients)) m_s->setColor(hueCycle(m_t, 0.f));
            if (!motion::settings.reduced) m_s->setPositionX(getContentSize().width / 2.f + std::sin(m_t * 0.35f) * 18.f);
        }
    };
}

CCTexture2D* fxArt(char const* name) {
    return fxArtFile(name);
}

namespace {
    class PetalRain : public CCNode {
        struct P {
            CCSprite* s;
            float x, y, vx, vy, spin, phase, size;
        };
        std::vector<P> m_p;
        float m_w = 0.f, m_h = 0.f, m_t = 0.f;

        void respawn(P& p, bool anywhere) {
            p.size = rnd(9.f, 17.f);
            p.x = rnd(-0.1f, 1.1f) * m_w;
            p.y = anywhere ? rnd(0.f, 1.f) * m_h : m_h + rnd(10.f, 60.f);
            p.vx = rnd(-26.f, -8.f);
            p.vy = rnd(-34.f, -18.f);
            p.spin = rnd(-90.f, 90.f);
            p.phase = rnd(0.f, 6.28f);
            p.s->setScale(p.size / std::max(1.f, p.s->getContentSize().width));
            p.s->setColor(themeColor(rnd(0.f, 1.f) < 0.5f ? ccColor3B { 255, 178, 222 } : ccColor3B { 255, 214, 238 }));
        }

    public:
        static PetalRain* create(float w, float h, int count) {
            auto* r = new PetalRain();
            if (!r->init()) {
                delete r;
                return nullptr;
            }
            r->autorelease();
            r->m_w = w;
            r->m_h = h;
            r->setContentSize({ w, h });
            auto* tex = blossoms() ? fxArtFile("fxart-petal-white.png") : synca::live::hexGem(12.f)->getTexture();
            if (!tex) tex = theme::particleTexture(art::SPR_PETAL);
            for (int i = 0; i < count && tex; ++i) {
                P p { CCSprite::createWithTexture(tex) };
                r->addChild(p.s);
                r->respawn(p, true);
                r->m_p.push_back(p);
            }
            r->scheduleUpdate();
            return r;
        }

        void update(float dt) override {
            bool on = motion::on(motion::settings.particles) && motion::on(motion::settings.sakura);
            this->setVisible(on);
            if (!on) return;
            dt *= motion::settings.speed;
            m_t += dt;
            for (auto& p : m_p) {
                p.x += (p.vx + std::sin(m_t * 1.3f + p.phase) * 14.f) * dt;
                p.y += p.vy * dt;
                if (p.y < -20.f || p.x < -40.f) respawn(p, false);
                p.s->setPosition({ p.x, p.y });
                p.s->setRotation(p.phase * 57.f + m_t * p.spin);
                // a petal turning over: its width breathes
                float base = p.size / std::max(1.f, p.s->getContentSize().width);
                p.s->setScaleX(base * (0.35f + 0.65f * std::abs(std::cos(p.phase + m_t * 1.9f))));
                float edge = std::min(1.f, std::min(p.y / 60.f, (m_h - p.y) / 60.f + 1.f));
                p.s->setOpacity(static_cast<GLubyte>(std::clamp(edge, 0.f, 1.f) * 210.f * motion::settings.intensity));
            }
        }
    };
}

CCNode* petalRain(float w, float h, int count) {
    return PetalRain::create(w, h, count);
}

CCNode* blossomBranch(float width, float delay, bool flip) {
    if (!blossoms()) return nullptr;   // the hexagon themes hang nothing over their panels
    return Branch::create(width, delay, flip);
}

CCNode* lightStreak(float width, float height) {
    return Streak::create(width, height);
}

CCNode* flower(float size, float delay, ccColor3B tint) {
    if (!blossoms()) {
        (void)tint;
        auto* holder = CCNode::create();
        holder->setContentSize({ size, size });
        holder->ignoreAnchorPointForPosition(false);
        holder->setAnchorPoint({ 0.5f, 0.5f });
        if (auto* c = synca::live::hexCluster(size * 0.66f, delay)) {
            c->setPosition({ size / 2.f, size / 2.f });
            holder->addChild(c);
        }
        return holder;
    }
    return Flower::create(size, delay, tint);
}

void outlineLight(CCNode* parent, float w, float h, float r, ccColor3B color, float secondsPerLap, float startAt) {
    if (!parent) return;
    if (auto* o = OutlineLight::create(w, h, r, color, secondsPerLap, startAt)) parent->addChild(o, 50);
}

void revealBorder(CCNode* parent, CCPoint at, float w, float h, float r, float delay, ccColor3B color) {
    if (!parent || !motion::on(motion::settings.transitions)) return;
    float s = 1.f;
    constexpr float PAD = 10.f;
    auto* tex = outlineTexture(w, h, r, s, PAD);
    if (!tex) return;
    float csf = CCDirector::get()->getContentScaleFactor();
    auto* sprite = CCSprite::createWithTexture(tex);
    sprite->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
    auto* timer = CCProgressTimer::create(sprite);
    timer->setType(kCCProgressTimerTypeRadial);
    timer->setScale(csf / s);
    timer->setColor(color);
    timer->setPosition(at);
    timer->setPercentage(0.f);
    timer->setOpacity(static_cast<GLubyte>(230.f * motion::settings.intensity));
    parent->addChild(timer, 60);
    float d = motion::dur(motion::settings.reduced ? 0.3f : 0.75f);
    timer->runAction(CCSequence::create(CCDelayTime::create(delay), CCEaseSineInOut::create(CCProgressFromTo::create(d, 0.f, 100.f)),
        CCFadeOut::create(motion::dur(0.7f)), CCRemoveSelf::create(), nullptr));
}

ccColor3B hueCycle(float t, float offset) {
    // pink (330) -> violet (280) -> blue (220) -> violet -> pink, slowly; then through the theme
    float u = std::fmod(t * 0.06f + offset, 1.f);
    float tri = u < 0.5f ? u * 2.f : 2.f - u * 2.f;
    float h = 330.f - tri * 110.f;
    float s = 0.55f, v = 1.f;
    float c = v * s, x = c * (1.f - std::abs(std::fmod(h / 60.f, 2.f) - 1.f)), m = v - c;
    float r = 0, g = 0, b = 0;
    int sector = static_cast<int>(h / 60.f) % 6;
    switch (sector) {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }
    return themeColor({ static_cast<GLubyte>((r + m) * 255.f), static_cast<GLubyte>((g + m) * 255.f), static_cast<GLubyte>((b + m) * 255.f) });
}

namespace {
    class EdgeGlow : public CCNode {
        CCSprite* m_s = nullptr;
        float m_t = 0.f, m_phase = 0.f;

    public:
        static EdgeGlow* create(float w, float h, float r, float phase) {
            auto* e = new EdgeGlow();
            if (!e->init()) {
                delete e;
                return nullptr;
            }
            e->autorelease();
            e->m_phase = phase;
            float s = 1.f;
            if (auto* tex = outlineTexture(w, h, r, s, 10.f)) {
                e->m_s = CCSprite::createWithTexture(tex);
                e->m_s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                e->m_s->setScale(CCDirector::get()->getContentScaleFactor() / s);
                e->addChild(e->m_s);
            }
            e->scheduleUpdate();
            return e;
        }
        void update(float dt) override {
            if (!m_s) return;
            bool on = motion::on(motion::settings.bloom);
            m_s->setVisible(on);
            if (!on) return;
            m_t += dt * motion::settings.speed;
            float k = (0.32f + 0.18f * std::sin(m_t * 1.3f + m_phase)) * motion::settings.intensity;
            m_s->setOpacity(static_cast<GLubyte>(255.f * k));
            m_s->setColor(motion::on(motion::settings.gradients) ? hueCycle(m_t, m_phase * 0.1f) : themeColor({ 230, 140, 255 }));
        }
    };

    class Sheen : public CCNode {
        CCSprite* m_a = nullptr;
        CCSprite* m_b = nullptr;
        float m_w = 0, m_h = 0, m_t = 0;

    public:
        static Sheen* create(float w, float h) {
            auto* n = new Sheen();
            if (!n->init()) {
                delete n;
                return nullptr;
            }
            n->autorelease();
            n->m_w = w;
            n->m_h = h;
            n->m_t = rnd(0.f, 30.f);
            auto* tex = theme::particleTexture(art::SPR_ORB);
            for (auto** s : { &n->m_a, &n->m_b }) {
                if (!tex) break;
                *s = CCSprite::createWithTexture(tex);
                (*s)->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                (*s)->setScale(std::min(w, h) * 0.9f / std::max(1.f, (*s)->getContentSize().width));
                n->addChild(*s);
            }
            n->scheduleUpdate();
            return n;
        }
        void update(float dt) override {
            bool on = motion::on(motion::settings.gradients);
            this->setVisible(on);
            if (!on) return;
            m_t += dt * motion::settings.speed;
            if (m_a) {
                float mw = std::max(0.f, m_w * 0.5f - std::min(m_w, m_h) * 0.3f), mh = std::max(0.f, m_h * 0.5f - std::min(m_w, m_h) * 0.3f);
                m_a->setPosition({ m_w * 0.5f + mw * std::sin(m_t * 0.11f), m_h * 0.5f + mh * std::sin(m_t * 0.07f + 1.f) });
                m_a->setColor(hueCycle(m_t, 0.f));
                m_a->setOpacity(static_cast<GLubyte>(46.f * motion::settings.intensity));
            }
            if (m_b) {
                float mw = std::max(0.f, m_w * 0.5f - std::min(m_w, m_h) * 0.3f), mh = std::max(0.f, m_h * 0.5f - std::min(m_w, m_h) * 0.3f);
                m_b->setPosition({ m_w * 0.5f + mw * std::sin(m_t * 0.09f + 2.f), m_h * 0.5f + mh * std::sin(m_t * 0.13f + 4.f) });
                m_b->setColor(hueCycle(m_t, 0.5f));
                m_b->setOpacity(static_cast<GLubyte>(36.f * motion::settings.intensity));
            }
        }
    };


}

void edgeGlow(CCNode* parent, CCPoint at, float w, float h, float r, float phase) {
    if (!parent) return;
    if (auto* e = EdgeGlow::create(w, h, r, phase)) {
        e->setPosition(at);
        parent->addChild(e, -1);
    }
}

void liquidSheen(CCNode* parent, float w, float h, float r) {
    (void)r;
    if (!parent) return;
    if (auto* s = Sheen::create(w, h)) parent->addChild(s, 1);
}

CCNode* glowCorner(float size, bool flip, float delay) {
    auto* root = CCNode::create();
    root->setContentSize({ size, size * 0.6f });
    // two curved streaks of light rising to the corner
    for (int i = 0; i < 2; ++i) {
        if (auto* s = lightStreak(size * (1.f - i * 0.25f), size * 0.18f)) {
            s->setPosition({ size * 0.5f, size * (0.12f + i * 0.1f) });
            s->setRotation(-14.f - i * 10.f);
            root->addChild(s, 0);
        }
    }
    if (auto* tw = Twinkle::create({ { size * 0.2f, size * 0.1f }, { size * 0.45f, size * 0.22f }, { size * 0.7f, size * 0.3f }, { size * 0.85f, size * 0.12f },
            { size * 0.6f, size * 0.42f } })) {
        root->addChild(tw, 2);
    }
    if (auto* fl = flower(size * 0.28f, delay, themeColor({ 255, 175, 235 }))) {
        fl->setPosition({ size * 0.78f, size * 0.22f });
        root->addChild(fl, 3);
        if (auto* gt = theme::particleTexture(art::SPR_ORB)) {
            auto* halo = CCSprite::createWithTexture(gt);
            halo->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            halo->setColor(themeColor({ 255, 150, 240 }));
            halo->setOpacity(150);
            halo->setScale(size * 0.7f / std::max(1.f, halo->getContentSize().width));
            halo->setPosition(fl->getPosition());
            root->addChild(halo, 1);
        }
    }
    if (flip) root->setScaleX(-1.f);
    return root;
}

void glint(CCNode* parent, CCPoint at, float size) {
    if (!parent) return;
    if (auto* gt = theme::particleTexture(art::SPR_ORB)) {
        auto* halo = CCSprite::createWithTexture(gt);
        halo->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        halo->setColor(themeColor({ 255, 150, 245 }));
        halo->setScale(size * 1.4f / std::max(1.f, halo->getContentSize().width));
        halo->setPosition(at);
        halo->setOpacity(60);
        parent->addChild(halo, 30);
        float d = rnd(1.4f, 2.4f);
        halo->runAction(CCRepeatForever::create(CCSequence::create(CCEaseSineInOut::create(CCFadeTo::create(d, 150)), CCEaseSineInOut::create(CCFadeTo::create(d, 50)), nullptr)));
    }
    if (auto* tw = Twinkle::create({ at, at + CCPoint(size * 0.35f, size * 0.25f) })) {
        tw->setScale(std::max(0.5f, size / 30.f));
        tw->setPosition(at - at * tw->getScale());   // the sparkles stay at their points when scaled
        parent->addChild(tw, 31);
    }
}

namespace {
    // a white rounded box whose opacity fades from the left (1) to the right (0), painted once per size
    CCTexture2D* rampTexture(float w, float h, float r) {
        static std::unordered_map<std::string, CCTexture2D*> map;
        float s = std::min(2.f, 512.f / std::max(w, h));
        int W = std::max(4, static_cast<int>(w * s)), H = std::max(4, static_cast<int>(h * s));
        std::string key = fmt::format("{}x{}r{:.0f}", W, H, r);
        if (auto it = map.find(key); it != map.end()) return it->second;
        art::Canvas c(W, H);
        float rr = r * s;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float qx = std::abs(x + 0.5f - W * 0.5f) - (W * 0.5f - rr), qy = std::abs(y + 0.5f - H * 0.5f) - (H * 0.5f - rr);
                float d = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - rr;
                float cover = std::clamp(0.5f - d, 0.f, 1.f);
                if (cover <= 0.f) continue;
                float u = (x + 0.5f) / W;
                c.put(x, y, art::rgb(255, 255, 255), cover * (1.f - u * u * (3.f - 2.f * u)));
            }
        auto* t = upload(W, H, c.rgba8());
        map[key] = t;
        return t;
    }

    class Glaze : public CCNode {
        CCSprite* m_a = nullptr;
        CCSprite* m_b = nullptr;
        float m_t = 0.f, m_offset = 0.f;
        GLubyte m_alpha = 70;

    public:
        static Glaze* create(float w, float h, float r, GLubyte alpha) {
            auto* n = new Glaze();
            if (!n->init()) {
                delete n;
                return nullptr;
            }
            n->autorelease();
            n->m_alpha = alpha;
            n->m_offset = rnd(0.f, 1.f);
            if (auto* tex = rampTexture(w, h, r)) {
                n->m_a = CCSprite::createWithTexture(tex);
                n->m_b = CCSprite::createWithTexture(tex);
                for (auto* s : { n->m_a, n->m_b }) {
                    s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
                    s->setScaleX(w / std::max(1.f, s->getContentSize().width));
                    s->setScaleY(h / std::max(1.f, s->getContentSize().height));
                    s->setPosition({ w / 2.f, h / 2.f });
                    n->addChild(s);
                }
                n->m_b->setScaleX(-n->m_b->getScaleX());   // the other hue from the right
            }
            n->scheduleUpdate();
            return n;
        }
        void update(float dt) override {
            if (!m_a) return;
            bool on = motion::on(motion::settings.gradients);
            this->setVisible(on);
            if (!on) return;
            m_t += dt * motion::settings.speed;
            GLubyte k = static_cast<GLubyte>(m_alpha * motion::settings.intensity);
            m_a->setColor(hueCycle(m_t * 1.6f, m_offset));
            m_b->setColor(hueCycle(m_t * 1.6f, m_offset + 0.35f));
            // the two sides breathe in turn: the gradient seems to slide
            m_a->setOpacity(static_cast<GLubyte>(k * (0.6f + 0.4f * std::sin(m_t * 0.9f))));
            m_b->setOpacity(static_cast<GLubyte>(k * (0.6f - 0.4f * std::sin(m_t * 0.9f))));
        }
    };
}

void hueGlaze(CCNode* parent, float w, float h, float r, GLubyte alpha, int z) {
    if (!parent || w < 2.f || h < 2.f) return;
    if (auto* g = Glaze::create(w, h, r, alpha)) parent->addChild(g, z);
}
ccColor3B numberColor() {
    // a bright, light colour of the theme (pink in SYNCA; whatever the theme's accent is elsewhere)
    auto c = themeColor({ 255, 150, 235 });
    auto lift = [](GLubyte v) { return static_cast<GLubyte>(v + (255 - v) * 0.35f); };
    return { lift(c.r), lift(c.g), lift(c.b) };
}

CCNode* flowerCluster(float size, float delay) {
    auto* root = CCNode::create();
    root->setContentSize({ size, size });
    if (!blossoms()) {
        if (auto* c = synca::live::hexCluster(size * 0.62f, delay)) {
            c->setPosition({ size / 2.f, size / 2.f });
            root->addChild(c);
        }
        return root;
    }
    struct P {
        float x, y, s, d;
    };
    P ps[3] = { { 0.5f, 0.5f, 0.6f, 0.f }, { 0.12f, 0.2f, 0.36f, 0.5f }, { 0.86f, 0.24f, 0.32f, 0.9f } };
    for (auto const& p : ps) {
        if (auto* fl = flower(size * p.s, delay + p.d, themeColor({ 255, 165, 230 }))) {
            fl->setPosition({ size * p.x, size * p.y });
            root->addChild(fl);
        }
    }
    return root;
}

void pressFx(CCNode* button) {
    if (!button || !motion::on(motion::settings.buttons)) return;
    CCSize size = button->getContentSize();
    if (size.width < 4.f || size.height < 4.f) return;
    // the border lights up
    if (auto* plate = live::hexBar(size.width + 4.f, std::min(size.height, 40.f), live::PILL, { 255, 150, 226 }, { 196, 130, 255 })) {
        plate->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        plate->setOpacity(static_cast<GLubyte>(120.f * motion::settings.intensity));
        plate->setPosition({ size.width / 2.f, size.height / 2.f });
        button->addChild(plate, 40);
        plate->runAction(CCSequence::create(CCFadeOut::create(motion::dur(0.35f)), CCRemoveSelf::create(), nullptr));
    }
    // a shine runs across it (inside its shape)
    auto* clip = ScissorNode::make(size.width, size.height);
    button->addChild(clip, 41);
    if (auto* t = shineTexture()) {
        auto* sh = CCSprite::createWithTexture(t);
        sh->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        sh->setOpacity(static_cast<GLubyte>(170.f * motion::settings.intensity));
        sh->setRotation(18.f);
        sh->setScaleY((size.height + 20.f) / std::max(1.f, sh->getContentSize().height));
        sh->setScaleX(std::max(0.3f, size.height / 60.f));
        sh->setPosition({ -20.f, size.height / 2.f });
        clip->addChild(sh);
        sh->runAction(CCSequence::create(CCEaseSineOut::create(CCMoveTo::create(motion::dur(0.42f), { size.width + 20.f, size.height / 2.f })), nullptr));
    }
    clip->runAction(CCSequence::create(CCDelayTime::create(motion::dur(0.45f)), CCRemoveSelf::create(), nullptr));
}

void shineEvery(CCNode* node, float w, float h, float radius, float period, float delay) {
    if (!node || !motion::on(motion::settings.gradients)) return;
    // radius < 0: a bar whose two ends come to a point, the light stays inside them
    CCNode* clip = nullptr;
    if (radius < 0.f) {
        float e = std::min(h * 0.5f * 0.57735f, w * 0.30f);
        CCPoint shape[6] = { { 0.f, h / 2.f }, { e, 0.f }, { w - e, 0.f }, { w, h / 2.f }, { w - e, h }, { e, h } };
        auto* stencil = CCDrawNode::create();
        stencil->drawPolygon(shape, 6, { 1.f, 1.f, 1.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f });
        clip = CCClippingNode::create(stencil);
        clip->setContentSize({ w, h });
    }
    else clip = ScissorNode::make(w, h);
    CCSize ns = node->getContentSize();
    clip->setPosition({ (ns.width - w) / 2.f, (ns.height - h) / 2.f });
    node->addChild(clip, 45);
    auto* t = shineTexture();
    if (!t) return;
    auto* sh = CCSprite::createWithTexture(t);
    sh->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
    sh->setOpacity(static_cast<GLubyte>(120.f * motion::settings.intensity));
    sh->setRotation(20.f);
    sh->setScaleY((h + 30.f) / std::max(1.f, sh->getContentSize().height));
    sh->setScaleX(std::max(0.4f, h / 50.f));
    sh->setPosition({ -40.f, h / 2.f });
    clip->addChild(sh);
    float run = motion::dur(0.9f);
    sh->runAction(CCSequence::create(CCDelayTime::create(delay),
        CCRepeat::create(CCSequence::create(CCPlace::create({ -40.f, h / 2.f }), CCEaseSineInOut::create(CCMoveTo::create(run, { w + 40.f, h / 2.f })),
                             CCDelayTime::create(std::max(0.5f, motion::dur(period))), nullptr),
            1000000),
        nullptr));
}

// v1.79.0 SAKURA GLASS (the owner's reference picture, docs/design/redesign-ref.jpg)
void sparkleStar(CCNode* parent, CCPoint at, float size, float delay, int z) {
    if (!parent) return;
    auto* tex = fxArtFile("fxart-sparkle-star.png");
    if (!tex) return;
    auto* s = CCSprite::createWithTexture(tex);
    s->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
    s->setScale(size / std::max(1.f, s->getContentSize().width));
    s->setPosition(at);
    s->setColor(themeColor({ 255, 220, 250 }));
    parent->addChild(s, z);
    if (!motion::on(motion::settings.bloom) || motion::settings.reduced) {
        s->setOpacity(static_cast<GLubyte>(200.f * motion::settings.intensity));
        return;
    }
    // it twinkles: grows bright and turns a little, then dims, each in its own time
    s->setOpacity(0);
    float base = s->getScale();
    float d = rnd(1.1f, 2.0f);
    s->runAction(CCSequence::create(CCDelayTime::create(delay + rnd(0.f, 1.5f)),
        CCRepeat::create(CCSequence::create(
                             CCSpawn::create(CCFadeTo::create(motion::dur(d * 0.4f), static_cast<GLubyte>(255.f * motion::settings.intensity)),
                                 CCEaseSineOut::create(CCScaleTo::create(motion::dur(d * 0.4f), base * 1.15f)), CCRotateBy::create(motion::dur(d * 0.4f), 20.f), nullptr),
                             CCSpawn::create(CCFadeTo::create(motion::dur(d * 0.6f), 40), CCEaseSineIn::create(CCScaleTo::create(motion::dur(d * 0.6f), base * 0.7f)),
                                 CCRotateBy::create(motion::dur(d * 0.6f), 20.f), nullptr),
                             CCDelayTime::create(rnd(0.6f, 2.4f)), nullptr),
            1000000),
        nullptr));
}

void sakuraCorners(CCNode* parent, float w, float h, float size, int mask, float delay, int z) {
    if (!parent || w < 8.f || h < 8.f) return;
    if (!blossoms()) {
        // a cluster of turning hexagons on each chosen corner
        CCPoint at[4] = { { 0.f, h }, { w, h }, { 0.f, 0.f }, { w, 0.f } };
        int bits[4] = { CORNER_TL, CORNER_TR, CORNER_BL, CORNER_BR };
        for (int k = 0; k < 4; ++k) {
            if (!(mask & bits[k])) continue;
            if (auto* c = synca::live::hexCluster(size * 0.30f, delay + 0.12f * k)) {
                c->setPosition({ at[k].x + (at[k].x > 0.f ? -size * 0.05f : size * 0.05f), at[k].y + (at[k].y > 0.f ? -size * 0.05f : size * 0.05f) });
                parent->addChild(c, z);
            }
        }
        return;
    }
    auto* tex = fxArtFile("fxart-sakura-corner.png");
    if (!tex) return;
    // the art's corner point sits at a quarter of its size from its top left: that point goes on the panel's corner
    constexpr float K = 0.25f;
    struct C {
        int bit;
        float x, y;
        bool fx, fy;
    };
    C cs[4] = { { CORNER_TL, 0.f, h, false, false }, { CORNER_TR, w, h, true, false }, { CORNER_BL, 0.f, 0.f, false, true }, { CORNER_BR, w, 0.f, true, true } };
    int i = 0;
    for (auto const& c : cs) {
        if (!(mask & c.bit)) continue;
        auto* s = CCSprite::createWithTexture(tex);
        float sc = size / std::max(1.f, s->getContentSize().width);
        // the pivot is the corner itself, so a sway turns the spray round the panel's corner
        // (a negative scale mirrors round the anchor, so the anchor is the art's own corner point for every corner)
        s->setAnchorPoint({ K, 1.f - K });
        s->setScaleX(c.fx ? -sc : sc);
        s->setScaleY(c.fy ? -sc : sc);
        s->setPosition({ c.x, c.y });
        s->setColor(themeColor({ 255, 236, 252 }));
        parent->addChild(s, z);
        if (motion::on(motion::settings.sakura) && !motion::settings.reduced) {
            float d = rnd(2.6f, 3.6f), a = rnd(1.6f, 2.6f) * (i % 2 ? 1.f : -1.f);
            s->setOpacity(0);
            s->runAction(CCSequence::create(CCDelayTime::create(delay + i * 0.12f), CCFadeIn::create(motion::dur(0.5f)), nullptr));
            s->runAction(CCRepeatForever::create(CCSequence::create(CCEaseSineInOut::create(CCRotateTo::create(motion::dur(d), a)),
                CCEaseSineInOut::create(CCRotateTo::create(motion::dur(d), -a * 0.6f)), nullptr)));
        }
        // a star twinkling on the corner
        sparkleStar(parent, { c.x + (c.fx ? 8.f : -8.f), c.y + (c.fy ? -8.f : 8.f) }, size * 0.3f, delay + 0.4f + i * 0.3f, z + 1);
        ++i;
    }
}

CCSprite* playDisc(float size) {
    auto* tex = fxArtFile("fxart-play-disc.png");
    if (!tex) return nullptr;
    auto* s = CCSprite::createWithTexture(tex);
    s->setScale(size / std::max(1.f, s->getContentSize().width));
    return s;
}

// v1.80.0 THE KIT FRAME: the hand-drawn neon outline (fxart-kit-frame.png, nine slices) round a w x h box whose origin is the bottom left
// of `parent`. variant 0..3 mirrors it, so neighbouring panels get different corners (round, cut, broken). It breathes a little.
CCNode* kitFrame(CCNode* parent, float w, float h, int variant, int z, float out, bool echo) {
    if (!parent || w < 16.f || h < 16.f) return nullptr;
    if (!blossoms()) return nullptr;   // the hexagon panels carry their own line
    auto* tex = fxArtFile("fxart-kit-frame.png");
    if (!tex) return nullptr;
    constexpr float CAP = 120.f, M = 44.f;
    auto make = [&](float bw, float bh, int v, GLubyte peak, ccColor3B tint) -> cocos2d::extension::CCScale9Sprite* {
        // v1.81.2: slices in picture pixels (artNine; the caps in points broke on high textures)
        float k = 1.f;
        auto* nine = synca::artNine(tex, CAP, CAP, CAP, CAP, 1.f, k);
        if (!nine) return nullptr;
        // the corners take at most ~40% of the shorter side
        float s = std::clamp(std::min(bw, bh) * 0.42f / (CAP - M), 0.22f, 0.62f);
        s = std::min(s, std::min(bw, bh) / (2.f * (CAP - M) + 1.f));   // the corners never overlap (a short box gets a finer line)
        nine->setContentSize({ (bw / s + 2.f * M) * k, (bh / s + 2.f * M) * k });
        nine->setScaleX((v & 1) ? -s / k : s / k);
        nine->setScaleY((v & 2) ? -s / k : s / k);
        nine->setPosition({ w / 2.f, h / 2.f });
        if (nine->_scale9Image) nine->_scale9Image->setBlendFunc({ GL_ONE, GL_ONE });   // light added
        nine->setColor(themeColor(tint));
        nine->setOpacity(peak);
        parent->addChild(nine, z);
        if (motion::on(motion::settings.bloom) && !motion::settings.reduced) {
            float d = rnd(1.8f, 2.6f);
            nine->runAction(CCRepeatForever::create(CCSequence::create(CCEaseSineInOut::create(CCFadeTo::create(motion::dur(d), static_cast<GLubyte>(peak * 0.62f))),
                CCEaseSineInOut::create(CCFadeTo::create(motion::dur(d), peak)), nullptr)));
        }
        return nine;
    };
    // v1.81.0: `out` moves the line off the glass (out > 0: it stands a little outside the panel, < 0: it runs inside it);
    // the echo is a fainter second line with the other corners on the other side of the edge, so the outlines cross and part like the kit's
    auto* main = make(w + 2.f * out, h + 2.f * out, variant, 255, { 255, 200, 246 });
    if (echo && std::abs(out) > 0.5f) make(w - 1.4f * out, h - 1.4f * out, variant ^ 3, 120, { 214, 170, 255 });
    return main;
}
CCSprite* artSprite(char const* name, float width) {
    // the small icons are painted with the others (one style, smooth at every size)
    static constexpr std::pair<char const*, int> DRAWN[] = { { "fxart-icon-music.png", uiart::IC_MUSIC }, { "fxart-icon-music-off.png", uiart::IC_MUSIC_OFF },
        { "fxart-icon-sound.png", uiart::IC_SOUND }, { "fxart-icon-sound-off.png", uiart::IC_SOUND_OFF }, { "fxart-icon-eye.png", uiart::IC_VISUALS },
        { "fxart-icon-eye-off.png", uiart::IC_EYE_OFF }, { "fxart-icon-star.png", uiart::IC_STAR }, { "fxart-icon-info.png", uiart::IC_INFO },
        { "fxart-icon-chevron.png", uiart::IC_CHEVRON }, { "fxart-icon-play.png", uiart::IC_PLAY } };
    for (auto const& [file, which] : DRAWN) {
        if (std::string_view(file) == name) return icon(which, width, which == uiart::IC_STAR ? ccColor3B { 255, 226, 120 } : ccColor3B { 255, 255, 255 });
    }
    auto* tex = fxArtFile(name);
    if (!tex) return nullptr;
    auto* s = CCSprite::createWithTexture(tex);
    s->setScale(width / std::max(1.f, s->getContentSize().width));
    return s;
}

}

// RIPPLE + LIGHT on Synca's own buttons (the ones marked "synca-fx" by the menu kit's builders)
class $modify(SyncaFxItem, CCMenuItemSpriteExtra) {
    void activate() {
        if (this->getUserFlag("synca-fx") && !this->getUserFlag("synca-switch")) synca::kit::pressFx(this);   // (a switch has a movement of its own)
        CCMenuItemSpriteExtra::activate();
    }
};
