#include "synca.hpp"

#ifdef GEODE_IS_MOBILE

#include <Geode/ui/SceneEvent.hpp>

using namespace geode::prelude;

namespace {

// The draggable Synca button (phones). Design notes:
// - It sits at z 100 in the scene: above the normal screens (z 0) and BELOW every popup (z 105 and up), so GD's own popups
//   keep their usual stacking order (an earlier version used z 10000 and pushed the editor's song / settings windows around).
// - It is not attached to the level editor at all.
// - It fades in and out, dims itself when it has not been touched for a moment, and glides to the finger while it is dragged.
class SyncaFloat : public CCLayer {
    CCSprite* m_icon = nullptr;
    CCPoint m_touchStart { 0.f, 0.f };
    CCPoint m_grab { 0.f, 0.f };
    CCPoint m_target { 0.f, 0.f };
    bool m_active = false;
    bool m_moved = false;
    bool m_blocked = true;
    float m_alpha = 0.f;
    float m_idle = 0.f;
    float m_pulse = 1.f;
    float m_check = 1.f;
    float m_baseScale = 1.f;

    static constexpr float SIZE = 58.f;
    static constexpr float FULL = 235.f;
    static constexpr float DIM = 72.f;
    static constexpr float IDLE_AFTER = 2.4f;

    CCSize winSize() const {
        return CCDirector::get()->getWinSize();
    }

    CCPoint clampToScreen(CCPoint p) const {
        auto win = winSize();
        float half = SIZE * 0.5f;
        p.x = std::clamp(p.x, half, win.width - half);
        p.y = std::clamp(p.y, half, win.height - half);
        return p;
    }

    void applySavedPosition() {
        auto win = winSize();
        auto* mod = Mod::get();
        float fx = static_cast<float>(mod->getSavedValue<double>("synca-float-x", 0.93));
        float fy = static_cast<float>(mod->getSavedValue<double>("synca-float-y", 0.58));
        m_target = clampToScreen({ fx * win.width, fy * win.height });
        m_icon->setPosition(m_target);
    }

    void savePosition() {
        auto win = winSize();
        Mod::get()->setSavedValue("synca-float-x", static_cast<double>(m_target.x / std::max(1.f, win.width)));
        Mod::get()->setSavedValue("synca-float-y", static_cast<double>(m_target.y / std::max(1.f, win.height)));
    }

    bool hits(CCPoint point) {
        auto p = this->convertToNodeSpace(point);
        float half = SIZE * 0.5f + 10.f;
        auto c = m_icon->getPosition();
        return std::abs(p.x - c.x) <= half && std::abs(p.y - c.y) <= half;
    }

