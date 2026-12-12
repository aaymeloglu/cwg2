// aiprefs.txt loader (gamedata/aiprefs.h): [RE ai.md "aiprefs.txt parameters"]
// ai_ReadPrefs (0043c430)'s own fidelity-critical missing-file behavior, the
// shipped-key parse, and the parser's malformed-line tolerance.
#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "gamedata/aiprefs.h"
#include "gamedata/data_root.h"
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

TEST_CASE("the bundled engine/data/aiprefs.txt parses to the shipped file's documented "
          "values [RE ai.md aiprefs table]") {
    // [RE ai.md]: "global attack threshold=1.0 / global change chance=50 /
    // hq order from global change chance=50 / group order from hq change
    // chance=50 / defensive VP weight=10 / defensive morale weight=15" --
    // the shipped file's own verbatim contents, bundled as engine/data/aiprefs.txt.
    const std::filesystem::path dir = std::filesystem::path(CWG2_REPO_ROOT) / "engine" / "data";
    GameDataPaths paths{dir, dir};
    const AiPrefs p = loadAiPrefs(paths);
    CHECK(p.attackThreshold == 1.0f);
    CHECK(p.changeChance == 50);
    CHECK(p.hqOrderFromGlobalChangeChance == 50);
    CHECK(p.groupOrderFromHqChangeChance == 50);
    CHECK(p.defensiveVpWeight == 10);
    CHECK(p.defensiveMoraleWeight == 15);
}

TEST_CASE("engine/data/aiprefs.txt is the shipped gamefiles/WIN95/aiprefs.txt with LF line endings", "[corpus]") {
    const std::filesystem::path repo = CWG2_REPO_ROOT;
    const std::filesystem::path shipped = repo / "gamefiles" / "WIN95" / "aiprefs.txt";
    if (!std::filesystem::exists(shipped)) SKIP("game data not present at " + shipped.string());
    auto bytes = [](const std::filesystem::path& f) {
        std::ifstream in(f, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    std::string expected = bytes(shipped);
    std::erase(expected, '\r');  // the shipped file is CRLF; ai_ReadPrefs's atof ignores the CR either way
    CHECK(bytes(repo / "engine" / "data" / "aiprefs.txt") == expected);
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

TEST_CASE("resolveExecDir: --exec-dir, else CWG2_EXEC_DIR, else the fallback [#119]", "[stage30]") {
    const std::filesystem::path root = "/build";  // the executable passes its own directory
    char prog[] = "cwg2", flag[] = "--exec-dir", dir[] = "/flag/WIN95", other[] = "--side", one[] = "1";
    char* withFlag[] = {prog, other, one, flag, dir};
    char* noFlag[] = {prog, other, one};
    char* dangling[] = {prog, flag};  // no value: ignored
    CHECK(resolveExecDir(5, withFlag, "/env/WIN95", root) == "/flag/WIN95");
    CHECK(resolveExecDir(5, withFlag, nullptr, root) == "/flag/WIN95");
    CHECK(resolveExecDir(3, noFlag, "/env/WIN95", root) == "/env/WIN95");
    CHECK(resolveExecDir(3, noFlag, nullptr, root) == root);
    CHECK(resolveExecDir(3, noFlag, "", root) == root);
    CHECK(resolveExecDir(2, dangling, nullptr, root) == root);
}

TEST_CASE("an exec dir resolved to gamefiles/WIN95 loads the shipped aiprefs.txt; an exec dir "
          "without the file loads none [#119]",
          "[corpus][stage30]") {
    const std::filesystem::path win95 = std::filesystem::path(CWG2_REPO_ROOT) / "gamefiles" / "WIN95";
    if (!std::filesystem::exists(win95 / "aiprefs.txt"))
        SKIP("game data not present at " + (win95 / "aiprefs.txt").string());
    const std::string win95Str = win95.string();
    std::vector<char> arg(win95Str.begin(), win95Str.end());
    arg.push_back('\0');
    char prog[] = "cwg2", flag[] = "--exec-dir";
    char* argv[] = {prog, flag, arg.data()};
    TempDir dataRoot{"aiprefs_dataroot"};  // stands in for CWG2DATA, which ships no aiprefs.txt

    const AiPrefs shipped =
        loadAiPrefs(GameDataPaths{dataRoot.path(), resolveExecDir(3, argv, nullptr, dataRoot.path())});
    CHECK(shipped.attackThreshold == 1.0f);
    CHECK(shipped.changeChance == 50);
    CHECK(shipped.hqOrderFromGlobalChangeChance == 50);
    CHECK(shipped.groupOrderFromHqChangeChance == 50);

    const AiPrefs none =
        loadAiPrefs(GameDataPaths{dataRoot.path(), resolveExecDir(1, argv, nullptr, dataRoot.path())});
    CHECK(none.attackThreshold == 0.0f);
    CHECK(none.changeChance == 0);
}

TEST_CASE("game data defaults to the directory beside cwg2 and explicit roots take precedence") {
    char prog[] = "cwg2", flag[] = "--data", path[] = "/custom";
    char* args[] = {prog, flag, path};
    TempDir tmp{"override"};
    const auto data = tmp.path() / "CWG2DATA";
    std::filesystem::create_directory(data);
    CHECK(resolveDataDir(1, args, nullptr, "/build") == "/build/CWG2DATA");
    CHECK(resolveDataDir(1, args, "", "/build") == "/build/CWG2DATA");
    CHECK(resolveDataDir(1, args, tmp.path().c_str(), "/build") == data);
    CHECK(resolveDataDir(1, args, data.c_str(), "/build") == data);
    CHECK(resolveDataDir(3, args, tmp.path().c_str(), "/build") == "/custom");
}

TEST_CASE("CWG2_DATA resolves either directory level for the executable and corpus") {
    TempDir tmp{"data_root"};
    const auto data = tmp.path() / "CWG2DATA";
    std::filesystem::create_directory(data);
    CHECK(gameDataRoot(tmp.path()) == data);
    CHECK(gameDataRoot(data) == data);
    CHECK(gameDataRoot("").empty());
    CHECK(discRoot(tmp.path()) == tmp.path());
    CHECK(discRoot(data) == data);
    std::filesystem::create_directory(tmp.path() / "HISTORY");
    CHECK(discRoot(data / "") == tmp.path());
    CHECK(discRoot(data / "missing/CWG2DATA") == data / "missing/CWG2DATA");
}
