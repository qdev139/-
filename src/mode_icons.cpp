// The gamemode icons shown in Synca's menu: the icons you actually play with.
//
// Vanilla icons come from GameManager. Custom icons (More Icons by hiimjasmine00, including the icons that come inside a texture
// pack) are asked from More Icons through its event API, so More Icons is only a SUGGESTED dependency: without it, or on a
// device where it is not installed, the plain icons are shown and nothing else changes.

#include <Geode/Geode.hpp>

#ifndef SYNCA_GD2091   // the 2.2091 package has no More Icons dependency (its headers are Geode 5 only)
#define MORE_ICONS_EVENTS
#include <hiimjustin000.more_icons/include/MoreIcons.hpp>
#endif

#include "synca.hpp"

namespace synca {

    cocos2d::CCNode* modeIconNode(int mode) {
        using namespace geode::prelude;
        // the same order as STUDIO_MODES: cube, ship, ball, ufo, wave, robot, spider, swing
        static constexpr IconType TYPES[8] = { IconType::Cube, IconType::Ship, IconType::Ball, IconType::Ufo, IconType::Wave,
            IconType::Robot, IconType::Spider, IconType::Swing };
        if (mode < 0 || mode >= 8) {
            return nullptr;
        }
        auto* gm = GameManager::get();
        int ids[8] = { gm->getPlayerFrame(), gm->getPlayerShip(), gm->getPlayerBall(), gm->getPlayerBird(), gm->getPlayerDart(),
            gm->getPlayerRobot(), gm->getPlayerSpider(), gm->getPlayerSwing() };
        auto* player = SimplePlayer::create(ids[mode]);
        if (!player) {
            return nullptr;
        }
        player->updatePlayerFrame(ids[mode], TYPES[mode]);
        // your custom icon of this gamemode (More Icons / a texture pack), if you have one equipped
#ifndef SYNCA_GD2091
        if (auto* info = more_icons::activeIcon(TYPES[mode])) {
            more_icons::updateSimplePlayer(player, info);
        }
#endif
        player->setColor(gm->colorForIdx(gm->getPlayerColor()));
        player->setSecondColor(gm->colorForIdx(gm->getPlayerColor2()));
        if (gm->getPlayerGlow()) {
            player->setGlowOutline(gm->colorForIdx(gm->getPlayerGlowColor()));
        }
        else {
            player->disableGlowOutline();
        }
        return player;
    }

    cocos2d::CCNode* shipIconNode() {
        auto* seat = cocos2d::CCNode::create();
        // (as the game itself seats them: the cube 5 up, the ship 5 down)
        if (auto* cube = modeIconNode(0)) {
            cube->setScale(0.55f);
            cube->setPosition({ 0.f, 5.f });
            seat->addChild(cube, 0);
        }
        if (auto* ship = modeIconNode(1)) {
            ship->setPosition({ 0.f, -5.f });
            seat->addChild(ship, 1);
        }
        return seat;
    }
}