#include "macro.hpp"
#include "features.hpp"
#include "macro_guide.hpp"
#include "macro_session.hpp"
#include "input_scheduler.hpp"

// MACRO 2.0, milestone 6: THE CLICK GUIDE. See macro_guide.hpp.
//
// TIME. A note's distance is the macro's step of the click minus the game's step counter now (smoothed between steps by the frame time),
// so the lane and the circles follow the game's own clock: a slow frame, the frame stepper or a pause move them exactly as the game moves.
// Where: the macro's own record of where the icon was when it pressed (every event keeps it).

namespace synca::mc::guide {

    namespace {
        constexpr float AHEAD_S = 3.f;      // the circles close over 3 seconds
        constexpr float AFTER_S = 0.18f;    // a note stays this long after its step, fading

        struct Settings {
            bool on = false;
            bool circles = true;
            bool lane = true;
            bool line = true;
            int snap = 0;        // ticks (at 240 TPS) a press may come early and be held for the macro's step; 0 = off
            bool letGo = false;
        } settings;

        struct Snap {
            bool active = false;
            int frame = -1;      // the macro's step the press is given at
        } snap;

        struct Held {
            bool active = false;
            int pressId = -1;
            int releaseFrame = -1;
        } held;
        bool swallowRelease = false;

        PlayLayer* owner = nullptr;
        CCDrawNode* world = nullptr;     // in the level (moves with the camera)
        CCDrawNode* screen = nullptr;    // the rhythm lane (on the screen)
        CCNode* ticker = nullptr;

        // premultiplied, as the draw nodes blend
        ccColor4F rgba(int r, int g, int b, float a) {
            return { r / 255.f * a, g / 255.f * a, b / 255.f * a, a };
        }

        ccColor4F alphaOf(ccColor4F c, float a) {
            float k = c.a > 0.0001f ? a / c.a : 0.f;
            return { c.r * k, c.g * k, c.b * k, a };
        }

        void ring(CCDrawNode* d, CCPoint c, float r, float width, ccColor4F color) {
            CCPoint pts[28];
            for (int i = 0; i < 28; ++i) {
                float a = 6.2831853f * static_cast<float>(i) / 28.f;
                pts[i] = CCPoint(c.x + r * std::cos(a), c.y + r * std::sin(a));
            }
            d->drawPolygon(pts, 28, { 0.f, 0.f, 0.f, 0.f }, width, color);
        }

        void bang(CCDrawNode* d, CCPoint c, float size, ccColor4F color) {
            // a "!" made of a bar and a dot
            d->drawSegment({ c.x, c.y + size * 0.15f }, { c.x, c.y + size }, size * 0.16f, color);
            neonDisc(d, { c.x, c.y - size * 0.15f }, size * 0.12f, color, 8);
        }

        bool levelMatches(PlayLayer* layer) {
            auto const& m = macro();
            if (m.events.empty() || !layer || !layer->m_level) return false;
            int id = layer->m_level->m_levelID.value();
            if (m.levelId != 0) return m.levelId == id;
            return m.levelName == std::string(layer->m_level->m_levelName);
        }

        bool active(PlayLayer* layer) {
            if (!settings.on || !layer || features::showcase() || editorOpen()) return false;
            auto s = state();
            if (s == State::Recording || s == State::Playing) return false;
            return levelMatches(layer);
        }

        // the counter's unit per step, read from the macro's path once per macro (not every frame)
        int unitOf() {
            static size_t pathSize = static_cast<size_t>(-1);
            static size_t events = 0;
            static int unit = 1;
            auto const& m = macro();
            if (m.path.size() != pathSize || m.events.size() != events) {
                pathSize = m.path.size();
                events = m.events.size();
                unit = std::max(1, stepUnit(m));
            }
            return unit;
        }

        float stepsPerSecond() {
            return static_cast<float>(std::max(240, buf.tps)) * static_cast<float>(unitOf());
        }

        Window const* windowOf(int pressId) {
            for (auto const& w : macro().windows) {
                if (w.id == pressId) return &w;
            }
            return nullptr;
        }

        Event const* byId(int id) {
            for (auto const& e : macro().events) {
                if (e.id == id) return &e;
            }
            return nullptr;
        }

        // the first macro press (recorded, not added) at or after `frame`
        Event const* nextPress(int frame) {
            auto const& list = macro().events;
            auto it = std::lower_bound(list.begin(), list.end(), frame, [](Event const& e, int f) { return e.frame < f; });
            for (; it != list.end(); ++it) {
                if (it->down && it->player == 1 && !(it->flags & FLAG_SYNC)) return &*it;
            }
            return nullptr;
        }

        // the macro press nearest to `frame` within `range` (for LET GO: which click your hold is)
        Event const* pressNear(int frame, int range) {
            Event const* best = nullptr;
            for (auto const& e : macro().events) {
                if (e.frame > frame + range) break;
                if (!e.down || e.player != 1 || (e.flags & FLAG_SYNC) || e.frame < frame - range) continue;
                if (!best || std::abs(e.frame - frame) < std::abs(best->frame - frame)) best = &e;
            }
            return best;
        }

