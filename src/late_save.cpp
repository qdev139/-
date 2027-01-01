#include "macro.hpp"
#include "features.hpp"
#include "late_save.hpp"
#include "input_scheduler.hpp"
#include "macro_ghost.hpp"
#include "macro_session.hpp"

#include <Geode/cocos/support/CCVertex.h>
#include <array>
#include <chrono>

// LATE CLICK RESCUE (Macro 2.0; v1.60.0: redirected the moment you press, no held death, jumps checked until they land) and THE INPUT TRAIL.
//
// THE COPIES. At the start of every physics step an exact copy of your icon is kept (every physics value, the position, the spin; the
// last few dozen steps, reused objects). Each copy has its own step number in this attempt.
//
// A PRESS. It goes to the game as it is. Between two steps (always without Click Between Frames) your icon is exactly the state the next
// step starts from, so it is checked AT ONCE: the ghost (macro_ghost.cpp: the game's own player update and collisions through the real
// level; everything put back after) plays the press from your icon now. If it lives, nothing happens. If it dies, the same press is played
// from the copy 1, 2, 3 ... ticks earlier (only while your button was up there; otherwise it is another click), up to the gamemode's limit
// (never past the global maximum). The first that lives is used right away: your icon takes that trajectory's state (position, speed,
// gravity, and the cube's spin as the game turned it tick by tick) before the game takes your press. A press that comes inside a step
// (another mod handing inputs mid-step) is checked the same way at the next step boundary.
// LIVES = for the cube, robot, ball, UFO and spider: the jump that press makes lands and stays on a surface (what comes after it needs your
// next click), at most ~0.5 s; for the ship, wave and swing: a short time (they follow your hold, which nobody knows in advance).
//
// NO HELD DEATH. A press that comes after the hit is too late: you die exactly when the game says (an icon going on inside a spike looked
// wrong and desynced the picture).
//
// THE WAVE (v1.0.41). It used to be put onto the way of the earlier press, which looked like a jump. Now it stays where it is and its climb
// gets steeper for a few ticks (bendWave): 2, 3, 4 or 6 times, the gentlest and shortest one that lives. It never makes up for more than a
// press "limit" ticks late costs. Letting go ends it.
//
// v1.63.0, AN EARLY RELEASE THEN A LATE PRESS: when you let go just before the late press (within the limit), the release is tried later
// too (the smallest change first), up to keeping your button down the whole time; such a press was refused before ("your button was down
// there"). A candidate must live past where the late press died by 14 ticks, and a jump must stay landed 8 ticks: a rescue is only used
// when it is clearly safe. The used trajectory is drawn on much further (to the ceiling / the ground). A death soon after a press the check
// found in time is logged ("LATE CHECK"), so the check can be tuned from real runs.
//
// NEVER: a release on its own, dual, 2-player or platformer levels, while a macro plays, while the frame stepper is on, a press the buffer
// or a macro gave. The ghost never changes your icon; only a used rescue does, once, with the state the ghost proved.

namespace synca::late {

    namespace {
        using Clock = std::chrono::steady_clock;
        constexpr int MAX_LIMIT = 16;
        constexpr int RING = 72;   // enough for the biggest limit at up to 1000 TPS plus a margin
        // the longest a trajectory is followed past now (ticks at 240 TPS); the gamemodes that SETTLE are followed until their jump landed
        constexpr int HORIZON[SM_COUNT] = { 130, 16, 70, 70, 30, 130, 70, 24 };
        constexpr int WAVE_NEAR = 14;       // a wave that dies later than this after a press may still be saved by letting go in time
        constexpr bool SETTLES[SM_COUNT] = { true, false, true, true, false, true, true, false };
        constexpr int SETTLE_TICKS = 3;     // the press as you gave it: a jump that lands and stays 3 ticks lives
        // v1.63.0: a rescue is only used when it is clearly safe (a rescue that still died a moment later was the complaint)
        constexpr int SETTLE_SURE = 8;      // a candidate's jump must stay landed 8 ticks
        constexpr int PICTURE_TICKS = 160;  // the used trajectory is drawn this far (held: to the ceiling / the ground, or until it dies)
        constexpr int MISSED_TICKS = 150;   // a death this soon after a press judged in time is logged (the check missed it)

        // the last press that was judged in time (a death soon after it is logged: the check missed something)
        struct Judged {
            long long seq = -1;
            int frame = 0;
            int mode = 0;
            int looked = 0;
        } judged;

        struct Past {
            PlayerObject* p = nullptr;
            long long seq = -1;     // this attempt's step number
            int frame = -1;         // the game's step counter at that step
            bool held = false;      // the button as the game had it at the start of that step
            CCPoint pos;
            int mode = 0;
        };
        std::array<Past, RING> ring {};
        PlayLayer* ringOwner = nullptr;
        long long seqNow = 0;       // the step number the next copy gets (between steps: the step about to run)
        int lastFrame = -1;

        // a press that came inside a step (checked at the next step boundary)
        struct Pending {
            bool active = false;
            int frame = -1;
            bool tap = false;       // released in the same step
            CCPoint at;
        } pending;

        int attempts = 0, rescues = 0;
        std::string lastLine = "No late press yet.";

