#pragma once

// SYNCA CRASH GUARD (v1.65.0): knows what Synca was doing when the game died, keeps the evidence, and keeps the user's work.
//  - BREADCRUMBS: the last 256 important operations in a ring of fixed slots (crash_ring.hpp): no allocation, no lock, ~0.2 us each.
//  - STATUS: once a second, a short picture of the session (memory, its growth, TPS asked / measured, game speed, level, progress, mode,
//    both players, recording / playback, checkpoints, the frame stepper's history) in a fixed buffer.
//  - LIVE FILE: every 2 seconds the status and the breadcrumbs are written to crashguard/session.live by a worker thread (never on the
//    physics or input path). A normal exit deletes it. Found at the next start = the last session did not end normally: even a death no
//    handler can see (out of memory, heap corruption, a forced close) leaves its last 2 seconds behind.
//  - FATAL HANDLER: an unhandled exception, std::terminate or abort writes a short crash file (code, address, module + offset, the call
//    stack's return addresses, the status and the breadcrumbs) into a file opened at start, and a minidump (MiniDumpWriteDump) into
//    another, from buffers made at start. Then Geode's own handler runs as before.
//  - REPORTS: at the next start each crash gets its own folder (crashguard/reports/<date time>), never overwritten; a window offers VIEW,
//    EXPORT, RESTORE RECORDING (the live autosave of a recording that was running), DISCARD and DISMISS. Nothing is uploaded.
//  - MEMORY: Synca's own memory users (the frame stepper's history) are cut when the game's memory runs high, and freed at once if an
//    allocation fails; the player's inputs are never touched.

#include <Geode/Geode.hpp>
#include <filesystem>
#include <string>

namespace synca::cg {

    void init();                       // at mod load: reports of the last session, handlers, the live writer
    void crumb(char const* text);      // one breadcrumb (time added)
    template <typename... Args>
    void crumbf(fmt::format_string<Args...> f, Args&&... args) {
        char line[200];
        auto r = fmt::format_to_n(line, sizeof line - 1, f, std::forward<Args>(args)...);
        line[std::min(r.size, sizeof line - 1)] = '\0';
        crumb(line);
    }

    void noteStep();                   // one physics step of the real game (the measured TPS)
    void frame(float dt);              // every drawn frame (cheap: the work is once a second)
    void markClean(char const* why);   // a normal end of the session

    size_t privateMB();                // the game's own memory now (MB)
    bool memoryHigh();                 // over the warning level (Synca's optional work holds back)
    size_t historyBudgetMB();          // the frame stepper's history budget (setting)

    // the reports
    bool reportPending();
    std::filesystem::path reportsFolder();
    void showReportWindow();           // the SYNCA CRASH DETECTED window (main menu)

    // the live autosave of a recording (crash recovery)
    std::filesystem::path liveRecordingPath();
}
