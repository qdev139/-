#include "sora_scene.hpp"
#include "sora_shaders.hpp"
#include "sora_shaders2.hpp"
#include "sora_shaders3.hpp"
#include "theme_fx.hpp"
#include "geode_compat.hpp"
#include "synca.hpp"
#include "canvas_core.hpp"
#include "ui_motion.hpp"
#include "theme_view.hpp"
#include "energy.hpp"

#include <array>
#include <cmath>
#include <deque>
#include <unordered_map>

using namespace geode::prelude;

namespace synca::live {

namespace {
    bool g_broken = false;   // a shader or a framebuffer failed once: not tried again until the game starts anew

    struct Palette {
        float a[3], b[3], c[3];
    };
    constexpr Palette PALETTES[S_COUNT] = {
        { { 1.f, .18f, .72f }, { .42f, .10f, 1.f }, { 1.f, .75f, .95f } },    // hexagons
        { { 1.f, .52f, .14f }, { .62f, .16f, .06f }, { 1.f, .93f, .78f } },   // black hole
        { { .62f, .42f, 1.f }, { .22f, .16f, .85f }, { 1.f, .62f, .92f } },   // galaxy
        { { .55f, .72f, 1.f }, { .06f, .22f, .62f }, { .80f, .94f, 1.f } },   // tide
        { { .20f, 1.f, .55f }, { .02f, .45f, .28f }, { .80f, 1.f, .88f } },   // source
        { { 1.f, .38f, .06f }, { .62f, .05f, .03f }, { 1.f, .82f, .35f } },   // inferno
        { { .35f, .95f, 1.f }, { .30f, .25f, 1.f }, { .9f, 1.f, 1.f } },      // hypercube
        { { 1.f, .62f, .30f }, { .36f, .16f, .52f }, { 1.f, .88f, .62f } },   // cathedral
        { { .95f, .70f, .32f }, { .55f, .68f, .98f }, { 1.f, .86f, .80f } },  // heaven
        { { .80f, .58f, .22f }, { .22f, .36f, .72f }, { 1.f, .88f, .55f } },  // porcelain
        { { 1.f, .25f, .70f }, { .30f, .30f, 1.f }, { 1.f, 1.f, 1.f } },      // prism
        { { 1.f, .20f, .62f }, { .20f, .55f, 1.f }, { 1.f, .75f, .35f } },    // downpour
        { { .98f, .74f, .86f }, { .42f, .60f, 1.f }, { 1.f, .93f, .55f } },   // everlasting eternity
        { { .92f, .92f, .97f }, { .20f, .20f, .25f }, { 1.f, .16f, .22f } },  // echoes of memoria
        { { .52f, .32f, 1.f }, { .26f, .15f, .74f }, { .80f, .72f, 1.f } },   // afterflow
        { { .78f, .81f, .97f }, { .28f, .27f, .43f }, { .97f, .98f, 1.f } },  // night star
    };
    constexpr Palette CANDY { { 1.f, .44f, .67f }, { .36f, .84f, .84f }, { 1.f, .97f, .98f } };   // the page change of ALYA

    char const* sceneSource(int scene) {
        using namespace synca::shaders;
        switch (scene) {
            case S_HOLE: return HOLE;
            case S_GALAXY: return GALAXY;
            case S_TIDE: return TIDE;
            case S_CODE: return CODE;
            case S_FIRE: return FIRE;
            case S_HYPER: return HYPER;
            case S_HALL: return HALL;
            case S_HEAVEN: return HEAVEN;
            case S_CHINA: return CHINA;
            case S_PRISM: return PRISM;
            case S_RAIN: return RAIN;
            case S_BLOOM: return BLOOM;
            case S_ECHO: return ECHO;
            case S_FLOW: return FLOW;
            case S_STAR: return STAR;
            default: return HEX;
        }
    }

    char const* wipeSource(int wipe) {
        using namespace synca::shaders;
        switch (wipe) {
            case fx::WAVE: return W_WAVE;
            case fx::HOLE: return W_HOLE;
            case fx::SPIRAL: return W_SPIRAL;
            case fx::CODE: return W_CODE;
            case fx::FIRE: return W_FIRE;
            case fx::CUBE: return W_CUBE;
            case fx::GATE: return W_GATE;
            case fx::CLOUD: return W_CLOUD;
            case fx::SHARD: return W_SHARD;
            case fx::PRISM: return W_PRISM;
            case fx::RAIN: return W_RAIN;
            case fx::PETAL: return W_PETAL;
            case fx::BLOOM: return W_BLOOM;
            case fx::INK: return W_INK;
            case fx::GLITCH: return W_GLITCH;
            case fx::FLOW: return W_FLOW;
            case fx::NEON: return W_NEON;
            case fx::FROST: return W_FROST;
            case fx::STARS: return W_STARS;
            case fx::AURORA: return W_AURORA;
            case fx::BUBBLE: return W_BUBBLE;
            case fx::SPARK: return W_SPARK;
            case fx::HEART: return W_HEART;
            case fx::PLAIN: return W_PLAIN;
            case fx::SHUTTER: return W_SHUTTER;
            case fx::STAR: return W_STAR;
            case fx::LOLLIPOP: return W_CANDY;
            default: return nullptr;
        }
    }

    // the picture a scene is made of (0 = it needs none)
    GLuint scenePicture(int scene) {
        char const* file = scene == S_BLOOM ? "synca-eternity-bg.jpg" : scene == S_ECHO ? "synca-memoria-bg.jpg" : nullptr;
        if (!file) return 0;
        auto* t = CCTextureCache::get()->addImage((synca::compat::resourcesDir() / file).generic_string().c_str(), false);
        return t ? t->getName() : 0;
    }

    // the accent slider of the Themes page turns the scenes' colours too
    void accent(float const in[3], float out[3]) {
        for (int i = 0; i < 3; ++i) out[i] = in[i];
        if (std::abs(g_accentHue) > 0.5f) {
            float a = g_accentHue * 0.01745329f, c = std::cos(a), s = std::sin(a);
            float r = in[0], g = in[1], b = in[2];
            out[0] = std::clamp((.299f + .701f * c + .168f * s) * r + (.587f - .587f * c + .330f * s) * g + (.114f - .114f * c - .497f * s) * b, 0.f, 1.f);
            out[1] = std::clamp((.299f - .299f * c - .328f * s) * r + (.587f + .413f * c + .035f * s) * g + (.114f - .114f * c + .292f * s) * b, 0.f, 1.f);
            out[2] = std::clamp((.299f - .300f * c + 1.25f * s) * r + (.587f - .588f * c - 1.05f * s) * g + (.114f + .886f * c - .203f * s) * b, 0.f, 1.f);
        }
        if (std::abs(g_accentSat - 1.f) > 0.01f) {
            float l = .299f * out[0] + .587f * out[1] + .114f * out[2];
            for (int i = 0; i < 3; ++i) out[i] = std::clamp(l + (out[i] - l) * g_accentSat, 0.f, 1.f);
        }
    }

    struct Program {
        CCGLProgram* p = nullptr;
        GLint t = -1, r = -1, m = -1, a = -1, b = -1, c = -1;
    };

    constexpr int TUNNEL = S_COUNT, VEIL = S_COUNT + 1, SOFT = S_COUNT + 2, WIPE0 = S_COUNT + 3, PROGRAMS = WIPE0 + fx::WIPE_COUNT;
    char const* VEIL_MAIN = "uniform sampler2D uS;\nuniform vec2 uR;\nuniform vec2 uM;\nuniform float uT;\n"
        "void main() { gl_FragColor = vec4(texture2D(uS, (gl_FragCoord.xy - uM) / uR).rgb, uT); }\n";

    // a program is kept for the whole session; the graphics context is made anew when the game changes its window (full screen on / off), so a
    // kept one is only used while its number still names a program with our uniforms
    Program* program(int which) {
        static std::array<Program, PROGRAMS> kept;
        static std::array<bool, PROGRAMS> bad {};   // (a newer scene or page change that failed: only that one is left out)
        if (bad[static_cast<size_t>(which)]) return nullptr;
        auto& k = kept[static_cast<size_t>(which)];
        if (k.p) {
            GLuint id = k.p->getProgram();
            if (id && glIsProgram(id) && glGetUniformLocation(id, "uR") == k.r && k.r >= 0) return &k;
            k = {};   // its numbers belong to a context that is gone: left alone
        }
        static constexpr char const* VERTEX = "attribute vec4 a_position;\nvoid main() { gl_Position = vec4(a_position.xy, 0.0, 1.0); }\n";
        std::string fragment = "#ifdef GL_ES\nprecision highp float;\n#endif\n";
        if (which != VEIL) fragment += synca::shaders::PRELUDE;
        if (which == WIPE0 + fx::LOLLIPOP) fragment += synca::shaders::CANDY_PARTS;
        if (which == VEIL) fragment += VEIL_MAIN;
        else if (which == TUNNEL) fragment += synca::shaders::TUNNEL_MAIN;
        else if (which == SOFT) fragment += synca::shaders::SOFT_MAIN;
        else if (which >= WIPE0) {
            auto const* wipe = wipeSource(which - WIPE0);
            if (!wipe) return nullptr;
            fragment += synca::shaders::WIPE_HEAD;
            fragment += wipe;
            fragment += synca::shaders::WIPE_MAIN;
        }
        else {
            fragment += sceneSource(which);
            fragment += synca::shaders::MAIN;
        }
        auto* p = new CCGLProgram();
        bool ok = p->initWithVertexShaderByteArray(VERTEX, fragment.c_str());
        if (ok) {
            p->addAttribute("a_position", kCCVertexAttrib_Position);
            ok = p->link();
        }
        if (ok) {
            GLint linked = 0;
            glGetProgramiv(p->getProgram(), GL_LINK_STATUS, &linked);
            ok = linked == GL_TRUE;
        }
        if (!ok) {
            bool one = which >= S_BLOOM && which != TUNNEL && which != VEIL;
            log::warn("{}: shader {} does not compile on this graphics card", one ? "a live picture is left out" : "the live backgrounds are off", which);
            p->release();
            if (one) bad[static_cast<size_t>(which)] = true;
            else g_broken = true;
            ccGLInvalidateStateCache();
            return nullptr;
        }
        p->updateUniforms();
        GLuint id = p->getProgram();
        k.p = p;
        k.t = glGetUniformLocation(id, "uT");
        k.r = glGetUniformLocation(id, "uR");
        k.m = glGetUniformLocation(id, "uM");
        k.a = glGetUniformLocation(id, "uA");
        k.b = glGetUniformLocation(id, "uB");
        k.c = glGetUniformLocation(id, "uC");
        // (a scene's picture uP, the page uS: always on the first texture unit, a sampler's own start value)
        return &k;
    }

    // A WHOLE WINDOW FADES: what is on the screen is kept, the window is drawn as always, then the kept picture is laid over it again, as strong
    // as the window is not there yet (its pieces never show through one another)
    struct Kept {
        GLuint tex = 0;
        int w = 0, h = 0;
        GLint view[4] {};
    };
    std::array<Kept, 3> g_kept;
    int g_veils = 0;

