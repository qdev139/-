#include <algorithm>
#include <string>
#include <vector>

using namespace geode::prelude;

#include "spam.hpp"
#include "synca.hpp"
#include "engine.hpp"

namespace synca {

std::string studioAdvice() {
    std::vector<std::string> notes;
    int longest = 0;
    for (int i = 0; i < SM_COUNT; ++i) longest = std::max(longest, studio.modeTicks[i]);

    if (!buf.enabled) {
        notes.push_back("The buffer is OFF (stage). Press the stage key or use the < > in the pause menu.");
    }
    if (buf.enabled && !studio.perMode && longest > buf.ticksAll) {
        notes.push_back(fmt::format("The stage is a preset ({} ticks for every mode), so your gamemode delays (up to {} ticks) are ignored. Turn on 'My delays on every stage' (Studio) or pick the PER MODE stage.", buf.ticksAll, longest));
    }
    if (buf.lowLatency && longest > 4) {
        notes.push_back("Low latency is on: every delay is capped at 1 frame, so the bigger gamemode delays do nothing.");
    }
    if (buf.perfMode && longest > 16) {
        notes.push_back("Performance mode is on with big delays: searches are cut short, so long delays are rarely found. Turn it off if the game runs fine.");
    }
    if (studio.perMode && longest > 32 && buf.userBudget < 8.0) {
        notes.push_back("Delays above 8 frames need time to search. Raise 'Prediction time budget' to 8 ms or more.");
    }
    if (buf.predictMovers && levelScan.done && levelScan.moving > 150) {
        notes.push_back(fmt::format("This level has {} moving objects. Predicted moving hazards only follows the 40 nearest to you; if it still lags, switch it off.", levelScan.moving));
    }
    if (studio.altOn) {
        for (int m = 0; m < SM_COUNT; ++m) {
            if (studio.spam[m].level == spam::L_OFF || studio.spam[m].wait <= 18) continue;
            notes.push_back(fmt::format("Spam assist, {}: a click may wait up to {} ticks. A wait that long makes a fast spam feel late; AUTO follows the buffer.", STUDIO_MODES[m].name, studio.spam[m].wait));
        }
        if (spam::adds() && !buf.autoNormalRuns) {
            notes.push_back("Spam assist: Aggressive and Full may only click for you in practice mode. In normal runs they just move your own clicks, until 'Also in normal runs' is on (the AUTO INPUTS ON text then shows).");
        }
    }
    if (studio.adaptiveOn && studio.perMode && studio.adaptiveMax > longest * 2 && longest > 0) {
        notes.push_back("The adaptive buffer may add more than twice your biggest delay at a death spot. Lower 'Adaptive max' if it feels late there.");
    }
    if (studio.shipGuard && !buf.autoNormalRuns) {
        notes.push_back("Ship guard only works in practice mode. Turn on 'Allow in normal runs' to use it in normal runs (the AUTO INPUTS ON text then shows).");
    }
    if (!studio.altOn && longest == 0) {
        notes.push_back("Every gamemode delay is 0, so the buffer has nothing to do. Raise at least one delay in the Gamemodes tab.");
    }

    if (notes.empty()) {
        return "Nothing looks wrong. Your settings fit together.";
    }
    std::string out;
    for (auto const& note : notes) out += "- " + note + "\n";
    return out;
}

}
