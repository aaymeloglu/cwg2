#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// A delimited text table: rows of string fields. The game's tabular formats
// (UDT/LDR/ORG/MHX/TMD/MLB/BTL/SPREAD) are tab-separated with CRLF or CR line
// endings, a trailing delimiter on each row (stripped here as one trailing
// empty field), occasional blank lines (skipped), and comma sub-lists inside
// single fields (split separately via splitList). Quote characters are
// ordinary text.
struct Table {
    std::string name;                                // label for error messages
    std::vector<std::vector<std::string>> rows;
};

Table parseTable(const uint8_t* data, size_t size, const std::string& name, char delimiter);
Table loadTable(const std::filesystem::path& path, char delimiter);

// Splits a comma sub-list field; a trailing comma's empty entry is dropped.
std::vector<std::string> splitList(const std::string& field);

// Typed access with loud context: "<name> row R col C: ..." on bad index or
// non-numeric content.
int fieldInt(const Table& t, size_t row, size_t col);
const std::string& fieldStr(const Table& t, size_t row, size_t col);

// Comma sub-list field converted to ints, with the same loud context.
std::vector<int> fieldIntList(const Table& t, size_t row, size_t col);

// Asserts the row has exactly `want` fields; loud error otherwise.
void requireCols(const Table& t, size_t row, size_t want);

}  // namespace cwg2