        // THE GLIDE (v1.61.0): the physics take the proven state at once; the PICTURE (the icon and the newest points of its trail) slides
        // from where it was onto that path over a moment, so nothing snaps. Never the hitbox: it is where the physics are.
        constexpr float GLIDE_S = 0.12f;
        struct Glide {
            bool active = false;
            PlayLayer* layer = nullptr;
            PlayerObject* player = nullptr;
            CCPoint offset;          // picture minus physics at the start (in the icon's parent space)
            float t = 0.f;
            CCPoint layerOrig;       // the icon layer's own position
            CCPoint lastTrail, lastShip;
            bool haveTrail = false, haveShip = false;
        } glide;

        // the candidates (never your icon); made once and never destroyed (a static one would give its players back at exit, after the pool)
        mc::GhostRun& runner() {
            static auto* r = new mc::GhostRun();
            return *r;
        }

        // ---- drawing
        CCDrawNode* trail = nullptr;
        PlayLayer* trailOwner = nullptr;
        int trailCount = 0;
        bool lastHeld = false;
        PlayLayer* lastHeldOwner = nullptr;
        CCDrawNode* rescueDraw = nullptr;
        PlayLayer* rescueOwner = nullptr;
        CCLabelBMFont* legend = nullptr;
        PlayLayer* legendOwner = nullptr;

        CCDrawNode* trailNode(PlayLayer* layer) {
            if (trailOwner == layer && trail) return trail;
            trailOwner = layer;
            trail = nullptr;
            trailCount = 0;
            auto* host = layer->m_aboveShaderObjectLayer ? layer->m_aboveShaderObjectLayer : layer->m_objectLayer;
            if (!host) return nullptr;
            trail = CCDrawNode::create();
            trail->setID("synca-input-trail");
            host->addChild(trail, 9980);
            return trail;
        }

        CCDrawNode* rescueNode(PlayLayer* layer) {
            if (rescueOwner == layer && rescueDraw) return rescueDraw;
            rescueOwner = layer;
            rescueDraw = nullptr;
            auto* host = layer->m_aboveShaderObjectLayer ? layer->m_aboveShaderObjectLayer : layer->m_objectLayer;
            if (!host) return nullptr;
            rescueDraw = CCDrawNode::create();
            rescueDraw->setID("synca-late-rescue");
            host->addChild(rescueDraw, 9985);
            return rescueDraw;
        }

        void showLegend(PlayLayer* layer) {
            bool want = settings.rescue && settings.show && !features::showcase();
            if (legendOwner != layer) {
                legendOwner = layer;
                legend = nullptr;
            }
            if (!legend) {
                legend = typeinfo_cast<CCLabelBMFont*>(layer->getChildByID("synca-late-legend"));
                if (!legend && want) {
                    legend = CCLabelBMFont::create("LATE RESCUE   red: your press as taken (X = dies)   orange: earlier ticks tried   green: used\n"
                        "yellow ring: where you pressed   cyan box: the tick used   -N: ticks recovered   xN: wave, N times as steep", "chatFont.fnt");
                    legend->setID("synca-late-legend");
                    legend->setAlignment(kCCTextAlignmentLeft);
                    legend->setAnchorPoint({ 0.f, 0.f });
                    legend->setScale(0.34f);
                    legend->setOpacity(190);
                    legend->setPosition({ 6.f, 6.f });
                    layer->addChild(legend, 1001);
                }
            }
            if (legend) legend->setVisible(want);
        }

        void box(CCDrawNode* d, CCRect r, ccColor4F c, float width) {
            CCPoint p[4] = { { r.getMinX(), r.getMinY() }, { r.getMaxX(), r.getMinY() }, { r.getMaxX(), r.getMaxY() }, { r.getMinX(), r.getMaxY() } };
            d->drawPolygon(p, 4, { 0.f, 0.f, 0.f, 0.f }, width, c);
        }

        void ringAt(CCDrawNode* d, CCPoint c, float r, float width, ccColor4F color) {
            CCPoint pts[20];
            for (int i = 0; i < 20; ++i) {
                float a = 6.2831853f * static_cast<float>(i) / 20.f;
                pts[i] = CCPoint(c.x + r * std::cos(a), c.y + r * std::sin(a));
            }
            d->drawPolygon(pts, 20, { 0.f, 0.f, 0.f, 0.f }, width, color);
        }

        void cross(CCDrawNode* d, CCPoint c, float r, ccColor4F color) {
            d->drawSegment({ c.x - r, c.y - r }, { c.x + r, c.y + r }, 1.6f, color);
            d->drawSegment({ c.x - r, c.y + r }, { c.x + r, c.y - r }, 1.6f, color);
        }

        void line(CCDrawNode* d, std::vector<CCPoint> const& pts, float width, ccColor4F c) {
            for (size_t i = 1; i < pts.size(); ++i) {
                if (std::abs(pts[i].y - pts[i - 1].y) > 200.f) continue;
                d->drawSegment(pts[i - 1], pts[i], width, c);
            }
        }

        std::vector<CCPoint> pathOf(mc::GhostRun const& r) {
            std::vector<CCPoint> out;
            out.reserve(r.samples().size());
            for (auto const& s : r.samples()) out.push_back({ s.x, s.y });
            return out;
        }

        // ---- the copies
        void freeRing() {
            for (auto& r : ring) {
                macro::freeSeedPlayer(r.p);
                r = {};
            }
            ringOwner = nullptr;
            seqNow = 0;
            lastFrame = -1;
        }

        // the copies of a level whose quit was missed: dropped, not freed (they belong to a level that may be gone)
        void dropRing() {
            for (auto& r : ring) r = {};
            ringOwner = nullptr;
            seqNow = 0;
            lastFrame = -1;
        }

