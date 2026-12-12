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
        auto readPatterns = [&](int column, auto& values) {
            const auto text = cellStringAt(t, int(r), column, "");
            size_t start = 0;
            for (int& value : values) {
                if (start >= text.size()) break;
                const size_t end = text.find(',', start);
                if (end != start) value = parseIntLenient(text.substr(start, end - start));
                if (end == std::string::npos) break;
                start = end + 1;
            }
        };
        readPatterns(base, row.basePatterns);
        readPatterns(road, row.roadPatterns);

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
