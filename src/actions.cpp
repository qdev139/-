#include "engine.hpp"

namespace synca {

void studioNotify(std::string const& text, bool warn) {
    ::synca::notify(text, warn ? NotificationIcon::Warning : NotificationIcon::None, 1.f);
}

void studioSetStage(int stage) {
    buf.stage = std::clamp(stage, 0, STAGE_COUNT - 1);
    if (studio.progressStageBands && GameManager::get()->m_playLayer) bandsPausedByHand = true;
    Mod::get()->setSavedValue("stage", buf.stage);
    if (studio.progressStageBands && buf.stage < STUDIO_STAGE_OFF) {
        studio.progressBaseStage = buf.stage;
        Mod::get()->setSavedValue("studio-progress-base-stage", static_cast<int64_t>(buf.stage));
    }
    resetPending();

    auto* layer = GameManager::get()->m_playLayer;
    handsOff(layer);
    if (layer && !buf.autoReleased && buf.appliedInput != buf.realInput) {
        sendButton(layer, buf.realInput);
    }
    applyStage();
    readSettings();
    saveProfile();
    say("stage -> {}", stageText());
    refreshAutoTag();
    refreshWatermark();
    refreshPanel();
}

void studioPresetStage(int stage) {
    if (buf.stage != STUDIO_STAGE_OFF) {
        studioSetStage(stage);
        return;
    }
    studio.resumeStage = std::clamp(stage, 0, STAGE_COUNT - 2);
    Mod::get()->setSavedValue("resume-stage", static_cast<int64_t>(studio.resumeStage));
    studioNotify("The buffer stays OFF");
}

void studioRememberStage() {
    if (buf.enabled) {
        studio.resumeStage = buf.stage;
        Mod::get()->setSavedValue("resume-stage", static_cast<int64_t>(studio.resumeStage));
    }
}

void studioToggle() {
    if (buf.enabled) {
        studioRememberStage();
        studioSetStage(STUDIO_STAGE_OFF);
        studioNotify("Buffer OFF");
    }
    else {
        int back = studio.resumeStage;
        if (back < 0 || back >= STUDIO_STAGE_OFF) {
            back = STUDIO_STAGE_CUSTOM;
        }
        studioSetStage(back);
        studioNotify(stageText());
    }
}

void studioPanic() {
    studioRememberStage();
    studioSetStage(STUDIO_STAGE_OFF);
    studioNotify("PANIC: buffer OFF, raw input", true);
}

}