        void forgetRing() {
            for (auto& r : ring) {
                r.seq = -1;
                r.frame = -1;
            }
            pending = {};
            judged = {};
        }

        // the copy of the step a press was taken in: the one kept at that step counter, or (the counter can skip a number between two
        // step hooks) the newest one kept before it
        Past const* byFrame(int frame) {
            Past const* best = nullptr;
            for (auto const& r : ring) {
                if (!r.p || r.seq < 0 || r.frame > frame) continue;
                if (!best || r.frame > best->frame || (r.frame == best->frame && r.seq > best->seq)) best = &r;
            }
            return best;
        }

        Past const* bySeq(long long seq) {
            for (auto const& r : ring) {
                if (r.p && r.seq == seq) return &r;
            }
            return nullptr;
        }

        void copyExact(PlayerObject* dst, PlayerObject* src) {
            bool full = buf.fullState;
            float shift = buf.ghostShiftX;
            buf.fullState = true;
            buf.ghostShiftX = 0.f;
            copyState(dst, src);
            buf.fullState = full;
            buf.ghostShiftX = shift;
            dst->setPosition(src->getPosition());
            dst->m_position = src->m_position;
            dst->m_lastPosition = src->m_lastPosition;
            dst->setRotation(src->getRotation());
            dst->m_isRotating = src->m_isRotating;
            dst->m_rotationSpeed = src->m_rotationSpeed;
            dst->m_rotateSpeed = src->m_rotateSpeed;
            dst->m_yVelocity = src->m_yVelocity;
        }

        size_t ringSize() {
            return static_cast<size_t>(std::clamp(st(settings.maxLimit) + 4, 6, RING));
        }

        void store(PlayLayer* layer, int frame) {
            Past* slot = nullptr;
            for (size_t i = 0; i < ringSize(); ++i) {
                auto& r = ring[i];
                if (r.seq < 0) {
                    slot = &r;
                    break;
                }
                if (!slot || r.seq < slot->seq) slot = &r;
            }
            if (!slot) return;
            if (!slot->p) slot->p = macro::makeSeedPlayer(layer);
            if (!slot->p) return;
            copyExact(slot->p, layer->m_player1);
            slot->p->setVisible(false);
            slot->seq = seqNow;
            slot->frame = frame;
            slot->held = gameHolds(layer->m_player1);
            slot->pos = layer->m_player1->getPosition();
            slot->mode = studioModeOf(layer->m_player1);
        }

        bool supported(PlayLayer* layer) {
            if (!layer || !layer->m_player1 || layer->m_player1->m_isDead) return false;
            if (layer->m_isPlatformer) return false;
            if (layer->m_level && layer->m_level->m_twoPlayerMode) return false;
            if (layer->m_gameState.m_isDualMode) return false;
            if (mc::state() == mc::State::Playing) return false;
            if (macro::stepper) return false;
            return true;
        }

        // where a trajectory starts: a kept copy, or your icon itself (between two steps it is exactly the state the next step starts from)
        struct Source {
            PlayerObject* p = nullptr;
            bool held = false;
            long long seq = 0;
            int frame = 0;
            CCPoint pos;
            int mode = 0;
        };

        Source fromPast(Past const& c) {
            return { c.p, c.held, c.seq, c.frame, c.pos, c.mode };
        }

        // the inputs of a candidate: a press at `frame` (and its release in the same step for a tap)
        std::vector<mc::Event> pressAt(int frame, bool tap) {
            std::vector<mc::Event> events;
            mc::Event press;
            press.id = 1;
            press.frame = frame;
            press.down = true;
            events.push_back(press);
            if (tap) {
                mc::Event release = press;
                release.id = 2;
                release.down = false;
                events.push_back(release);
            }
            return events;
        }

        // from a copy where your button was still down: the release at `releaseFrame`, then the press at `pressFrame`
        std::vector<mc::Event> releaseThenPress(int releaseFrame, int pressFrame) {
            std::vector<mc::Event> events;
            mc::Event release;
            release.id = 1;
            release.frame = releaseFrame;
            release.down = false;
            events.push_back(release);
            mc::Event press;
            press.id = 2;
            press.frame = pressFrame;
            press.down = true;
            events.push_back(press);
            return events;
        }

        // one trajectory from a copy (`held` = your button there): `reach` steps to now (the state then is kept), then until `horizon`
        // more steps, or (settle > 0) until a jump has landed and stayed that many steps
        bool tryRun(PlayLayer* layer, PlayerObject* from, bool held, std::vector<mc::Event> const& events, long long reach, int horizon, int settle,
            Clock::time_point began, double budgetMs, bool& overBudget, Bend bent = {}) {
            auto& run = runner();
            int stopAt = static_cast<int>(reach) + std::max(1, horizon);
            if (!run.beginFrom(layer, from, held, events, stopAt, true, static_cast<int>(reach), settle)) return false;
            run.bendWave(bent);
            while (!run.done()) {
                double left = budgetMs - std::chrono::duration<double, std::milli>(Clock::now() - began).count();
                if (left <= 0.0) {
                    overBudget = true;
                    run.cancel();
                    return false;
                }
                run.step(layer, left);
            }
            return run.result().kind == mc::GhostResult::Kind::Completed && run.result().hitStep < 0;
        }

