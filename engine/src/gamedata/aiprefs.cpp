#include "gamedata/aiprefs.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>

namespace cwg2 {

namespace {

// atof-equivalent: parses a leading numeric prefix, 0.0 on no valid prefix
// (empty string, garbage, or a string that doesn't start with a number) --
// exactly `std::strtod`'s own contract, which is what ai_ReadPrefs's `_atof`
// reduces to (ai.md's "malformed VALUE silently becomes 0" reading).
double parseValue(std::string_view s) {
    // strtod wants a NUL-terminated buffer; s is a substring view into a
    // std::string line, so copy the tail once rather than reach for a
    // from_chars variant that can't skip leading whitespace the same way.
    return std::strtod(std::string(s).c_str(), nullptr);
}

// True (and *outValue set) iff `line` starts with `key` followed immediately
// by '='. `key` is the BARE key text (no trailing '='); ai_ReadPrefs's own
// per-key comparison length is len(key)+1, i.e. the '=' is part of the
// matched prefix, not the value.
bool matchKey(std::string_view line, std::string_view key, double& outValue) {
    const std::string prefix = std::string(key) + "=";
    if (line.size() < prefix.size() || line.compare(0, prefix.size(), prefix) != 0) return false;
    outValue = parseValue(line.substr(prefix.size()));
    return true;
}

}  // namespace

AiPrefs loadAiPrefs(const GameDataPaths& paths) {
    AiPrefs prefs;  // starts at the BSS-zero / static-init-10/15 baseline

    const std::filesystem::path path = paths.execDir / "aiprefs.txt";
    std::ifstream in(path);
    if (!in) return prefs;  // ai_ReadPrefs: file-not-found -> return AS-IS, no defaults set

    std::string line;
    double v = 0.0;
    while (std::getline(in, line)) {
        // No break/continue on match -- ai_ReadPrefs itself re-tests all six
        // keys per line (see aiprefs.h's own citation); the six prefixes are
        // mutually exclusive so this is behaviorally identical to an
        // early-exit scan, just structurally faithful to the original's loop.
        if (matchKey(line, "global attack threshold", v)) prefs.attackThreshold = static_cast<float>(v);
        if (matchKey(line, "global change chance", v)) prefs.changeChance = static_cast<int>(v);
        if (matchKey(line, "hq order from global change chance", v))
            prefs.hqOrderFromGlobalChangeChance = static_cast<int>(v);
        if (matchKey(line, "group order from hq change chance", v))
            prefs.groupOrderFromHqChangeChance = static_cast<int>(v);
        if (matchKey(line, "defensive VP weight", v)) prefs.defensiveVpWeight = static_cast<int>(v);
        if (matchKey(line, "defensive morale weight", v)) prefs.defensiveMoraleWeight = static_cast<int>(v);
    }
    return prefs;
}

}  // namespace cwg2