    bool veilBegin() {
        if (g_broken || g_veils >= static_cast<int>(g_kept.size()) || !program(VEIL)) return false;
        auto& k = g_kept[static_cast<size_t>(g_veils)];
        glGetIntegerv(GL_VIEWPORT, k.view);
        int w = k.view[2], h = k.view[3];
        if (w < 8 || h < 8) return false;
        GLint old = 0;
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
        if (!k.tex || !glIsTexture(k.tex)) {
            glGenTextures(1, &k.tex);
            k.w = k.h = 0;
        }
        glBindTexture(GL_TEXTURE_2D, k.tex);
        if (k.w != w || k.h != h) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            k.w = w;
            k.h = h;
        }
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, k.view[0], k.view[1], w, h);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(old));
        ++g_veils;
        return true;
    }

    void veilEnd(float shown) {
        auto& k = g_kept[static_cast<size_t>(--g_veils)];
        auto* p = program(VEIL);
        if (!p) return;
        GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
        if (depth) glDisable(GL_DEPTH_TEST);
        ccGLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        p->p->use();
        if (p->t >= 0) glUniform1f(p->t, std::clamp(1.f - shown, 0.f, 1.f));
        if (p->r >= 0) glUniform2f(p->r, static_cast<float>(k.w), static_cast<float>(k.h));
        if (p->m >= 0) glUniform2f(p->m, static_cast<float>(k.view[0]), static_cast<float>(k.view[1]));
        GLint old = 0;
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
        glBindTexture(GL_TEXTURE_2D, k.tex);
        static GLfloat const QUAD[8] = { -1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f };
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position);
        glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, QUAD);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(old));
        if (depth) glEnable(GL_DEPTH_TEST);
        ccGLBlendFunc(CC_BLEND_SRC, CC_BLEND_DST);
    }

    CCPoint cursor() {
#ifdef GEODE_IS_WINDOWS
        auto win = CCDirector::get()->getWinSize();
        auto at = geode::cocos::getMousePos();
        return { std::clamp(at.x / std::max(1.f, win.width) * 2.f - 1.f, -1.f, 1.f), std::clamp(at.y / std::max(1.f, win.height) * 2.f - 1.f, -1.f, 1.f) };
#else
        return { 0.f, 0.f };
#endif
    }

    // a texture the graphics card draws into
    class Target {
        GLuint m_fbo = 0;
    public:
        CCTexture2D* texture = nullptr;
        int w = 0, h = 0;

        ~Target() {
            if (m_fbo) glDeleteFramebuffers(1, &m_fbo);
            CC_SAFE_RELEASE(texture);
        }

        bool make(int width, int height) {
            w = std::max(16, width);
            h = std::max(16, height);
            std::vector<uint8_t> clear(static_cast<size_t>(w) * h * 4, 0);
            texture = new CCTexture2D();
            if (!texture->initWithData(clear.data(), kCCTexture2DPixelFormat_RGBA8888, w, h, CCSize(static_cast<float>(w), static_cast<float>(h)))) return false;
            texture->setAntiAliasTexParameters();
            GLint old = 0;
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old);
            glGenFramebuffers(1, &m_fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->getName(), 0);
            bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(old));
            return ok;
        }

        bool draw(int which, float seconds, CCPoint mouse, Palette const& pal, GLuint picture = 0) {
            auto* p = program(which);
            if (!p || !m_fbo) return false;
            GLint oldFbo = 0, view[4] {};
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);
            glGetIntegerv(GL_VIEWPORT, view);
            GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST), stencil = glIsEnabled(GL_STENCIL_TEST), depth = glIsEnabled(GL_DEPTH_TEST);
            if (scissor) glDisable(GL_SCISSOR_TEST);
            if (stencil) glDisable(GL_STENCIL_TEST);
            if (depth) glDisable(GL_DEPTH_TEST);
            glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
            glViewport(0, 0, w, h);
            ccGLBlendFunc(GL_ONE, GL_ZERO);
            p->p->use();
            float a[3], b[3], c[3];
            accent(pal.a, a);
            accent(pal.b, b);
            accent(pal.c, c);
            if (p->t >= 0) glUniform1f(p->t, seconds);
            if (p->r >= 0) glUniform2f(p->r, static_cast<float>(w), static_cast<float>(h));
            if (p->m >= 0) glUniform2f(p->m, mouse.x, mouse.y);
            if (p->a >= 0) glUniform3f(p->a, a[0], a[1], a[2]);
            if (p->b >= 0) glUniform3f(p->b, b[0], b[1], b[2]);
            if (p->c >= 0) glUniform3f(p->c, c[0], c[1], c[2]);
            static GLfloat const QUAD[8] = { -1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f };
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position);
            glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, QUAD);
            GLint oldTex = 0;
            if (picture) {
                glActiveTexture(GL_TEXTURE0);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTex);
                glBindTexture(GL_TEXTURE_2D, picture);
            }
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            if (picture) glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(oldTex));
            glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(oldFbo));
            glViewport(view[0], view[1], view[2], view[3]);
            if (scissor) glEnable(GL_SCISSOR_TEST);
            if (stencil) glEnable(GL_STENCIL_TEST);
            if (depth) glEnable(GL_DEPTH_TEST);
            ccGLBlendFunc(CC_BLEND_SRC, CC_BLEND_DST);
            return true;
        }
    };

    // the seconds of the live scenes go on while the menu is closed and opened again (the picture does not jump back to its start)
    float g_clock = 20.f;

    class LiveScene : public CCSprite {
        std::unique_ptr<Target> m_target;
        int m_scene = 0, m_w = 0, m_h = 0;
        GLuint m_from = 0;
        float m_t = 0.f, m_wait = 0.f;
        CCPoint m_mouse { 0.f, 0.f };
        // a slow computer: the picture is drawn smaller, then slower
        float m_frames = 0.f, m_time = 0.f, m_scale = 1.f;
        int m_level = 0;

    public:
        static LiveScene* create(int scene, int w, int h) {
            auto* s = new LiveScene();
            if (s->setup(scene, w, h)) {
                s->autorelease();
                return s;
            }
            delete s;
            return nullptr;
        }

        bool setup(int scene, int w, int h) {
            m_scene = std::clamp(scene, 0, static_cast<int>(S_COUNT) - 1);
            m_w = w;
            m_h = h;
            m_t = g_clock;
            m_target = std::make_unique<Target>();
            m_from = scenePicture(m_scene);
            if (!m_target->make(w, h) || !m_target->draw(m_scene, m_t, m_mouse, PALETTES[m_scene], m_from)) {
                if (m_scene < S_BLOOM) g_broken = true;
                return false;
            }
            if (!CCSprite::initWithTexture(m_target->texture)) return false;
            this->setFlipY(true);
            this->setID("sora-live-scene");
            this->scheduleUpdate();
            return true;
        }

        void smaller() {
            if (m_level >= 3) return;
            ++m_level;
            float k = m_level == 1 ? 0.75f : 0.55f;
            auto next = std::make_unique<Target>();
            if (!next->make(static_cast<int>(m_w * k), static_cast<int>(m_h * k)) || !next->draw(m_scene, m_t, m_mouse, PALETTES[m_scene], m_from)) return;
            CCSize before = this->getContentSize();
            float sx = this->getScaleX(), sy = this->getScaleY();
            this->setTexture(next->texture);
            this->setTextureRect({ 0.f, 0.f, next->texture->getContentSize().width, next->texture->getContentSize().height });
            this->setFlipY(true);
            // the picture has fewer pixels, the sprite keeps its place on the screen
            this->setScaleX(sx * before.width / std::max(1.f, this->getContentSize().width));
            this->setScaleY(sy * before.height / std::max(1.f, this->getContentSize().height));
            m_target = std::move(next);
        }

        void update(float dt) override {
            if (!m_target || !this->isVisible() || this->getOpacity() == 0) return;
            float step = std::min(dt, 0.1f) * std::max(0.25f, motion::settings.speed) * (motion::settings.reduced ? 0.6f : 1.f);
            // (the calm ones go a little faster: black hole, heaven, prism, rain)
            static constexpr float PACE[] = { 1.f, 1.6f, 1.25f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.8f, 1.2f, 1.9f, 1.4f, 1.1f, 1.f, 1.3f, 1.2f };
            m_t += step * (m_scene < static_cast<int>(std::size(PACE)) ? PACE[m_scene] : 1.f);
            g_clock = m_t;
            // how fast the screen goes with this picture on it (about a second at a time)
            m_frames += 1.f;
            m_time += dt;
            if (m_time > 1.2f) {
                if (m_frames / m_time < 42.f) smaller();
                m_frames = m_time = 0.f;
            }
            if (!motion::settings.live) return;   // the moving background is switched off: a still picture
            m_wait -= dt;
            if (m_wait > 0.f) return;
            m_wait = motion::settings.quality <= 1 || m_level >= 3 ? 1.f / 30.f : 1.f / 62.f;
            CCPoint want = cursor();
            float k = std::min(1.f, 0.05f + m_wait * 2.6f);
            m_mouse = m_mouse + (want - m_mouse) * k;
            m_target->draw(m_scene, m_t, m_mouse, PALETTES[m_scene], m_from);
        }
    };

    // a gallery card's still picture: they are drawn one per frame
    class Still : public CCSprite {
        std::unique_ptr<Target> m_target;
        int m_scene = 0;
        bool m_done = false;
        static std::deque<Still*>& line() {
            static std::deque<Still*> q;
            return q;
        }
    public:
        static Still* create(int scene, int w, int h) {
            auto* s = new Still();
            s->m_scene = std::clamp(scene, 0, static_cast<int>(S_COUNT) - 1);
            s->m_target = std::make_unique<Target>();
            if (!s->m_target->make(w, h) || !s->initWithTexture(s->m_target->texture)) {
                delete s;
                return nullptr;
            }
            s->autorelease();
            s->setFlipY(true);
            s->setVisible(false);   // (not see-through: a card that fades in remembers the opacity it finds)
            line().push_back(s);
            s->scheduleUpdate();
            return s;
        }
        ~Still() override { std::erase(line(), this); }
        void update(float) override {
            if (m_done || line().empty() || line().front() != this) return;
            line().pop_front();
            m_done = true;
            this->unscheduleUpdate();
            if (g_broken || !m_target->draw(m_scene, 9.f, { 0.f, 0.f }, PALETTES[m_scene], scenePicture(m_scene))) return;
            this->setVisible(true);
            if (!this->numberOfRunningActions()) {
                this->setOpacity(0);
                this->runAction(CCFadeTo::create(0.25f, 255));
            }
        }
        void onExit() override {
            // a card taken away before its turn lets the next one draw
            std::erase(line(), this);
            CCSprite::onExit();
        }
        void onEnter() override {
            CCSprite::onEnter();
            if (!m_done && std::find(line().begin(), line().end(), this) == line().end()) line().push_back(this);
        }
    };

    // what stands on the screen now, kept as a texture (the page a page change bends, burns or pulls in; the picture behind the glass)
    struct Copy {
        GLuint tex = 0;
        int w = 0, h = 0;
        ~Copy() { if (tex && glIsTexture(tex)) glDeleteTextures(1, &tex); }
        bool take() {
            GLint view[4] {}, old = 0;
            glGetIntegerv(GL_VIEWPORT, view);
            if (view[2] < 8 || view[3] < 8) return false;
            glActiveTexture(GL_TEXTURE0);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
            if (!tex || !glIsTexture(tex)) {
                glGenTextures(1, &tex);
                w = h = 0;
            }
            glBindTexture(GL_TEXTURE_2D, tex);
            if (w != view[2] || h != view[3]) {
                w = view[2];
                h = view[3];
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, view[0], view[1], w, h);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(old));
            return true;
        }
    };

    class Tunnel : public CCSprite {
        std::unique_ptr<Target> m_target;
        std::function<void()> m_middle;
        Copy m_page;
        int m_which = TUNNEL;
        float m_variant = 0.f;
        float m_t = 0.f, m_length = 0.6f;
        bool m_has = false;
    public:
        inline static int running = 0;
        static Tunnel* create(std::function<void()> middle, int which, float variant, float seconds) {
            auto* s = new Tunnel();
            ++running;   // (the destructor takes it away again)
            auto win = CCDirector::get()->getWinSize();
            s->m_which = which;
            s->m_variant = variant;
            s->m_target = std::make_unique<Target>();
            int w = which == TUNNEL ? 720 : 960;
            if (!s->m_target->make(w, static_cast<int>(w * win.height / std::max(1.f, win.width))) ||
                !s->m_target->draw(which, 0.f, { variant, 0.f }, palette()) || !s->initWithTexture(s->m_target->texture)) {
                delete s;
                return nullptr;
            }
            s->autorelease();
            s->setFlipY(true);
            s->setBlendFunc({ GL_ONE, GL_ONE_MINUS_SRC_ALPHA });
            s->setPosition({ win.width / 2.f, win.height / 2.f });
            s->setScaleX(win.width / std::max(1.f, s->getContentSize().width));
            s->setScaleY(win.height / std::max(1.f, s->getContentSize().height));
            s->setID("sora-tunnel");
            s->m_middle = std::move(middle);
            s->m_length = std::max(0.2f, seconds);
            s->scheduleUpdate();
            return s;
        }
        ~Tunnel() override { --running; }
        // the colours of the theme's own live scene, or the menu's
        static Palette palette() {
            int live = STUDIO_THEMES[std::clamp(studio.themeIndex, 0, THEME_COUNT - 1)].live;
            if (live > 0 && live < S_COUNT) return PALETTES[live];
            if (fx::now().wipe == fx::LOLLIPOP) return CANDY;
            auto a = themeColor({ 255, 46, 184 }), b = themeColor({ 122, 40, 255 }), c = themeColor({ 255, 206, 244 });
            return { { a.r / 255.f, a.g / 255.f, a.b / 255.f }, { b.r / 255.f, b.g / 255.f, b.b / 255.f }, { c.r / 255.f, c.g / 255.f, c.b / 255.f } };
        }
        void update(float dt) override {
            if (!m_has) return;   // the page is kept by the first draw
            // a long frame (the page being built) never skips the opening half
            float before = m_t;
            m_t += std::min(dt, 0.04f) / m_length;
            if (before < 0.5f && m_t >= 0.5f) {
                m_t = 0.5f;
                if (m_middle) {
                    auto run = std::move(m_middle);
                    m_middle = nullptr;
                    run();
                }
            }
            if (m_t >= 1.f) {
                this->unscheduleUpdate();
                this->runAction(CCRemoveSelf::create());
                this->setVisible(false);
            }
        }
        void draw() override {
            // everything under it has just been drawn: that is the page it works on
            if (!m_has) {
                m_page.take();
                m_has = true;
                return;
            }
            // (the covered moment is drawn as the end of the closing half: the page is built in that frame)
            m_target->draw(m_which, m_t == 0.5f ? 0.4999f : m_t, { m_variant, 0.f }, palette(), m_page.tex);
            CCSprite::draw();
        }
        void onExit() override {
            // taken away early (the scene changed): the page change still happens
            if (m_middle) {
                auto run = std::move(m_middle);
                m_middle = nullptr;
                geode::queueInMainThread(run);
            }
            CCSprite::onExit();
        }
    };
}
bool supported() { return !g_broken && motion::settings.quality >= 0; }