        // a point of a motion streak moved, and the two pieces of the strip around it built again
        void shiftNewest(CCMotionStreak* streak, CCPoint by, CCPoint& last, bool& have) {
            if (!streak || streak->m_uNuPoints == 0 || !streak->m_pPointVertexes || !streak->m_pVertices) return;
            unsigned n = streak->m_uNuPoints;
            CCPoint& newest = streak->m_pPointVertexes[n - 1];
            if (have && newest.equals(last)) return;   // moved already
            newest = newest + by;
            last = newest;
            have = true;
            unsigned from = n >= 2 ? n - 2 : 0;
            ccVertexLineToPolygon(streak->m_pPointVertexes, streak->m_fStroke, streak->m_pVertices, from, n - from);
        }

        void endGlide(bool restore) {
            if (glide.active && restore && glide.player && glide.layer == GameManager::get()->m_playLayer && glide.layer->m_player1 == glide.player &&
                glide.player->m_mainLayer) {
                glide.player->m_mainLayer->setPosition(glide.layerOrig);
            }
            glide = {};
        }

        void applyGlide(CCPoint cur) {
            auto* p = glide.player;
            auto* parent = p ? p->getParent() : nullptr;
            if (!p || !parent || !p->m_mainLayer) return;
            // the offset in the icon's own space (its spin and size taken into account)
            CCPoint pos = p->getPosition();
            CCPoint a = p->convertToNodeSpace(parent->convertToWorldSpace(pos + cur));
            CCPoint b = p->convertToNodeSpace(parent->convertToWorldSpace(pos));
            p->m_mainLayer->setPosition(glide.layerOrig + (a - b));
            shiftNewest(p->m_regularTrail, cur, glide.lastTrail, glide.haveTrail);
            shiftNewest(p->m_shipStreak, cur, glide.lastShip, glide.haveShip);
        }

        void startGlide(PlayLayer* layer, PlayerObject* p, CCPoint offset) {
            endGlide(true);
            if (!settings.glide || !p || !p->m_mainLayer || (std::abs(offset.x) < 0.3f && std::abs(offset.y) < 0.3f)) return;
            glide.active = true;
            glide.layer = layer;
            glide.player = p;
            glide.offset = offset;
            glide.t = 0.f;
            glide.layerOrig = p->m_mainLayer->getPosition();
            applyGlide(offset);
        }

        void adopt(PlayLayer* layer, PlayerObject* real, PlayerObject* g) {
            int mode = studioModeOf(real);
            CCPoint before = real->getPosition();
            // gravity and size switched the game's way first (their pictures), then every value of the proven state
            if (g->m_isUpsideDown != real->m_isUpsideDown) real->flipGravity(g->m_isUpsideDown, true);
            if ((g->m_vehicleSize < 1.f) != (real->m_vehicleSize < 1.f)) real->togglePlayerScale(g->m_vehicleSize < 1.f, true);
            // the icon's own angle and spin stay: the game turns it on from there (the ship's tilt animates, nothing snaps)
            float angle = real->getRotation();
            bool rotating = real->m_isRotating;
            float rotationSpeed = real->m_rotationSpeed;
            float rotateSpeed = real->m_rotateSpeed;
            bool visible = real->isVisible();
            copyExact(real, g);   // copyState is made for hidden copies: it hides its target, so the icon is shown again below
            real->setVisible(visible);
            real->m_isDead = false;
            real->setRotation(angle);
            real->m_isRotating = rotating;
            real->m_rotationSpeed = rotationSpeed;
            real->m_rotateSpeed = rotateSpeed;
            // the cube's spin starts the way a jump starts it (the ghost never spins: its spin is switched off)
            if (mode == SM_CUBE && !real->m_isOnGround) real->runNormalRotation(false, 1.f);
            CCPoint after = real->getPosition();
            if (mode == SM_SPIDER) {
                real->playSpiderDashEffect(before, after);   // the spider teleports: it gets its own dash, no glide
            }
            else startGlide(layer, real, before - after);
        }

