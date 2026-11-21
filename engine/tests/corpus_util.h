#pragma once

// Shared corpus-root resolution [Stage 8 Task 1, ledger 23]. The repo's real,
// gitignored game-data tree lives at <repo>/iso/CWG2DATA -- CWG2DATA/ nested
// under a plain top-level iso/ that also carries the original installer's
// OTHER top-level files (SETUP.EXE, AUTORUN, etc; corpus_test.cpp's own
// recursive LBM/WAV/SMK scan walks all of iso/, not just CWG2DATA/).
//
// Before this task the corpus-gated test files disagreed on what CWG2_DATA
// and the no-env default meant: corpus_test.cpp/corpus_gamedata_test.cpp/
// corpus_battle_test.cpp read CWG2_DATA (when set) as already pointing at
// the iso LEVEL, defaulting to <repo>/iso -- the SAME convention README.md
// documents ("CWG2_DATA (default: iso/)"). ai_turn_test.cpp/
// ai_battle_e2e_test.cpp instead read CWG2_DATA as pointing at the CWG2DATA
// level, defaulting to <repo>/iso/CWG2DATA. Both conventions were internally
// consistent (each file's own dataRoot()/corpusDataRoot() plus its own call
// sites resolved real paths), but the two disagreed with each other and with
// README.md.
//
// Unified onto the iso-level convention (README.md's own documented
// default, and the one 3 of the 5 files already used): this helper always
// returns the iso level. A caller that needs the CWG2DATA level (GameDataPaths
// construction) appends "CWG2DATA" itself -- corpus_battle_test.cpp's own
// pre-existing `root / "CWG2DATA"` idiom, now shared by every caller that
// needs it (ai_turn_test.cpp, ai_battle_e2e_test.cpp).
//
// CWG2_REPO_ROOT is a compile definition (engine/CMakeLists.txt, target
// cwg2_tests): "${CMAKE_CURRENT_SOURCE_DIR}/..", i.e. the repo root.

#include <cstdlib>
#include <filesystem>

#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/rule_tables.h"

namespace cwg2::test {

inline std::filesystem::path corpusDataRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return std::filesystem::path(env);
    return std::filesystem::path(CWG2_REPO_ROOT) / "iso";
}

// The five corpus tables resolveAttack and the grind read (Stage 16 T2a). Older per-test copies of these
// five loads fold onto this at their next touch.
struct CorpusRuleTables {
    SpreadTable unitTypes, weapons;
    TerrFxTable terrFx;
    TransFxTable transFx;
    TileInfoTable tileInfo;
    // The rules' RuleTables over these loaded tables and a scenario map (all borrowed).
    RuleTables view(const ScenarioMap& map) const { return {unitTypes, weapons, map, tileInfo, terrFx, transFx}; }
};
inline CorpusRuleTables loadCorpusRuleTables(const GameDataPaths& paths) {
    return {loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT"), loadSpreadTable(paths.spreadDir() / "WEAPON.TXT"),
            loadTerrFx(paths.spreadDir() / "TERRFX.TXT"), loadTransFx(paths.spreadDir() / "TRANSFX.TXT"),
            loadTileInfo(paths.spreadDir() / "TILEINFO.TXT")};
}

}  // namespace cwg2::test
