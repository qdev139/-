#include "macro.hpp"
#include "features.hpp"
#include "late_save.hpp"

// THE ALPHA'S EXPERIMENTAL EXTRAS (v1.55.0)
//
// DEATH WARNING (CLICK / RELEASE): every 8 physics steps the game's ghost plays on from your icon with what you hold now. When that dies within
// 20 ticks and the other input lives, a painted CLICK! (or RELEASE!) tag shows over your icon until it is no longer true. It never clicks.
// SHOWCASE MODE: hides every Synca visual in the level (path, trail, input trail, the macro's click guide, the stepper's HUD, and what
// Zen mode hides: watermark, panel, dots), for recording a clean video.
// EXPLAIN EVERY DEATH: every death gets one line in the log (where, what killed you, your last click, what a late click rescue tried), and
// with SHOW IT ON SCREEN a painted card at the top of the screen for 4 seconds.
// REPLAY GHOST (BEST ATTEMPT): your furthest attempt of this session runs beside you as a see-through icon (your own icon, in its gamemode,
// as it turned), step by step.

namespace synca::features {

    namespace {
        struct Settings {
            bool warning = false, showcase = false, explain = false, explainScreen = false, ghost = false;
            int ghostOpacity = 90;
        } cfg;

        // ---- death warning
        CCNode* warnTag = nullptr;
        CCLabelBMFont* warnText = nullptr;
        PlayLayer* warnOwner = nullptr;
        bool warnShown = false;
        bool warnPress = true;

        // ---- explain
        CCNode* card = nullptr;

        // ---- replay ghost
        struct Sample {
            int frame;
            CCPoint pos;
            float rot;
            uint8_t mode;
            bool flip;
        };
        std::vector<Sample> attempt, best;
        float attemptMaxX = 0.f, bestMaxX = -1.f;
        PlayLayer* ghostOwner = nullptr;
        SimplePlayer* ghost = nullptr;
        int ghostMode = -1;

        IconType iconOf(int mode) {
            switch (mode) {
                case SM_SHIP: return IconType::Ship;
                case SM_BALL: return IconType::Ball;
                case SM_UFO: return IconType::Ufo;
                case SM_WAVE: return IconType::Wave;
                case SM_ROBOT: return IconType::Robot;
                case SM_SPIDER: return IconType::Spider;
                case SM_SWING: return IconType::Swing;
                default: return IconType::Cube;
            }
        }

        CCNode* host(PlayLayer* layer) {
            return layer->m_aboveShaderObjectLayer ? layer->m_aboveShaderObjectLayer : layer->m_objectLayer;
        }

        void hideById(CCNode* root, int depth) {
            if (!root || depth < 0) return;
            auto* kids = root->getChildren();
            if (!kids) return;
            for (auto* child : CCArrayExt<CCNode*>(kids)) {
                std::string id = std::string(child->getID());
                if (id.rfind("synca", 0) == 0 && id != "synca-macro" && id != "synca-editor") child->setVisible(false);
                hideById(child, depth - 1);
            }
        }

        void showcaseStep(PlayLayer* layer, int frame) {
            if (!cfg.showcase || frame % 15 != 0) return;
            if (buf.pathNode) buf.pathNode->setVisible(false);
            if (buf.trailNode) buf.trailNode->setVisible(false);
            hideById(host(layer), 1);
            hideById(layer, 2);
            if (auto* scene = CCDirector::get()->getRunningScene()) {
                if (auto* hud = scene->getChildByID("synca-stepper-hud")) hud->setVisible(false);
            }
        }

