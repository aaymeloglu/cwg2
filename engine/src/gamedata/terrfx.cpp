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
    const int contigCol = findColumn(t, "Contig?");  // col 5 (terrfx.h's own citation)
    const int moveCol = findColumn(t, "Move");
    // terrfx.h's own citation: Form/DigIn/Rest are the plain, unqualified
    // columns -- findColumn's exact-name match already excludes their O-/H-
    // siblings ("O-Form"/"H-Form" etc contain "Form" as a substring but are
    // NOT equal to it), so no extra disambiguation is needed here.
    const int formCol = findColumn(t, "Form");
    const int attackCol = findColumn(t, "Attack");
    const int fleeCol = findColumn(t, "Flee");  // col 9 (terrfx.h's own +0x1c citation)
    const int digInCol = findColumn(t, "Dig In?");
    const int restCol = findColumn(t, "Rest");
    const int coverPreparedCol = findColumn(t, "Prepared");
    const int coverNaturalCol = findColumn(t, "Natural");
    const int moraleCol = findColumn(t, "Morale");  // col 16 (terrfx.h's own +0x38 citation)
    // Rest/dig-in stat-recovery columns (terrfx.h's own citation on the
    // +0x44/+0x48/+0x4c/+0x50 struct offsets): exact header names, so
    // findColumn's exact-name match distinguishes "O-digin"/"O-Rest" etc from
    // their base "Dig In?"/"Rest" legality-gate siblings above.
    const int digInRecover7Col = findColumn(t, "O-digin");
    const int digInRecover8Col = findColumn(t, "H-digin");
    const int restRecover7Col = findColumn(t, "O-Rest");
    const int restRecover8Col = findColumn(t, "H-Rest");
    // Stage 8 W3 columns (terrfx.h's own citation on the formFatigue7/8 +
    // attackDamage7/8 + defendDamage7/8 fields): exact header names, same
    // findColumn convention as the rest/dig-in columns above.
    const int formFatigue7Col = findColumn(t, "O-Form");
    const int formFatigue8Col = findColumn(t, "H-Form");
    const int attackDamage7Col = findColumn(t, "O-Attack");
    const int attackDamage8Col = findColumn(t, "H-Attack");
    const int defendDamage7Col = findColumn(t, "O-Defend");
    const int defendDamage8Col = findColumn(t, "H-Defend");

    TerrFxTable out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const int id = parseIntLenient(cellStringAt(t, int(r), int(kIdCol), ""));
        if (id <= 0) continue;  // blank/junk row, same tolerance as tileinfo.cpp's id filter

        TerrFxRow row;
        row.id = id;
        row.unitClass = cellIntAt(t, int(r), classCol, 0);
        row.formation = cellIntAt(t, int(r), formationCol, 0);
        row.contig = cellIntAt(t, int(r), contigCol, 0);
        row.move = cellIntAt(t, int(r), moveCol, 0);
        row.form = cellIntAt(t, int(r), formCol, 0);
        row.attack = cellIntAt(t, int(r), attackCol, 0);
        row.flee = cellIntAt(t, int(r), fleeCol, 0);
        row.digIn = cellIntAt(t, int(r), digInCol, 0);
        row.rest = cellIntAt(t, int(r), restCol, 0);
        row.coverPrepared = cellIntAt(t, int(r), coverPreparedCol, 0);
        row.coverNatural = cellIntAt(t, int(r), coverNaturalCol, 0);
        row.morale = cellIntAt(t, int(r), moraleCol, 0);
        row.digInRecover7 = cellIntAt(t, int(r), digInRecover7Col, 0);
        row.digInRecover8 = cellIntAt(t, int(r), digInRecover8Col, 0);
        row.restRecover7 = cellIntAt(t, int(r), restRecover7Col, 0);
        row.restRecover8 = cellIntAt(t, int(r), restRecover8Col, 0);
        row.formFatigue7 = cellIntAt(t, int(r), formFatigue7Col, 0);
        row.formFatigue8 = cellIntAt(t, int(r), formFatigue8Col, 0);
        row.attackDamage7 = cellIntAt(t, int(r), attackDamage7Col, 0);
        row.attackDamage8 = cellIntAt(t, int(r), attackDamage8Col, 0);
        row.defendDamage7 = cellIntAt(t, int(r), defendDamage7Col, 0);
        row.defendDamage8 = cellIntAt(t, int(r), defendDamage8Col, 0);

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
    for (const int overlayId : hex.list3) {
        if (overlayId == kNoOverlayId) continue;
        const int row = tileInfo.rowForId(overlayId);
        if (row >= 0) mask |= tileInfo.rows[size_t(row)].terrFx;
    }
    return mask;
}

