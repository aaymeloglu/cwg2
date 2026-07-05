#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// A SPREAD/*.TXT rule table (or any header-rowed tab table): first row is the
// header; cells are addressed by header name, case-insensitively.
// Exception: TERRMOD.TXT is headerless — every row is data, so `header` holds
// its first data row; read it via parseTable directly rather than name-based
// cell access.
struct SpreadTable {
    std::string name;
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;

    size_t columnIndex(const std::string& headerName) const;  // throws if absent
    const std::string& cell(size_t row, const std::string& headerName) const;
    int cellInt(size_t row, const std::string& headerName) const;
};

SpreadTable parseSpreadTable(const uint8_t* data, size_t size, const std::string& name);
SpreadTable loadSpreadTable(const std::filesystem::path& path);

}  // namespace cwg2
