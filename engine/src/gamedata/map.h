#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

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
    int u5 = 0, u6 = 0, u7 = 0;             // fields 5-7
    std::vector<int> list8;                 // field 8
    // field 9: this hex's own .MLB label id (99999 = none). Resolved Stage 5
    // Task 2: loader_ReadMhxHexGrid (00413d10) stores this raw value per hex;
    // FUN_00412950 resolves it against g_MapLabels at load, and
    // render_DrawMapLabel (004b72f0) draws the match at this hex's own screen
    // position — see docs/formats/mlb.md "Label placement on the map".
    int labelId = 0;
    std::vector<int> list10;                // field 10
    int u11 = 0, u12 = 0, u13 = 0, u14 = 0, u15 = 0;  // fields 11-15
    // field 16: resolved Stage 3 (mhx.md) — row index [0,72) into the
    // scenario's .TMD terrain-modifier table; 99999 = none. Cwg2.exe
    // 00413d10 case 0x10 stores it at hex-record dword 0x25; consumers index
    // g_TerrainMods[terrModIdx] (00436ba0, 00415680) and g_TerrainModCells
    // (00442890, the same index selects the mod's overlay sprite).
    int terrModIdx = 0;
    int u17 = 0;  // field 17
    std::vector<int> list18;                // field 18
    int u19 = 0, u20 = 0;                   // fields 19-20
    std::vector<std::string> raw;           // all 21 fields, verbatim
};

// One .TMD row (5 canonical fields; semantics pending — raw ints kept).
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
