#pragma once

// VIDEO BACKGROUNDS (v1.67.0, Windows): an .mp4 decoded by Windows' own Media Foundation on a worker thread (the video stream only:
// no sound, ever), scaled down to at most `maxWidth`, kept in a small queue of reused frames; the main thread only uploads the frame due
// now into one texture (glTexSubImage2D). It loops without a gap (the time base carries over the restart). A file that cannot be
// decoded leaves an error and a black sprite, never a crash.

#include <Geode/Geode.hpp>
#include <filesystem>
#include <memory>
#include <string>

namespace synca::video {

    struct Frame {
        int w = 0, h = 0;
        std::vector<uint8_t> rgba;
    };

    // the first frame of a video (previews), at most maxWidth wide; false + error when it cannot be read
    bool firstFrame(std::filesystem::path const& file, int maxWidth, Frame& out, std::string& error);

    // a sprite that plays a video, looping, silent. It starts transparent and fades in on its first frame.
    class Player : public cocos2d::CCSprite {
    public:
        // loopAt: it starts again after so many seconds (0 = at its end)
        static Player* create(std::filesystem::path const& file, int maxWidth = 960, double loopAt = 0.0);
        // the picture goes with a sound that is at `seconds` now (call it every frame; needs loopAt)
        void follow(double seconds);
        ~Player() override;
        void update(float dt) override;
        bool failed() const;
        std::string error() const;
        bool ready() const { return m_ready; }

    private:
        struct Shared;
        std::shared_ptr<Shared> m_shared;
        double m_clock = 0.0;
        double m_loop = 0.0;
        bool m_follows = false;
        bool m_ready = false;
        int m_texW = 0, m_texH = 0;
    };
}
