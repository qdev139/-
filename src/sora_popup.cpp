#include "synca.hpp"
#include "sora_scene.hpp"
#include "theme_view.hpp"
#include "ui_kit.hpp"
#include "ui_motion.hpp"

using namespace geode::prelude;

// SORA'S OWN MESSAGE WINDOW: a title, a text and one or two buttons, in the menu's glass. It flies out of the button that opened it, turns
// towards the cursor, and goes back there. Used in place of the game's blue box.

namespace {

    class AskWindow : public CCLayerColor {
        synca::live::Tilt* m_panel = nullptr;
        CCMenu* m_menu = nullptr;
        std::function<void(bool)> m_done;

    public:
        static AskWindow* create(std::function<void(bool)> done) {
            auto* layer = new AskWindow();
            if (layer->initWithColor(ccc4(0, 0, 0, 0))) {
                layer->autorelease();
                layer->m_done = std::move(done);
                return layer;
            }
            delete layer;
            return nullptr;
        }

        void registerWithTouchDispatcher() override {
            CCTouchDispatcher::get()->addTargetedDelegate(this, kCCMenuHandlerPriority - 20, true);
        }
        bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }
        void keyBackClicked() override { finish(false); }

        void onEnter() override {
            CCLayerColor::onEnter();
            synca::menuBlockInput(true);
        }
        void onExit() override {
            synca::menuBlockInput(false);
            CCLayerColor::onExit();
        }

        // the buttons come before the layer that swallows the touches. One frame later: this window is opened by a click, and until that click is
        // over the touch dispatcher only keeps a new menu on its waiting list (asking for its priority then crashes)
        void raiseMenu(float) {
            if (m_menu && CCTouchDispatcher::get()->findHandler(m_menu)) m_menu->setHandlerPriority(kCCMenuHandlerPriority - 21);
        }

        void onButton(CCObject* sender) {
            synca::kit::pressFx(static_cast<CCNode*>(sender));
            finish(sender->getTag() == 1);
        }

        void finish(bool yes) {
            if (!m_panel || m_panel->leaving()) return;
            this->runAction(CCFadeTo::create(synca::motion::dur(0.26f), 0));
            auto done = std::move(m_done);
            m_done = nullptr;
            Ref<CCNode> self = this;
            synca::live::windowOut(m_panel, [self, done, yes] {
                queueInMainThread([self, done, yes] {
                    self->removeFromParentAndCleanup(true);
                    if (done) done(yes);
                });
            });
        }

        CCMenuItemSpriteExtra* button(std::string const& name, float w, bool bright, int tag, CCPoint at) {
            constexpr float H = 24.f;
            auto* body = CCNode::create();
            body->setContentSize({ w, H });
            body->ignoreAnchorPointForPosition(false);
            body->setAnchorPoint({ 0.5f, 0.5f });
            if (auto* bar = synca::live::hexBar(w, H, bright ? synca::live::PILL : synca::live::GLASS)) {
                bar->setPosition({ w / 2.f, H / 2.f });
                body->addChild(bar);
            }
            auto* label = synca::trLabel(name, synca::fontDisplay());
            label->limitLabelWidth(w - 22.f, 0.44f, 0.16f);
            label->setPosition({ w / 2.f, H / 2.f + 0.5f });
            body->addChild(label, 2);
            auto* item = CCMenuItemSpriteExtra::create(body, this, menu_selector(AskWindow::onButton));
            item->setTag(tag);
            item->setPosition(at);
            synca::motion::Hover::attach(item, 1.06f);
            return item;
        }

        void build(std::string const& title, std::string const& text, std::string const& ok, std::string const& yes) {
            auto win = CCDirector::get()->getWinSize();
            this->setTouchEnabled(true);
            this->setKeypadEnabled(true);
            this->runAction(CCFadeTo::create(synca::motion::dur(0.2f), 150));

            // the text decides the height; a long one (statistics) gets smaller letters, never a taller window than the screen
            float w = std::min(text.size() > 260 ? 400.f : 310.f, win.width - 30.f), room = win.height - 130.f;
            float scale = 0.78f;
            CCLabelBMFont* words = nullptr;
            for (;; scale -= 0.05f) {
                std::string lines;
                for (size_t at = 0; at <= text.size();) {
                    size_t end = std::min(text.find('\n', at), text.size());
                    lines += (at ? "\n" : "") + synca::wrapText(synca::fontBody(), text.substr(at, end - at), scale, w - 48.f);
                    at = end + 1;
                }
                words = CCLabelBMFont::create(lines.c_str(), synca::fontBody());
                words->setAlignment(text.size() > 160 ? kCCTextAlignmentLeft : kCCTextAlignmentCenter);
                if (words->getContentSize().height * scale <= room || scale <= 0.42f) break;
            }
            words->setScale(scale);
            float tall = words->getScaledContentSize().height;
            float h = std::max(118.f, tall + 92.f);

            m_panel = synca::live::Tilt::create(w, h, 3.4f);
            m_panel->setPosition({ win.width / 2.f, win.height / 2.f });
            m_panel->setScale(std::min(1.f, (win.height - 16.f) / h));
            this->addChild(m_panel, 1);
            auto* back = synca::live::cardPanel(w, h);
            back->setPosition({ w / 2.f, h / 2.f });
            m_panel->addChild(back);
            m_panel->addChild(synca::windowPlate(w, h, 0.93f), -1);

            auto* head = synca::trLabel(title, synca::fontDisplay());
            head->limitLabelWidth(w - 60.f, 0.62f, 0.24f);
            head->setPosition({ w / 2.f, h - 23.f });
            m_panel->addChild(head, 3);
            if (auto* line = synca::live::hexBar(w * 0.62f, 3.f, synca::live::FADED)) {
                line->setPosition({ w / 2.f, h - 38.f });
                m_panel->addChild(line, 2);
            }
            words->setColor({ 244, 222, 246 });
            words->setPosition({ w / 2.f, (h - 40.f + 38.f) / 2.f });
            m_panel->addChild(words, 3);

            auto* menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_panel->addChild(menu, 5);
            if (yes.empty()) menu->addChild(button(ok, 104.f, true, 0, { w / 2.f, 23.f }));
            else {
                menu->addChild(button(ok, 104.f, false, 0, { w / 2.f - 60.f, 23.f }));
                menu->addChild(button(yes, 104.f, true, 1, { w / 2.f + 60.f, 23.f }));
            }
            m_menu = menu;
            this->scheduleOnce(schedule_selector(AskWindow::raiseMenu), 0.f);
            synca::live::windowIn(m_panel);
            if (yes.empty()) synca::playUiSound("synca-ui-open.wav");
        }
    };

}

namespace synca {

    void askWindow(std::string const& title, std::string const& text, std::string const& ok, std::string const& yes, std::function<void(bool)> done) {
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene) return;
        if (auto* old = scene->getChildByID("synca-ask")) old->removeFromParentAndCleanup(true);
        auto* layer = AskWindow::create(std::move(done));
        if (!layer) return;
        layer->setID("synca-ask");
        scene->addChild(layer, 10500);   // (on the scene first: the touch priorities need it)
        layer->build(trText(title), trText(text), ok, yes);
    }

}
