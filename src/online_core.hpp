#pragma once

// Sora ONLINE (v1.78.0, milestone 10): the parts that need no game, unit tested in tools/tests/online_core_test.cpp.
//   - the three kinds of content and their folders
//   - safe file names (no path, no traversal, no Windows device names)
//   - the BUFFER PROFILE format: a level's learned click memory (the saved spots of engine_memory.cpp, one row per slice of the level) and
//     its adaptive bonus (synca_state.hpp), as plain text
//   - the checks every downloaded text passes before it is saved, and again before it is imported
// Nothing here runs anything: every format is data read field by field; an unknown or broken line rejects the whole file.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace synca::online {

    enum class Kind { Cfg = 0, Macro = 1, Profile = 2 };

    inline char const* kindKey(Kind k) {
        switch (k) {
            case Kind::Cfg: return "cfg";
            case Kind::Macro: return "macro";
            case Kind::Profile: return "profile";
        }
        return "cfg";
    }

    inline char const* kindFolder(Kind k) {
        switch (k) {
            case Kind::Cfg: return "configs";
            case Kind::Macro: return "macros";
            case Kind::Profile: return "profiles";
        }
        return "configs";
    }

    inline char const* kindExtension(Kind k) {
        switch (k) {
            case Kind::Cfg: return ".synca-cfg";
            case Kind::Macro: return ".synca2";
            case Kind::Profile: return ".synca-profile";
        }
        return ".txt";
    }

    constexpr size_t MAX_CFG = 24000;
    constexpr size_t MAX_MACRO = 1900000;
    constexpr size_t MAX_PROFILE = 400000;
    constexpr size_t MAX_PROFILE_ROWS = 200000;
    constexpr int PROFILE_FORMAT = 1;

    inline size_t maxSize(Kind k) {
        return k == Kind::Cfg ? MAX_CFG : (k == Kind::Macro ? MAX_MACRO : MAX_PROFILE);
    }

    // an id the server gives: 16 lowercase hex digits
    inline bool validId(std::string const& id) {
        if (id.size() != 16) return false;
        return std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    }

    // a name that can only ever be a file inside the folder it is put in
    inline std::string safeFileName(std::string const& name, size_t maxLen = 48) {
        std::string out;
        bool space = false;
        for (unsigned char c : name) {
            bool keep = std::isalnum(c) || c == '-' || c == '_' || c == '(' || c == ')';
            if (keep) {
                if (space && !out.empty()) out.push_back(' ');
                space = false;
                out.push_back(static_cast<char>(c));
            }
            else {
                space = true;   // spaces, dots, slashes, colons and everything else become one space
            }
            if (out.size() >= maxLen) break;
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        if (out.empty()) out = "item";
        // Windows device names cannot be file names (CON, PRN, AUX, NUL, COM1-9, LPT1-9), with or without an extension
        std::string upper = out.substr(0, out.find(' '));
        for (auto& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        static constexpr char const* DEVICES[] = { "CON", "PRN", "AUX", "NUL" };
        bool device = false;
        for (auto const* d : DEVICES) device = device || upper == d;
        if (upper.size() == 4 && (upper.rfind("COM", 0) == 0 || upper.rfind("LPT", 0) == 0) && upper[3] >= '1' && upper[3] <= '9') device = true;
        if (device) out = "_" + out;
        return out;
    }

    inline bool plainAscii(std::string const& text) {
        return std::all_of(text.begin(), text.end(), [](char ch) {
            auto c = static_cast<unsigned char>(ch);
            return (c >= 0x20 && c <= 0x7e) || c == '\t' || c == '\r' || c == '\n';
        });
    }

    // ---------------------------------------------------------------- setup codes (CFG) and macros: the first checks

    inline bool checkCfg(std::string const& code, std::string& error) {
        if (code.size() <= 20 || code.size() > MAX_CFG) {
            error = "a setup code must be 21 to 24000 characters";
            return false;
        }
        if (code.rfind("synca1;", 0) != 0) {
            error = "that is not a setup code";
            return false;
        }
        for (unsigned char c : code) {
            if (!(std::isalnum(c) || c == '_' || c == '.' || c == ':' || c == '=' || c == ';' || c == ',' || c == '+' || c == '-' || c == ' ')) {
                error = "the setup code has characters a setup code cannot contain";
                return false;
            }
        }
        return true;
    }

    // the cheap checks before the full read (macro_core read() parses every line afterwards)
    inline bool checkMacroText(std::string const& text, std::string& error) {
        if (text.size() < 40 || text.size() > MAX_MACRO) {
            error = "a macro must be between 40 bytes and 1.9 MB";
            return false;
        }
        if (!plainAscii(text)) {
            error = "a macro is plain text";
            return false;
        }
        if (text.rfind("SYNCA-MACRO 2", 0) != 0) {
            error = "that is not a macro of format 2";
            return false;
        }
        return true;
    }

    // ---------------------------------------------------------------- BUFFER PROFILES

    struct SpotRow {
        int slice = 0;
        uint32_t ok = 0, bad = 0, deaths = 0, delaySum = 0, last = 0, broken = 0;
    };

    struct Profile {
        int levelId = 0;             // 0 = a level on this PC (no online id)
        std::string levelName;
        std::string key;             // the memory key: "level_<id>" or "local_<name>" (engine_memory.cpp)
        std::vector<SpotRow> spots;
        std::vector<int> adaptive;   // the adaptive bonus per percent (0..32), may be empty
    };

    inline bool validKey(std::string const& key) {
        if (key.size() < 7 || key.size() > 80) return false;
        bool level = key.rfind("level_", 0) == 0, local = key.rfind("local_", 0) == 0;
        if (!level && !local) return false;
        for (size_t i = 6; i < key.size(); ++i) {
            auto c = static_cast<unsigned char>(key[i]);
            if (level ? !std::isdigit(c) : !(std::isalnum(c) || c == '_')) return false;
        }
        return true;
    }

    inline std::string writeProfile(Profile const& p) {
        std::ostringstream out;
        out << "SYNCA-PROFILE " << PROFILE_FORMAT << '\n';
        std::string name;
        for (char c : p.levelName) name.push_back((static_cast<unsigned char>(c) >= 0x20 && static_cast<unsigned char>(c) <= 0x7e) ? c : ' ');
        out << "level " << p.levelId << ' ' << name << '\n';
        out << "key " << p.key << '\n';
        out << "memory " << p.spots.size() << '\n';
        for (auto const& s : p.spots) {
            out << s.slice << ' ' << s.ok << ' ' << s.bad << ' ' << s.deaths << ' ' << s.delaySum << ' ' << s.last << ' ' << s.broken << '\n';
        }
        out << "adaptive ";
        if (p.adaptive.empty()) out << '-';
        for (size_t i = 0; i < p.adaptive.size(); ++i) out << (i ? "," : "") << p.adaptive[i];
        out << '\n' << "end\n";
        return out.str();
    }

    namespace detail {
        inline bool parseUint(std::string const& s, uint32_t& v) {
            if (s.empty() || s.size() > 10) return false;
            uint64_t n = 0;
            for (char c : s) {
                if (c < '0' || c > '9') return false;
                n = n * 10 + static_cast<uint64_t>(c - '0');
            }
            if (n > 0xffffffffull) return false;
            v = static_cast<uint32_t>(n);
            return true;
        }
        inline bool parseInt(std::string const& s, int& v, int lo, int hi) {
            if (s.empty() || s.size() > 11) return false;
            size_t i = 0;
            bool neg = s[0] == '-';
            if (neg) i = 1;
            if (i >= s.size()) return false;
            long long n = 0;
            for (; i < s.size(); ++i) {
                if (s[i] < '0' || s[i] > '9') return false;
                n = n * 10 + (s[i] - '0');
            }
            if (neg) n = -n;
            if (n < lo || n > hi) return false;
            v = static_cast<int>(n);
            return true;
        }
        inline std::vector<std::string> split(std::string const& s, char by) {
            std::vector<std::string> out;
            size_t pos = 0;
            while (true) {
                size_t end = s.find(by, pos);
                out.push_back(s.substr(pos, end == std::string::npos ? std::string::npos : end - pos));
                if (end == std::string::npos) break;
                pos = end + 1;
            }
            return out;
        }
    }

    // strict: every line must be what the format says, in order, or the whole profile is refused
    inline std::optional<Profile> readProfile(std::string const& textIn, std::string& error) {
        if (textIn.size() > MAX_PROFILE) {
            error = "the profile is larger than 400 KB";
            return std::nullopt;
        }
        if (!plainAscii(textIn)) {
            error = "a buffer profile is plain text";
            return std::nullopt;
        }
        std::string text;
        text.reserve(textIn.size());
        for (char c : textIn) {
            if (c != '\r') text.push_back(c);
        }
        auto lines = detail::split(text, '\n');
        while (!lines.empty() && lines.back().empty()) lines.pop_back();
        size_t at = 0;
        auto next = [&](std::string& line) {
            if (at >= lines.size()) return false;
            line = lines[at++];
            return true;
        };
        std::string line;
        Profile p;
        if (!next(line) || line != "SYNCA-PROFILE 1") {
            error = line.rfind("SYNCA-PROFILE ", 0) == 0 ? "a buffer profile of another format (this version reads format 1)" : "that is not a buffer profile";
            return std::nullopt;
        }
        if (!next(line) || line.rfind("level ", 0) != 0) {
            error = "the profile names no level";
            return std::nullopt;
        }
        {
            std::string rest = line.substr(6);
            size_t sp = rest.find(' ');
            std::string id = sp == std::string::npos ? rest : rest.substr(0, sp);
            if (!detail::parseInt(id, p.levelId, 0, 2000000000)) {
                error = "the profile's level id is not a number";
                return std::nullopt;
            }
            p.levelName = sp == std::string::npos ? std::string() : rest.substr(sp + 1).substr(0, 60);
        }
        if (!next(line) || line.rfind("key ", 0) != 0 || !validKey(line.substr(4))) {
            error = "the profile's level key is not valid";
            return std::nullopt;
        }
        p.key = line.substr(4);
        if (p.levelId > 0 && p.key != "level_" + std::to_string(p.levelId)) {
            error = "the profile's level key does not match its level id";
            return std::nullopt;
        }
        uint32_t rows = 0;
        if (!next(line) || line.rfind("memory ", 0) != 0 || !detail::parseUint(line.substr(7), rows) || rows > MAX_PROFILE_ROWS) {
            error = "the profile has no valid memory section";
            return std::nullopt;
        }
        p.spots.reserve(rows);
        for (uint32_t i = 0; i < rows; ++i) {
            if (!next(line)) {
                error = "the profile file is cut off";
                return std::nullopt;
            }
            auto f = detail::split(line, ' ');
            SpotRow s;
            if (f.size() != 7 || !detail::parseInt(f[0], s.slice, -100000, 10000000) || !detail::parseUint(f[1], s.ok) || !detail::parseUint(f[2], s.bad) ||
                !detail::parseUint(f[3], s.deaths) || !detail::parseUint(f[4], s.delaySum) || !detail::parseUint(f[5], s.last) ||
                !detail::parseUint(f[6], s.broken)) {
                error = "memory row " + std::to_string(i + 1) + " of the profile is broken";
                return std::nullopt;
            }
            p.spots.push_back(s);
        }
        if (!next(line) || line.rfind("adaptive ", 0) != 0) {
            error = "the profile has no adaptive line";
            return std::nullopt;
        }
        std::string adapt = line.substr(9);
        if (adapt != "-") {
            auto parts = detail::split(adapt, ',');
            if (parts.size() > 200) {
                error = "the profile's adaptive line is too long";
                return std::nullopt;
            }
            for (auto const& part : parts) {
                int v = 0;
                if (!detail::parseInt(part, v, 0, 32)) {
                    error = "the profile's adaptive line is broken";
                    return std::nullopt;
                }
                p.adaptive.push_back(v);
            }
        }
        if (!next(line) || line != "end" || at != lines.size()) {
            error = "the profile file is cut off or has extra lines";
            return std::nullopt;
        }
        return p;
    }
}