namespace {
    CCGLProgram* g_airProgram = nullptr;
    GLint g_airTime = -1, g_airPower = -1;
    bool g_airBroken = false;

    CCGLProgram* airProgram() {
        if (g_airBroken) return nullptr;
        if (g_airProgram) {
            GLuint id = g_airProgram->getProgram();
            if (id && glIsProgram(id) && g_airTime >= 0 && glGetUniformLocation(id, "u_time") == g_airTime) return g_airProgram;
            g_airProgram = nullptr;   // its numbers belong to a window that is gone (full screen on / off): left alone
        }
        static constexpr char const* VERTEX = "attribute vec4 a_position;\nattribute vec2 a_texCoord;\nattribute vec4 a_color;\n"
            "#ifdef GL_ES\nvarying highp vec2 v_texCoord;\nvarying highp vec4 v_fragmentColor;\n#else\nvarying vec2 v_texCoord;\nvarying vec4 v_fragmentColor;\n#endif\n"
            "void main() { gl_Position = CC_MVPMatrix * a_position; v_fragmentColor = a_color; v_texCoord = a_texCoord; }\n";
        static char const* FRAGMENT = R"(
#ifdef GL_ES
precision highp float;
#endif
varying vec4 v_fragmentColor;
varying vec2 v_texCoord;
uniform sampler2D CC_Texture0;
uniform float u_time;
uniform float u_power;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
void main() {
    vec2 uv = v_texCoord;
    vec2 flow = vec2(sin(u_time * 0.70 + uv.y * 7.0) + 0.5 * sin(u_time * 1.15 + uv.y * 15.0 + uv.x * 4.0),
                     cos(u_time * 0.60 + uv.x * 6.0) + 0.4 * sin(u_time * 0.95 + uv.x * 13.0));
    uv += flow * vec2(0.0046, 0.0040) * u_power;
    vec4 c = texture2D(CC_Texture0, uv);
    // only what is brighter than the picture round it: stars, windows, lamps
    vec3 round = texture2D(CC_Texture0, uv + vec2(0.011, 0.0)).rgb + texture2D(CC_Texture0, uv - vec2(0.011, 0.0)).rgb
               + texture2D(CC_Texture0, uv + vec2(0.0, 0.017)).rgb + texture2D(CC_Texture0, uv - vec2(0.0, 0.017)).rgb;
    float spot = smoothstep(0.03, 0.30, dot(c.rgb - round * 0.25, vec3(0.34)));
    c.rgb *= 1.0 + spot * (noise(uv * vec2(34.0, 19.0) + vec2(u_time * 0.9, -u_time * 0.6)) - 0.45) * 1.3 * u_power;
    float b = (uv.x + uv.y * 0.35 + 0.45 - fract(u_time * 0.075) * 2.3) * 4.2;
    c.rgb += c.rgb * exp(-b * b) * 0.38 * u_power;
    gl_FragColor = c * v_fragmentColor;
}
)";
        auto* p = new CCGLProgram();
        bool ok = p->initWithVertexShaderByteArray(VERTEX, FRAGMENT);
        if (ok) {
            p->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
            p->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
            p->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
            ok = p->link();
        }
        if (ok) {
            GLint linked = 0;
            glGetProgramiv(p->getProgram(), GL_LINK_STATUS, &linked);
            ok = linked == GL_TRUE;
        }
        if (!ok) {
            log::warn("the painted backgrounds stay still: their shader does not compile on this graphics card");
            g_airBroken = true;
            p->release();
            ccGLInvalidateStateCache();
            return nullptr;
        }
        p->updateUniforms();
        g_airTime = glGetUniformLocation(p->getProgram(), "u_time");
        g_airPower = glGetUniformLocation(p->getProgram(), "u_power");
        g_airProgram = p;
        return p;
    }

    class MovingPicture : public CCSprite {
        float m_t = 0.f, m_power = 0.f;
    public:
        static MovingPicture* create(CCTexture2D* texture) {
            auto* s = new MovingPicture();
            if (s->initWithTexture(texture)) {
                s->autorelease();
                s->m_t = g_clock;
                if (auto* p = airProgram()) s->setShaderProgram(p);
                s->scheduleUpdate();
                return s;
            }
            delete s;
            return nullptr;
        }
        void update(float dt) override {
            bool on = motion::settings.live && !motion::settings.reduced && motion::settings.quality > 0;
            m_power += ((on ? 1.f : 0.f) - m_power) * std::min(1.f, dt * 3.f);
            m_t += std::min(dt, 0.1f) * std::max(0.25f, motion::settings.speed) * m_power;
            g_clock = m_t;
        }
        void draw() override {
            if (auto* p = airProgram()) {
                if (this->getShaderProgram() != p) this->setShaderProgram(p);
                p->use();
                if (g_airTime >= 0) glUniform1f(g_airTime, m_t);
                if (g_airPower >= 0) glUniform1f(g_airPower, m_power);
            }
            CCSprite::draw();
        }
    };
}

CCSprite* movingPicture(CCTexture2D* texture) {
    return texture ? MovingPicture::create(texture) : nullptr;
}

CCSprite* makeScene(int scene, int width, int height) {
    if (g_broken) return nullptr;
#ifdef GEODE_IS_MOBILE
    width = width * 6 / 10;
    height = height * 6 / 10;
#endif
    if (motion::settings.quality <= 1) {
        width = width * 3 / 4;
        height = height * 3 / 4;
    }
    return LiveScene::create(scene, width, height);
}

CCSprite* makeStill(int scene, int width, int height) {
    return g_broken ? nullptr : Still::create(scene, width, height);
}

bool tunnelRunning() { return Tunnel::running > 0; }

void tunnel(std::function<void()> middle) {
    auto* scene = CCDirector::get()->getRunningScene();
    if (!scene || g_broken || motion::settings.quality < 2 || motion::settings.reduced || !motion::settings.transitions || tunnelRunning()) {
        middle();
        return;
    }
    auto const& how = fx::now();
    auto shared = std::make_shared<std::function<void()>>(std::move(middle));
    Tunnel* node = nullptr;
    if (how.wipe != fx::HEX) node = Tunnel::create([shared] { (*shared)(); }, WIPE0 + how.wipe, how.variant, motion::dur(how.seconds));
    if (!node) node = Tunnel::create([shared] { (*shared)(); }, TUNNEL, 0.f, motion::dur(0.52f));
    if (!node) {
        g_broken = true;
        (*shared)();
        return;
    }
    scene->addChild(node, 10050);
}

void prepare() {
    if (g_broken || motion::settings.quality < 2) return;
    int wipe = fx::now().wipe;
    program(wipe == fx::HEX ? TUNNEL : WIPE0 + wipe);
    if (g_panels) program(SOFT);
}

// ---------------------------------------------------------------------------------------------------------------------- the glass of the panels

namespace {
    struct Glass {
        CCGLProgram* p = nullptr;
        GLint s = -1, q = -1, z = -1, v = -1, x = -1, k = -1, h = -1, t = -1, a = -1, i = -1;
        bool bad = false;
    } g_glass;
    // the picture behind the panes: as it is, and small and soft
    struct Behind {
        Copy sharp;
        std::unique_ptr<Target> one, two;
        unsigned frame = 0;
        bool has = false;
    } g_behind;

    CCGLProgram* glassProgram() {
        auto& g = g_glass;
        if (g.bad || g_broken) return nullptr;
        if (g.p) {
            GLuint id = g.p->getProgram();
            if (id && glIsProgram(id) && g.z >= 0 && glGetUniformLocation(id, "uZ") == g.z) return g.p;
            g.p = nullptr;   // (its window is gone: full screen on / off)
        }
        auto* p = new CCGLProgram();
        bool ok = p->initWithVertexShaderByteArray(synca::shaders::GLASS_VERTEX, synca::shaders::GLASS_FRAGMENT);
        if (ok) {
            p->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
            p->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
            p->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
            ok = p->link();
        }
        if (ok) {
            GLint linked = 0;
            glGetProgramiv(p->getProgram(), GL_LINK_STATUS, &linked);
            ok = linked == GL_TRUE;
        }
        if (!ok) {
            log::warn("the glass panels are off: their shader does not compile on this graphics card");
            g.bad = true;
            p->release();
            ccGLInvalidateStateCache();
            return nullptr;
        }
        p->updateUniforms();
        GLuint id = p->getProgram();
        g.p = p;
        g.s = glGetUniformLocation(id, "uS");
        g.q = glGetUniformLocation(id, "uQ");
        g.z = glGetUniformLocation(id, "uZ");
        g.v = glGetUniformLocation(id, "uV");
        g.x = glGetUniformLocation(id, "uX");
        g.k = glGetUniformLocation(id, "uK");
        g.h = glGetUniformLocation(id, "uH");
        g.t = glGetUniformLocation(id, "uT");
        g.a = glGetUniformLocation(id, "uA");
        g.i = glGetUniformLocation(id, "uI");
        return p;
    }

