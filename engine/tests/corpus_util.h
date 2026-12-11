#pragma once

#include <cstdlib>
#include <filesystem>

#include "gamedata/data_root.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/rule_tables.h"

namespace cwg2::test {

inline std::filesystem::path corpusDataRoot() {
    if (const char* env = std::getenv("CWG2_DATA"); env && *env) return discRoot(env);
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