        // A LATE WAVE PRESS (v1.0.41): from your icon as it is now, the button held
        void bendWave(PlayLayer* layer, int frame, CCPoint pressedAt) {
            auto& run = runner();
            auto* p1 = layer->m_player1;
            int limit = st(limitFor(SM_WAVE)), tries = 0;
            bool held = gameHolds(p1), over = false;   // (a press that came inside a step was taken already)
            auto began = Clock::now();
            double budget = static_cast<double>(settings.budgetMs);
            auto lives = [&](Bend b, int steps, int letGo = -1) {
                auto events = held ? std::vector<mc::Event>() : pressAt(0, false);
                if (letGo >= 0) {
                    mc::Event release;
                    release.id = 2;
                    release.frame = letGo;
                    release.down = false;
                    events.push_back(release);
                }
                return tryRun(layer, p1, held, events, 0, steps, 0, began, budget, over, b);
            };
            auto inTime = [&](int looked) { judged = { seqNow, frame, SM_WAVE, looked }; };
            int look = st(HORIZON[SM_WAVE]);
            if (lives({}, look)) return inTime(look);
            int died = run.result().hitStep;
            if (over || died < 0) return;
            auto original = pathOf(run);
            CCPoint deathAt(run.result().hitX, run.result().hitY);
            if (died > st(WAVE_NEAR)) {
                for (int letGo : { died / 2, died * 3 / 4, died / 4 }) {
                    if (lives({}, died + st(settings.pastDeath), letGo)) return inTime(died);
                    if (over) return;
                }
            }
            judged = {};
            ++attempts;
            began = Clock::now();   // you are about to die, so the search may take twice the budget
            budget *= 2.0;
            int past = died + st(settings.pastDeath);
            Bend used;
            std::vector<CCPoint> way;
            for (float slope : { 2.f, 3.f, 4.f, 6.f }) {
                // (a press k ticks late is 2k ticks of climbing too low)
                for (int n = 1; static_cast<float>(n) * (slope - 1.f) <= 2.f * static_cast<float>(limit) && !used.left && !over; n += 1 + n / 4) {
                    ++tries;
                    Bend b { slope, n };
                    bool alive = lives(b, past);
                    int hit = run.result().hitStep;
                    // past the old hit and then into what comes after it: letting go in between counts as well
                    if (!alive && !over && hit > died + 1) alive = lives(b, past, (died + hit) / 2);
                    if (alive) {
                        used = b;
                        way = pathOf(run);
                    }
                    else if (hit >= 0 && hit < n) break;   // (it dies before the steep part is over: longer changes nothing)
                }
                if (used.left || over) break;
            }
            double ms = std::chrono::duration<double, std::milli>(Clock::now() - began).count();
            if (used.left) {
                bend = used;
                ++rescues;
                lastLine = fmt::format("Rescued a late wave press: {:.0f}x as steep for {} tick{}, {} tr{}, {:.2f} ms.", used.slope, used.left, used.left == 1 ? "" : "s",
                    tries, tries == 1 ? "y" : "ies", ms);
                say("LATE RESCUE applied: wave press at step {} dies as taken ({} steps on); {:.0f}x as steep for {} steps, limit {}; {} tried, must live {} steps; {:.2f} ms",
                    frame, died, used.slope, used.left, limitFor(SM_WAVE), tries, past, ms);
            }
            else {
                char const* reason = over ? "over the time budget" : "no steeper climb within the limit lives";
                lastLine = fmt::format("Late wave press not rescued: {} ({} tried, limit {}).", reason, tries, limitFor(SM_WAVE));
                say("LATE RESCUE refused: wave press at step {} dies as taken ({} steps on); {} ({} tried, must live {} steps, limit {}, {:.2f} ms)", frame, died, reason,
                    tries, past, limitFor(SM_WAVE), ms);
            }
            if (!settings.show || features::showcase()) return;
            showLegend(layer);
            auto* d = rescueNode(layer);
            if (!d) return;
            line(d, original, 1.0f, neonPremul({ 1.f, 0.2f, 0.25f, 0.9f }));
            cross(d, deathAt, 8.f, { 1.f, 0.15f, 0.2f, 1.f });
            ringAt(d, pressedAt, 8.f, 1.6f, { 1.f, 0.9f, 0.2f, 1.f });
            if (!used.left) return;
            line(d, way, 1.8f, { 0.2f, 1.f, 0.35f, 1.f });
            auto* label = CCLabelBMFont::create(fmt::format("x{:.0f}", used.slope).c_str(), "bigFont.fnt");
            label->setScale(0.4f);
            label->setColor({ 90, 255, 140 });
            label->setPosition({ pressedAt.x, pressedAt.y + 22.f });
            d->addChild(label);
        }

