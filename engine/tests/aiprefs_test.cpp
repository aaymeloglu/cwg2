// aiprefs.txt loader (gamedata/aiprefs.h): [RE ai.md "aiprefs.txt parameters"]
// ai_ReadPrefs (0043c430)'s own fidelity-critical missing-file behavior, the
// shipped-key parse, and the parser's malformed-line tolerance.
#include <catch2/catch_test_macros.hpp>

#include <fstream>

#include "gamedata/aiprefs.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::TempDir;

TEST_CASE("missing aiprefs.txt zeros the BSS-backed knobs but keeps the "
          "static-initialized weights [RE ai.md aiprefs]") {
    TempDir tmp{"aiprefs_missing"};
    GameDataPaths paths{tmp.path(), tmp.path()};  // execDir has no aiprefs.txt
    const AiPrefs p = loadAiPrefs(paths);

    // [RE ai.md: "with aiprefs.txt missing, the attack threshold and all
    // three change chances are 0" -- NOT the shipped defaults]
    CHECK(p.attackThreshold == 0.0f);
    CHECK(p.changeChance == 0);
    CHECK(p.hqOrderFromGlobalChangeChance == 0);
    CHECK(p.groupOrderFromHqChangeChance == 0);
    // [RE ai.md: "only g_AiDefensiveVpWeight/g_AiDefensiveMoraleWeight are
    // static-initialized ... to 10/15" -- these survive a missing file]
    CHECK(p.defensiveVpWeight == 10);
    CHECK(p.defensiveMoraleWeight == 15);
}

TEST_CASE("a default-constructed AiPrefs matches the missing-file baseline") {
    // [INV] AiPrefs{} and loadAiPrefs() of a nonexistent file must agree --
    // the struct's own default member initializers ARE the missing-file
    // fidelity contract, not a second, possibly-drifting copy of it.
    const AiPrefs defaults;
    CHECK(defaults.attackThreshold == 0.0f);
    CHECK(defaults.changeChance == 0);
    CHECK(defaults.hqOrderFromGlobalChangeChance == 0);
    CHECK(defaults.groupOrderFromHqChangeChance == 0);
    CHECK(defaults.defensiveVpWeight == 10);
    CHECK(defaults.defensiveMoraleWeight == 15);
}

TEST_CASE("the shipped gamefiles/WIN95/aiprefs.txt parses to its documented "
          "values [RE ai.md aiprefs table]",
          "[corpus]") {
    // [RE ai.md]: "global attack threshold=1.0 / global change chance=50 /
    // hq order from global change chance=50 / group order from hq change
    // chance=50 / defensive VP weight=10 / defensive morale weight=15" --
    // the shipped file's own verbatim contents, gamefiles/WIN95/aiprefs.txt.
    const std::filesystem::path dir = std::filesystem::path(CWG2_REPO_ROOT) / "gamefiles" / "WIN95";
    if (!std::filesystem::exists(dir / "aiprefs.txt"))
        SKIP("game data not present at " + (dir / "aiprefs.txt").string());
    GameDataPaths paths{dir, dir};
    const AiPrefs p = loadAiPrefs(paths);
    CHECK(p.attackThreshold == 1.0f);
    CHECK(p.changeChance == 50);
    CHECK(p.hqOrderFromGlobalChangeChance == 50);
    CHECK(p.groupOrderFromHqChangeChance == 50);
    CHECK(p.defensiveVpWeight == 10);
    CHECK(p.defensiveMoraleWeight == 15);
}

TEST_CASE("malformed/unknown lines are silently skipped, matching "
          "ai_ReadPrefs's own no-error tolerance [RE ai.md/0043c430]") {
    TempDir tmp{"aiprefs_malformed"};
    {
        std::ofstream out(tmp / "aiprefs.txt");
        out << "; a comment line, no '=' at all\n"
            << "\n"                                  // blank line
            << "totally unrecognized key=123\n"
            << "global attack threshold=2.5\n"        // one real key, should still land
            << "global change chance=not_a_number\n"; // matches the key, garbage value -> 0
    }
    GameDataPaths paths{tmp.path(), tmp.path()};
    const AiPrefs p = loadAiPrefs(paths);
    CHECK(p.attackThreshold == 2.5f);
    CHECK(p.changeChance == 0);  // atof("not_a_number") == 0.0, per ai.md's own reading
    // Untouched keys keep their missing-file baseline.
    CHECK(p.hqOrderFromGlobalChangeChance == 0);
    CHECK(p.defensiveVpWeight == 10);
    CHECK(p.defensiveMoraleWeight == 15);
}

TEST_CASE("the '=' sign is part of the matched key prefix -- a key without "
          "a trailing '=' must not match [RE ai.md key-length re-derivation]") {
    TempDir tmp{"aiprefs_prefix"};
    {
        std::ofstream out(tmp / "aiprefs.txt");
        // "global attack threshold VALUE" (no '=') must NOT match the key --
        // this is the mutation tooth for the key-length-includes-'=' finding
        // documented in aiprefs.cpp's own matchKey citation.
        out << "global attack threshold 9.0\n";
    }
    GameDataPaths paths{tmp.path(), tmp.path()};
    const AiPrefs p = loadAiPrefs(paths);
    CHECK(p.attackThreshold == 0.0f);  // no match -> stays at the missing-file baseline
}

TEST_CASE("every shipped key is independently wired, not just the first "
          "[mutation tooth]") {
    TempDir tmp{"aiprefs_allkeys"};
    {
        std::ofstream out(tmp / "aiprefs.txt");
        out << "global attack threshold=3.0\n"
            << "global change chance=11\n"
            << "hq order from global change chance=22\n"
            << "group order from hq change chance=33\n"
            << "defensive VP weight=44\n"
            << "defensive morale weight=55\n";
    }
    GameDataPaths paths{tmp.path(), tmp.path()};
    const AiPrefs p = loadAiPrefs(paths);
    CHECK(p.attackThreshold == 3.0f);
    CHECK(p.changeChance == 11);
    CHECK(p.hqOrderFromGlobalChangeChance == 22);
    CHECK(p.groupOrderFromHqChangeChance == 33);
    CHECK(p.defensiveVpWeight == 44);
    CHECK(p.defensiveMoraleWeight == 55);
}
