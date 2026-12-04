#include "gamedata/map.h"

#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/table.h"

namespace cwg2 {

std::vector<MapHex> parseMapHexes(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    std::vector<MapHex> out;
    out.reserve(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        requireCols(t, r, 21);
        MapHex h;
        h.hexId = fieldInt(t, r, 0);
        h.tileId = fieldInt(t, r, 1);
        h.u2 = fieldInt(t, r, 2);
        h.list3 = fieldIntList(t, r, 3);
        h.u4 = fieldInt(t, r, 4);
        h.u5 = fieldInt(t, r, 5);
        h.elevGrid = fieldInt(t, r, 6);
        h.u7 = fieldInt(t, r, 7);
        h.list8 = fieldIntList(t, r, 8);
        h.labelId = fieldInt(t, r, 9);
        h.list10 = fieldIntList(t, r, 10);
        h.roadCode = fieldInt(t, r, 11);
        h.u12 = fieldInt(t, r, 12);
        h.u13 = fieldInt(t, r, 13);
        h.railCode = fieldInt(t, r, 14);
        h.u15 = fieldInt(t, r, 15);
        h.terrModIdx = fieldInt(t, r, 16);
        h.u17 = fieldInt(t, r, 17);
        h.list18 = fieldIntList(t, r, 18);
        h.u19 = fieldInt(t, r, 19);
        h.meleeVpCount = fieldInt(t, r, 20);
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
        for (size_t c = 0; c < 5; ++c) m.raw.push_back(fieldInt(t, r, c));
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
        // full byte pattern is "id\t\r\n\t\r\n" — the one-field row is
        // followed by a lone-tab line (verified zero exceptions across all
        // 35 affected files). Best read as a normal "id\ttext\t" row whose
        // text contains a literal CRLF; parseTable discards the orphan
        // "\t\r\n" as blank, so the loader normalizes to empty text. Measured
        // on ~6.7k rows across 35 of 213 corpus MLB files (e.g. CHAT1.MLB id
        // 1011, CHEAT1.MLB ids 2/3/6/...) — treat a bare id as a label with
        // empty text rather than throwing.
        const size_t cols = t.rows[r].size();
        if (cols != 1 && cols != 2)
            throw std::runtime_error(t.name + " row " + std::to_string(r) +
                                     ": expected 1 or 2 fields, got " + std::to_string(cols));
        const int id = fieldInt(t, r, 0);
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
