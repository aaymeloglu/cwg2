#include "shell/prefs.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>

#include "assets/ini.h"

namespace cwg2 {

namespace fs = std::filesystem;

namespace {

// Parse an integer, returning `fallback` on anything that isn't a clean whole
// number (empty, non-numeric, trailing junk). Keeps a hand-edited or truncated
// prefs file from ever throwing — a bad value just reverts to its default.
int parseInt(const std::string& s, int fallback) {
    try {
        size_t consumed = 0;
        int v = std::stoi(s, &consumed);
        if (consumed != s.size()) return fallback;
        return v;
    } catch (...) {
        return fallback;
    }
}

// Read an int key, clamp to [lo, hi]; out-of-range or missing -> default.
template <typename Enum>
Enum readEnum(const IniDoc& doc, const char* key, Enum def, int lo, int hi) {
    int v = parseInt(doc.optValue(key, ""), static_cast<int>(def));
    if (v < lo || v > hi) v = static_cast<int>(def);
    return static_cast<Enum>(v);
}

bool readBool(const IniDoc& doc, const char* key, bool def) {
    return parseInt(doc.optValue(key, ""), def ? 1 : 0) != 0;
}

}  // namespace

fs::path Prefs::defaultPath() {
    if (const char* home = std::getenv("HOME")) {
        return fs::path(home) / "Library" / "Application Support" / "CWG2" /
               "prefs.ini";
    }
    return fs::path("prefs.ini");  // $HOME unset (e.g. a stripped test env)
}

Prefs Prefs::load(const fs::path& path) {
    Prefs p;  // starts at the captured defaults
    std::error_code ec;
    if (!fs::exists(path, ec)) return p;  // first run

    IniDoc doc;
    try {
        doc = loadIni(path);
    } catch (...) {
        return p;  // malformed -> defaults, never fatal
    }

    p.difficulty = readEnum(doc, "difficulty", Difficulty::Beginner, 0, 2);
    p.fullVisibility = readBool(doc, "fullVisibility", true);
    p.lineOfSight = readBool(doc, "lineOfSight", false);
    p.lineOfFire = readBool(doc, "lineOfFire", true);
    p.timeLimit = readEnum(doc, "timeLimit", TimeLimit::None, 0, 5);
    p.music = readEnum(doc, "music", MusicMode::Historical, 0, 3);
    p.combatReport = readEnum(doc, "combatReport", CombatReport::Always, 0, 3);
    p.soundFx = readBool(doc, "soundFx", true);
    p.videoClips = readBool(doc, "videoClips", true);
    p.turnSeparators = readBool(doc, "turnSeparators", false);
    p.autoSelectNextUnit = readBool(doc, "autoSelectNextUnit", false);
    p.autoResolutionSwitching = readBool(doc, "autoResolutionSwitching", true);
    p.scrollSpeed =
        std::clamp(parseInt(doc.optValue("scrollSpeed", ""), 0), 0, kMaxSpeed);
    p.moveSpeed =
        std::clamp(parseInt(doc.optValue("moveSpeed", ""), 0), 0, kMaxSpeed);
    p.hideWPInstructions = readBool(doc, "hideWPInstructions", false);
    p.parchmentDialogs = readBool(doc, "parchmentDialogs", false);
    return p;
}

bool Prefs::save(const fs::path& path) const {
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);  // ec swallowed; the
        // open below is the real success test (a race that creates the dir
        // still lets the write through).
    }

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;

    out << "; Civil War General 2 shell preferences (Options dialog).\n"
        << "difficulty=" << static_cast<int>(difficulty) << "\n"
        << "fullVisibility=" << (fullVisibility ? 1 : 0) << "\n"
        << "lineOfSight=" << (lineOfSight ? 1 : 0) << "\n"
        << "lineOfFire=" << (lineOfFire ? 1 : 0) << "\n"
        << "timeLimit=" << static_cast<int>(timeLimit) << "\n"
        << "music=" << static_cast<int>(music) << "\n"
        << "combatReport=" << static_cast<int>(combatReport) << "\n"
        << "soundFx=" << (soundFx ? 1 : 0) << "\n"
        << "videoClips=" << (videoClips ? 1 : 0) << "\n"
        << "turnSeparators=" << (turnSeparators ? 1 : 0) << "\n"
        << "autoSelectNextUnit=" << (autoSelectNextUnit ? 1 : 0) << "\n"
        << "autoResolutionSwitching=" << (autoResolutionSwitching ? 1 : 0) << "\n"
        << "scrollSpeed=" << scrollSpeed << "\n"
        << "moveSpeed=" << moveSpeed << "\n"
        << "hideWPInstructions=" << (hideWPInstructions ? 1 : 0) << "\n"
        << "parchmentDialogs=" << (parchmentDialogs ? 1 : 0) << "\n";
    return out.good();
}

fs::path userSaveDir() {
    if (const char* home = std::getenv("HOME")) {
        return fs::path(home) / "Library" / "Application Support" / "CWG2" /
               "SAVEGAME";
    }
    return fs::path("SAVEGAME");  // $HOME unset (e.g. a stripped test env)
}

}  // namespace cwg2
