#include "synca.hpp"
#include "ui_scroll.hpp"

#include <Geode/modify/CCMouseDispatcher.hpp>

// THE WHEEL OVER SYNCA (v1.63.0). See ui_scroll.hpp.

using namespace geode::prelude;

namespace synca::ui {
    namespace {
        struct Target {
            WeakRef<CCNode> node;
            CCMouseDelegate* delegate = nullptr;
        };

        std::vector<Target>& targets() {
            static auto* list = new std::vector<Target>();
            return *list;
        }

        // the node's box on the screen
        bool under(CCNode* node, CCPoint mouse) {
            auto size = node->getContentSize();
            CCPoint a = node->convertToWorldSpace(CCPoint(0.f, 0.f));
            CCPoint b = node->convertToWorldSpace(CCPoint(size.width, size.height));
            return mouse.x >= std::min(a.x, b.x) && mouse.x <= std::max(a.x, b.x) && mouse.y >= std::min(a.y, b.y) && mouse.y <= std::max(a.y, b.y);
        }
    }

    void claimWheel(CCNode* node) {
        auto* delegate = typeinfo_cast<CCMouseDelegate*>(node);
        if (!node || !delegate) return;
        auto& list = targets();
        std::erase_if(list, [node](Target const& t) {
            auto alive = t.node.lock();
            return !alive || alive.data() == node;
        });
        list.push_back({ WeakRef<CCNode>(node), delegate });
    }

    // the panel under the mouse (the newest first: what was opened last is on top); nullptr = none
    CCMouseDelegate* wheelTarget() {
        auto& list = targets();
        std::erase_if(list, [](Target const& t) { return !t.node.lock(); });
        CCPoint mouse = geode::cocos::getMousePos();
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            auto node = it->node.lock();
            if (!node || !node->isRunning() || !geode::cocos::nodeIsVisible(node.data())) continue;
            if (under(node.data(), mouse)) return it->delegate;
        }
        return nullptr;
    }
}

class $modify(SyncaWheel, CCMouseDispatcher) {
    static void onModify(auto& self) {
        // before the other mods' hooks of the same function (a zoom mod's), so a wheel turn over Synca never reaches them
        if (self.setHookPriority("cocos2d::CCMouseDispatcher::dispatchScrollMSG", Priority::VeryEarly).isErr()) {
            (void)self.setHookPriority("CCMouseDispatcher::dispatchScrollMSG", Priority::VeryEarly);
        }
    }

    bool dispatchScrollMSG(float y, float x) {
        if (auto* target = synca::ui::wheelTarget()) {
            target->scrollWheel(y, x);
            return true;
        }
        return CCMouseDispatcher::dispatchScrollMSG(y, x);
    }
};
