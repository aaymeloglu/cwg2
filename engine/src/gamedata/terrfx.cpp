#include "gamedata/terrfx.h"

#include "assets/file_bytes.h"
#include "assets/parse_util.h"
#include "gamedata/spread.h"

namespace cwg2 {

namespace {

// int64 packing for the (id, unitClass, formation) -> row-index map: id
// fits [1,24], unitClass observed [1,12]-ish, formation {0,1} -- generous
// per-field width leaves no realistic collision risk.
int64_t packKey(int id, int unitClass, int formation) {
    return (int64_t(id) << 32) | (int64_t(unitClass) << 8) | int64_t(formation);
}

constexpr int kNoBitId = -1;

// terrFxIdForBit's derivation (terrfx.h's own citation): bit position ->
// TERRFX.TXT numeric id, name-matched between TILEINFO.TXT's first-
// encountered Description per bit and TERRFX.TXT's own Name column.
// Indexed by bit position [0,20) (the 20 distinct bits the shipped
// TILEINFO.TXT corpus actually uses); kNoBitId for any position outside
// that observed set.
constexpr int kBitToTerrFxId[20] = {
    /* bit 0  Grass        -> id 1  Grass         */ 1,
    /* bit 1  City         -> id 9  City          */ 9,
    /* bit 2  Water        -> id 3  Water         */ 3,
    /* bit 3  Swamp        -> id 2  Swamp         */ 2,
    /* bit 4  Fort         -> id 16 Fort          */ 16,
    /* bit 5  Stream       -> id 12 Stream        */ 12,
    /* bit 6  River        -> id 13 River         */ 13,
    /* bit 7  Coast        -> id 18 Coast         */ 18,
    /* bit 8  Road         -> id 6  Road (oracle-verified, see terrfx.h) */ 6,
    /* bit 9  Maj Rd/Bridg -> id 7  Major Road (JUDGMENT CALL, see terrfx.h) */ 7,
    /* bit 10 City/Rail    -> id 10 Rail (JUDGMENT CALL, see terrfx.h) */ 10,
    /* bit 11 UN-rail Gap  -> id 24 Un-Rail Gap   */ 24,
    /* bit 12 Wall         -> id 14 Wall          */ 14,
    /* bit 13 Pontoon      -> id 20 Pontoon       */ 20,
    /* bit 14 Sunken Road  -> id 8  Sunken Rd     */ 8,
    /* bit 15 Trees        -> id 4  Trees         */ 4,
    /* bit 16 Rocky Knoll  -> id 19 Rocky Knoll   */ 19,
    /* bit 17 Ruined Fort  -> id 17 Ruined Fort   */ 17,
    /* bit 18 Tree/Swamp   -> id 5  Tree/Swamp    */ 5,
    /* bit 19 Abatis       -> id 15 Abatis        */ 15,
};

// Tie-break for a hex whose effective mask has MULTIPLE bits set (a road
// cut through grass under a tree line, matching the same multi-bit hex
// battlefield.md's kTerrFxPriority citation documents for the unrelated
// thumbnail-cell selector): this port's own judgment call, constructed/
// tactical features outrank natural cover outranks bare Grass -- the same
// ordering philosophy as (and independently re-derived from, since
// gamedata/ cannot include shell/battle_hud.cpp) kTerrFxPriority, chosen
// because a hex's DOMINANT terrain feature for movement-cost purposes is
// plausibly the same constructed-beats-natural feature that dominates its
// visual read. Only the Road-outranks-Grass-and-Trees relationship is
// independently oracle-grounded (via kTerrFxPriority's own citation); the
// rest of this ordering is unverified, same caveat as terrFxIdForBit's own
// header citation.
constexpr int kBitPriority[20] = {
    8 /*Road*/,        9 /*MajRd/Bridg*/, 14 /*SunkenRoad*/, 11 /*UN-railGap*/,
    10 /*City/Rail*/,  13 /*Pontoon*/,    1 /*City*/,        4 /*Fort*/,
    17 /*RuinedFort*/, 12 /*Wall*/,       19 /*Abatis*/,     7 /*Coast*/,
    6 /*River*/,       5 /*Stream*/,      2 /*Water*/,       18 /*Tree/Swamp*/,
    3 /*Swamp*/,       16 /*RockyKnoll*/, 15 /*Trees*/,      0 /*Grass*/,
};

}  // namespace

const TerrFxRow* TerrFxTable::find(int id, int unitClass, int formation) const {
    const auto it = keyToRow_.find(packKey(id, unitClass, formation));
    return it == keyToRow_.end() ? nullptr : &rows[size_t(it->second)];
}

TerrFxTable parseTerrFx(const uint8_t* data, size_t size, const std::string& name) {
    const SpreadTable t = parseSpreadTable(data, size, name);
    // Column 0's own header is literally " ID" (a genuine leading space in
    // the shipped file, verified byte-for-byte against TERRFX.TXT) --
    // findColumn's case-insensitive compare does not trim whitespace, so a
    // name-based "ID" lookup would silently fail here where it succeeds for
    // every OTHER SPREAD/*.TXT file. Read positionally instead, the same
    // tolerance TERRMOD.TXT's own headerless quirk gets (spread.md).
    constexpr size_t kIdCol = 0;
    const int classCol = findColumn(t, "Class");
    const int formationCol = findColumn(t, "Formation");
    const int moveCol = findColumn(t, "Move");

    TerrFxTable out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const int id = parseIntLenient(cellStringAt(t, int(r), int(kIdCol), ""));
        if (id <= 0) continue;  // blank/junk row, same tolerance as tileinfo.cpp's id filter

        TerrFxRow row;
        row.id = id;
        row.unitClass = cellIntAt(t, int(r), classCol, 0);
        row.formation = cellIntAt(t, int(r), formationCol, 0);
        row.move = cellIntAt(t, int(r), moveCol, 0);

        const int64_t key = packKey(row.id, row.unitClass, row.formation);
        // First row wins on a duplicate triple (tileinfo.cpp's own
        // first-match precedent for this exact shape of ambiguity).
        if (out.keyToRow_.find(key) == out.keyToRow_.end())
            out.keyToRow_[key] = static_cast<int>(out.rows.size());
        out.rows.push_back(row);
    }
    return out;
}

TerrFxTable loadTerrFx(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseTerrFx(bytes.data(), bytes.size(), path.string());
}

std::optional<uint32_t> effectiveTerrFxMask(const MapHex& hex, const TileInfoTable& tileInfo) {
    const int baseRow = tileInfo.rowForId(hex.tileId);
    if (baseRow < 0) return std::nullopt;
    uint32_t mask = tileInfo.rows[size_t(baseRow)].terrFx;
    constexpr int kNoOverlayId = 99999;  // .MHX list3 sentinel (mhx.md field 3)
    for (const int overlayId : hex.list3) {
        if (overlayId == kNoOverlayId) continue;
        const int row = tileInfo.rowForId(overlayId);
        if (row >= 0) mask |= tileInfo.rows[size_t(row)].terrFx;
    }
    return mask;
}

std::optional<int> terrFxIdForBit(uint32_t effectiveMask) {
    for (const int bit : kBitPriority) {
        if ((effectiveMask & (1u << bit)) == 0) continue;
        const int id = kBitToTerrFxId[bit];
        if (id != kNoBitId) return id;
    }
    return std::nullopt;
}

}  // namespace cwg2
