#include "gamedata/spread.h"

#include <cctype>
#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

bool headerEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

}  // namespace

size_t SpreadTable::columnIndex(const std::string& headerName) const {
    for (size_t i = 0; i < header.size(); ++i)
        if (headerEquals(header[i], headerName)) return i;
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
    const std::string& s = cell(row, headerName);
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        throw std::runtime_error(name + " row " + std::to_string(row) + " col '" + headerName +
                                 "': not an integer: '" + s + "'");
    return value;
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

}  // namespace cwg2