    class Source : public CCNode {
    public:
        ~Source() override { g_behind.has = false; }
        void draw() override {
            if (!g_panels || !program(SOFT)) return;
            auto& b = g_behind;
            if (!b.sharp.take()) return;
            b.has = true;
            // the soft one changes slowly: every second frame is enough
            if (b.two && b.frame++ % 2) return;
            int w = 300, h = std::max(16, 300 * b.sharp.h / std::max(1, b.sharp.w));
            if (!b.one || b.one->h != h || !glIsTexture(b.one->texture->getName())) {
                b.one = std::make_unique<Target>();
                b.two = std::make_unique<Target>();
                if (!b.one->make(w, h) || !b.two->make(w, h)) {
                    b.one.reset();
                    b.two.reset();
                    g_glass.bad = true;
                    return;
                }
            }
            Palette none {};
            b.one->draw(SOFT, 0.f, { 1.f, 0.f }, none, b.sharp.tex);
            b.two->draw(SOFT, 0.f, { 0.f, 1.f }, none, b.one->texture->getName());
        }
    };

    class Pane : public CCNodeRGBA {
        float m_w = 0.f, m_h = 0.f;
    public:
        static Pane* create(float w, float h) {
            auto* s = new Pane();
            if (!s->init()) {
                delete s;
                return nullptr;
            }
            s->autorelease();
            s->m_w = w;
            s->m_h = h;
            s->setContentSize({ w, h });
            s->setCascadeOpacityEnabled(false);
            return s;
        }
        void draw() override {
            auto* p = glassProgram();
            if (!p) return;
            auto& g = g_glass;
            auto& b = g_behind;
            GLint view[4] {};
            glGetIntegerv(GL_VIEWPORT, view);
            bool has = b.has && b.two && b.sharp.tex;
            p->use();
            p->setUniformsForBuiltins();
            // how many of its own points the screen is wide
            CCPoint o = this->convertToWorldSpace({ 0.f, 0.f }), e = this->convertToWorldSpace({ 100.f, 0.f });
            float scale = std::max(0.05f, o.getDistance(e) / 100.f);
            auto win = CCDirector::get()->getWinSize();
            auto accentColor = themeColor({ 255, 110, 210 }), base = themeColor({ 22, 12, 34 });
            if (g.s >= 0) glUniform1i(g.s, 0);
            if (g.q >= 0) glUniform1i(g.q, 1);
            glUniform2f(g.z, m_w, m_h);
            if (g.v >= 0) glUniform4f(g.v, static_cast<float>(view[0]), static_cast<float>(view[1]), static_cast<float>(view[2]), static_cast<float>(view[3]));
            if (g.x >= 0) glUniform4f(g.x, win.width / scale, win.height / scale, 0.f, 0.f);
            if (g.k >= 0) glUniform1f(g.k, static_cast<float>(g_panels));
            if (g.h >= 0) glUniform1f(g.h, has ? 1.f : 0.f);
            if (g.t >= 0) glUniform1f(g.t, motion::settings.live && !motion::settings.reduced ? std::fmod(g_clock, 600.f) : 0.f);
            if (g.a >= 0) glUniform3f(g.a, accentColor.r / 255.f, accentColor.g / 255.f, accentColor.b / 255.f);
            if (g.i >= 0) glUniform3f(g.i, base.r / 255.f, base.g / 255.f, base.b / 255.f);
            GLint old0 = 0, old1 = 0;
            glActiveTexture(GL_TEXTURE1);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &old1);
            glBindTexture(GL_TEXTURE_2D, has ? b.two->texture->getName() : 0);
            glActiveTexture(GL_TEXTURE0);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &old0);
            glBindTexture(GL_TEXTURE_2D, has ? b.sharp.tex : 0);
            constexpr float E = 14.f;
            GLfloat at[8] = { -E, -E, m_w + E, -E, -E, m_h + E, m_w + E, m_h + E };
            GLfloat color[16];
            for (int i = 0; i < 16; ++i) color[i] = i % 4 == 3 ? this->getDisplayedOpacity() / 255.f : 1.f;
            ccGLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            ccGLEnableVertexAttribs(kCCVertexAttribFlag_PosColorTex);
            glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, at);
            glVertexAttribPointer(kCCVertexAttrib_TexCoords, 2, GL_FLOAT, GL_FALSE, 0, at);
            glVertexAttribPointer(kCCVertexAttrib_Color, 4, GL_FLOAT, GL_FALSE, 0, color);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(old0));
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(old1));
            glActiveTexture(GL_TEXTURE0);
            ccGLBlendFunc(CC_BLEND_SRC, CC_BLEND_DST);
        }
    };
}

void loadPanels() { g_panels = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("studio-panel-style", 0)), 0, 2); }

void setPanels(int style) {
    g_panels = std::clamp(style, 0, 2);
    Mod::get()->setSavedValue("studio-panel-style", static_cast<int64_t>(g_panels));
}

CCNode* glassPane(float w, float h) {
    if (!g_panels || !glassProgram()) return nullptr;
    return Pane::create(w, h);
}

CCNode* glassSource() {
    auto* s = new Source();
    s->init();
    s->autorelease();
    s->setID("sora-glass-source");
    return s;
}
// ---------------------------------------------------------------------------------------------------------------------- the turning cards

Tilt* Tilt::create(float w, float h, float degrees) {
    auto* t = new Tilt();
    if (!t->init()) {
        delete t;
        return nullptr;
    }
    t->autorelease();
    static float phase = 0.f;
    t->m_phase = phase += 1.7f;
    t->m_max = degrees;
    t->setContentSize({ w, h });
    t->ignoreAnchorPointForPosition(false);
    t->setAnchorPoint({ 0.5f, 0.5f });
    t->scheduleUpdate();
    return t;
}

void Tilt::swingIn(float degrees, float delay, float seconds) {
    m_swing = m_swingFrom = degrees;
    m_swingTo = 0.f;
    m_swingT = 0.f;
    m_swingDelay = delay;
    m_swingDur = std::max(0.01f, seconds);
}

void Tilt::swingOut(float degrees, float delay, float seconds) {
    m_swingFrom = m_swing;
    m_swingTo = degrees;
    m_swingT = 0.f;
    m_swingDelay = delay;
    m_swingDur = std::max(0.01f, seconds);
}

void Tilt::flyIn(CCPoint const& from, float delay, float seconds) {
    if (m_flyTo != 0.f || !this->isVisible()) m_fly = 0.f;   // (on its way out it turns back from where it is)
    this->setVisible(true);
    m_home = from;
    m_done = nullptr;
    m_flyFrom = m_fly;
    m_flyTo = 1.f;
    m_flyT = 0.f;
    m_flyDelay = delay;
    m_flyDur = std::max(0.01f, seconds);
}

void Tilt::flyOut(float seconds, std::function<void()> done) {
    m_done = std::move(done);
    m_flyFrom = m_fly;
    m_flyTo = 0.f;
    m_flyT = 0.f;
    m_flyDelay = 0.f;
    m_flyDur = std::max(0.01f, seconds);
}

// a soft light under the cursor, cut to the card's shape
void Tilt::moveShine(float k) {
    if (m_lift < 0.01f || motion::settings.quality < 2) {
        if (m_shine) m_shine->setVisible(false);
        return;
    }
    auto size = this->getContentSize();
    if (!m_shine) {
        auto* stencil = CCDrawNode::create();
        constexpr float E = 2.f, C = 14.f;
        CCPoint ring[8] = { { E, E + C }, { E + C, E }, { size.width - E - C, E }, { size.width - E, E + C }, { size.width - E, size.height - E - C },
            { size.width - E - C, size.height - E }, { E + C, size.height - E }, { E, size.height - E - C } };
        stencil->drawPolygon(ring, 8, { 1.f, 1.f, 1.f, 1.f }, 0.f, { 0.f, 0.f, 0.f, 0.f });
        m_shine = CCClippingNode::create(stencil);
        m_spot = CCSprite::create("synca-dot-glow.png"_spr);
        if (m_spot) {
            m_spot->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            m_spot->setColor(themeColor({ 255, 150, 226 }));
            m_spot->setScaleX(420.f / std::max(1.f, m_spot->getContentSize().width));
            m_spot->setScaleY(300.f / std::max(1.f, m_spot->getContentSize().height));
            m_spot->setPosition(this->convertToNodeSpace(geode::cocos::getMousePos()));
            m_shine->addChild(m_spot);
        }
        this->addChild(m_shine, -4);
    }
    m_shine->setVisible(true);
    if (!m_spot) return;
    CCPoint at = m_spot->getPosition(), to = this->convertToNodeSpace(geode::cocos::getMousePos());
    to.x = std::clamp(to.x, 0.f, size.width);
    to.y = std::clamp(to.y, 0.f, size.height);
    m_spot->setPosition(at + (to - at) * std::min(1.f, k * 2.2f));
    m_spot->setOpacity(static_cast<GLubyte>(46.f * std::clamp(m_lift, 0.f, 1.f)));
}

void Tilt::update(float dt) {
    if (!this->isVisible()) return;
    m_t += dt;
    if (m_flyDur > 0.f) {
        m_flyT += std::min(dt, 0.05f);
        float u = std::clamp((m_flyT - m_flyDelay) / m_flyDur, 0.f, 1.f);
        m_fly = m_flyFrom + (m_flyTo - m_flyFrom) * u;
        if (u >= 1.f) {
            m_flyDur = 0.f;
            if (m_flyTo == 0.f) {
                Ref<Tilt> self = this;
                this->setVisible(false);
                auto done = std::move(m_done);
                m_done = nullptr;
                if (done) done();
                return;
            }
        }
    }
    if (m_swingDur > 0.f) {
        m_swingT += std::min(dt, 0.05f);   // (a slow frame while the page is built never skips the swing)
        float u = std::clamp((m_swingT - m_swingDelay) / m_swingDur, 0.f, 1.f);
        float e = m_swingTo == 0.f ? 1.f - std::pow(1.f - u, 3.f) : u * u;
        m_swing = m_swingFrom + (m_swingTo - m_swingFrom) * e;
        if (u >= 1.f) m_swingDur = 0.f;
    }
    float wantX = 0.f, wantY = 0.f, lift = 0.f;
    if (motion::settings.quality >= 2 && !motion::settings.reduced) {
        float sway = 0.35f;
        wantX = std::sin(m_t * 0.7f + m_phase) * sway;
        wantY = std::cos(m_t * 0.53f + m_phase * 1.3f) * sway;
#ifdef GEODE_IS_WINDOWS
        auto win = CCDirector::get()->getWinSize();
        auto size = this->getContentSize();
        CCPoint centre = this->convertToWorldSpace({ size.width / 2.f, size.height / 2.f });
        CCPoint corner = this->convertToWorldSpace({ size.width, size.height });
        CCPoint mouse = geode::cocos::getMousePos();
        float dx = (mouse.x - centre.x) / std::max(1.f, win.width * 0.5f), dy = (mouse.y - centre.y) / std::max(1.f, win.height * 0.5f);
        wantY += std::clamp(dx, -1.f, 1.f) * m_max;
        wantX += std::clamp(-dy, -1.f, 1.f) * m_max * 0.8f;
        if (std::abs(mouse.x - centre.x) < std::abs(corner.x - centre.x) && std::abs(mouse.y - centre.y) < std::abs(corner.y - centre.y)) lift = 1.f;
#endif
    }
    float k = 1.f - std::exp(-dt * 7.f);
    m_ax += (wantX - m_ax) * k;
    m_ay += (wantY - m_ay) * k;
    m_lift += (lift - m_lift) * k;
#ifdef GEODE_IS_WINDOWS
    this->moveShine(k);
#endif
}

