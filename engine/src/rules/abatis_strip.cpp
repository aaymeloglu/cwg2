#include "rules/abatis_strip.h"

#include <algorithm>

#include "rules/movement.h"  // hexAt
#include "rules/overlay_retile.h"
#include "rules/river_works.h"

namespace cwg2 {

bool clearAbatis(MapHex& hex, const TileInfoTable& tileInfo) {
    if ((uint32_t(hex.u2) & kAbatisTerrFxBit) == 0) return false;  // 004102b0's own entry test
    hex.u2 = int(uint32_t(hex.u2) & ~kAbatisTerrFxBit);
    overlay::drop(hex, kAbatisTerrFxBit, tileInfo);
    return true;
}

void stripAbatisAt(BattleState& state, ScenarioMap& liveMap, const TileInfoTable& tileInfo, int hexId) {
    MapHex* hex = hexAt(liveMap, hexId);
    if (!hex || !clearAbatis(*hex, tileInfo)) return;
    auto& built = state.abatisBuiltHexes;
    const auto existing = std::lower_bound(built.begin(), built.end(), hexId);
    if (existing != built.end() && *existing == hexId) {
        built.erase(existing);
    } else {
        auto& record = state.abatisStrippedHexes;
        const auto at = std::lower_bound(record.begin(), record.end(), hexId);
        if (at == record.end() || *at != hexId) record.insert(at, hexId);
    }
    // 004102b0 -> 00412950 on the captured hex: the occupant list in roster order, the owner byte from
    // each occupant (412b1d). An empty cell keeps its owner.
    if (const auto& occupants = state.unitsAt(hexId); !occupants.empty()) {
        const int first = occupants.front();
        state.placeUnitInRosterOrder(first, hexId);
    }
}

namespace {
constexpr unsigned kFort = 0x10, kRuin = 0x20000, kRiver = kRiverTerrFxBit;
using overlay::matches;

// 00499b40, with the placed tile's bit added to u2 as 00412950's rebuild would.
bool placeOverlay(MapHex& hex, const TileInfoRow& tile, const TileInfoTable& tiles) {
    if (!overlay::place(hex, tile, tiles)) return false;
    hex.u2 |= int(tile.terrFx);
    return true;
}

bool buildAbatis(MapHex& hex, const TileInfoTable& tiles) {
    if (hex.u2 & kAbatisTerrFxBit) return false;
    if (!overlay::placeAbatis(hex, tiles)) return false;
    hex.u2 |= int(kAbatisTerrFxBit);
    return true;
}

bool retileFort(MapHex& hex, const TileInfoTable& tiles, unsigned bit) {
    for (const auto& tile : tiles.rows) {
        if (!(tile.terrFx & bit) || !overlay::baseMatches(tile, hex)) continue;
        if (!matches(tile.pattern, hex.u4) && !matches(tile.pattern, hex.u4, true)) continue;
        if (!std::any_of(tile.roadPatterns.begin(), tile.roadPatterns.end(),
                         [&](int road) { return matches(road, hex.roadCode); })) continue;
        if (matches(tile.fortPattern, hex.u17, false, true)) return placeOverlay(hex, tile, tiles);
    }
    return false;
}

// 0040ca10 then 0040d710. Work on seven copies so a failed tile lookup
// cannot leak a partial change, including from the button's silent probe.
struct FortPatch {
    MapHex centre;
    std::array<std::optional<MapHex>, 6> neighbours;

    bool prepare(const ScenarioMap& map, const TileInfoTable& tiles, int id) {
        const auto* original = hexAt(map, id);
        if (!original || original->hexId != id || !(original->u2 & kFort)) return false;
        centre = *original;
        const auto around = hexNeighbors(id / 100, id % 100);
        auto code = mhxCodeDigits(centre.u17);
        for (size_t d = 0; d < around.size(); ++d) {
            const auto [col, row] = around[d];
            if (!inMapBounds(map, col, row)) continue;
            const auto* hex = hexAt(map, hexIdOf(col, row));
            if (!hex) continue;
            if (hex->hexId != hexIdOf(col, row)) return false;
            neighbours[d] = *hex;
            if (hex->u2 & (kFort | kRuin)) code[d + 1] = 1;
        }
        for (int& tile : centre.list3)
            if (tile != kNoOverlayId && (overlay::maskOf(tile, tiles) & (kFort | kRuin))) tile = kNoOverlayId;
        centre.u2 &= ~int(kFort | kRuin);
        for (int connected : {0, 1}) {
            code[0] = connected * 2;
            centre.u17 = overlay::encode(code);
            if (connected && !retileFort(centre, tiles, kRuin)) return false;
            for (size_t d = 0; d < around.size(); ++d) {
                if (!neighbours[d]) continue;
                auto& hex = *neighbours[d];
                auto pattern = mhxCodeDigits(hex.u17);
                pattern[(d + 3) % 6 + 1] = connected;
                hex.u17 = overlay::encode(pattern);
                if (connected && !pattern[0]) continue;
                if ((hex.u2 & (kFort | kRuin)) && !retileFort(hex, tiles, (hex.u2 & kFort) ? kFort : kRuin))
                    return false;
            }
        }
        return true;
    }

