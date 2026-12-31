// Unit tests for SYNCa ONLINE's offline parts (src/online_core.hpp): safe file names, setup code and macro checks, the buffer profile format.
// Build + run: tools/tests/run_tests.ps1

#include "../../src/online_core.hpp"

#include <cstdio>
#include <string>

using namespace synca::online;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++checks;                                                                      \
        if (!(cond)) {                                                                 \
            ++failures;                                                                \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                              \
    } while (0)

static void names() {
    CHECK(safeFileName("My Macro") == "My Macro");
    CHECK(safeFileName("../../windows/system32") == "windows system32");
    CHECK(safeFileName("..\\..\\evil.dll") == "evil dll");
    CHECK(safeFileName("C:\\x") == "C x");
    CHECK(safeFileName("") == "item");
    CHECK(safeFileName("....") == "item");
    CHECK(safeFileName("CON") == "_CON");
    CHECK(safeFileName("nul.txt") == "_nul txt");
    CHECK(safeFileName("COM3") == "_COM3");
    CHECK(safeFileName("COMPUTER") == "COMPUTER");
    CHECK(safeFileName(std::string(200, 'a')).size() == 48);
    CHECK(safeFileName("a\x01\xff b") == "a b");
    CHECK(validId("0123456789abcdef"));
    CHECK(!validId("0123456789ABCDEF"));
    CHECK(!validId("../../0123456789"));
    CHECK(!validId("0123"));
}

static void cfgAndMacro() {
    std::string e;
    CHECK(checkCfg("synca1;studio-alt-max-delay=16;a2-on=1;", e));
    CHECK(!checkCfg("synca1;x=1;", e));                                   // too short
    CHECK(!checkCfg("synca2;studio-alt-max-delay=16;a2-on=1;", e));
    CHECK(!checkCfg("synca1;studio-alt-max-delay=16;<script>=1;", e));
    CHECK(!checkCfg("synca1;" + std::string(MAX_CFG, 'a'), e));
    std::string macro = "SYNCA-MACRO 2\nname x\nlevel 1 y\nevents 0\nend\n" + std::string(20, ' ');
    CHECK(checkMacroText(macro, e));
    CHECK(!checkMacroText("SYNCA-MACRO 1\n" + std::string(60, 'a'), e));
    CHECK(!checkMacroText("MZ\x90" + std::string(60, 'a'), e));            // a program is not a macro
    CHECK(!checkMacroText("SYNCA-MACRO 2\n" + std::string(60, '\x01'), e));
    CHECK(!checkMacroText(std::string(10, 'a'), e));
}

static Profile sample() {
    Profile p;
    p.levelId = 91953772;
    p.levelName = "USKC STARTPOS";
    p.key = "level_91953772";
    p.spots.push_back({ 12, 3, 1, 2, 40, 5, 0 });
    p.spots.push_back({ -3, 0, 0, 1, 0, 0, 1 });
    p.spots.push_back({ 999, 4294967295u, 7, 0, 0, 2, 0 });
    p.adaptive = { 0, 4, 32, 1 };
    return p;
}

static void profiles() {
    std::string e;
    auto p = sample();
    auto text = writeProfile(p);
    auto back = readProfile(text, e);
    CHECK(back.has_value());
    if (back) {
        CHECK(back->levelId == p.levelId && back->levelName == p.levelName && back->key == p.key);
        CHECK(back->spots.size() == 3 && back->spots[2].ok == 4294967295u && back->spots[1].slice == -3 && back->spots[1].broken == 1);
        CHECK(back->adaptive == p.adaptive);
        CHECK(writeProfile(*back) == text);   // stable round trip
    }
    // CRLF line ends are fine
    std::string crlf;
    for (char c : text) {
        if (c == '\n') crlf += "\r\n";
        else crlf.push_back(c);
    }
    CHECK(readProfile(crlf, e).has_value());
    // a local level and no adaptive line values
    Profile local;
    local.key = "local_My_Level";
    local.levelName = "My Level";
    auto lt = writeProfile(local);
    auto lb = readProfile(lt, e);
    CHECK(lb.has_value() && lb->spots.empty() && lb->adaptive.empty());

    auto broken = [&](std::string const& t) { return !readProfile(t, e).has_value(); };
    CHECK(broken("SYNCA-PROFILE 2\n" + text.substr(text.find('\n') + 1)));
    CHECK(broken(text.substr(0, text.size() - 4)));                                    // no end
    CHECK(broken(text + "extra\n"));                                                   // lines after end
    std::string badRow = text;
    badRow.replace(badRow.find("12 3 1 2 40 5 0"), 15, "12 3 1 2 40 5 x");
    CHECK(broken(badRow));
    std::string badCount = text;
    badCount.replace(badCount.find("memory 3"), 8, "memory 4");
    CHECK(broken(badCount));
    std::string badKey = text;
    badKey.replace(badKey.find("key level_91953772"), 18, "key level_1");
    CHECK(broken(badKey));                                                              // key and id disagree
    std::string traversal = writeProfile(local);
    traversal.replace(traversal.find("key local_My_Level"), 18, "key local_../../x");
    CHECK(broken(traversal));
    std::string badAdapt = text;
    badAdapt.replace(badAdapt.find("adaptive 0,4,32,1"), 17, "adaptive 0,4,33,1");
    CHECK(broken(badAdapt));
    CHECK(broken("SYNCA-PROFILE 1\nlevel 1 x\nkey level_1\nmemory 300000\n"));
    CHECK(broken(std::string(MAX_PROFILE + 1, 'a')));
    CHECK(broken("SYNCA-PROFILE 1\nlevel 1 \xc3\xa9\nkey level_1\nmemory 0\nadaptive -\nend\n"));   // not plain text
    CHECK(validKey("level_1") && validKey("local_abc_9") && !validKey("level_x") && !validKey("other_1") && !validKey("local_a b"));
}

int main() {
    names();
    cfgAndMacro();
    profiles();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
