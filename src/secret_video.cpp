#include "synca.hpp"

#include <Geode/utils/file.hpp>
#include <cstring>

using namespace geode::prelude;

// THE SECRET BUTTON. The picture of the topbar button plays a short video over the whole screen, with its sound. The game has no video
// player, so the video is turned into two files by tools/video2frames.cpp (Windows' own Media Foundation, no ffmpeg needed):
//   resources/synca-secret.bin   JPEG frames in one file: "SYV1", frame count, fps * 1000, width, height, count + 1 offsets, the JPEGs
//   resources/synca-secret.wav   the sound
// One frame is decoded per screen update and put on a sprite; the frame shown follows the clock, so a slow frame is skipped, never the sound.
namespace {

struct Clip {
    ByteVector data;
    std::vector<uint32_t> offsets;
    double fps = 30.0;
    int width = 0;
    int height = 0;

    bool load() {
        auto read = geode::utils::file::readBinary(Mod::get()->getResourcesDir() / "synca-secret.bin");
        if (!read) return false;
        data = std::move(read.unwrap());
        if (data.size() < 20 || std::memcmp(data.data(), "SYV1", 4) != 0) return false;
        uint32_t count = 0, fpsMilli = 0;
        uint16_t w = 0, h = 0;
        std::memcpy(&count, &data[4], 4);
        std::memcpy(&fpsMilli, &data[8], 4);
        std::memcpy(&w, &data[12], 2);
        std::memcpy(&h, &data[14], 2);
        if (count == 0 || count > 20000 || !w || !h || fpsMilli < 1000) return false;
        if (data.size() < 16 + (static_cast<size_t>(count) + 1) * 4) return false;
        offsets.resize(static_cast<size_t>(count) + 1);
        std::memcpy(offsets.data(), &data[16], offsets.size() * 4);
        for (size_t i = 0; i < offsets.size(); ++i) {
            if (offsets[i] > data.size() || (i > 0 && offsets[i] < offsets[i - 1])) return false;
        }
        fps = fpsMilli / 1000.0;
        width = w;
        height = h;
        return true;
    }

    int frames() const {
        return offsets.empty() ? 0 : static_cast<int>(offsets.size()) - 1;
    }

    double seconds() const {
        return frames() / fps;
    }
};

class SecretVideo : public CCLayerColor {
    Clip m_clip;
    CCSprite* m_view = nullptr;
    int m_shown = -1;
    float m_time = 0.f;
    int m_channelId = -1;
    bool m_ending = false;

public:
    static void show() {
        auto* scene = CCDirector::get()->getRunningScene();
        if (!scene || scene->getChildByID("synca-secret")) return;
        auto* layer = new SecretVideo();
        if (layer->initWithColor(ccc4(0, 0, 0, 0)) && layer->build()) {
            layer->autorelease();
            layer->setID("synca-secret");
            scene->addChild(layer, 99999);
            return;
        }
        delete layer;
    }

    // every tap and the back key stop here while it plays: nothing under the video can be touched
    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, -99999, true);
    }
    bool ccTouchBegan(CCTouch*, CCEvent*) override { return true; }
    void keyBackClicked() override {}

    bool build() {
        if (!m_clip.load()) {
            ::synca::notify("The secret video files are missing from the mod (resources/synca-secret.bin).", NotificationIcon::Warning, 2.5f);
            return false;
        }
        auto win = CCDirector::get()->getWinSize();
        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);
        this->runAction(CCFadeTo::create(0.25f, 255));

        m_view = CCSprite::create();
        if (!m_view) return false;
        m_view->setPosition({ win.width / 2.f, win.height / 2.f });
        this->addChild(m_view, 1);
        showFrame(0);

        // the sound: the game's own music and the menu music go quiet while it plays
        synca::stopMenuIntro();
        if (auto* engine = FMODAudioEngine::sharedEngine()) {
            m_channelId = engine->playEffect(Mod::get()->expandSpriteName("synca-secret.wav").c_str(), 1.f, 0.f, 1.f);
            muteGameMusic();
        }
        this->scheduleUpdate();
        return true;
    }

    static void muteGameMusic() {
        if (auto* engine = FMODAudioEngine::sharedEngine()) {
            if (engine->m_backgroundMusicChannel) engine->m_backgroundMusicChannel->setVolume(0.f);
        }
    }

    void showFrame(int index) {
        index = std::clamp(index, 0, m_clip.frames() - 1);
        if (index == m_shown) return;
        m_shown = index;
        uint32_t from = m_clip.offsets[static_cast<size_t>(index)];
        uint32_t to = m_clip.offsets[static_cast<size_t>(index) + 1];
        if (to <= from) return;
        auto* image = new CCImage();
        if (image->initWithImageData(&m_clip.data[from], static_cast<int>(to - from), CCImage::kFmtJpg)) {
            auto* texture = new CCTexture2D();
            if (texture->initWithImage(image)) {
                // the texture's size is in POINTS (pixels divided by the game's content scale, 2 or 4 on high graphics): a rect in
                // pixels drew only the top-left part of the frame and smeared its edges over the rest of the screen (v1.44.1)
                auto size = texture->getContentSize();
                m_view->setTexture(texture);
                m_view->setTextureRect({ 0.f, 0.f, size.width, size.height });
                if (size.width > 0.f && size.height > 0.f) {
                    auto win = CCDirector::get()->getWinSize();
                    m_view->setScale(std::min(win.width / size.width, win.height / size.height));
                }
            }
            texture->release();
        }
        image->release();
    }

    void update(float dt) override {
        m_time += dt;
        if (m_ending) return;
        muteGameMusic();
        double length = m_clip.seconds();
        if (m_time >= length + 0.2 || m_time > length + 6.0) {
            finishSoon();
            return;
        }
        showFrame(static_cast<int>(m_time * m_clip.fps));
    }

    void finishSoon() {
        m_ending = true;
        this->runAction(CCSequence::create(CCFadeTo::create(0.4f, 0), CCCallFunc::create(this, callfunc_selector(SecretVideo::finish)), nullptr));
        if (m_view) m_view->runAction(CCFadeTo::create(0.4f, 0));
    }

    void finish() {
        this->unscheduleUpdate();
        if (auto* engine = FMODAudioEngine::sharedEngine()) {
            if (m_channelId >= 0) {
                if (auto* channel = engine->channelForChannelID(m_channelId)) channel->stop();
            }
            if (engine->m_backgroundMusicChannel) engine->m_backgroundMusicChannel->setVolume(engine->getBackgroundMusicVolume());
        }
        synca::playMenuIntro();
        this->removeFromParentAndCleanup(true);
    }
};

}

namespace synca {

void playSecretVideo() {
    SecretVideo::show();
}

}