        void warningStep(PlayLayer* layer, int frame) {
            auto* p1 = layer->m_player1;
            if (warnOwner != layer) {
                warnOwner = layer;
                warnTag = nullptr;
                warnText = nullptr;
                warnShown = false;
            }
            if (!cfg.warning || cfg.showcase || !p1 || p1->m_isDead || !buf.ghost1 || buf.simulating) {
                if (warnTag) warnTag->setVisible(false);
                return;
            }
            if (frame % 8 == 0) {
                bool held = gameHolds(p1);
                int horizon = st(20);
                SimEnd end;
                buf.orbClick = buf.assumeOrbs;
                bool keep = buf.appliedInput;
                buf.appliedInput = held;
                simulate(layer, p1, nullptr, false, 0, held, horizon, -1, horizon, &end);
                bool diesAsIs = buf.ghostDied;
                bool other = false;
                if (diesAsIs) {
                    simulate(layer, p1, nullptr, false, 0, !held, horizon, -1, horizon, &end);
                    other = !buf.ghostDied;
                }
                buf.appliedInput = keep;
                warnShown = diesAsIs && other;
                warnPress = !held;
            }
            if (!warnTag) {
                warnTag = CCNode::create();
                warnTag->setID("synca-death-warning");
                if (auto* pill = paintedPanel(64.f, 18.f, 9.f, GlassKind::Button, ccc4(255, 46, 166, 255), 1.f, false)) warnTag->addChild(pill);
                warnText = CCLabelBMFont::create("CLICK!", "bigFont.fnt");
                warnText->setScale(0.34f);
                warnTag->addChild(warnText, 2);
                host(layer)->addChild(warnTag, 9990);
            }
            warnTag->setVisible(warnShown);
            if (warnShown) {
                warnText->setString(warnPress ? "CLICK!" : "RELEASE!");
                warnTag->setPosition(p1->getPosition() + CCPoint(0.f, 34.f));
                float pulse = 1.f + 0.08f * std::sin(static_cast<float>(frame) * 0.4f);
                warnTag->setScale(pulse);
            }
        }

        void ghostStep(PlayLayer* layer, int frame) {
            auto* p1 = layer->m_player1;
            if (!p1) return;
            if (ghostOwner != layer) {
                ghostOwner = layer;
                ghost = nullptr;
                attempt.clear();
                best.clear();
                bestMaxX = -1.f;
                attemptMaxX = 0.f;
                ghostMode = -1;
            }
            // this attempt
            if (!p1->m_isDead) {
                attempt.push_back({ frame, p1->getPosition(), p1->getRotation(), static_cast<uint8_t>(studioModeOf(p1)), p1->m_isUpsideDown });
                attemptMaxX = std::max(attemptMaxX, p1->getPositionX());
            }
            if (!cfg.ghost || cfg.showcase || best.empty()) {
                if (ghost) ghost->setVisible(false);
                return;
            }
            auto it = std::lower_bound(best.begin(), best.end(), frame, [](Sample const& s, int f) { return s.frame < f; });
            if (it == best.end() || it->frame != frame) {
                if (ghost) ghost->setVisible(false);
                return;
            }
            if (!ghost) {
                auto* gm = GameManager::get();
                ghost = SimplePlayer::create(gm->getPlayerFrame());
                if (!ghost) return;
                ghost->setID("synca-replay-ghost");
                ghost->setColor(gm->colorForIdx(gm->getPlayerColor()));
                ghost->setSecondColor(gm->colorForIdx(gm->getPlayerColor2()));
                host(layer)->addChild(ghost, 9970);
                ghostMode = -1;
            }
            if (it->mode != ghostMode) {
                ghostMode = it->mode;
                auto type = iconOf(ghostMode);
                ghost->updatePlayerFrame(GameManager::get()->activeIconForType(type), type);
            }
            ghost->setVisible(true);
            ghost->setOpacity(static_cast<GLubyte>(std::clamp(cfg.ghostOpacity, 0, 100) * 255 / 100 * 6 / 10));
            ghost->setPosition(it->pos);
            ghost->setRotation(it->rot);
            ghost->setScaleY(it->flip ? -std::abs(p1->getScaleY()) : std::abs(p1->getScaleY()));
            ghost->setScaleX(std::abs(p1->getScaleX()));
        }

