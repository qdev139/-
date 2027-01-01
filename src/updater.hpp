#pragma once

#include <string>

// THE UPDATE BUTTON (v1.0.36). Asks the website for the newest version, and after a yes downloads it, checks it and puts it in the place of this one.
namespace synca::updater {
    inline std::string site = "https://qdev139.github.io/-website/";   // (the test bench puts a local one here)
    void check();
    // v1.0.39 HIDE IN THE MODS FOLDER (saved value "hide-in-folder"): the package gets Windows' own "hidden" mark, its name and place stay. Windows only
    void hideFile();
}