        void give(PlayLayer* layer, bool down) {
            sched::execute(layer, down, true, sched::Source::Guide);
        }

        void ensureNodes(PlayLayer* layer) {
            if (owner == layer) return;
            owner = layer;
            world = nullptr;
            screen = nullptr;
            ticker = nullptr;
            auto* host = layer->m_objectLayer;
            if (!host) return;
            world = CCDrawNode::create();
            world->setID("synca-guide-world");
            host->addChild(world, 9970);
            screen = CCDrawNode::create();
            screen->setID("synca-guide-lane");
            layer->addChild(screen, 1003);
        }

        void drawGuide(PlayLayer* layer, float now) {
            world->clear();
            screen->clear();
            auto const& list = macro().events;
            float sps = stepsPerSecond();
            float from = now - AFTER_S * sps, to = now + AHEAD_S * sps;
            auto first = std::lower_bound(list.begin(), list.end(), static_cast<int>(std::floor(from)), [](Event const& e, int f) { return e.frame < f; });
            auto win = CCDirector::get()->getWinSize();
            // THE LANE: the hit line on the left, 3 seconds of clicks to its right
            float x0 = 46.f, x1 = win.width - 18.f, y = win.height - 14.f;
            float pps = (x1 - x0) / (AHEAD_S * sps);
            if (settings.lane) {
                CCPoint band[4] = { { x0 - 16.f, y - 9.f }, { x1, y - 9.f }, { x1, y + 9.f }, { x0 - 16.f, y + 9.f } };
                screen->drawPolygon(band, 4, rgba(10, 6, 16, 0.45f), 0.f, rgba(0, 0, 0, 0));
                screen->drawSegment({ x0, y - 10.f }, { x0, y + 10.f }, 1.4f, rgba(255, 255, 255, 0.9f));
            }
            float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(layer->m_gameState.m_levelTime) * 14.f);
            for (auto it = first; it != list.end() && static_cast<float>(it->frame) <= to; ++it) {
                auto const& e = *it;
                if (e.player != 1 || (e.flags & FLAG_SYNC)) continue;
                float dt = (static_cast<float>(e.frame) - now) / sps;   // seconds until it, negative = past
                float fade = dt >= 0.f ? 1.f : std::clamp(1.f + dt / AFTER_S, 0.f, 1.f);
                auto const* w = e.down ? windowOf(e.id) : nullptr;
                bool tight = w && w->early + w->late + 1 <= 2;
                float size = w ? std::clamp(5.f + 1.1f * static_cast<float>(w->early + w->late), 5.f, 14.f) : 8.f;
                ccColor4F c = tight ? rgba(255, 60, 70, 0.95f * fade) : e.down ? rgba(255, 90, 200, 0.95f * fade) : rgba(255, 180, 80, 0.85f * fade);
                // the lane
                if (settings.lane) {
                    float x = x0 + (static_cast<float>(e.frame) - now) * pps;
                    if (e.down) {
                        if (auto const* r = e.pair >= 0 ? byId(e.pair) : nullptr) {
                            float xr = x0 + (static_cast<float>(r->frame) - now) * pps;
                            if (xr > x0 - 16.f) screen->drawSegment({ std::max(x, x0 - 16.f), y }, { std::min(xr, x1), y }, 2.2f, rgba(255, 120, 210, 0.5f * fade));
                        }
                        if (x >= x0 - 16.f && x <= x1) {
                            neonDisc(screen, { x, y }, size * 0.55f, c, 14);
                            if (!w) neonDisc(screen, { x, y }, size * 0.25f, rgba(10, 6, 16, 0.9f), 10);   // not measured: hollow
                            if (tight) bang(screen, { x, y + 10.f }, 7.f + 2.f * pulse, rgba(255, 60, 70, fade));
                        }
                    }
                    else if (x >= x0 - 16.f && x <= x1) {
                        CCPoint sq[4] = { { x - 3.f, y - 3.f }, { x + 3.f, y - 3.f }, { x + 3.f, y + 3.f }, { x - 3.f, y + 3.f } };
                        screen->drawPolygon(sq, 4, c, 0.f, c);
                    }
                }
                if (!e.down) continue;
                CCPoint at { e.x, e.y };
                // the vertical line through the spot
                if (settings.line) world->drawSegment({ at.x, at.y - 150.f }, { at.x, at.y + 150.f }, 0.8f, rgba(255, 255, 255, 0.18f * fade));
                if (!settings.circles) continue;
                // the hold: a line to where the macro released
                if (auto const* r = e.pair >= 0 ? byId(e.pair) : nullptr) {
                    world->drawSegment(at, { r->x, r->y }, 2.f, rgba(255, 120, 210, 0.35f * fade));
                    CCPoint sq[4] = { { r->x - 3.f, r->y - 3.f }, { r->x + 3.f, r->y - 3.f }, { r->x + 3.f, r->y + 3.f }, { r->x - 3.f, r->y + 3.f } };
                    world->drawPolygon(sq, 4, rgba(255, 180, 80, 0.7f * fade), 0.f, rgba(0, 0, 0, 0));
                }
                // the note and its approach circle (closing over 3 s)
                float note = size + 4.f;
                world->drawDot(at, note, alphaOf(c, 0.28f * fade));
                ring(world, at, note, 1.6f, c);
                if (dt > 0.f) {
                    float r = note + 54.f * (dt / AHEAD_S);
                    ring(world, at, r, 1.4f, alphaOf(c, (0.25f + 0.75f * (1.f - dt / AHEAD_S)) * fade));
                }
                if (tight) bang(world, { at.x, at.y + note + 8.f }, 10.f + 3.f * pulse, rgba(255, 60, 70, fade));
            }
        }

