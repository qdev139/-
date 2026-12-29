#pragma once

#include <filesystem>
#include <string>

// CLICK SYNC (clicksync.cpp): the click log, the mic, live mic sync to VB-CABLE, click sounds in the game, click packs, the video tool
namespace synca::clicksync {
    void load();
    void onRaw(bool down, bool p2);          // your finger (before the buffer)
    void onDelivered(bool down, bool p2);    // when the game took it
    void tick();                             // every frame
    std::filesystem::path packsFolder();
    std::filesystem::path logsFolder();
    void nextPack();
    std::string packStatus();
    void openTool();
    std::string statusText();
}
