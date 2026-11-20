#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "assets/parse_util.h"
#include "corpus_util.h"
#include "gamedata/branch_rank.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;

namespace {

RankTable rankFrom(const std::string& text) {
    return parseRankTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "RANK.TXT");
}
BranchTable branchFrom(const std::string& text) {
    return parseBranchTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "BRANCH.TXT");
}

// A BRANCH row whose 24 rank cells are 2000 + column index, so every
// column -> slot mapping is distinguishable.
std::string syntheticBranchRow(int id) {
    std::string row = std::to_string(id) + "\tTest\ts1\ts2\ts3\ts4";
    for (int col = 6; col < 30; ++col) row += "\t" + std::to_string(2000 + col);
    return row + "\r\n";
}

const std::string kBranchHeader =
    "Branch ID\tName\tsuffix 1\tsuffix 2\tsuffix 3\tsuffix 4\tUnion Corps max rank\tConf Corps max rank\t"
    "Union Corps target rank\tConf Corps target rank\tUnion Corps min rank\tConf Corps min rank\t"
    "Union Div max rank\tConf Div max rank\tUnion Div target rank\tConf Div target rank\tUnion Div min rank\t"
    "Conf Div min rank\tUnion Brig max rank\tConf Brig max rank\tUnion Brig target rank\tConf Brig target rank\t"
    "Union Brig min rank\tConf Brig min rank\tUnion Reg max rank\tConf Reg max rank\tUnion Reg target rank\t"
    "Conf Reg target rank\tUnion Reg min rank\tConf Reg min rank\r\n";

fs::path spreadFile(const char* name) {
    const fs::path root = corpusDataRoot();
    return GameDataPaths{root / "CWG2DATA"}.spreadDir() / name;
}

}  // namespace

TEST_CASE("parseRankTable keeps data rows in file order behind the atoi gate [RE 00407390]",
          "[stage15][branch-rank]") {
    const RankTable t = rankFrom("Rank ID\tName\r\n1001\tAdmiral\r\n1008\tBrigadier Gen\r\n\r\n");
    REQUIRE(t.rows.size() == 2);  // header: atoi("Rank ID") == 0 (0040741b jle)
    CHECK(t.rows[0].id == 1001);
    CHECK(t.rows[1].id == 1008);
    CHECK(t.rows[1].raw.at(1) == "Brigadier Gen");
    CHECK(t.indexOfId(1008) == 1);
    CHECK(t.indexOfId(1013) == -1);
}

TEST_CASE("RankTable::indexOfId returns the first match [RE 00408b70 408eb5..408ec7]", "[stage15][branch-rank]") {
    const RankTable t = rankFrom("1009\tA\r\n1009\tB\r\n");
    CHECK(t.indexOfId(1009) == 0);
}

TEST_CASE("parseBranchTable maps Union/Confederate columns to side*4+level slots [RE 004078a4]",
          "[stage15][branch-rank]") {
    const BranchTable t = branchFrom(kBranchHeader + syntheticBranchRow(1001));
    REQUIRE(t.rows.size() == 1);
    const BranchRow& b = t.rows[0];
    CHECK(b.id == 1001);
    // Confederate slots 0..3 read cols 7/13/19/25 (max) and 11/17/23/29 (min);
    // Union slots 4..7 read cols 6/12/18/24 (max) and 10/16/22/28 (min).
    CHECK(b.maxRankId == std::array<int, 8>{2007, 2013, 2019, 2025, 2006, 2012, 2018, 2024});
    CHECK(b.minRankId == std::array<int, 8>{2011, 2017, 2023, 2029, 2010, 2016, 2022, 2028});
    CHECK(b.raw.size() == 30);
    CHECK(branchEchelonSlot(1, 2) == 6);
    CHECK(t.indexOfId(1001) == 0);
    CHECK(t.indexOfId(1004) == -1);
}

TEST_CASE("parseBranchTable rejects a data row without exactly 30 cells", "[stage15][branch-rank]") {
    const std::string shortRow = "1001\tInfantry\tCorps\r\n";
    CHECK_THROWS(branchFrom(kBranchHeader + shortRow));
}

