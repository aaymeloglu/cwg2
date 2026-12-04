#include "gamedata/branch_rank.h"

#include <optional>

#include "assets/file_bytes.h"
#include "assets/parse_util.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

constexpr size_t kRankCols = 2;    // "Rank ID", "Name"
constexpr size_t kBranchCols = 30; // id, name, 4 suffixes, 24 rank cells

template <typename Row>
int firstIndexOf(const std::vector<Row>& rows, int id) {
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == id) return int(i);
    return -1;
}

}  // namespace

int RankTable::indexOfId(int rankId) const { return firstIndexOf(rows, rankId); }
int BranchTable::indexOfId(int branchId) const { return firstIndexOf(rows, branchId); }

RankTable parseRankTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    RankTable out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const std::optional<int> id = legendGatedRowKey(t.rows[r]);  // 0040741b/0040741f
        if (!id) continue;
        requireCols(t, r, kRankCols);
        out.rows.push_back({*id, t.rows[r]});
    }
    return out;
}

RankTable loadRankTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseRankTable(bytes.data(), bytes.size(), path.string());
}

BranchTable parseBranchTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    BranchTable out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const std::optional<int> id = legendGatedRowKey(t.rows[r]);  // 0040755b/00407563
        if (!id) continue;
        requireCols(t, r, kBranchCols);
        const std::vector<std::string>& cells = t.rows[r];
        BranchRow row;
        row.id = *id;
        // Per level L the six cells 6+6L..11+6L are Union max, Conf max, Union
        // target, Conf target, Union min, Conf min (jump table 004078a4).
        for (int level = 0; level < kOrgLevels; ++level) {
            const size_t base = 6 + 6 * size_t(level);
            row.maxRankId[branchEchelonSlot(1, level)] = parseIntLenient(cells[base]);
            row.maxRankId[branchEchelonSlot(0, level)] = parseIntLenient(cells[base + 1]);
            row.targetRankId[branchEchelonSlot(1, level)] = parseIntLenient(cells[base + 2]);
            row.targetRankId[branchEchelonSlot(0, level)] = parseIntLenient(cells[base + 3]);
            row.minRankId[branchEchelonSlot(1, level)] = parseIntLenient(cells[base + 4]);
            row.minRankId[branchEchelonSlot(0, level)] = parseIntLenient(cells[base + 5]);
        }
        row.raw = cells;
        out.rows.push_back(std::move(row));
    }
    return out;
}

BranchTable loadBranchTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseBranchTable(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