void Tilt::visit() {
    if (!m_bVisible || std::abs(m_swing) > 86.f) return;
    if (m_fly >= 1.f) {
        this->drawTurned();
        return;
    }
    if (m_fly <= 0.002f || !this->getParent()) return;
    // coming: it shoots out and settles a touch past its size; going: it gathers speed. The place, the size, the turn and the fade each have
    // a pace of their own
    bool coming = m_flyTo != 0.f;
    float u = m_fly, w = u - 1.f;
    float way = coming ? 1.f + w * w * w : u * u * (3.f - 2.f * u);
    float grow = coming ? 1.f + w * w * (2.1f * w + 1.1f) : way;
    float fade = coming ? std::min(1.f, u * 2.2f) : std::min(1.f, u * 1.5f);
    CCPoint c = this->getPosition(), home = this->getParent()->convertToNodeSpace(m_home);
    float size = 0.16f + 0.84f * grow;
    CCPoint at = home + (c - home) * way;
    bool veiled = fade < 0.995f && veilBegin();
    float swing = m_swing, ax = m_ax;
    m_swing += (1.f - way) * (home.x <= c.x ? -58.f : 58.f);
    m_ax += (1.f - way) * (home.y <= c.y ? 34.f : -34.f);
    kmGLPushMatrix();
    kmGLTranslatef(at.x, at.y, 0.f);
    kmGLScalef(size, size, 1.f);
    kmGLTranslatef(-c.x, -c.y, 0.f);
    this->drawTurned();
    kmGLPopMatrix();
    m_swing = swing;
    m_ax = ax;
    if (veiled) veilEnd(fade);
}

void windowIn(Tilt* panel, float delay) {
    if (!panel) return;
    auto win = CCDirector::get()->getWinSize();
    CCPoint from { win.width / 2.f, -win.height * 0.2f };
    synca::theme::pressedAt(from);
    bool move = motion::on(motion::settings.transitions);
    panel->flyIn(from, move ? motion::dur(delay) : 0.f, move ? motion::dur(0.52f) : 0.01f);
}

void windowOut(Tilt* panel, std::function<void()> done) {
    if (!panel || !panel->isVisible() || !panel->isRunning() || !motion::on(motion::settings.transitions)) {
        if (panel) panel->setVisible(false);
        if (done) done();
        return;
    }
    panel->flyOut(motion::dur(0.32f), std::move(done));
}

void burst(CCNode* parent, CCPoint const& at, float size, bool on) {
    if (!parent || motion::settings.quality < 1) return;
    auto* holder = CCNode::create();
    holder->setPosition(at);
    parent->addChild(holder, 60);
    ccColor3B hot = on ? themeColor({ 255, 96, 206 }) : ccColor3B { 176, 168, 190 };
    auto unit = [] { return static_cast<float>(std::rand() % 1000) / 999.f; };
    if (auto* flash = CCSprite::create("synca-dot-glow.png"_spr); flash && on) {
        flash->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        flash->setColor(hot);
        float k = size / std::max(1.f, flash->getContentSize().width);
        flash->setScale(k * 1.2f);
        flash->setOpacity(230);
        flash->runAction(CCSpawn::create(CCEaseExponentialOut::create(CCScaleTo::create(motion::dur(0.5f), k * 3.4f)), CCFadeOut::create(motion::dur(0.5f)), nullptr));
        holder->addChild(flash, 0);
    }
    for (int i = 0; i < (on ? 2 : 1); ++i) {
        auto* ring = hexLine(size, i ? 1.2f : 2.6f);
        if (!ring) continue;
        float k = ring->getScale();
        ring->setColor(i ? ccColor3B { 255, 255, 255 } : hot);
        ring->setScale(k * 0.7f);
        ring->runAction(CCSpawn::create(CCEaseExponentialOut::create(CCScaleTo::create(motion::dur(0.6f + 0.1f * i), k * (i ? 2.3f : 1.75f))),
            CCFadeOut::create(motion::dur(0.55f + 0.1f * i)), CCRotateBy::create(motion::dur(0.6f), i ? -40.f : 30.f), nullptr));
        holder->addChild(ring, 1);
    }
    int count = on ? 12 : 6;
    for (int i = 0; i < count; ++i) {
        auto* gem = on ? hexGem(size * (0.12f + 0.16f * unit())) : hexGem(size * (0.10f + 0.10f * unit()), { 176, 168, 190 }, { 96, 90, 112 });
        if (!gem) continue;
        float a = 6.2831853f * (static_cast<float>(i) + unit() * 0.7f) / static_cast<float>(count), far1 = size * (0.8f + 0.8f * unit()), t = motion::dur(0.45f + 0.35f * unit());
        gem->setPosition({ std::cos(a) * size * 0.3f, std::sin(a) * size * 0.3f });
        gem->runAction(CCSpawn::create(CCEaseExponentialOut::create(CCMoveTo::create(t, { std::cos(a) * far1, std::sin(a) * far1 })),
            CCEaseSineIn::create(CCScaleTo::create(t, 0.01f)), CCRotateBy::create(t, 240.f * (unit() - 0.5f)), nullptr));
        holder->addChild(gem, 2);
    }
    holder->runAction(CCSequence::create(CCDelayTime::create(motion::dur(1.f)), CCRemoveSelf::create(), nullptr));
}

namespace {
    class HoverLight : public CCNode {
    public:
        CCSprite* light = nullptr;
        CCNode* gem = nullptr;
        float t = 0.f, turn = 0.f;
        void onEnter() override {
            CCNode::onEnter();
            this->scheduleUpdate();
        }
        void onExit() override {
            this->unscheduleUpdate();
            CCNode::onExit();
        }
        void update(float dt) override {
            bool over = motion::mouseOver(this->getParent());
            float want = over ? 1.f : 0.f;
            if (t == want && !over) return;
            t += (want - t) * (1.f - std::exp(-std::min(dt, 0.05f) * 11.f));
            if (std::abs(want - t) < 0.004f) t = want;
            if (light) light->setOpacity(static_cast<GLubyte>(255.f * t));
            if (gem) gem->setRotation(turn + 180.f * t);
        }
    };
}

void hoverLight(CCNode* item, CCSprite* light, CCNode* gem) {
    if (light) light->setOpacity(0);
#ifdef GEODE_IS_WINDOWS
    if (!item) return;
    auto* h = new HoverLight();
    if (!h->init()) {
        delete h;
        return;
    }
    h->autorelease();
    h->light = light;
    h->gem = gem;
    if (gem) h->turn = gem->getRotation();
    item->addChild(h);
#endif
}

// what is drawn next is turned round `c` (a point of the space it is drawn in): one 4 x 4 matrix, z stays 0
void turnMatrix(CCPoint const& c, float degreesX, float degreesY, float scale) {
    constexpr float RAD = 0.01745329f, EYE = 1300.f;
    float ax = degreesX * RAD, ay = degreesY * RAD;
    float cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay);
    float wx = sy / EYE, wy = -sx * cy / EYE;
    float w0 = 1.f - wx * c.x - wy * c.y;
    float xx = cy * scale, xy = sx * sy * scale, yy = cx * scale;
    kmMat4 m;
    kmMat4Identity(&m);
    m.mat[0] = xx + c.x * wx;
    m.mat[1] = c.y * wx;
    m.mat[3] = wx;
    m.mat[4] = xy + c.x * wy;
    m.mat[5] = yy + c.y * wy;
    m.mat[7] = wy;
    m.mat[12] = -xx * c.x - xy * c.y + c.x * w0;
    m.mat[13] = -yy * c.y + c.y * w0;
    m.mat[15] = w0;
    kmGLMultMatrix(&m);
}

void Tilt::drawTurned() {
    if (m_clip) {
        auto size = this->getContentSize();
        CCPoint a = this->convertToWorldSpace({ -24.f, -24.f }), b = this->convertToWorldSpace({ size.width + 24.f, size.height + 24.f });
        CCPoint c0 = m_clip->convertToWorldSpace({ 0.f, 0.f }), c1 = m_clip->convertToWorldSpace({ m_clip->getContentSize().width, m_clip->getContentSize().height });
        if (std::max(a.y, b.y) < std::min(c0.y, c1.y) || std::min(a.y, b.y) > std::max(c0.y, c1.y)) return;
    }
    if (std::abs(m_ax) < 0.01f && std::abs(m_ay + m_swing + m_base) < 0.01f && m_lift < 0.01f) {
        CCNode::visit();
        return;
    }
    float scale = 1.f + 0.006f * m_lift;
    CCPoint c = this->getPosition();
    if (!this->isIgnoreAnchorPointForPosition()) {
        auto size = this->getScaledContentSize();
        c = c + CCPoint((0.5f - this->getAnchorPoint().x) * size.width, (0.5f - this->getAnchorPoint().y) * size.height);
    }
    kmGLPushMatrix();
    turnMatrix(c, m_ax, m_ay + m_swing + m_base, scale);
    CCNode::visit();
    kmGLPopMatrix();
}

// ---------------------------------------------------------------------------------------------------------------------------- the switch

namespace {
    class SwitchFlow : public CCNode {
        energy::Mesh m_mesh;
    public:
        static SwitchFlow* create() {
            auto* f = new SwitchFlow();
            if (!f->init()) {
                delete f;
                return nullptr;
            }
            f->autorelease();
            f->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
            return f;
        }
        // from the track's left end (0, 0) to the knob, `h` = the track's height
        void show(float length, float h, float power, float time) {
            m_mesh.v.clear();
            if (power < 0.02f || length < 6.f) return;
            auto hot = themeColor({ 255, 226, 247 }), pink = themeColor({ 255, 232, 248 }), violet = themeColor({ 236, 206, 255 });
            static std::vector<float> ts;
            energy::steps(ts, 0.f, 1.f, 16, false);
            auto calm = [&](float t) { return std::min(1.f, t * length / 9.f); };
            // a wave of light that runs to the knob, two strands round it
            m_mesh.band(ts, [&](float t, float off) { return CCPoint(t * length, off); }, [&](float) { return h * 0.13f; },
                [&](float t) { return energy::col(hot, std::pow(0.5f + 0.5f * std::sin(t * length * 0.16f - time * 5.6f), 3.f) * 0.85f * power * calm(t), 0.8f); }, h * 0.55f);
            for (int k = 0; k < 2; ++k) {
                auto phase = [&](float t) { return t * length * 0.23f - time * (k ? 5.2f : 4.3f) + static_cast<float>(k) * 3.1415927f; };
                m_mesh.band(ts, [&](float t, float off) { return CCPoint(t * length, std::sin(phase(t)) * h * 0.24f * calm(t) + off); },
                    [&](float t) { return 0.60f + 0.45f * std::max(0.f, std::cos(phase(t))); },
                    [&](float t) { return energy::col(k ? violet : pink, (0.50f + 0.50f * std::max(0.f, std::cos(phase(t)))) * power * calm(t), 0.4f); });
            }
            for (int i = 0; i < 4; ++i) {
                float seed = std::fmod(static_cast<float>(i) * 0.61803f, 1.f), u = std::fmod(seed + time * (0.55f + 0.3f * seed), 1.f), fade = std::sin(u * 3.1415927f);
                CCPoint p(u * length, std::sin(time * 2.7f + seed * 40.f) * h * 0.26f);
                m_mesh.spark(p, 1.7f + 1.3f * seed, time * 2.f + seed * 9.f, energy::col({ 255, 255, 255 }, 0.95f * fade * power, 0.4f));
            }
        }
        void draw() override { m_mesh.draw(this); }
    };
}