    void commit(ScenarioMap& map, BattleState* state) {
        auto put = [&](MapHex& hex) {
            const int id = hex.hexId;
            *hexAt(map, id) = std::move(hex);
            if (state && !state->unitsAt(id).empty()) state->placeUnitInRosterOrder(state->unitsAt(id).front(), id);
        };
        put(centre);
        for (auto& hex : neighbours)
            if (hex) put(*hex);
    }
};

void recordHex(std::vector<int>& ids, int id) {
    const auto at = std::lower_bound(ids.begin(), ids.end(), id);
    if (at == ids.end() || *at != id) ids.insert(at, id);
}

bool ruinFort(BattleState& state, ScenarioMap& map, const TileInfoTable& tiles, int id) {
    FortPatch patch;
    if (!patch.prepare(map, tiles, id)) return false;
    patch.commit(map, &state);
    recordHex(state.ruinedFortHexes, id);
    return true;
}
}  // namespace

void captureWorks(BattleState& state, ScenarioMap& map, const TileInfoTable& tiles,
                  const TransFxTable& trans, int id) {
    const auto* hex = hexAt(map, id);
    if (!hex) return;
    if ((hex->u2 & kFort) && trans.find((unsigned(hex->u2) & ~kFort) | kRuin))
        ruinFort(state, map, tiles, id);
    stripAbatisAt(state, map, tiles, id);
}

EngineerWork engineerWorkCase(const MapHex& hex) {
    const unsigned u2 = unsigned(hex.u2);
    if (u2 & kRiver) return (u2 & kPontoonTerrFxBit) ? EngineerWork::kDismantlePontoon : EngineerWork::kBuildPontoon;
    if (u2 & kFort) return EngineerWork::kRuinFort;
    return (u2 & kAbatisTerrFxBit) ? EngineerWork::kClearAbatis : EngineerWork::kBuildAbatis;
}

bool canWorkAt(const ScenarioMap& map, const TileInfoTable& tiles, const TransFxTable& trans, int id) {
    const auto* hex = hexAt(map, id);
    if (!hex) return false;
    MapHex candidate = *hex;
    switch (engineerWorkCase(*hex)) {
    case EngineerWork::kBuildPontoon: return buildPontoon(map, candidate, tiles, trans);
    case EngineerWork::kDismantlePontoon: return dismantlePontoon(map, candidate, tiles, trans);
    case EngineerWork::kRuinFort:
        return trans.find((unsigned(hex->u2) & ~kFort) | kRuin) && FortPatch{}.prepare(map, tiles, id);
    case EngineerWork::kClearAbatis: return true;
    case EngineerWork::kBuildAbatis:
        return trans.find(unsigned(hex->u2) | kAbatisTerrFxBit) && buildAbatis(candidate, tiles);
    }
    return false;
}

bool engineerWorkAt(BattleState& state, ScenarioMap& map, const TileInfoTable& tiles,
                    const TransFxTable& trans, int id) {
    auto* hex = hexAt(map, id);
    if (!hex || !canWorkAt(map, tiles, trans, id)) return false;
    switch (engineerWorkCase(*hex)) {
    case EngineerWork::kBuildPontoon:
    case EngineerWork::kDismantlePontoon: return workRiver(&state, map, tiles, trans, id);
    case EngineerWork::kRuinFort: return ruinFort(state, map, tiles, id);
    case EngineerWork::kClearAbatis: stripAbatisAt(state, map, tiles, id); return true;
    case EngineerWork::kBuildAbatis: break;
    }
    if (!buildAbatis(*hex, tiles)) return false;
    if (!std::erase(state.abatisStrippedHexes, id)) recordHex(state.abatisBuiltHexes, id);
    if (!state.unitsAt(id).empty()) state.placeUnitInRosterOrder(state.unitsAt(id).front(), id);
    return true;
}

bool applyTerrainChanges(ScenarioMap& map, const TileInfoTable& tileInfo, const BattleState& state,
                         const TransFxTable& trans) {
    for (int id : state.ruinedFortHexes) {
        FortPatch patch;
        const auto* hex = hexAt(map, id);
        if (!hex || !trans.find((unsigned(hex->u2) & ~kFort) | kRuin)) return false;
        if (!patch.prepare(map, tileInfo, id)) return false;
        patch.commit(map, nullptr);
    }
    for (int id : state.abatisBuiltHexes) {
        MapHex* hex = hexAt(map, id);
        if (!hex || (hex->u2 & (kFort | kRuin | kRiver | kAbatisTerrFxBit)) ||
            !canWorkAt(map, tileInfo, trans, id) || !buildAbatis(*hex, tileInfo)) return false;
    }
    for (const int hexId : state.abatisStrippedHexes) {
        MapHex* hex = hexAt(map, hexId);
        if (!hex || !clearAbatis(*hex, tileInfo)) return false;
    }
    // Last, in their own order. No shipped river hex carries a fort, ruin or Abatis (survey_rivers.log),
    // so these edits and the ones above never touch the same cell, and a fort's ruin changes no City bit
    // the river retile reads. A bridge also rebuilds its neighbours' words (00412950); every cell the
    // edits above change already holds its rebuild (river_works_corpus_test.cpp), so the order of the
    // two kinds does not change the map.
    for (const int hexId : state.pontoonEdits)
        if (!workRiver(nullptr, map, tileInfo, trans, hexId)) return false;
    return true;
}

}  // namespace cwg2
