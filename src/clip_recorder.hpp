#pragma once

// CLICK SYNC, THE RECORDER (clip_recorder.cpp). One key: press it, open a level, play; press it again and the video is there.
//
// While it records, the game's picture, the game's sound, your microphone and the time of every click are kept on one clock, without holding the
// game up (a slow encoder drops a picture, never a frame of the game). When you stop, clip_audio.hpp puts every click's sound where the game
// took it after the buffer, and the finished sound is laid under the picture. Nothing else is needed: no OBS, no virtual cable.

#include "clip_audio.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace synca::clip {
    enum class State { Idle, Armed, Recording, Making };

    struct Settings {
        int size = 1;             // 0 = 720p, 1 = 1080p, 2 = 1440p, 3 = the game window as it is
        int fps = 60;
        int quality = 1;          // 0 = small file, 1 = good, 2 = best
        int minutes = 20;         // it stops by itself after this
        bool mic = true;
        bool voice = true;        // false = only the clicks of the microphone, no voice and no room
        int micVolume = 100, gameVolume = 100;
        int clickMs = 110;        // how long a click's own sound is, at most
        bool stopOnLeave = false;
        bool badge = true;        // the small REC sign (you see it, the video does not)
    };
    inline Settings settings;

    constexpr int THUMB_W = 128, THUMB_H = 72;

    struct Saved {
        std::filesystem::path file;
        std::string name;                 // the level
        float seconds = 0.f;
        int clicks = 0, found = 0, moved = 0;
        float averageMs = 0.f, biggestMs = 0.f;
        int w = 0, h = 0, fps = 0;
        int64_t when = 0;                 // Unix seconds
        double megabytes = 0.0;
        int thumbs = 0;
        std::vector<uint8_t> strip;       // the thumbs one after the other, RGB, top row first
    };

    inline bool pickingKey = false;                            // the menu waits for a new key: the old one does nothing
    inline std::chrono::steady_clock::time_point pickedAt {};
    bool works();                         // this device can do it (Windows)
    void load();
    void toggle();                        // the key
    State state();
    float seconds();                      // recorded so far
    float progress();                     // 0 .. 1 while the video is made
    std::string lastError();
    int version();                        // another number = something to draw again (the state, the list)
    std::vector<Saved> const& saved();    // your videos, the newest first
    void play(std::filesystem::path const& file);
    void openFolder();
    void onRaw(bool down, bool p2);       // your finger (before the buffer)
    void onTaken(bool down, bool p2, bool byGame = false);   // when the game took it (byGame = you died or started over: nobody clicked)
    void feedMic(float const* pcm, size_t frames, int rate, std::chrono::steady_clock::time_point end);   // a new piece of the microphone's sound
    std::vector<audio::Click> const& lastClicks();   // of the last recording, in seconds of the video
    void onQuit();                        // the level closes
    void closing();                       // the game closes: a running recording is still saved
    void frameTick();                     // every finished frame, before it is shown (the swapBuffers hook in render.cpp)
}