Switch* Switch::create(float w, float h, bool on) {
    auto* s = new Switch();
    if (!s->init()) {
        delete s;
        return nullptr;
    }
    s->autorelease();
    s->setContentSize({ w, h });
    s->ignoreAnchorPointForPosition(false);
    s->setAnchorPoint({ 0.5f, 0.5f });
    float th = std::min(20.f, h * 0.8f), tw = std::min(w, th * 2.2f), y = h / 2.f;
    s->m_mid = w - tw / 2.f;
    s->m_run = tw - th * 1.12f;
    if (auto* dark = hexBar(tw, th)) {
        dark->setPosition({ s->m_mid, y });
        s->addChild(dark, 0);
    }
    s->m_glow = CCSprite::create("synca-dot-glow.png"_spr);
    if (s->m_glow) {
        s->m_glow->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        s->m_glow->setColor(themeColor({ 255, 90, 206 }));
        s->m_glow->setPosition({ s->m_mid, y });
        s->addChild(s->m_glow, 0);
    }
    s->m_lit = hexBar(tw, th, PILL);
    if (s->m_lit) {
        s->m_lit->setPosition({ s->m_mid, y });
        s->addChild(s->m_lit, 1);
    }
    if ((s->m_flow = SwitchFlow::create())) {
        s->m_flow->setPosition({ s->m_mid - tw / 2.f + 4.f, y });
        s->addChild(s->m_flow, 2);
    }
    s->m_knob = CCNode::create();
    s->m_gem = hexGem(th * 1.12f, { 255, 255, 255 }, { 255, 222, 244 });
    if (s->m_gem) s->m_knob->addChild(s->m_gem, 0);
    s->m_ring = hexLine(th * 0.52f, 1.6f);
    if (s->m_ring) s->m_knob->addChild(s->m_ring, 1);
    s->addChild(s->m_knob, 3);
    s->m_t = s->m_to = on ? 1.f : 0.f;
    s->place();
    static int count = 0;
    s->m_wait = static_cast<float>(count++ % 9) / 9.f / 61.f;   // (the switches of a page are not all worked out in the same frame)
    if (on) s->scheduleUpdate();
    return s;
}

void Switch::set(bool on, bool instant) {
    m_to = on ? 1.f : 0.f;
    if (instant || motion::settings.quality == 0) {
        m_t = m_to;
        m_burst = 0.f;
        if (on) this->scheduleUpdate();
        else this->unscheduleUpdate();
        this->place();
        return;
    }
    if (on) m_burst = 1.f;
    this->scheduleUpdate();
}

void Switch::update(float dt) {
    bool flows = m_to > 0.f && energy::on();
    if (m_t == m_to && m_burst <= 0.f) {
        // at rest: off = nothing to do; on = the light goes on streaming (60 times a second, and only where somebody sees it)
        if (!flows) {
            this->place();
            this->unscheduleUpdate();
            return;
        }
        m_wait += std::min(dt, 0.05f);
        if (m_wait < 1.f / 61.f) return;
        m_spin += m_wait;
        m_wait = 0.f;
        if (geode::cocos::nodeIsVisible(this)) this->place();
        return;
    }
    float pace = std::max(0.25f, motion::settings.speed);
    m_spin += std::min(dt, 0.05f);
    m_t += (m_to - m_t) * (1.f - std::exp(-std::min(dt, 0.05f) * 13.f * pace));
    m_burst = std::max(0.f, m_burst - dt * 2.4f * pace);
    if (std::abs(m_to - m_t) < 0.004f) m_t = m_to;
    this->place();
}

void Switch::place() {
    float y = this->getContentSize().height / 2.f, bump = std::sin(m_t * 3.1415927f);
    auto mix = [this](ccColor3B a, ccColor3B b) {
        return ccColor3B { static_cast<GLubyte>(a.r + (b.r - a.r) * m_t), static_cast<GLubyte>(a.g + (b.g - a.g) * m_t), static_cast<GLubyte>(a.b + (b.b - a.b) * m_t) };
    };
    if (m_lit) m_lit->setOpacity(static_cast<GLubyte>(255.f * m_t));
    if (m_glow) {
        float grow = 1.f - m_burst;
        m_glow->setScaleX((m_run * 2.6f + 30.f * grow) / std::max(1.f, m_glow->getContentSize().width));
        m_glow->setScaleY((m_run * 1.7f + 30.f * grow) / std::max(1.f, m_glow->getContentSize().height));
        m_glow->setOpacity(static_cast<GLubyte>(200.f * m_burst * m_burst));
    }
    m_knob->setPosition({ m_mid - m_run / 2.f + m_run * m_t, y });
    m_knob->setRotation(180.f * m_t + 26.f * m_spin * m_t);
    if (m_flow) {
        float th = std::min(20.f, this->getContentSize().height * 0.8f);
        static_cast<SwitchFlow*>(m_flow)->show(m_knob->getPositionX() - m_flow->getPositionX(), th, energy::on() ? m_t : 0.f, m_spin);
    }
    m_knob->setScaleX(1.f + 0.22f * bump);
    m_knob->setScaleY(1.f - 0.10f * bump);
    if (m_gem) m_gem->setColor(mix({ 172, 156, 188 }, { 255, 255, 255 }));
    if (m_ring) m_ring->setColor(mix(themeColor({ 92, 66, 116 }), themeColor({ 240, 56, 168 })));
}

// ---------------------------------------------------------------------------------------------------------------------- painted hexagons

namespace {
    std::unordered_map<std::string, CCTexture2D*>& paints() {
        static std::unordered_map<std::string, CCTexture2D*> map;
        return map;
    }

    CCTexture2D* keep(std::string const& key, int w, int h, std::function<void(std::vector<uint8_t>&)> paint) {
        auto& map = paints();
        if (auto it = map.find(key); it != map.end()) return it->second;
        std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4, 0);
        paint(px);
        auto* t = new CCTexture2D();
        if (!t->initWithData(px.data(), kCCTexture2DPixelFormat_RGBA8888, w, h, CCSize(static_cast<float>(w), static_cast<float>(h)))) {
            t->release();
            t = nullptr;
        }
        else t->setAntiAliasTexParameters();
        map[key] = t;
        return t;
    }

    // the signed distance to a hexagon with its points left and right, half height r
    float hexDist(float x, float y, float r) {
        x = std::abs(x);
        y = std::abs(y);
        return std::max(y, x * 0.8660254f + y * 0.5f) - r;
    }
}

