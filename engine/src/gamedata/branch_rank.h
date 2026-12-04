#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// Typed views of SPREAD/RANK.TXT and SPREAD/BRANCH.TXT (docs/formats/branch-rank.md),
// the two tables the live leader-replacement chain reads (00462e60 family). Only the
// columns that chain reads are named; every row keeps all its cells in `raw`, the
// roster-record convention.

// RANK.TXT, loader_ReadRankTable (00407390): a line is data iff atoi(line) is in
// (0, 10000) (0040741b/0040741f); col 0 -> +0x00 (00407448), col 1 -> +0x04
// (0040747e), stride 0x2c (0040748f). The row position is the rank index that
// 00408b70 stores in a leader's +0x64 (408eb2..408ec7).
struct RankRow {
    int id = 0;                    // col 0 "Rank ID"
    std::vector<std::string> raw;  // every cell, verbatim
};

struct RankTable {
    std::vector<RankRow> rows;
    // First row whose id equals rankId (00408b70 breaks on the first match); -1 if none.
    int indexOfId(int rankId) const;
};

// The eight per-echelon slots of each BRANCH rank array: side*4 + level, side 0
// Confederate, level 0 corps .. 3 regiment (the index 00462ff3 and 00463751/00463757
// build; 004074d0 stores Confederate cells at +0xcc..+0xd8 and Union at +0xdc..+0xe8).
inline constexpr int kOrgLevels = 4;  // .ORG f20: 0 corps .. 3 regiment
inline constexpr size_t kBranchEchelonSlots = 2 * kOrgLevels;
constexpr size_t branchEchelonSlot(int side, int level) { return size_t(side * kOrgLevels + level); }

// BRANCH.TXT, loader_ReadBranchTable (004074d0): same atoi gate (0040755b/00407563);
// col 0 -> +0x00 (0040758b), stride 0x18c (00407863). The jump table at 004078a4
// (index = col - 1) stores the 24 rank cells as three 8-dword arrays: max at +0xcc,
// target at +0x10c (header "target"; the interlude's promotions 004ac990 read it) and
// min at +0x14c.
struct BranchRow {
    int id = 0;                                        // col 0 "Branch ID"
    std::array<int, kBranchEchelonSlots> maxRankId{};  // +0xcc[slot]: cols 7/13/19/25 Conf, 6/12/18/24 Union
    std::array<int, kBranchEchelonSlots> targetRankId{};  // +0x10c[slot]: cols 9/15/21/27 Conf, 8/14/20/26 Union
    std::array<int, kBranchEchelonSlots> minRankId{};  // +0x14c[slot]: cols 11/17/23/29 Conf, 10/16/22/28 Union
    std::vector<std::string> raw;                      // all 30 cells, verbatim
};

struct BranchTable {
    std::vector<BranchRow> rows;
    // First row whose id equals branchId; -1 if none (branch-rank.md on 004a11e0).
    int indexOfId(int branchId) const;
};

RankTable parseRankTable(const uint8_t* data, size_t size, const std::string& name);
RankTable loadRankTable(const std::filesystem::path& path);
BranchTable parseBranchTable(const uint8_t* data, size_t size, const std::string& name);
BranchTable loadBranchTable(const std::filesystem::path& path);

}  // namespace cwg2