    // Cheap state check a few times a second (not every frame).
    void refreshState() {
        auto* scene = this->getParent();
        bool blocked = synca::mobileMenuBlockedByGameplay();
        if (scene) {
            if (scene->getChildByType<LevelEditorLayer>(0)) {
                blocked = true;
            }
            int wanted = 100;
            if (auto* pause = scene->getChildByType<PauseLayer>(0)) {
                wanted = std::max(wanted, pause->getZOrder() + 1);
            }
            if (this->getZOrder() != wanted) {
                scene->reorderChild(this, wanted);
            }
        }
        m_blocked = blocked;
        auto win = winSize();
        if (std::abs(this->getContentSize().width - win.width) > 1.f) {
            this->setContentSize(win);
            applySavedPosition();
        }
    }

public:
    static SyncaFloat* create() {
        auto* ret = new SyncaFloat();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init() override {
        if (!CCLayer::init()) {
            return false;
        }
        this->setID("synca-float");
        this->setContentSize(winSize());
        this->setTouchEnabled(true);
        m_icon = CCSprite::create("synca-mark.png"_spr);
        if (!m_icon) {
            return false;
        }
        m_baseScale = SIZE / std::max(1.f, m_icon->getContentSize().height);
        m_icon->setScale(m_baseScale);
        m_icon->setOpacity(0);
        this->addChild(m_icon);
        applySavedPosition();
        this->setVisible(false);
        this->scheduleUpdate();
        return true;
    }

    void wake() {
        m_idle = 0.f;
    }

    void update(float dt) override {
        dt = std::min(dt, 0.1f);
        m_check += dt;
        if (m_check >= 0.15f) {
            m_check = 0.f;
            refreshState();
        }
        if (m_active) {
            m_idle = 0.f;
        }
        else {
            m_idle += dt;
        }

        // fade: in when it may show, out when a level is running, dim when it has been left alone for a moment
        float targetAlpha = m_blocked ? 0.f : m_active ? 255.f : (m_idle > IDLE_AFTER ? DIM : FULL);
        float rate = m_blocked ? 9.f : (targetAlpha < m_alpha ? 2.6f : 8.f);
        m_alpha += (targetAlpha - m_alpha) * std::min(1.f, dt * rate);
        if (std::abs(targetAlpha - m_alpha) < 0.6f) {
            m_alpha = targetAlpha;
        }
        m_icon->setOpacity(static_cast<GLubyte>(std::clamp(m_alpha, 0.f, 255.f)));
        bool shown = m_alpha > 0.5f;
        if (this->isVisible() != shown) {
            this->setVisible(shown);
        }

        // glide to the finger instead of jumping to it
        auto pos = m_icon->getPosition();
        auto delta = m_target - pos;
        if (std::abs(delta.x) > 0.05f || std::abs(delta.y) > 0.05f) {
            float k = std::min(1.f, dt * (m_active ? 24.f : 14.f));
            m_icon->setPosition(pos + delta * k);
        }
        else if (delta.x != 0.f || delta.y != 0.f) {
            m_icon->setPosition(m_target);
        }

        // a small lift while it is dragged
        float wantPulse = (m_active && m_moved) ? 1.16f : 1.f;
        m_pulse += (wantPulse - m_pulse) * std::min(1.f, dt * 14.f);
        m_icon->setScale(m_baseScale * m_pulse);
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority - 20, true);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (m_blocked || m_alpha < 40.f || !this->isVisible() || !hits(touch->getLocation())) {
            return false;
        }
        m_active = true;
        m_moved = false;
        m_idle = 0.f;
        m_touchStart = touch->getLocation();
        m_grab = m_icon->getPosition() - this->convertToNodeSpace(m_touchStart);
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (!m_active) {
            return;
        }
        auto here = touch->getLocation();
        if (!m_moved && ccpDistance(here, m_touchStart) > 9.f) {
            m_moved = true;
        }
        if (m_moved) {
            m_target = clampToScreen(this->convertToNodeSpace(here) + m_grab);
        }
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override {
        if (!m_active) {
            return;
        }
        m_active = false;
        m_idle = 0.f;
        if (m_moved) {
            savePosition();
        }
        else {
            synca::openMenu();
        }
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
        ccTouchEnded(touch, event);
    }
};

void attachFloat(CCScene* scene) {
    if (!scene || typeinfo_cast<CCTransitionScene*>(scene)) {
        return;
    }
    if (scene->getChildByType<LoadingLayer>(0)) {
        return;
    }
    if (scene->getChildByType<LevelEditorLayer>(0)) {
        return;
    }
    if (scene->getChildByID("synca-float")) {
        return;
    }
    if (auto* layer = SyncaFloat::create()) {
        scene->addChild(layer, 100);
    }
}

}

$on_mod(Loaded) {
    static auto sceneListener = SceneEvent().listen([](CCScene* scene) {
        queueInMainThread([scene] {
            if (scene == CCDirector::get()->getRunningScene()) {
                attachFloat(scene);
            }
        });
    });
    (void)sceneListener;
}

namespace synca {

void wakeFloatButton() {
    auto* scene = CCDirector::get()->getRunningScene();
    if (!scene) return;
    if (auto* node = typeinfo_cast<SyncaFloat*>(scene->getChildByID("synca-float"))) {
        node->wake();
    }
}

}

#else

namespace synca {

void wakeFloatButton() {}

}

#endif