        void endAttempt() {
            if (!attempt.empty() && attemptMaxX > bestMaxX) {
                best = attempt;
                std::sort(best.begin(), best.end(), [](Sample const& a, Sample const& b) { return a.frame < b.frame; });
                // practice: steps repeat after a checkpoint; the latest sample of a step wins
                std::vector<Sample> clean;
                for (auto const& s : best) {
                    if (!clean.empty() && clean.back().frame == s.frame) clean.back() = s;
                    else clean.push_back(s);
                }
                best = std::move(clean);
                bestMaxX = attemptMaxX;
            }
            attempt.clear();
            attemptMaxX = 0.f;
        }

        void showCard(PlayLayer* layer, std::string const& text) {
            if (card) {
                card->removeFromParentAndCleanup(true);
                card = nullptr;
            }
            auto* ui = layer->m_uiLayer;
            if (!ui) return;
            auto win = CCDirector::get()->getWinSize();
            card = CCNode::create();
            card->setID("synca-death-card");
            float w = std::min(win.width - 40.f, 360.f);
            if (auto* panel = paintedPanel(w, 34.f, 10.f, GlassKind::Dark, ccc4(14, 2, 12, 235))) card->addChild(panel);
            auto* label = CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
            label->setScale(0.5f);
            label->limitLabelWidth(w - 16.f, 0.55f, 0.25f);
            card->addChild(label, 2);
            card->setPosition({ win.width / 2.f, win.height - 40.f });
            ui->addChild(card, 1000);
            card->setScale(0.85f);
            card->runAction(CCEaseBackOut::create(CCScaleTo::create(0.2f, 1.f)));
            card->runAction(CCSequence::create(CCDelayTime::create(4.f), CCFadeOut::create(0.4f), CCRemoveSelf::create(), nullptr));
        }

        char const* objectKind(GameObject* o) {
            if (!o) return "the floor / a wall";
            switch (o->m_objectType) {
                case GameObjectType::Hazard: return "a spike";
                case GameObjectType::AnimatedHazard: return "a saw";
                case GameObjectType::Solid: return "a block";
                case GameObjectType::Slope: return "a slope";
                default: return "an object";
            }
        }
    }

    void load() {
        auto* mod = Mod::get();
        cfg.warning = mod->getSavedValue<bool>("death-warning", false);
        cfg.showcase = mod->getSavedValue<bool>("showcase-mode", false);
        cfg.explain = mod->getSavedValue<bool>("explain-deaths", false);
        cfg.explainScreen = mod->getSavedValue<bool>("explain-deaths-screen", false);
        cfg.ghost = mod->getSavedValue<bool>("replay-ghost", false);
        cfg.ghostOpacity = static_cast<int>(mod->getSavedValue<int64_t>("replay-ghost-opacity", 90));
    }

    bool showcase() { return cfg.showcase; }

    void afterStep(PlayLayer* layer) {
        if (!layer || buf.simulating) return;
        int frame = macro::frameNow(layer);
        showcaseStep(layer, frame);
        warningStep(layer, frame);
        ghostStep(layer, frame);
    }

    void onDeath(PlayLayer* layer, GameObject* object) {
        if (!layer || !layer->m_player1) return;
        if (cfg.explain || cfg.explainScreen) {
            auto* p1 = layer->m_player1;
            float pct = layer->m_levelLength > 0.f ? std::clamp(p1->getPositionX() / layer->m_levelLength * 100.f, 0.f, 100.f) : 0.f;
            std::string line = fmt::format("Died at {:.1f}% ({}) on {}. {}", pct, macro::modeName(studioModeOf(p1)), objectKind(object),
                gameHolds(p1) ? "You were holding." : "You were not holding.");
            if (cfg.explain) say("DEATH: {}", line);
            if (cfg.explainScreen && !cfg.showcase) showCard(layer, line);
        }
        endAttempt();
    }

    void onReset(PlayLayer* layer) {
        (void)layer;
        endAttempt();
        if (warnTag) warnTag->setVisible(false);
    }

    void onQuit() {
        warnTag = nullptr;
        warnText = nullptr;
        warnOwner = nullptr;
        ghost = nullptr;
        ghostOwner = nullptr;
        attempt.clear();
        best.clear();
        bestMaxX = -1.f;
        card = nullptr;
    }
}

$on_mod(Loaded) {
    synca::features::load();
}