        // A LATE PRESS (v1.63.0). The candidates, the smallest change first (k = the press k ticks earlier, j = the release before it j ticks
        // later): the press earlier while your button was up there (as before), and when you had let go just before (an early release, then a
        // late press: the case that was refused with "your button was down there"), the release later too, up to keeping the button down the
        // whole time. A candidate must live past where the late press died by a margin, and a jump must stay landed longer than the check of
        // the press as you gave it: a rescue is only used when it is clearly safe.
        void evaluate(PlayLayer* layer, Source const& base, bool tap, CCPoint pressedAt) {
            auto& run = runner();
            auto began = Clock::now();
            auto* p1 = layer->m_player1;
            if (!supported(layer) || base.held || !base.p) return;   // held there already: not a new press
            int mode = std::clamp(base.mode, 0, SM_COUNT - 1);
            int limit = st(limitFor(mode));
            if (limit <= 0) return;
            if (mode == SM_WAVE) {
                if (!tap) bendWave(layer, base.frame, pressedAt);
                return;
            }
            long long reach = seqNow - base.seq;   // 0 when the press is checked from your icon now
            bool overBudget = false;
            int horizon = std::max(1, st(HORIZON[mode]));
            int settle = SETTLES[mode] ? std::max(1, st(SETTLE_TICKS)) : 0;
            // is it late? the press as the game takes it (its own time budget; when that runs out nothing is known and nothing changes)
            double budget = static_cast<double>(settings.budgetMs);
            if (tryRun(layer, base.p, false, pressAt(0, tap), reach, horizon, settle, began, budget, overBudget)) {
                judged = { base.seq, base.frame, mode, horizon };   // in time: a death soon after it is logged (the check missed something)
                return;
            }
            if (overBudget) return;
            judged = {};
            ++attempts;
            // it is late: you are about to die, so the search may take twice the budget
            began = Clock::now();
            budget *= 2.0;
            auto original = pathOf(run);
            CCPoint deathAt = original.empty() ? p1->getPosition() : original.back();
            int diedIn = horizon;   // steps after now the late press died
            if (run.result().hitStep >= 0) {
                deathAt = CCPoint(run.result().hitX, run.result().hitY);
                diedIn = std::max(0, run.result().hitStep - static_cast<int>(reach));
            }
            int sureHorizon = std::max(horizon, diedIn + st(settings.pastDeath));
            int sureSettle = SETTLES[mode] ? std::max(1, st(SETTLE_SURE)) : 0;

            // the release before this press, if it came within the limit: the newest copy where your button was still down (it was let go
            // during that step)
            Past const* rel = nullptr;
            int relBack = 0;
            if (!tap && settings.earlyRelease) {
                for (int b = 1; b <= limit + 1; ++b) {
                    auto const* c = bySeq(base.seq - b);
                    if (!c) break;
                    if (c->held) {
                        rel = c;
                        relBack = b;
                        break;
                    }
                }
            }
            struct Cand {
                int k = 0, j = 0;
                bool through = false;   // no release at all: the button stays down from the copy where it was down
            };
            std::vector<Cand> cands;
            bool haveThrough = false;
            for (int s = 1; s <= limit; ++s) {
                if (!rel || s < relBack) cands.push_back({ s, 0, false });   // the press earlier, while your button was up there
                if (!rel) continue;
                for (int k = std::min(s - 1, relBack); k >= 0; --k) {         // the release later as well
                    int j = s - k;
                    if (j >= relBack - k) {
                        if (!haveThrough) cands.push_back({ k, j, true });
                        haveThrough = true;
                        continue;
                    }
                    cands.push_back({ k, j, false });
                }
            }

            std::vector<std::vector<CCPoint>> tried;
            Cand used;
            bool found = false;
            bool portalSkip = false;
            Past const* usedFrom = nullptr;
            std::vector<CCPoint> chosen;
            std::vector<mc::Event> usedEvents;
            long long usedReach = 0;
            char const* stop = nullptr;
            for (auto const& c : cands) {
                Past const* from = nullptr;
                std::vector<mc::Event> events;
                long long r = 0;
                if (c.j == 0 && !c.through) {
                    from = bySeq(base.seq - c.k);
                    if (!from) {
                        stop = "no copy that far back";
                        break;
                    }
                    if (from->held) continue;
                    events = pressAt(0, tap);
                    r = reach + c.k;
                }
                else {
                    from = rel;
                    r = reach + relBack;
                    if (!c.through) events = releaseThenPress(c.j, relBack - c.k);
                }
                if (!from || !from->p) continue;
                bool alive = tryRun(layer, from->p, from->held, events, r, sureHorizon, sureSettle, began, budget, overBudget);
                tried.push_back(pathOf(run));
                if (overBudget) {
                    stop = "over the time budget";
                    break;
                }
                if (!alive || !run.keptState()) continue;
                if (studioModeOf(run.keptState()) != studioModeOf(p1)) {
                    portalSkip = true;   // it would pass a gamemode portal: that state is not put on your icon
                    continue;
                }
                used = c;
                usedFrom = from;
                usedEvents = events;
                usedReach = r;
                chosen = tried.back();
                found = true;
                break;
            }
            double ms = std::chrono::duration<double, std::milli>(Clock::now() - began).count();
            CCPoint before = p1->getPosition();
            std::vector<CCPoint> picture;
            if (found && usedFrom) {
                adopt(layer, p1, run.keptState());
                ++rescues;
                CCPoint after = p1->getPosition();
                std::string what = used.through ? std::string("kept your button down through the early release")
                    : used.j == 0 ? fmt::format("pressed {} tick{} earlier", used.k, used.k == 1 ? "" : "s")
                                  : fmt::format("released {} tick{} later{}", used.j, used.j == 1 ? "" : "s",
                                        used.k > 0 ? fmt::format(" and pressed {} earlier", used.k) : std::string());
                lastLine = fmt::format("Rescued a late {} press: {}, {:.1f} units moved, {} tr{}, {:.2f} ms.", macro::modeName(mode), what,
                    std::hypot(after.x - before.x, after.y - before.y), tried.size(), tried.size() == 1 ? "y" : "ies", ms);
                say("LATE RESCUE applied: {} press at step {} dies as taken ({} steps on); {} (from step {}), limit {} (gamemode {}, maximum {}); "
                    "pos ({:.1f}, {:.1f}) -> ({:.1f}, {:.1f}); {} candidate{} tried, must live {} steps{}; {:.2f} ms",
                    macro::modeName(mode), base.frame, diedIn, what, usedFrom->frame, limitFor(mode), settings.limit[mode], settings.maxLimit, before.x, before.y,
                    after.x, after.y, tried.size(), tried.size() == 1 ? "" : "s", sureHorizon, sureSettle > 0 ? fmt::format(" (or land and stay {})", sureSettle) : "",
                    ms);
                if (used.j == 0 && !used.through) {
                    mc::onRescuedPress(layer, base.frame, usedFrom->frame);
                }
                else {
                    // the release moves later (kept down through: it moves onto the press, a gap of nothing), the press earlier
                    mc::onRescuedRelease(layer, rel->frame, used.through ? relBack : used.j);
                    if (used.k > 0 && !used.through) mc::onRescuedPress(layer, base.frame, base.frame - used.k);
                }
                // the picture: the used trajectory followed much further (holding: up to the ceiling or down to the ground, or until it dies)
                if (settings.show && !features::showcase()) {
                    bool over = false;
                    if (tryRun(layer, usedFrom->p, usedFrom->held, usedEvents, usedReach, std::max(sureHorizon, st(PICTURE_TICKS)), 0, Clock::now(),
                            static_cast<double>(settings.budgetMs), over) || run.result().hitStep >= 0) {
                        picture = pathOf(run);
                    }
                }
            }
            else {
                char const* reason = stop ? stop
                    : portalSkip  ? "the only living ones would pass a gamemode portal (that state is not put on your icon)"
                    : rel         ? "no earlier press and no later release within the limit lives"
                                  : "no earlier tick within the limit lives";
                lastLine = fmt::format("Late {} press not rescued: {} ({} tried, limit {}).", macro::modeName(mode), reason, tried.size(), limitFor(mode));
                say("LATE RESCUE refused: {} press at step {} dies as taken ({} steps on); {} ({} candidate{} tried{}, must live {} steps, limit {} = gamemode {} / "
                    "maximum {}, {:.2f} ms)",
                    macro::modeName(mode), base.frame, diedIn, reason, tried.size(), tried.size() == 1 ? "" : "s",
                    rel ? fmt::format(", you let go {} step{} before it", relBack, relBack == 1 ? "" : "s") : std::string(), sureHorizon, limitFor(mode),
                    settings.limit[mode], settings.maxLimit, ms);
            }
            if (!settings.show || features::showcase()) return;
            showLegend(layer);
            auto* d = rescueNode(layer);
            if (!d) return;
            line(d, original, 1.0f, neonPremul({ 1.f, 0.2f, 0.25f, 0.9f }));
            cross(d, deathAt, 8.f, { 1.f, 0.15f, 0.2f, 1.f });
            for (size_t i = 0; i < tried.size(); ++i) {
                if (found && i + 1 == tried.size()) continue;
                line(d, tried[i], 0.7f, neonPremul({ 1.f, 0.6f, 0.1f, 0.75f }));
            }
            ringAt(d, pressedAt, 8.f, 1.6f, { 1.f, 0.9f, 0.2f, 1.f });
            if (found && usedFrom) {
                if (picture.size() > chosen.size()) line(d, picture, 1.1f, neonPremul({ 0.2f, 1.f, 0.35f, 0.45f }));
                line(d, chosen, 1.8f, { 0.2f, 1.f, 0.35f, 1.f });
                box(d, CCRect(usedFrom->pos.x - 6.f, usedFrom->pos.y - 6.f, 12.f, 12.f), { 0.2f, 0.95f, 1.f, 1.f }, 1.6f);
                std::string tag = used.through ? std::string("held") : used.j == 0 ? fmt::format("-{}", used.k)
                                                                      : fmt::format("-{} / R+{}", used.k, used.j);
                auto* label = CCLabelBMFont::create(tag.c_str(), "bigFont.fnt");
                label->setScale(0.4f);
                label->setColor({ 90, 255, 140 });
                label->setPosition({ usedFrom->pos.x, usedFrom->pos.y + 22.f });
                d->addChild(label);
            }
        }
    }