TEST_CASE("corpus: every shipped RANK.TXT/BRANCH.TXT parses; one copy of each", "[stage15][branch-rank][corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    int ranks = 0, branches = 0;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (!e.is_regular_file()) continue;
        const std::string name = e.path().filename().string();
        if (equalsIgnoreCase(name, "RANK.TXT")) {
            ++ranks;
            CHECK(loadRankTable(e.path()).rows.size() == 13);
        } else if (equalsIgnoreCase(name, "BRANCH.TXT")) {
            ++branches;
            CHECK(loadBranchTable(e.path()).rows.size() == 4);
        }
    }
    CHECK(ranks == 1);
    CHECK(branches == 1);
}

TEST_CASE("corpus: RANK.TXT ids 1001..1013 in order", "[stage15][branch-rank][corpus]") {
    const fs::path file = spreadFile("RANK.TXT");
    if (!fs::exists(file)) SKIP("no RANK.TXT at " + file.string());
    const RankTable t = loadRankTable(file);
    REQUIRE(t.rows.size() == 13);
    for (size_t i = 0; i < t.rows.size(); ++i) CHECK(t.rows[i].id == 1001 + int(i));
    CHECK(t.rows[7].raw.at(1) == "Brigadier Gen");
}

TEST_CASE("corpus: BRANCH.TXT rank slots match the shipped file", "[stage15][branch-rank][corpus]") {
    const fs::path file = spreadFile("BRANCH.TXT");
    if (!fs::exists(file)) SKIP("no BRANCH.TXT at " + file.string());
    const BranchTable t = loadBranchTable(file);
    REQUIRE(t.rows.size() == 4);
    using A = std::array<int, 8>;
    const A infMax{1005, 1006, 1007, 1008, 1005, 1007, 1008, 1009};
    const A infMin{1007, 1008, 1009, 1013, 1008, 1009, 1010, 1013};
    CHECK(t.rows[0].id == 1001);
    CHECK(t.rows[0].maxRankId == infMax);
    CHECK(t.rows[0].minRankId == infMin);
    CHECK(t.rows[1].id == 1002);
    CHECK(t.rows[1].maxRankId == infMax);
    CHECK(t.rows[1].minRankId == infMin);
    CHECK(t.rows[2].id == 1003);
    CHECK(t.rows[2].maxRankId == A{1005, 1008, 1009, 1010, 1005, 1008, 1010, 1011});
    CHECK(t.rows[2].minRankId == A{1009, 1011, 1012, 1013, 1010, 1012, 1013, 1013});
    CHECK(t.rows[3].id == 1004);
    CHECK(t.rows[3].maxRankId == A{1001, 1001, 1002, 1003, 1001, 1001, 1002, 1003});
    CHECK(t.rows[3].minRankId == A{1002, 1003, 1004, 1004, 1002, 1003, 1004, 1004});
}

TEST_CASE("corpus: every BRANCH band resolves in RANK with max no junior to min [RE 004a11e0]",
          "[stage15][branch-rank][corpus]") {
    const fs::path branchFile = spreadFile("BRANCH.TXT");
    const fs::path rankFile = spreadFile("RANK.TXT");
    if (!fs::exists(branchFile) || !fs::exists(rankFile)) SKIP("SPREAD tables not present");
    const BranchTable branches = loadBranchTable(branchFile);
    const RankTable ranks = loadRankTable(rankFile);
    for (const BranchRow& b : branches.rows)
        for (size_t slot = 0; slot < 8; ++slot) {
            INFO("branch " << b.id << " slot " << slot);
            const int maxIdx = ranks.indexOfId(b.maxRankId[slot]);
            const int minIdx = ranks.indexOfId(b.minRankId[slot]);
            CHECK(maxIdx >= 0);
            CHECK(minIdx >= 0);
            CHECK(maxIdx <= minIdx);
        }
}

TEST_CASE("corpus: every UNITTYPE.TXT Branch value names a BRANCH row", "[stage15][branch-rank][corpus]") {
    const fs::path branchFile = spreadFile("BRANCH.TXT");
    const fs::path typeFile = spreadFile("UNITTYPE.TXT");
    if (!fs::exists(branchFile) || !fs::exists(typeFile)) SKIP("SPREAD tables not present");
    const BranchTable branches = loadBranchTable(branchFile);
    const SpreadTable types = loadSpreadTable(typeFile);
    REQUIRE(types.rows.size() == 16);
    for (size_t r = 0; r < types.rows.size(); ++r) CHECK(branches.indexOfId(types.cellInt(r, "Branch")) >= 0);
}
