#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// The .MHX list3 overlay sentinel: no overlay tile in that slot (mhx.md field 3).
inline constexpr int kNoOverlayId = 99999;

// One .MHX row = one hex. 21 canonical tab fields (measured uniform across
// all 215 files); fields at indices 3, 8, 10, 18 are comma sub-lists.
// Pinned semantics: field 0 is the hex id (Read_Map.wri numbering:
// column*100 + row); field 1 correlates with terrain tile ids (verified in
// this stage's analysis against TILEINFO/HEX* sheets). Unpinned fields keep
// positional names (u<index>) until Stage 3 — full raw row retained.
struct MapHex {
    int hexId = 0;             // field 0
    int tileId = 0;            // field 1
    int u2 = 0;                // field 2
    std::vector<int> list3;    // field 3 (e.g. 99999,99999,99999,99999,)
    int u4 = 0;                // field 4 (7-digit bitfield-like values)
    int u5 = 0;
    // field 6: resolved Stage 6 (Task 4) / renamed Stage 10 Task 1 (re/
    // notes/orders.md "STATIC PIN (Stage 9, 2026-09-08)" step 3, mhx.md's
    // own field-6 row). Hex elevation/height; Cwg2.exe 00413d10 case 6
    // stores it at hex record +0x30+8, read by combat_FireEstimateElevationFactor
    // (004664c0) as elevGrid[hex] AND by the STATIC PIN's own climb-penalty
    // step 7 (`D.elev > S.elev` adds the delta to Move).
    int elevGrid = 0;
    // field 7: the cell owner byte +0x3c (loader 413fa1): 0, 1, or 2 = unowned. Defaults to 2, the
    // grid reset's value (0049a090, 49a19a), so a hand-built map seeds no owner.
    int u7 = 2;
    // field 8: the cell's per-side VP value list8 (+0x40/+0x44). Mutable in battle (melee 0045a7b0, drift
    // 0045a960); the live value is BattleState::vpPairAt, which reads this when the battle has not changed it.
    std::vector<int> list8;
    // field 9: this hex's own .MLB label id (99999 = none). Resolved Stage 5
    // Task 2: loader_ReadMhxHexGrid (00413d10) stores this raw value per hex;
    // FUN_00412950 resolves it against g_MapLabels at load, and
    // render_DrawMapLabel (004b72f0) draws the match at this hex's own screen
    // position — see docs/formats/mlb.md "Label placement on the map".
    int labelId = 0;
    std::vector<int> list10;                // field 10
    // field 11: renamed Stage 10 Task 1 (re/notes/orders.md "STATIC PIN
    // (Stage 9, 2026-09-08)" step 3, mhx.md's own field-11 row). The
    // road/major-road/sunken-road/city 7-digit code: leading digit = road
    // TYPE (1 Road, 2 Major Road, verified against the BULL1 corpus rows),
    // the six trailing digits are per-side codes, side k = digit at
    // 10^(5-k). state_ComputeHexMoveCost's own road-following step
    // (FUN_00415200) reads this at hex record +0x74.
    int roadCode = 0;
    int u12 = 0, u13 = 0;
    // field 14: renamed Stage 10 Task 1 (same STATIC PIN citation as
    // roadCode above, mhx.md's own field-14 row). The rail/un-rail 7-digit
    // code, SAME side-digit decoding as roadCode; read at hex record +0x80
    // when roadCode's own side digit is 0 (road-following falls back to
    // rail).
    int railCode = 0;
    int u15 = 0;  // field 15
    // field 16: resolved Stage 3 (mhx.md) — row index [0,72) into the
    // scenario's .TMD terrain-modifier table; 99999 = none. Cwg2.exe
    // 00413d10 case 0x10 stores it at hex-record dword 0x25; consumers index
    // g_TerrainMods[terrModIdx] (00436ba0, 00415680) and g_TerrainModCells
    // (00442890, the same index selects the mod's overlay sprite).
    int terrModIdx = 0;
    int u17 = 0;  // field 17
    std::vector<int> list18;                // field 18
    int u19 = 0;                            // field 19
    // field 20: the cell's melee-attack counter +0xa4 (loader 41420a), which 0045a7b0 counts up on a
    // non-VP hex until it creates one. 0 in every scenario file; a save carries it. The live value is
    // BattleState::meleeVpCountAt.
    int meleeVpCount = 0;
    std::vector<std::string> raw;           // all 21 fields, verbatim
};

// .MHX field 8 as loaded, the side's VP value (cell +0x40[side]); 0 past the parsed list. Battle-time
// readers take the live value, BattleState::vpValueAt.
inline int vpValueOf(const MapHex& hex, int side) {
    return side >= 0 && size_t(side) < hex.list8.size() ? hex.list8[size_t(side)] : 0;
}

// .MHX field 18 (cell +0x98[side], loader 4141b6): the side's supply hex. Static in battle (its other
// writers are the editor and the grid reset 0049a090). The editor warning 004701c0 names it, 00498810
// takes it as a routed unit's flee target, and 45c9bd lets a unit exit the board through it.
// 0 past the parsed list. re/export/stage29-evidence/pins-77.md §2.
inline int supplyFlagOf(const MapHex& hex, int side) {
    return side >= 0 && size_t(side) < hex.list18.size() ? hex.list18[size_t(side)] : 0;
}
inline bool isSupplyHex(const MapHex& hex, int side) { return supplyFlagOf(hex, side) != 0; }
// [+0x98] + [+0x9c], the sum the AI readers test (436b02, 43758e).
inline int supplyFlagSum(const MapHex& hex) { return supplyFlagOf(hex, 0) + supplyFlagOf(hex, 1); }

// One .TMD row (5 canonical fields; column semantics resolved Stage 10 Task
// 4 -- see docs/formats/tmd.md and rules/movement.h's own TerrainModContext
// citation for the [RE 00414bc0] overlay that reads `raw` by column index;
// raw ints kept here rather than named fields since consumers outside
// rules/movement.cpp have no reason to know the column layout).
struct TerrainMod {
    std::vector<int> raw;
};

// One .MLB row: label id + text.
struct MapLabel {
    int id = 0;
    std::string text;
};

std::vector<MapHex> parseMapHexes(const uint8_t* data, size_t size, const std::string& name);
std::vector<MapHex> loadMapHexes(const std::filesystem::path& path);

std::vector<TerrainMod> parseTerrainMods(const uint8_t* data, size_t size,
                                         const std::string& name);
std::vector<TerrainMod> loadTerrainMods(const std::filesystem::path& path);

std::vector<MapLabel> parseMapLabels(const uint8_t* data, size_t size,
                                     const std::string& name);
std::vector<MapLabel> loadMapLabels(const std::filesystem::path& path);

}  // namespace cwg2
