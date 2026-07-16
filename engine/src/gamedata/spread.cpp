#include "gamedata/spread.h"

#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/parse_util.h"
#include "assets/table.h"

namespace cwg2 {

size_t SpreadTable::columnIndex(const std::string& headerName) const {
    for (size_t i = 0; i < header.size(); ++i)
        if (equalsIgnoreCase(header[i], headerName)) return i;
    throw std::runtime_error(name + ": no column '" + headerName + "'");
}

const std::string& SpreadTable::cell(size_t row, const std::string& headerName) const {
    const size_t col = columnIndex(headerName);
    if (row >= rows.size())
        throw std::runtime_error(name + ": row " + std::to_string(row) + " out of range");
    if (col >= rows[row].size())
        throw std::runtime_error(name + " row " + std::to_string(row) + ": missing column '" +
                                 headerName + "'");
    return rows[row][col];
}

int SpreadTable::cellInt(size_t row, const std::string& headerName) const {
    return parseInt(cell(row, headerName),
                    name + " row " + std::to_string(row) + " col '" + headerName + "'");
}

SpreadTable parseSpreadTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    if (t.rows.empty()) throw std::runtime_error(name + ": empty table");
    SpreadTable out;
    out.name = name;
    out.header = t.rows[0];
    out.rows.assign(t.rows.begin() + 1, t.rows.end());
    return out;
}

SpreadTable loadSpreadTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseSpreadTable(bytes.data(), bytes.size(), path.string());
}

int findColumn(const SpreadTable& t, const char* headerName) {
    for (size_t i = 0; i < t.header.size(); ++i)
        if (equalsIgnoreCase(t.header[i], headerName)) return static_cast<int>(i);
    return -1;
}

int cellIntAt(const SpreadTable& t, int row, int col, int fallback) {
    if (col < 0 || row < 0 || size_t(row) >= t.rows.size() || size_t(col) >= t.rows[size_t(row)].size())
        return fallback;
    return parseIntLenient(t.rows[size_t(row)][size_t(col)]);
}

std::string cellStringAt(const SpreadTable& t, int row, int col, const std::string& fallback) {
    if (col < 0 || row < 0 || size_t(row) >= t.rows.size() || size_t(col) >= t.rows[size_t(row)].size())
        return fallback;
    return t.rows[size_t(row)][size_t(col)];
}

}  // namespace cwg2
