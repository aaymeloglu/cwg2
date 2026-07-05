#include "gamedata/map.h"

#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

int toInt(const Table& t, size_t row, size_t col) { return fieldInt(t, row, col); }

std::vector<int> toIntList(const Table& t, size_t row, size_t col) {
    std::vector<int> out;
    for (const std::string& part : splitList(fieldStr(t, row, col))) {
        int value = 0;
        const auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), value);
        if (ec != std::errc() || ptr != part.data() + part.size())
            throw std::runtime_error(t.name + " row " + std::to_string(row) + " col " +
                                     std::to_string(col) + ": bad list entry '" + part + "'");
        out.push_back(value);
    }
    return out;
}

void requireCols(const Table& t, size_t row, size_t want) {
    if (t.rows[row].size() != want)
        throw std::runtime_error(t.name + " row " + std::to_string(row) + ": expected " +
                                 std::to_string(want) + " fields, got " +
                                 std::to_string(t.rows[row].size()));
}

}  // namespace

std::vector<MapHex> parseMapHexes(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<MapHex> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 21);
        MapHex h;
        h.hexId = toInt(t, r, 0);
        h.tileId = toInt(t, r, 1);
        h.u2 = toInt(t, r, 2);
        h.list3 = toIntList(t, r, 3);
        h.u4 = toInt(t, r, 4);
        h.u5 = toInt(t, r, 5);
        h.u6 = toInt(t, r, 6);
        h.u7 = toInt(t, r, 7);
        h.list8 = toIntList(t, r, 8);
        h.u9 = toInt(t, r, 9);
        h.list10 = toIntList(t, r, 10);
        h.u11 = toInt(t, r, 11);
        h.u12 = toInt(t, r, 12);
        h.u13 = toInt(t, r, 13);
        h.u14 = toInt(t, r, 14);
        h.u15 = toInt(t, r, 15);
        h.u16 = toInt(t, r, 16);
        h.u17 = toInt(t, r, 17);
        h.list18 = toIntList(t, r, 18);
        h.u19 = toInt(t, r, 19);
        h.u20 = toInt(t, r, 20);
        h.raw = t.rows[r];
        out.push_back(std::move(h));
    }
    return out;
}

std::vector<MapHex> loadMapHexes(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseMapHexes(bytes.data(), bytes.size(), path.string());
}

std::vector<TerrainMod> parseTerrainMods(const uint8_t* data, size_t size,
                                         const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<TerrainMod> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 5);
        TerrainMod m;
        for (size_t c = 0; c < 5; ++c) m.raw.push_back(toInt(t, r, c));
        out.push_back(std::move(m));
    }
    return out;
}

std::vector<TerrainMod> loadTerrainMods(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseTerrainMods(bytes.data(), bytes.size(), path.string());
}

std::vector<MapLabel> parseMapLabels(const uint8_t* data, size_t size,
                                     const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<MapLabel> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        // Normally 2 fields (id, text). When the label text is empty, the
        // source data has only one tab ("id\t\r\n" with no decorative
        // trailing delimiter); parseTable's generic trailing-empty-field
        // strip then collapses that lone empty text field away, leaving
        // just the id. Measured on ~6.7k rows across 35 of 213 corpus MLB
        // files (e.g. CHAT1.MLB id 1011, CHEAT1.MLB ids 2/3/6/...) — treat a
        // bare id as a label with empty text rather than throwing.
        const size_t cols = t.rows[r].size();
        if (cols != 1 && cols != 2)
            throw std::runtime_error(t.name + " row " + std::to_string(r) +
                                     ": expected 1 or 2 fields, got " + std::to_string(cols));
        const int id = toInt(t, r, 0);
        const std::string text = cols == 2 ? fieldStr(t, r, 1) : std::string();
        out.push_back(MapLabel{id, text});
    }
    return out;
}

std::vector<MapLabel> loadMapLabels(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseMapLabels(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
