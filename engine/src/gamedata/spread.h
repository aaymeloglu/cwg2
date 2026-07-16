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

// Non-throwing case-insensitive header lookup — SpreadTable::columnIndex
// throws on a missing column (fine for one-shot load-time reads), but a
// per-frame or per-selection consumer that resolves a column once and reads
// it many times must degrade a genuinely missing column into "can't resolve
// this" rather than aborting construction/selection. -1 = not found.
// Promoted from MapRenderer's own (formerly file-local) helper, Task 13 —
// BattleScreen's org-priority unit scan needs the identical tolerant lookup.
int findColumn(const SpreadTable& t, const char* headerName);

// Safe cell read at a pre-resolved column index: an unresolved column
// (col<0) or a short/degenerate data row degrades to `fallback` rather than
// throwing — SpreadTable::cell/cellInt throw on either, which a hot-path or
// best-effort read can't afford.
int cellIntAt(const SpreadTable& t, int row, int col, int fallback);

// String counterpart to cellIntAt, same non-throwing contract — added Stage
// 6 Task 7 for the reinforcement-arrival modal's unit-type description
// lookup (UNITTYPE.TXT "Description"), a plain string column with no int
// parse involved.
std::string cellStringAt(const SpreadTable& t, int row, int col, const std::string& fallback);

}  // namespace cwg2
