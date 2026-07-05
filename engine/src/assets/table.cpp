#include "assets/table.h"

#include <charconv>
#include <stdexcept>

#include "assets/file_bytes.h"

namespace cwg2 {
namespace {

[[noreturn]] void failAt(const std::string& name, size_t row, size_t col,
                         const std::string& what) {
    throw std::runtime_error(name + " row " + std::to_string(row) + " col " +
                             std::to_string(col) + ": " + what);
}

}  // namespace

Table parseTable(const uint8_t* data, size_t size, const std::string& name, char delimiter) {
    Table t;
    t.name = name;
    std::vector<std::string> row;
    std::string field;
    auto endField = [&] {
        row.push_back(std::move(field));
        field.clear();
    };
    auto endRow = [&] {
        endField();
        // A trailing delimiter produces one empty trailing field: strip it.
        if (row.size() > 1 && row.back().empty()) row.pop_back();
        const bool blank = row.size() == 1 && row[0].empty();
        if (!blank) t.rows.push_back(std::move(row));
        row.clear();
    };
    for (size_t i = 0; i < size; ++i) {
        const char c = static_cast<char>(data[i]);
        if (c == delimiter) {
            endField();
        } else if (c == '\r') {
            endRow();
            if (i + 1 < size && data[i + 1] == '\n') ++i;
        } else if (c == '\n') {
            endRow();
        } else {
            field.push_back(c);
        }
    }
    if (!field.empty() || !row.empty()) endRow();  // no final newline
    return t;
}

Table loadTable(const std::filesystem::path& path, char delimiter) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseTable(bytes.data(), bytes.size(), path.string(), delimiter);
}

std::vector<std::string> splitList(const std::string& field) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : field) {
        if (c == ',') {
            out.push_back(std::move(cur));
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}

const std::string& fieldStr(const Table& t, size_t row, size_t col) {
    if (row >= t.rows.size())
        failAt(t.name, row, col, "row out of range (" + std::to_string(t.rows.size()) + " rows)");
    if (col >= t.rows[row].size())
        failAt(t.name, row, col,
               "col out of range (" + std::to_string(t.rows[row].size()) + " cols)");
    return t.rows[row][col];
}

int fieldInt(const Table& t, size_t row, size_t col) {
    const std::string& s = fieldStr(t, row, col);
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || ptr != s.data() + s.size())
        failAt(t.name, row, col, "not an integer: '" + s + "'");
    return value;
}

std::vector<int> fieldIntList(const Table& t, size_t row, size_t col) {
    std::vector<int> out;
    for (const std::string& part : splitList(fieldStr(t, row, col))) {
        int value = 0;
        const auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), value);
        if (ec != std::errc() || ptr != part.data() + part.size())
            failAt(t.name, row, col, "bad list entry '" + part + "'");
        out.push_back(value);
    }
    return out;
}

void requireCols(const Table& t, size_t row, size_t want) {
    if (row >= t.rows.size())
        failAt(t.name, row, 0, "row out of range (" + std::to_string(t.rows.size()) + " rows)");
    if (t.rows[row].size() != want)
        throw std::runtime_error(t.name + " row " + std::to_string(row) + ": expected " +
                                 std::to_string(want) + " fields, got " +
                                 std::to_string(t.rows[row].size()));
}

}  // namespace cwg2
