#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace cwg2 {

// Typed view of SPREAD/TILEINFO.TXT, mirroring the original engine's record
// (loader_ReadTileInfoRows 004131e0; docs/formats/tileinfo.md). MHX supplies the initial tiles.
// Engineers and captured forts use the pattern columns at runtime.
struct TileInfoRow {
    int id = 0;             // col 0, joined by .MHX tileId/list3
    uint32_t terrFx = 0;    // col 1, single-bit terrain-class mask (0x100 = animated water)
    int page = 0;           // col 3, 0-based sheet page -> hex{page+1}.lbm
    int cellX = 0;          // col 4, 0..8
    int cellY = 0;          // col 5, 0..7
    int overlayClass = 0;   // col 8, 0 = base tile
    int pattern = 0;        // col 6, +0x10
    // Lists (cols 7, 9, 11, 12): a present cell sets all four entries, 0 past its last comma
    // (loader_GetSubField 00475560). The defaults survive only when the row stops before the column.
    std::array<int, 4> basePatterns{99, 99, 99, 99};                        // +0x14, one byte each
    std::array<int, 4> roadPatterns{5555555, 5555555, 5555555, 5555555};    // +0x20
    int coastPattern = 0;                                                   // col 10, +0x30
    std::array<int, 4> streamPatterns{5555555, 5555555, 5555555, 5555555};  // +0x34
    std::array<int, 4> railPatterns{5555555, 5555555, 5555555, 5555555};    // +0x44
    int wallPattern = 0;                                                    // col 13, +0x54
    int fortPattern = 0;                                                    // col 14, +0x58
};

struct TileInfoTable {
    std::vector<TileInfoRow> rows;
    // Row index for a tile id, -1 if absent — the once-per-load resolution the
    // original caches per hex (00412950).
    int rowForId(int id) const;

private:
    friend TileInfoTable parseTileInfo(const uint8_t*, size_t, const std::string&);
    std::unordered_map<int, int> idToRow_;
};

TileInfoTable parseTileInfo(const uint8_t* data, size_t size, const std::string& name);
TileInfoTable loadTileInfo(const std::filesystem::path& path);

}  // namespace cwg2
