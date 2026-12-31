#pragma once

// THE INTERNAL RECORDER (render.cpp; v1.62.0 rebuilt for steady speed). A level to an .mp4 with what Windows has built in (Media Foundation;
// no FFmpeg to install): H.264, or HEVC where this PC has an HEVC encoder (needed past H.264's limits: 4K above ~64 FPS, 8K).
//
// While it renders every frame moves the game by exactly 1 / FPS of a second. The picture is read from the GPU without stalling it (two
// buffers in turn), converted to the encoder's own format (NV12) on several threads and handed over in reused memory, through a short queue
// (the game waits when it is full, so no frame is ever dropped). The SOUND is the level's own song decoded from its file and laid under each
// frame at the game's own level time, so it stays in sync however slowly (or quickly) the PC renders. The old live capture ran ahead of a
// slow render, piled up in the writer and made it slower and slower. Every stage is timed.

#include <filesystem>
#include <string>

class PlayLayer;

namespace synca::render {
    struct Settings {
        int preset = 1;           // 0 = the game window's own size, 1 = 1080p, 2 = 1440p, 3 = 4K (2160p), 4 = 8K (4320p)
        int fps = 60;
        int bitrateMbps = 40;
        int quality = 0;          // 0 = by bitrate; 1..100 = by quality (when the encoder takes it)
        int codec = 0;            // 0 = automatic, 1 = H.264, 2 = HEVC
        bool hardware = true;     // the GPU's encoder when there is one
        int audio = 1;            // 0 = no sound, 1 = the level's song (exact), 2 = what the game plays live (drifts when slow)
        bool fast = true;         // as fast as the PC goes (not held to real time); the song's sound stays exact. Off with live sound.
        float fadeIn = 0.5f;      // seconds
        float fadeOut = 1.f;
        float afterEnd = 3.f;     // seconds kept after the level is finished
        bool leaveWhenDone = false;
        bool playMacro = true;    // play the loaded macro of this level while rendering
    };
    inline Settings settings;

    void load();
    void startNow();              // arms it and restarts the level: it records from 0% once the level runs with no menu open (again = stop)
    void stop(char const* why);   // finishes the file
    void cancel();                // stops and throws the file away
    bool active();
    bool armed();
    float frameDt();              // while rendering: the time step every frame gets (1 / FPS)
    void applyPreset(int size, int fps);
    bool presetWorks(int size, int fps, std::string* why = nullptr);   // this PC can encode it (an encoder exists and the codec allows it)
    std::string status();         // what it is doing, how far, how long still
    std::string statsLine();      // every stage's time (p50 / p95 / p99)
    std::string loadLine();       // the queue, memory, CPU, GPU, the encoder really used
    std::string support();        // what this PC really does for the chosen target
    std::string testLine();       // the last TEST's result (or what TEST does)
    void probe();                 // TEST: the exact settings on a 2-second test video (in the background): works or not, and how fast
    std::filesystem::path folder();
    void openFolder();
    void pickFolder();            // a folder picker; resetFolder() = the default folder again
    void resetFolder();
    void onLevelInit(PlayLayer* layer);
    void onComplete();
    void onQuit();
    void frameTick();             // every finished frame (the swapBuffers hook): starts an armed render, captures the picture
}
