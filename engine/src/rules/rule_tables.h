#pragma once

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"

namespace cwg2 {

// The read-only rule data the order, retreat and combat helpers pass around (Stage 16
// T2c), as non-owning references to tables the caller keeps alive. The tests'
// CorpusRuleTables owns the loaded tables and hands out a RuleTables view.
struct RuleTables {
    const SpreadTable& unitTypes;
    const SpreadTable& weapons;
    const ScenarioMap& map;
    const TileInfoTable& tileInfo;
    const TerrFxTable& terrFx;
    const TransFxTable& transFx;
};

}  // namespace cwg2
