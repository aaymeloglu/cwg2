#include "rules/abatis_strip.h"

#include <algorithm>

#include "rules/movement.h"  // hexAt

namespace cwg2 {

bool clearAbatis(MapHex& hex, const TileInfoTable& tileInfo) {
    if ((uint32_t(hex.u2) & kAbatisTerrFxBit) == 0) return false;  // 004102b0's own entry test
    hex.u2 = int(uint32_t(hex.u2) & ~kAbatisTerrFxBit);
    // 00499a90 reads the overlay's cached TILEINFO row (+0x20 + 4i); rowForId is the same resolution.
    for (int& overlayId : hex.list3) {
        if (overlayId == kNoOverlayId) continue;
        const int row = tileInfo.rowForId(overlayId);
        if (row >= 0 && (tileInfo.rows[size_t(row)].terrFx & kAbatisTerrFxBit) != 0) overlayId = kNoOverlayId;
    }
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
constexpr unsigned kFort = 0x10, kRuin = 0x20000, kRiver = 0x40;

unsigned overlayMask(int id, const TileInfoTable& tiles) {
    const int idx = tiles.rowForId(id);
    return idx < 0 ? 0u : tiles.rows[size_t(idx)].terrFx;
}

// 00499b40 and 00499bf0. Each overlay has one of four slots.
bool placeOverlay(MapHex& hex, const TileInfoRow& tile, const TileInfoTable& tiles) {
    if (hex.list3.size() > 4) return false;
    hex.list3.resize(4, kNoOverlayId);
    for (int& id : hex.list3) {
        if (id != kNoOverlayId && !(overlayMask(id, tiles) & tile.terrFx)) continue;
        id = tile.id;
        std::sort(hex.list3.begin(), hex.list3.end(), [&](int a, int b) {
            const auto key = [&](int value) { return value == kNoOverlayId ? 9999999u : overlayMask(value, tiles); };
            return key(a) < key(b);
        });
        hex.u2 |= int(tile.terrFx);
        return true;
    }
    return false;
}

bool baseMatches(const MapHex& hex, const TileInfoRow& tile) {
    const auto& p = tile.basePatterns;
    return p.front() == 0 || std::find(p.begin(), p.end(), hex.u5 & 255) != p.end();
}

bool buildAbatis(MapHex& hex, const TileInfoTable& tiles) {
    if (hex.u2 & kAbatisTerrFxBit) return false;
    for (const auto& tile : tiles.rows)
        if ((tile.terrFx & kAbatisTerrFxBit) && baseMatches(hex, tile)) return placeOverlay(hex, tile, tiles);
    return false;
}

using Pattern = std::array<int, 7>;
int encode(const Pattern& digits) {
    int code = 0;
    for (int digit : digits) code = code * 10 + digit;
    return code;
}

bool matches(int pattern, int actual, bool decrement = false, bool tileOnly = false) {
    const auto p = mhxCodeDigits(pattern), a = mhxCodeDigits(actual);
    for (size_t i = 0; i < p.size(); ++i) {
        const int value = a[i] - int(decrement);
        if (p[i] != 9 && (tileOnly || value != 9) && p[i] != value) return false;
    }
    return true;
}

bool retileFort(MapHex& hex, const TileInfoTable& tiles, unsigned bit) {
    for (const auto& tile : tiles.rows) {
        if (!(tile.terrFx & bit) || !baseMatches(hex, tile)) continue;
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
            if (tile != kNoOverlayId && (overlayMask(tile, tiles) & (kFort | kRuin))) tile = kNoOverlayId;
        centre.u2 &= ~int(kFort | kRuin);
        for (int connected : {0, 1}) {
            code[0] = connected * 2;
            centre.u17 = encode(code);
            if (connected && !retileFort(centre, tiles, kRuin)) return false;
            for (size_t d = 0; d < around.size(); ++d) {
                if (!neighbours[d]) continue;
                auto& hex = *neighbours[d];
                auto pattern = mhxCodeDigits(hex.u17);
                pattern[(d + 3) % 6 + 1] = connected;
                hex.u17 = encode(pattern);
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

bool canWorkAt(const ScenarioMap& map, const TileInfoTable& tiles, const TransFxTable& trans, int id) {
    const auto* hex = hexAt(map, id);
    if (!hex || (hex->u2 & kRiver)) return false;
    if (hex->u2 & kFort)
        return trans.find((unsigned(hex->u2) & ~kFort) | kRuin) && FortPatch{}.prepare(map, tiles, id);
    if (hex->u2 & kAbatisTerrFxBit) return true;
    if (!trans.find(unsigned(hex->u2) | kAbatisTerrFxBit)) return false;
    MapHex candidate = *hex;
    return buildAbatis(candidate, tiles);
}

bool engineerWorkAt(BattleState& state, ScenarioMap& map, const TileInfoTable& tiles,
                    const TransFxTable& trans, int id) {
    auto* hex = hexAt(map, id);
    if (!hex || !canWorkAt(map, tiles, trans, id)) return false;
    if (hex->u2 & kFort) return ruinFort(state, map, tiles, id);
    if (hex->u2 & kAbatisTerrFxBit) {
        stripAbatisAt(state, map, tiles, id);
        return true;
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
    return true;
}

}  // namespace cwg2
