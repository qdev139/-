#pragma once
// Geode 5 (GD 2.2081) vs Geode 6 (GD 2.2091) differences, in one place.
// Force-included into every source file by both CMakeLists (root = 2.2081, gd2091/ = 2.2091).
// SYNCA_GD2091 is defined only by gd2091/CMakeLists.txt.
#ifdef __cplusplus
#include <Geode/Geode.hpp>
#include <Geode/ui/TextInput.hpp>
#include <chrono>
#include <filesystem>
#include <vector>

#ifdef SYNCA_GD2091
// 2.2091 bindings use std::vector where 2.2081 used gd::vector
namespace gd { template <class T> using vector = std::vector<T>; }
#endif

#ifndef _WIN32
#include <ctime>
// Windows' name for localtime_r (its arguments are the other way round)
inline int localtime_s(std::tm* out, std::time_t const* t) { return localtime_r(t, out) ? 0 : 1; }
#endif

namespace synca::compat {

// Geode 6 returns asp::fs::Path for the mod dirs; the mod works with std::filesystem::path
inline std::filesystem::path saveDir() {
#ifdef SYNCA_GD2091
    return std::filesystem::path(geode::Mod::get()->getSaveDir().native());
#else
    return geode::Mod::get()->getSaveDir();
#endif
}
inline std::filesystem::path resourcesDir() {
#ifdef SYNCA_GD2091
    return std::filesystem::path(geode::Mod::get()->getResourcesDir().native());
#else
    return geode::Mod::get()->getResourcesDir();
#endif
}
inline void openFolder(std::filesystem::path const& p) {
#ifdef SYNCA_GD2091
#ifdef _WIN32
    geode::utils::file::openFolder(asp::fs::Path::fromWide(p.wstring()));
#else
    geode::utils::file::openFolder(asp::fs::Path(p.string()));
#endif
#else
    geode::utils::file::openFolder(p);
#endif
}
template <class Req> inline void timeoutSecs(Req& req, int secs) {
#ifdef SYNCA_GD2091
    req.timeout(asp::Duration::fromSecs(secs));
#else
    req.timeout(std::chrono::seconds(secs));
#endif
}

// TextInput: Geode 6 dropped getInputNode / setTextAlign / defocus
inline void inputAlign(geode::TextInput* in, bool center) {
#ifdef SYNCA_GD2091
    in->setAlignment(center ? geode::Label::Alignment::Center : geode::Label::Alignment::Left);
#else
    in->setTextAlign(center ? geode::TextInputAlign::Center : geode::TextInputAlign::Left);
#endif
}
inline void inputColors(geode::TextInput* in, cocos2d::ccColor3B text, cocos2d::ccColor3B placeholder) {
#ifdef SYNCA_GD2091
    if (auto* l = in->getContentLabel()) l->setColor(text);
    in->setPlaceholderColor({ placeholder.r, placeholder.g, placeholder.b, 255 });
#else
    in->getInputNode()->setLabelNormalColor(text);
    in->getInputNode()->setLabelPlaceholderColor(placeholder);
#endif
}
// how big the typed text and the grey hint are drawn at most
inline void inputTextScale(geode::TextInput* in, float scale) {
#ifdef SYNCA_GD2091
    in->setFontScale(scale);
    in->setPlaceholderScale(scale);
#else
    in->getInputNode()->setMaxLabelScale(scale);
    in->getInputNode()->setLabelPlaceholderScale(scale);
#endif
}
inline bool inputFocused(geode::TextInput* in) {
#ifdef SYNCA_GD2091
    return in->isFocused();
#else
    auto* n = in->getInputNode();
    return n && n->m_selected;
#endif
}
inline void inputUnfocus(geode::TextInput* in) {
#ifdef SYNCA_GD2091
    in->unfocus();
#else
    in->defocus();
#endif
}

} // namespace synca::compat

// CCMouseDelegate::scrollWheel returns bool in Geode 6
#ifdef SYNCA_GD2091
#define SYNCA_SCROLL_RET bool
#define SYNCA_SCROLL_DONE return true
#else
#define SYNCA_SCROLL_RET void
#define SYNCA_SCROLL_DONE return
#endif
#endif

namespace synca::compat {
// the node that owns the text box's touch handler
inline cocos2d::CCTouchDelegate* inputTouchNode(geode::TextInput* in) {
#ifdef SYNCA_GD2091
    return in;
#else
    return in->getInputNode();
#endif
}
}