    void bendStep(PlayerObject* p, float before) {
        Bend* b = &bend;
        int left = bend.left;
        if (buf.simulating) {
            if (ghostBend) {
                b = ghostBend;
                left = b->left;
            }
            else left = p == buf.ghost1 ? left - buf.simTick : 0;
        }
        if (left <= 0) return;
        bool steep = p->m_isDart && gameHolds(p);
        if (steep) {
            float more = (p->getPositionY() - before) * (b->slope - 1.f);
            p->setPosition(p->getPosition() + CCPoint(0.f, more));
            p->m_position.y += more;
        }
        if (buf.simulating && !ghostBend) return;
        b->left = steep ? left - 1 : 0;
        // the trail is straight between its points: one where the climb is normal again
        if (!buf.simulating && steep && !b->left && p->m_waveTrail) p->m_waveTrail->addPoint(p->getPosition());
    }

    void copyIcon(PlayerObject* dst, PlayerObject* src) { copyExact(dst, src); }

    int limitFor(int mode) {
        int own = settings.limit[std::clamp(mode, 0, SM_COUNT - 1)];
        if (own <= 0) return 0;
        return std::clamp(std::min(own, settings.maxLimit), 0, MAX_LIMIT);
    }

    std::string statusLine() {
        if (!settings.rescue) return "Late click rescue is off.";
        return fmt::format("{} late press{} found, {} rescued. Last: {}", attempts, attempts == 1 ? "" : "es", rescues, lastLine);
    }

