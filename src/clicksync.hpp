#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// CLICK SYNC (clicksync.cpp): the mic, click sounds in the game, click packs
namespace synca::clicksync {
    void load();
    void onRaw(bool down, bool p2);          // your finger (before the buffer)
    void onDelivered(bool down, bool p2);    // when the game took it
    void byGame(bool on);                    // the game itself presses or lets go right now (a new attempt): not your finger
    void tick();                             // every frame
    std::filesystem::path packsFolder();
    void nextPack();
    // v1.0.11 the chosen pack's sounds (else made ones) as plain samples, each beginning with its click: for clicks a microphone did not hear
    std::vector<std::vector<float>> clearClicks(bool down, int rate);
    std::string packStatus();
    // the microphone, for the recorder (clip_recorder.cpp): the sink gets every new piece of sound (mono) and when it ended
    using MicSink = std::function<void(float const* pcm, size_t frames, int rate, std::chrono::steady_clock::time_point end)>;
    void hold(bool on, MicSink to = {});     // the microphone opens (a moment later, on its own thread); without a sink only its level is kept
    bool micRunning();
    bool micOpening();                       // asked for, not there yet
    void warm();                             // the list of microphones is read in the background (the Click Sync page opens)
    float micLevel();                        // 0 .. 1, the loudest of the last moment
    std::vector<std::string> micNames();     // the first one is Windows' default
    std::string micNow();
    std::string micError();
}
