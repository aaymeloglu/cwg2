#include "gamedata/tileinfo.h"

#include "assets/file_bytes.h"
#include "assets/parse_util.h"
#include "gamedata/spread.h"

namespace cwg2 {
namespace {

// Bounds-checked cell access that degrades to an empty field rather than
// throwing: parseTable strips only one trailing empty field per row, so
// short/degenerate rows (tileinfo.md's trailing tab-only padding, the
// embedded stray-header row) can fall short of the header's 16 columns.
const std::string& cellOrEmpty(const std::vector<std::vector<std::string>>& rows, size_t row,
                               size_t col) {
    static const std::string kEmpty;
    return col < rows[row].size() ? rows[row][col] : kEmpty;
}

}  // namespace

int TileInfoTable::rowForId(int id) const {
    const auto it = idToRow_.find(id);
    return it == idToRow_.end() ? -1 : it->second;
}

TileInfoTable parseTileInfo(const uint8_t* data, size_t size, const std::string& name) {
    const SpreadTable t = parseSpreadTable(data, size, name);
    const size_t idCol = t.columnIndex("ID");
    const size_t terrFxCol = t.columnIndex("TerrFx ID");
    const size_t pageCol = t.columnIndex("Page");
    const size_t xCol = t.columnIndex("X");
    const size_t yCol = t.columnIndex("Y");
    const size_t overlayCol = t.columnIndex("Overlay");

    const int pattern = findColumn(t, "Pattern");
    const int base = findColumn(t, "BasePat");
    const int road = findColumn(t, "Road pat");
    const int fort = findColumn(t, "Fort");
    const int coast = findColumn(t, "Coast");
    const int stream = findColumn(t, "Stream");
    const int rail = findColumn(t, "Rail");
    const int wall = findColumn(t, "Wall");
    TileInfoTable out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        // The engine's own filter (tileinfo.md): rows whose first field isn't
        // an integer in (0, 10000) are skipped entirely. Non-numeric junk
        // (e.g. the "not-a-row" placeholder) parses to 0 via atoi() semantics
        // and so is rejected by the same range check.
        const int id = parseIntLenient(cellOrEmpty(t.rows, r, idCol));
        if (id <= 0 || id >= 10000) continue;

        TileInfoRow row;
        row.id = id;
        row.terrFx = static_cast<uint32_t>(parseIntLenient(cellOrEmpty(t.rows, r, terrFxCol)));
        row.page = parseIntLenient(cellOrEmpty(t.rows, r, pageCol));
        row.cellX = parseIntLenient(cellOrEmpty(t.rows, r, xCol));
        row.cellY = parseIntLenient(cellOrEmpty(t.rows, r, yCol));
        row.overlayClass = parseIntLenient(cellOrEmpty(t.rows, r, overlayCol));

        row.pattern = cellIntAt(t, int(r), pattern, 0);
        row.fortPattern = cellIntAt(t, int(r), fort, 0);
        row.coastPattern = cellIntAt(t, int(r), coast, 0);
        row.wallPattern = cellIntAt(t, int(r), wall, 0);
        // loader_GetSubField (00475560): subfield k keeps only the digits and '-' of the k-th
        // comma-separated piece, then atoi; a piece past the end is "" and reads 0.
        auto readPatterns = [&](int column, auto& values) {
            const auto text = cellStringAt(t, int(r), column, "");
            if (text.empty()) return;
            size_t start = 0;
            for (int& value : values) {
                std::string kept;
                for (; start < text.size() && text[start] != ','; ++start)
                    if ((text[start] >= '0' && text[start] <= '9') || text[start] == '-') kept += text[start];
                ++start;
                value = parseIntLenient(kept);
            }
        };
        readPatterns(base, row.basePatterns);
        readPatterns(road, row.roadPatterns);
        readPatterns(stream, row.streamPatterns);
        readPatterns(rail, row.railPatterns);

        // First id wins on duplicates (00412950 linear-searches rows and
        // stops at the first match).
        if (out.idToRow_.find(id) == out.idToRow_.end())
            out.idToRow_[id] = static_cast<int>(out.rows.size());
        out.rows.push_back(row);
    }
    return out;
}

TileInfoTable loadTileInfo(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseTileInfo(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