    void load() {
        auto* mod = Mod::get();
        bool old = mod->getSavedValue<bool>("late-input-trail", false);
        settings.trailHitbox = mod->getSavedValue<bool>("late-trail-hitbox", old);
        settings.trailClicks = mod->getSavedValue<bool>("late-trail-clicks", old);
        settings.trailPath = mod->getSavedValue<bool>("late-trail-path", old);
        settings.trail = settings.trailHitbox || settings.trailClicks || settings.trailPath;
        settings.rescue = mod->getSavedValue<bool>("late-rescue-on", false);
        for (int i = 0; i < SM_COUNT; ++i) {
            settings.limit[i] = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>(LIMIT_KEYS[i], LIMIT_DEFAULTS[i])), 0, MAX_LIMIT);
        }
        settings.maxLimit = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("late-limit-max", 10)), 1, MAX_LIMIT);
        settings.budgetMs = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("late-rescue-budget", 10)), 1, 30);
        settings.show = mod->getSavedValue<bool>("late-rescue-show", true);
        settings.earlyRelease = mod->getSavedValue<bool>("late-early-release", true);
        settings.glide = mod->getSavedValue<bool>("late-glide", true);
        settings.pastDeath = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("late-past-death", 14)), 4, 60);
        if (!settings.rescue) pending = {};
    }

    void beforeStep(PlayLayer* layer) {
        if (!layer || !layer->m_player1 || buf.simulating) return;
        if (!settings.rescue || (!buf.enabled && !buf.suspended)) {   // (OFF means off; a macro session only suspends the buffer)
            pending = {};
            if (ringOwner == layer) freeRing();
            else if (ringOwner) dropRing();
            return;
        }
        if (ringOwner != layer) {
            if (ringOwner) dropRing();
            ringOwner = layer;
        }
        int f = macro::frameNow(layer);
        // back in time (a respawn, the frame stepper): the copies belong to another attempt
        if (lastFrame >= 0 && f < lastFrame) forgetRing();
        lastFrame = f;
        // a press that came inside the last step: was it late?
        if (pending.active && f != pending.frame) {
            auto p = pending;
            pending = {};
            if (auto const* base = byFrame(p.frame)) evaluate(layer, fromPast(*base), p.tap, p.at);
        }
        if (layer->m_player1->m_isDead) {
            pending = {};
            // a death soon after a press the check found in time: logged, so the check can be tuned from real runs
            if (judged.seq >= 0 && seqNow - judged.seq <= st(MISSED_TICKS)) {
                auto pos = layer->m_player1->getPosition();
                say("LATE CHECK: the {} press at step {} was judged in time (followed {} steps, it lived), but you died {} steps after it at "
                    "({:.0f}, {:.0f}): what killed you came after what the check follows, or another input did it",
                    macro::modeName(judged.mode), judged.frame, judged.looked, seqNow - judged.seq, pos.x, pos.y);
            }
            judged = {};
            return;
        }
        // this step's copy (after a rescue: the copy is the rescued state)
        store(layer, f);
        ++seqNow;
        if (legend && legendOwner == layer) showLegend(layer);
    }

    void onDelivered(PlayLayer* layer, bool down, bool isPlayer1, bool injected) {
        if (!settings.rescue || buf.simulating || !layer || !isPlayer1 || ringOwner != layer) return;
        auto* p1 = layer->m_player1;
        if (!p1) return;
        if (!down) {
            if (pending.active && pending.frame == macro::inputFrame(layer)) pending.tap = true;
            return;
        }
        if (injected) return;   // the buffer or a macro gave it
        if (!macro::insideStep()) {
            // between two steps: your icon is exactly the state the next step starts from, so the press is checked (and redirected) now
            Source live;
            live.p = p1;
            live.held = gameHolds(p1);
            live.seq = seqNow;
            live.frame = macro::frameNow(layer);
            live.pos = p1->getPosition();
            live.mode = studioModeOf(p1);
            evaluate(layer, live, false, p1->getPosition());
            return;
        }
        pending.active = true;
        pending.frame = macro::inputFrame(layer);
        pending.tap = false;
        pending.at = p1->getPosition();
    }

    void frame(float dt) {
        if (!glide.active) return;
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer || layer != glide.layer || layer->m_player1 != glide.player || glide.player->m_isDead) {
            endGlide(layer == glide.layer && layer && layer->m_player1 == glide.player);
            return;
        }
        if (layer->m_isPaused) return;
        glide.t += std::max(0.f, dt);
        float u = std::clamp(glide.t / GLIDE_S, 0.f, 1.f);
        float ease = 1.f - (1.f - u) * (1.f - u) * (1.f - u);   // ease out (cubic)
        if (u >= 1.f) {
            endGlide(true);
            return;
        }
        applyGlide(glide.offset * (1.f - ease));
    }

    void afterStep(PlayLayer* layer) {
        if (!settings.trail || !layer || !layer->m_player1 || buf.simulating || features::showcase()) return;
        auto* p1 = layer->m_player1;
        auto* d = trailNode(layer);
        if (!d) return;
        if (++trailCount > 9600) {
            d->clear();
            trailCount = 0;
        }
        bool holding = gameHolds(p1);
        CCPoint c = p1->getPosition();
        if (settings.trailHitbox) {
            box(d, p1->getObjectRect(), holding ? neonPremul({ 0.1f, 0.85f, 0.2f, 0.85f }) : neonPremul({ 0.9f, 0.12f, 0.15f, 0.85f }), 0.7f);
        }
        if (settings.trailPath) ringAt(d, c, 2.2f, 0.6f, { 0.15f, 0.25f, 1.f, 0.95f });
        if (lastHeldOwner != layer) {
            lastHeldOwner = layer;
            lastHeld = holding;
        }
        if (settings.trailClicks && holding != lastHeld) {
            if (float x = 0.f, y = 0.f; sched::clickMark(x, y)) c = CCPoint(x, y);   // (between the ticks: Sub-frame interpolator)
            if (holding) ringAt(d, c, 9.f, 1.6f, { 1.f, 1.f, 1.f, 1.f });
            else box(d, CCRect(c.x - 8.f, c.y - 8.f, 16.f, 16.f), { 1.f, 1.f, 1.f, 1.f }, 1.6f);
        }
        lastHeld = holding;
    }

    void onReset(PlayLayer* layer) {
        bend = {};
        endGlide(true);
        if (trailOwner == layer && trail) {
            trail->clear();
            trailCount = 0;
        }
        if (rescueOwner == layer && rescueDraw) {
            rescueDraw->clear();
            rescueDraw->removeAllChildrenWithCleanup(true);
        }
        forgetRing();
    }

    void onQuit() {
        bend = {};
        endGlide(true);
        trail = nullptr;
        trailOwner = nullptr;
        rescueDraw = nullptr;
        rescueOwner = nullptr;
        legend = nullptr;
        legendOwner = nullptr;
        pending = {};
        freeRing();
    }
}