const TransFxRow* TransFxTable::find(uint32_t rawValue) const {
    const auto it = valueToRow_.find(rawValue);
    return it == valueToRow_.end() ? nullptr : &rows[size_t(it->second)];
}

TransFxTable parseTransFx(const uint8_t* data, size_t size, const std::string& name) {
    const SpreadTable t = parseSpreadTable(data, size, name);
    // Unlike TERRFX.TXT's " ID", TRANSFX.TXT's own header has no leading-
    // space quirk (verified byte-for-byte) -- name-based lookup works.
    const int valueCol = findColumn(t, "TerrFX ID");
    const int indexCol = findColumn(t, "Index");
    const int graphicCol = findColumn(t, "Graphic id");
    const int losCol = findColumn(t, "LOS Block?");

    TransFxTable out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const std::string& raw = cellStringAt(t, int(r), valueCol, "");
        if (raw.empty()) continue;
        const int value = parseIntLenient(raw);
        if (value <= 0) continue;  // blank/junk row

        TransFxRow row;
        row.rawValue = uint32_t(value);
        row.index = cellIntAt(t, int(r), indexCol, 0);
        row.graphicId = cellIntAt(t, int(r), graphicCol, 0);
        row.losBlock = cellIntAt(t, int(r), losCol, 0) != 0;

        // First row wins on a duplicate raw value (tileinfo.cpp/terrfx.cpp's
        // own shared precedent for this exact shape of ambiguity).
        if (out.valueToRow_.find(row.rawValue) == out.valueToRow_.end())
            out.valueToRow_[row.rawValue] = static_cast<int>(out.rows.size());
        out.rows.push_back(row);
    }
    return out;
}

TransFxTable loadTransFx(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseTransFx(bytes.data(), bytes.size(), path.string());
}

std::vector<int> terrFxIdsForMask(uint32_t effectiveMask, const TransFxTable& transFx) {
    // Tier 1: the FULL mask, direct -- FUN_004147a0's own first move (round-
    // 2 correction, terrfx.h's own citation). Covers both the 20 plain
    // single-bit terrains AND the 52 real multi-bit bridge/ford combos
    // (e.g. a river hex WITH a bridge overlay resolves straight to "Maj Rd
    // Bridge" here, never decomposing into River's own Move=-50).
    if (const TransFxRow* direct = transFx.find(effectiveMask); direct && direct->index > 0)
        return {direct->index};

    // Tier 2: per-bit decomposition -- only reached on a miss, or a combo
    // row whose own Index is 0 (an unauthored/no-bridge combination).
    std::vector<int> ids;
    for (uint32_t bit = 1; bit != 0; bit <<= 1) {
        if ((effectiveMask & bit) == 0) continue;
        const TransFxRow* row = transFx.find(bit);
        if (row && row->index > 0) ids.push_back(row->index);
        // A set bit with no TransFxTable row (or, in principle, a combo-
        // only index==0 row for a value that isn't actually a single bit)
        // is silently skipped -- terrfx.h's own citation: never invent an
        // id.
    }
    return ids;
}

}  // namespace cwg2