CCSprite* hexGem(float size, ccColor3B left, ccColor3B right) {
    int const N = size > 36.f ? 224 : 96;   // (a big one has its fine lines, a small one is not shrunk too far)
    auto a = themeColor(left), b = themeColor(right);
    auto key = fmt::format("gem:{}:{},{},{}:{},{},{}", N, a.r, a.g, a.b, b.r, b.g, b.b);
    auto* tex = keep(key, N, N, [&](std::vector<uint8_t>& px) {
        float r = N * 0.355f, k = N / 96.f;
        for (int py = 0; py < N; ++py) {
            for (int pxl = 0; pxl < N; ++pxl) {
                float x = pxl + 0.5f - N / 2.f, y = N / 2.f - py - 0.5f;
                float d = hexDist(x, y, r);
                float cover = std::clamp(0.5f - d, 0.f, 1.f);
                float t = std::clamp((x + r * 1.15f) / (r * 2.3f) * 0.75f + (r - y) / (2.f * r) * 0.25f, 0.f, 1.f);
                float c[3] = { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
                // cut like a stone: six bevelled sides, a dark groove, six faces that meet in the middle; each lit by how much it looks up left
                float inner = hexDist(x, y, r * 0.70f), core = hexDist(x, y, r * 0.44f);
                float side = std::round(std::atan2(y, x) / 1.0471976f - 0.5f) * 1.0471976f + 0.5235988f, look = std::cos(side - 2.1f);
                float light = inner > 0.f ? 0.88f + 0.40f * look : core > 0.f ? 0.98f - 0.13f * look : 1.05f + 0.05f * look;
                light += 0.10f * y / r;
                float groove = std::exp(-std::abs(inner) / (0.7f * k)) * 0.30f;
                float rim = std::exp(-std::abs(d + 1.5f * k) / (0.95f * k)) * (0.72f + 0.28f * look) + std::exp(-std::abs(inner + 1.6f * k) / (0.6f * k)) * (0.34f + 0.20f * look)
                    + std::exp(-std::abs(core) / (0.5f * k)) * 0.10f;
                // a soft shine over the upper left
                float sx = (x + r * 0.34f) / (r * 0.62f), sy = (y - r * 0.46f) / (r * 0.34f);
                rim += std::exp(-(sx * sx + sy * sy) * 1.6f) * 0.22f;
                for (auto& v : c) {
                    float lit = v * light * (1.f - groove);
                    v = std::clamp(lit + (255.f - lit) * std::clamp(rim, 0.f, 1.f) * 0.72f, 0.f, 255.f);
                }
                float glow = d > 0.f ? std::exp(-d / (5.f * k)) * 0.42f : 0.f;
                float alpha = cover + glow * (1.f - cover);
                uint8_t* q = &px[(static_cast<size_t>(py) * N + pxl) * 4];
                for (int i = 0; i < 3; ++i) q[i] = static_cast<uint8_t>(c[i]);
                q[3] = static_cast<uint8_t>(std::clamp(alpha, 0.f, 1.f) * 255.f + 0.5f);
            }
        }
    });
    if (!tex) return CCSprite::create("sparkle.png"_spr);
    auto* s = CCSprite::createWithTexture(tex);
    s->setScale(size / (0.82f * std::max(1.f, s->getContentSize().width)));   // the hexagon is 0.82 of the picture's width, the rest is its glow
    return s;
}

CCSprite* hexStand(bool lit) {
    constexpr float S = 4.f, HALF = 48.f, UP = 36.f, DOWN = 32.f, R = STAND_R, A = R * 0.8660254f, FLAT = STAND_FLAT, WALL = 8.f;
    constexpr int W = static_cast<int>(2.f * HALF * S), H = static_cast<int>((UP + DOWN) * S);
    auto a = themeColor(lit ? ccColor3B { 255, 74, 178 } : ccColor3B { 118, 104, 136 }), b = themeColor(lit ? ccColor3B { 142, 66, 255 } : ccColor3B { 62, 52, 80 });
    auto line = themeColor(lit ? ccColor3B { 255, 214, 244 } : ccColor3B { 196, 176, 214 }), ink = themeColor(lit ? ccColor3B { 58, 12, 74 } : ccColor3B { 30, 22, 42 });
    auto key = fmt::format("stand:{}:{},{},{}:{},{},{}:{},{},{}", lit, a.r, a.g, a.b, b.r, b.g, b.b, line.r, line.g, line.b);
    auto* tex = keep(key, W, H, [&](std::vector<uint8_t>& px) {
        using canvas_core::RGBA;
        auto pre = [](ccColor3B c, float al, float k = 1.f) {
            auto one = [&](GLubyte v) { return std::clamp(v / 255.f * k, 0.f, 1.f) * al; };
            return RGBA { one(c.r), one(c.g), one(c.b), al };
        };
        auto at = [&](float x, float y) {
            RGBA out { 0.f, 0.f, 0.f, 0.f };
            float tone = std::clamp(0.5f + x / (2.2f * R), 0.f, 1.f);
            auto body = energy::mix(a, b, tone);
            float top = hexDist(x, y / FLAT, A);                                                        // < 0: on the top face
            float edge = -FLAT * std::min(A, 2.f * (A - 0.8660254f * std::abs(x)));                     // the front edge of the top at this x
            float down = std::abs(x) <= R ? (edge - y) / WALL : 9.f;                                    // 0..1: on a wall
            // the light it throws on the floor
            float fx = x / (R + 9.f), fy = (y + WALL + 1.f) / (R * FLAT + 9.f), floor = std::exp(-(fx * fx + fy * fy) * 1.5f);
            out = lit ? canvas_core::scale(pre(body, 1.f), floor * 0.85f) : RGBA { 0.f, 0.f, 0.f, floor * 0.55f };
            if (lit && y > 0.f) {   // the beam over it
                float wide = R * (0.70f + 0.0045f * y), edgeSoft = canvas_core::smooth(wide, wide - 9.f, std::abs(x)), fade = 1.f - canvas_core::smooth(0.f, UP - 2.f, y);
                out = over(out, canvas_core::scale(pre(body, 0.6f, 1.25f), edgeSoft * fade * fade * 0.60f));
            }
            if (down >= 0.f && down <= 1.f) {
                float ax = std::abs(x), face = ax < R * 0.5f ? 0.70f : x < 0.f ? 0.92f : 0.46f;
                RGBA wall = pre(energy::mix(body, ink, 0.25f + 0.55f * down), 1.f, face * 1.15f);
                float strip = std::exp(-std::pow((down - 0.52f) / 0.13f, 2.f)) * canvas_core::smooth(1.2f, 3.2f, std::min(std::abs(ax - R * 0.5f), R - ax));
                wall = over(wall, pre(line, strip * (lit ? 0.95f : 0.22f)));
                wall = over(wall, pre(line, (1.f - canvas_core::smooth(0.f, 0.8f, std::abs(ax - R * 0.5f))) * 0.45f));   // its two upright edges
                wall = over(wall, pre(line, canvas_core::smooth(0.86f, 1.f, down) * 0.35f));
                out = over(out, wall);
            }
            if (top <= 0.f) {
                float far01 = std::clamp(0.5f + y / (2.f * A * FLAT), 0.f, 1.f);
                RGBA face = pre(energy::mix(body, ink, lit ? 0.42f - 0.22f * far01 : 0.34f - 0.20f * far01), 1.f);
                float r1 = hexDist(x, y / FLAT, A * 0.70f), r2 = hexDist(x, y / FLAT, A * 0.40f);
                if (r1 < 0.f) face = over(face, pre(lit ? body : line, lit ? 0.45f : 0.08f, 1.15f));
                if (lit) face = over(face, pre(line, std::exp(-(x * x + y * y / (FLAT * FLAT)) / (R * R * 0.16f)) * 0.75f));
                auto ring = [&](float dist, float w, float al) { face = over(face, pre(line, (1.f - canvas_core::smooth(w * 0.4f, w, std::abs(dist))) * al)); };
                ring(r1, 1.3f, lit ? 0.80f : 0.38f);
                ring(r2, 0.9f, lit ? 0.45f : 0.18f);
                ring(top + 1.1f, 1.9f, lit ? 1.f : 0.72f);
                out = over(out, face);
            }
            // (nothing reaches the edge of the picture)
            return canvas_core::scale(out, canvas_core::smooth(0.f, 9.f, HALF - std::abs(x)) * canvas_core::smooth(0.f, 9.f, y + DOWN));
        };
        for (int py = 0; py < H; ++py) {
            for (int pxl = 0; pxl < W; ++pxl) {
                RGBA sum { 0.f, 0.f, 0.f, 0.f };
                for (int s = 0; s < 4; ++s) {
                    auto c = at((pxl + 0.25f + 0.5f * (s & 1)) / S - HALF, UP - (py + 0.25f + 0.5f * (s >> 1)) / S);
                    sum = { sum.r + c.r * 0.25f, sum.g + c.g * 0.25f, sum.b + c.b * 0.25f, sum.a + c.a * 0.25f };
                }
                uint8_t* q = &px[(static_cast<size_t>(py) * W + pxl) * 4];
                float inv = sum.a > 1e-4f ? 1.f / sum.a : 0.f;
                q[0] = static_cast<uint8_t>(std::clamp(sum.r * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[1] = static_cast<uint8_t>(std::clamp(sum.g * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[2] = static_cast<uint8_t>(std::clamp(sum.b * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[3] = static_cast<uint8_t>(std::clamp(sum.a, 0.f, 1.f) * 255.f + 0.5f);
            }
        }
    });
    if (!tex) return CCSprite::create("sparkle.png"_spr);
    auto* s = CCSprite::createWithTexture(tex);
    s->setScale(2.f * HALF / std::max(1.f, s->getContentSize().width));
    s->setAnchorPoint({ 0.5f, DOWN / (UP + DOWN) });
    return s;
}

namespace {
    class HexFlow : public CCNode {
        energy::Mesh m_mesh;
        CCSprite* m_follow = nullptr;
        FlowStyle m_style = FLOW_GEM;
        float m_r = 20.f, m_time = 0.f, m_wait = 0.f, m_drawn = -1.f;
        CCPoint m_corner[7];

        CCPoint at(float t, float off) const {
            t = std::clamp(t, 0.f, 1.f) * 6.f;
            int side = std::min(5, static_cast<int>(t));
            auto p = (m_corner[side] + (m_corner[side + 1] - m_corner[side]) * (t - static_cast<float>(side))) * (m_r + off * 1.1547005f);
            return m_style == FLOW_STAND ? CCPoint(p.x, p.y * STAND_FLAT) : p;
        }

        // the power sign: an open ring and a bar, white, with a glow while it is on
        void sign(float power) {
            static std::vector<float> ts;
            auto glow = themeColor({ 255, 120, 214 });
            energy::steps(ts, 0.f, 1.f, 40, false);
            auto ring = [](float t, float off) {
                float a = 2.2f + (6.2831853f - 1.26f) * t;
                return CCPoint(std::cos(a) * (8.6f + off), std::sin(a) * (8.6f + off) - 1.f);
            };
            auto bar = [](float t, float off) { return CCPoint(off, 2.f + 8.6f * t); };
            float beat = 0.75f + 0.25f * std::sin(m_time * 2.4f);
            m_mesh.band(ts, ring, [](float) { return 1.3f; }, [&](float) { return energy::col(glow, 0.75f * power * beat, 1.f); }, 10.f);
            m_mesh.band(ts, ring, [](float) { return 1.3f; }, [&](float) { return energy::col({ 255, 255, 255 }, 0.72f + 0.28f * power); });
            energy::steps(ts, 0.f, 1.f, 2, false);
            m_mesh.band(ts, bar, [](float) { return 1.3f; }, [&](float) { return energy::col({ 255, 255, 255 }, 0.72f + 0.28f * power); });
        }

        void redraw(float power, bool alive) {
            m_mesh.v.clear();
            m_drawn = power;
            auto place = [this](float t, float off) { return at(t, off); };
            if (m_style == FLOW_POWER) {
                if (alive && power > 0.f) {   // a band of light crosses the stone every three seconds
                    float s = (std::fmod(m_time, 3.f) / 1.1f - 0.5f) * 2.f * m_r;
                    if (std::abs(s) < m_r) {
                        std::vector<float> ts { 0.f, 1.f };
                        float inside = m_r - 4.f;
                        m_mesh.band(ts, [&](float t, float off) {
                            float x = std::clamp(s + off, -inside * 0.8660254f, inside * 0.8660254f);
                            return CCPoint(x, (2.f * t - 1.f) * (inside - 0.5773503f * std::abs(x)));
                        }, [](float) { return 1.5f; }, [&](float) { return energy::col({ 255, 255, 255 }, 0.34f * power, 0.8f); }, 9.f);
                    }
                }
                sign(power);
            }
            if (power < 0.01f) return;
            if (m_style == FLOW_STAND && alive) {   // sparks rise in the beam
                auto pink = themeColor({ 255, 110, 206 }), hot = themeColor({ 255, 222, 246 });
                for (int i = 0; i < 9; ++i) {
                    float seed = std::fmod(static_cast<float>(i) * 0.61803f + 0.13f, 1.f), u = std::fmod(seed + m_time * (0.22f + 0.20f * std::fmod(seed * 5.7f, 1.f)), 1.f);
                    CCPoint p((std::fmod(seed * 9.31f, 1.f) * 2.f - 1.f) * m_r * 0.66f + 2.f * std::sin(m_time * 1.7f + seed * 30.f), u * 34.f - 3.f);
                    float fade = std::sin(u * 3.1415927f) * power, size = 1.2f + 1.3f * std::fmod(seed * 3.7f, 1.f);
                    m_mesh.light(p, size * 2.6f, energy::col(pink, 0.55f * fade, 1.f), 8);
                    m_mesh.spark(p, size * 2.f, m_time + seed * 12.f, energy::col(hot, 0.95f * fade, 0.4f));
                }
            }
            if (m_style == FLOW_POWER) energy::loop(m_mesh, place, 1.7f, m_time, alive, power, 5, 2.6f);
            else if (m_style == FLOW_STAND) energy::loop(m_mesh, place, 1.2f, m_time, alive, power, 4, 2.4f);
            else energy::loop(m_mesh, place, 1.2f, m_time, alive, power, 5, 1.8f);
        }

    public:
        static HexFlow* create(float radius, FlowStyle style, CCSprite* follow) {
            auto* f = new HexFlow();
            if (!f->init()) {
                delete f;
                return nullptr;
            }
            f->autorelease();
            f->m_r = radius;
            f->m_style = style;
            f->m_follow = follow;
            for (int i = 0; i < 7; ++i) {
                float a = (style == FLOW_POWER ? 1.5707963f : 3.1415927f) - 1.0471976f * static_cast<float>(i);
                f->m_corner[i] = CCPoint(std::cos(a), std::sin(a));
            }
            f->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
            f->scheduleUpdate();
            return f;
        }
        void update(float dt) override {
            float power = m_follow ? m_follow->getOpacity() / 255.f : 1.f;
            bool alive = energy::on();
            if (power <= 0.f && m_drawn == 0.f) return;
            m_time += std::min(dt, 0.05f);
            m_wait -= dt;
            if (power == m_drawn && (!alive || m_wait > 0.f)) return;
            if (m_drawn >= 0.f && !geode::cocos::nodeIsVisible(this)) return;
            m_wait = 1.f / 90.f;
            redraw(power, alive);
        }
        void draw() override { m_mesh.draw(this); }
    };
}

CCNode* hexFlow(float radius, FlowStyle style, CCSprite* follow) { return HexFlow::create(radius, style, follow); }

CCSprite* hexBar(float w, float h, BarStyle style, ccColor3B left, ccColor3B right) {
    using namespace canvas_core;
    constexpr float P = 12.f;
    float s = std::max(w, h) > 700.f ? 2.f : 3.f;
    w = std::max(8.f, std::round(w / 2.f) * 2.f);
    h = std::max(6.f, std::round(h));
    auto a = themeColor(left), b = themeColor(right);
    auto glowC = themeColor({ 255, 92, 222 }), lineC = themeColor({ 255, 186, 236 }), inkA = themeColor({ 34, 13, 50 }), inkB = themeColor({ 14, 5, 26 });
    int W = static_cast<int>((w + 2.f * P) * s), H = static_cast<int>((h + 2.f * P) * s);
    auto key = fmt::format("bar:{:.0f}:{:.0f}:{}:{},{},{}:{},{},{}:{},{},{}", w, h, static_cast<int>(style), a.r, a.g, a.b, b.r, b.g, b.b, inkA.r, inkA.g, inkA.b);
    auto* tex = keep(key, W, H, [&](std::vector<uint8_t>& px) {
        auto pre = [](ccColor3B c, float al) { return canvas_core::RGBA { c.r / 255.f * al, c.g / 255.f * al, c.b / 255.f * al, al }; };
        for (int py = 0; py < H; ++py) {
            float y = (static_cast<float>(H - py) - 0.5f) / s - P;
            float ty = std::clamp(1.f - y / h, 0.f, 1.f);
            for (int pxl = 0; pxl < W; ++pxl) {
                float x = (static_cast<float>(pxl) + 0.5f) / s - P;
                float tx = std::clamp(x / w, 0.f, 1.f);
                float d = shapeDist(x, y, w, h, 0.f, true);
                float cover = std::clamp(0.5f - d * s, 0.f, 1.f);
                canvas_core::RGBA out { 0.f, 0.f, 0.f, 0.f };
                if (style == PILL) {
                    canvas_core::RGBA body = canvas_core::lerp(pre(a, 1.f), pre(b, 1.f), std::clamp(tx * 0.9f + ty * 0.1f, 0.f, 1.f));
                    if (d > 0.f) out = canvas_core::scale(canvas_core::lerp(pre(glowC, 1.f), pre(b, 1.f), tx), std::exp(-d / 3.4f) * 0.55f);
                    body = over(body, canvas_core::scale({ 1.f, 1.f, 1.f, 1.f }, (1.f - canvas_core::smooth(0.f, 0.6f, ty)) * 0.14f));
                    body = over(body, canvas_core::scale({ 1.f, 1.f, 1.f, 1.f }, (1.f - canvas_core::smooth(0.f, 0.9f, std::abs(d + 0.7f))) * 0.45f));
                    out = over(out, canvas_core::scale(body, cover));
                }
                else {
                    if (d > 0.f) out = over({ 0.f, 0.f, 0.f, std::exp(-d / 4.f) * 0.30f }, canvas_core::scale(pre(glowC, 1.f), std::exp(-d / 3.f) * 0.12f));
                    canvas_core::RGBA body = canvas_core::lerp(pre(inkA, 0.78f), pre(inkB, 0.84f), ty);
                    float ends = std::exp(-std::min(x, w - x) / 60.f);
                    body = over(body, canvas_core::scale(pre(glowC, 1.f), 0.10f * ends));
                    body = over(body, canvas_core::scale(pre(lineC, 1.f), (1.f - canvas_core::smooth(0.f, 0.85f, std::abs(d + 0.7f))) * (0.30f + 0.55f * ends)));
                    out = over(out, canvas_core::scale(body, cover));
                    if (style == FADED) out = canvas_core::scale(out, canvas_core::smooth(-2.f, 54.f, std::min(x, w - x)));
                }
                uint8_t* q = &px[(static_cast<size_t>(py) * W + pxl) * 4];
                float al = std::clamp(out.a, 0.f, 1.f), inv = al > 1e-4f ? 1.f / al : 0.f;
                q[0] = static_cast<uint8_t>(std::clamp(out.r * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[1] = static_cast<uint8_t>(std::clamp(out.g * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[2] = static_cast<uint8_t>(std::clamp(out.b * inv, 0.f, 1.f) * 255.f + 0.5f);
                q[3] = static_cast<uint8_t>(al * 255.f + 0.5f);
            }
        }
    });
    if (!tex) return CCSprite::create("sparkle.png"_spr);
    auto* sprite = CCSprite::createWithTexture(tex);
    sprite->setScale((w + 2.f * P) / std::max(1.f, sprite->getContentSize().width));
    return sprite;
}

CCSprite* hexLine(float size, float line) {
    int N = size > 260.f ? 768 : size > 90.f ? 384 : 128;
    float px1 = N * 0.94f / std::max(1.f, size);   // picture pixels per point
    float thick = std::max(1.1f, line * px1);
    auto* tex = keep(fmt::format("line:{}:{:.1f}", N, thick), N, N, [&](std::vector<uint8_t>& px) {
        float r = N * 0.47f * 0.8660254f - thick;
        for (int py = 0; py < N; ++py) {
            for (int pxl = 0; pxl < N; ++pxl) {
                float d = std::abs(hexDist(pxl + 0.5f - N / 2.f, py + 0.5f - N / 2.f, r)) - thick * 0.5f;
                float a = std::clamp(0.5f - d, 0.f, 1.f);
                uint8_t* q = &px[(static_cast<size_t>(py) * N + pxl) * 4];
                q[0] = q[1] = q[2] = 255;
                q[3] = static_cast<uint8_t>(a * 255.f + 0.5f);
            }
        }
    });
    if (!tex) return CCSprite::create("sparkle.png"_spr);
    auto* s = CCSprite::createWithTexture(tex);
    s->setScale(size / (0.94f * std::max(1.f, s->getContentSize().width)));
    return s;
}

CCTexture2D* themedArt(char const* file) {
    auto key = fmt::format("art:{}:{}:{:.0f}:{:.2f}", file, studio.themeIndex, g_accentHue, g_accentSat);
    auto& map = paints();
    if (auto it = map.find(key); it != map.end()) return it->second;
    auto path = compat::resourcesDir() / file;
    std::error_code ec;
    auto* image = new CCImage();
    CCTexture2D* tex = nullptr;
    if (std::filesystem::exists(path, ec) && image->initWithImageFile(path.generic_string().c_str()) && image->getData() && image->hasAlpha() &&
        image->getBitsPerComponent() == 8) {
        int w = image->getWidth(), h = image->getHeight();
        auto const* from = reinterpret_cast<uint8_t const*>(image->getData());
        bool pre = image->isPremultipliedAlpha();
        tex = keep(key, w, h, [&](std::vector<uint8_t>& px) {
            for (size_t i = 0; i < px.size(); i += 4) {
                uint8_t a = from[i + 3];
                if (!a) continue;
                auto whole = [&](uint8_t v) { return static_cast<GLubyte>(pre ? std::min(255, (v * 255 + a / 2) / a) : v); };
                auto c = themeColor({ whole(from[i]), whole(from[i + 1]), whole(from[i + 2]) });
                px[i] = c.r;
                px[i + 1] = c.g;
                px[i + 2] = c.b;
                px[i + 3] = a;
            }
        });
    }
    else map[key] = nullptr;
    image->release();
    return tex;
}

CCNode* cardPanel(float w, float h, bool gems) {
    auto* holder = CCNode::create();
    holder->setContentSize({ w, h });
    holder->ignoreAnchorPointForPosition(false);
    holder->setAnchorPoint({ 0.5f, 0.5f });
    bool glass = false;
    if (auto* pane = glassPane(w, h)) {
        glass = true;
        holder->addChild(pane);
        gems = gems && g_panels != P_LIQUID;   // (round corners: nothing to sit on)
    }
    // one small painted card is stretched to every size: its corners keep their shape
    constexpr float BW = 150.f, BH = 150.f, S = 3.f, P = canvas_core::PAD;
    constexpr int W = static_cast<int>((BW + 2.f * P) * S), H = static_cast<int>((BH + 2.f * P) * S);
    auto* tex = glass ? nullptr : keep(fmt::format("card:{}:{:.0f}:{:.2f}", studio.themeIndex, g_accentHue, g_accentSat), W, H, [&](std::vector<uint8_t>& px) {
        uint8_t base[4] = { 24, 12, 38, 255 };
        canvas_core::paint(px, W, H, S, BW, BH, 15.f, canvas_core::DARK, base, 1.f, [](canvas_core::C3 c) {
            auto t = themeColor({ c.r, c.g, c.b });
            return canvas_core::C3 { t.r, t.g, t.b };
        });
    });
    if (tex) {
        float cap = (P + 46.f) * S, k = 1.f;
        if (auto* nine = artNine(tex, cap, cap, cap, cap, 1.f / S, k)) {
            // a card smaller than its two caps is painted at its own size
            float full = 2.f * cap / S + 2.f;
            if (w + 2.f * P < full || h + 2.f * P < full) {
                if (auto* own = paintedPanel(w, h, 13.f, GlassKind::Dark, ccc4(24, 12, 38, 255))) {
                    own->setPosition({ w / 2.f, h / 2.f });
                    holder->addChild(own);
                }
            }
            else {
                nine->setContentSize({ (w + 2.f * P) * S * k, (h + 2.f * P) * S * k });
                nine->setPosition({ w / 2.f, h / 2.f });
                holder->addChild(nine);
            }
        }
    }
    if (gems) {
        float off = 5.5f;
        for (int i = 0; i < 2; ++i) {
            auto* gem = hexGem(i ? 10.f : 13.f);
            gem->setPosition(i ? CCPoint(w - off, off) : CCPoint(off, h - off));
            holder->addChild(gem, 2);
            if (motion::settings.quality >= 1 && studio.fxLevel >= 1) {
                float s = gem->getScale();
                gem->runAction(CCRepeatForever::create(CCSequence::create(CCEaseSineInOut::create(CCScaleTo::create(1.6f + i * 0.3f, s * 1.18f)),
                    CCEaseSineInOut::create(CCScaleTo::create(1.6f + i * 0.3f, s)), nullptr)));
            }
        }
    }
    return holder;
}

CCNode* hexCluster(float size, float delay) {
    auto* holder = CCNode::create();
    struct H {
        float x, y, s, spin;
        bool solid;
    };
    static constexpr H SET[6] = { { 0.f, 0.f, 1.f, 26.f, false }, { 0.f, 0.f, 0.62f, -18.f, false }, { 0.f, 0.f, 0.30f, 0.f, true },
        { 0.62f, 0.34f, 0.24f, 0.f, true }, { -0.52f, 0.52f, 0.15f, 0.f, true }, { 0.40f, -0.56f, 0.18f, 14.f, false } };
    int index = 0;
    for (auto const& h : SET) {
        CCSprite* s = h.solid ? hexGem(size * h.s) : hexLine(size * h.s, 1.3f);
        if (!s) continue;
        if (!h.solid) {
            s->setColor(themeColor(index == 0 ? ccColor3B { 255, 120, 214 } : ccColor3B { 186, 116, 255 }));
            s->setOpacity(190);
        }
        s->setPosition({ h.x * size * 0.62f, h.y * size * 0.62f });
        holder->addChild(s, index);
        if (motion::settings.quality >= 1) {
            if (h.spin != 0.f) s->runAction(CCRepeatForever::create(CCRotateBy::create(std::abs(h.spin), h.spin > 0.f ? 360.f : -360.f)));
            float keepScale = s->getScale();
            s->setScale(0.01f);
            s->runAction(CCSequence::create(CCDelayTime::create(motion::dur(delay + 0.07f * index)),
                CCEaseBackOut::create(CCScaleTo::create(motion::dur(0.5f), keepScale)), nullptr));
        }
        ++index;
    }
    return holder;
}

}