        class Ticker : public CCNode {
        public:
            PlayLayer* layer = nullptr;
            int lastFrame = -1;
            float smooth = 0.f;

            static Ticker* create(PlayLayer* layer) {
                auto* t = new Ticker();
                if (t && t->init()) {
                    t->autorelease();
                    t->layer = layer;
                    return t;
                }
                delete t;
                return nullptr;
            }

            void update(float dt) override {
                if (!layer || GameManager::get()->m_playLayer != layer || owner != layer || !world || !screen) return;
                bool on = active(layer);
                world->setVisible(on);
                screen->setVisible(on);
                if (!on) return;
                int f = macro::frameNow(layer);
                if (f != lastFrame) {
                    lastFrame = f;
                    smooth = static_cast<float>(f);
                }
                else if (!layer->m_isPaused) {
                    smooth = std::min(smooth + dt * stepsPerSecond(), static_cast<float>(f + unitOf()));
                }
                drawGuide(layer, smooth);
            }
        };
    }

    void load() {
        auto* mod = Mod::get();
        settings.on = mod->getSavedValue<bool>("guide-on", false);
        settings.circles = mod->getSavedValue<bool>("guide-circles", true);
        settings.lane = mod->getSavedValue<bool>("guide-lane", true);
        settings.line = mod->getSavedValue<bool>("guide-line", true);
        settings.snap = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("guide-snap", 0)), 0, 12);
        settings.letGo = mod->getSavedValue<bool>("guide-letgo", false);
        if (!settings.on) {
            snap = {};
            held = {};
            swallowRelease = false;
        }
    }

    bool isOn() {
        return settings.on;
    }

    void beforeStep(PlayLayer* layer) {
        if (!layer || buf.simulating) return;
        if (settings.on) {
            ensureNodes(layer);
            if (owner == layer && !ticker) {
                ticker = Ticker::create(layer);
                if (ticker) {
                    ticker->setID("synca-guide-ticker");
                    layer->addChild(ticker);
                    ticker->scheduleUpdate();
                }
            }
        }
        if (!active(layer)) {
            if (snap.active) {
                give(layer, true);   // the guide went off while a press waited: it goes now
                snap = {};
            }
            held = {};
            return;
        }
        int f = macro::frameNow(layer);
        // SNAP: the held press is given at the macro's step
        if (snap.active && f >= snap.frame) {
            int at = snap.frame;
            snap = {};
            give(layer, true);
            say("GUIDE: your early press was given at the macro's step {}", at);
        }
        // LET GO: your hold ends at the macro's release
        if (settings.letGo && held.active && f >= held.releaseFrame) {
            held.active = false;
            if (layer->m_player1 && gameHolds(layer->m_player1)) {
                give(layer, false);
                swallowRelease = true;
                say("GUIDE: let go at the macro's release (step {})", f);
            }
        }
    }

    bool onRawInput(PlayLayer* layer, bool down, bool isPlayer1) {
        if (!isPlayer1 || buf.simulating || buf.injecting || !active(layer)) return false;
        int now = macro::inputFrame(layer);
        int u = unitOf();
        if (!down) {
            if (swallowRelease) {
                swallowRelease = false;
                return true;   // the guide let go for you already
            }
            if (snap.active) {
                // released before the macro's step came: the press goes now, then this release
                snap = {};
                give(layer, true);
            }
            held = {};
            return false;
        }
        swallowRelease = false;
        // which macro click this press is (for LET GO)
        if (settings.letGo) {
            if (auto const* p = pressNear(now, st(8) * u); p && p->pair >= 0) {
                if (auto const* r = byId(p->pair)) {
                    held.active = true;
                    held.pressId = p->id;
                    held.releaseFrame = r->frame;
                }
            }
        }
        // SNAP (early only): a press a few ticks before the macro's press waits for it
        if (settings.snap > 0) {
            if (auto const* p = nextPress(now); p && p->frame > now && p->frame - now <= st(settings.snap) * u) {
                snap.active = true;
                snap.frame = p->frame;
                if (settings.letGo && p->pair >= 0) {
                    if (auto const* r = byId(p->pair)) {
                        held.active = true;
                        held.pressId = p->id;
                        held.releaseFrame = r->frame;
                    }
                }
                return true;
            }
        }
        return false;
    }

    void onQuit() {
        owner = nullptr;
        world = nullptr;
        screen = nullptr;
        ticker = nullptr;
        snap = {};
        held = {};
        swallowRelease = false;
    }
}
