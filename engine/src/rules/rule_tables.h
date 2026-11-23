#pragma once

#include <type_traits>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"

namespace cwg2 {

// The rule data the order, retreat and combat helpers pass around (Stage 16 T2c), as non-owning
// references to tables the caller keeps alive. The tests' CorpusRuleTables owns the loaded tables and
// hands out a RuleTables view.
//
// `RuleTables` reads the map. `LiveRuleTables` is the same tables over the battle's live map, which
// resolveAttack writes: a capture strips its hex's Abatis (#61, rules/abatis_strip.h). It converts to
// a `RuleTables` over the same map for every reader.
template <class Map>
struct BasicRuleTables {
    const SpreadTable& unitTypes;
    const SpreadTable& weapons;
    Map& map;
    const TileInfoTable& tileInfo;
    const TerrFxTable& terrFx;
    const TransFxTable& transFx;

    operator BasicRuleTables<const ScenarioMap>() const
        requires(!std::is_const_v<Map>)
    {
        return {unitTypes, weapons, map, tileInfo, terrFx, transFx};
    }
};
using RuleTables = BasicRuleTables<const ScenarioMap>;
using LiveRuleTables = BasicRuleTables<ScenarioMap>;

}  // namespace cwg2
