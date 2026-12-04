#pragma once

// SPREAD/BRANCH.TXT and RANK.TXT test text and typed tables (docs/formats/branch-rank.md),
// shared by every test that writes a SPREAD directory or builds an org table by hand.

#include <string>

#include "gamedata/branch_rank.h"

namespace cwg2::test {

// The shipped files, verbatim.
inline const std::string kRankText =
    "Rank ID\tName\r\n1001\tAdmiral\r\n1002\tCommodore\r\n1003\tCommander\r\n1004\tNavy Captain\r\n"
    "1005\tGeneral\r\n1006\tLieutenant Gen\r\n1007\tMajor General\r\n1008\tBrigadier Gen\r\n"
    "1009\tColonel\r\n1010\tLieut. Colonel\r\n1011\tMajor\r\n1012\tCaptain\r\n1013\tLieutenant\r\n";
inline const std::string kBranchHeaderText =
    "Branch ID\tName\tsuffix 1\tsuffix 2\tsuffix 3\tsuffix 4\tUnion Corps max rank\tConf Corps max rank\t"
    "Union Corps target rank\tConf Corps target rank\tUnion Corps min rank\tConf Corps min rank\t"
    "Union Div max rank\tConf Div max rank\tUnion Div target rank\tConf Div target rank\tUnion Div min rank\t"
    "Conf Div min rank\tUnion Brig max rank\tConf Brig max rank\tUnion Brig target rank\tConf Brig target rank\t"
    "Union Brig min rank\tConf Brig min rank\tUnion Reg max rank\tConf Reg max rank\tUnion Reg target rank\t"
    "Conf Reg target rank\tUnion Reg min rank\tConf Reg min rank\r\n";
inline const std::string kBranchText =
    kBranchHeaderText +
    "1001\tInfantry\tCorps\tDiv\tBde\tReg\t1005\t1005\t1007\t1006\t1008\t1007\t1007\t1006\t1008\t1007\t1009\t1008\t"
    "1008\t1007\t1009\t1008\t1010\t1009\t1009\t1008\t1010\t1009\t1013\t1013\r\n"
    "1002\tCavalry\tCorps\tCavDiv\tCavBde\tCav\t1005\t1005\t1007\t1006\t1008\t1007\t1007\t1006\t1008\t1007\t1009\t"
    "1008\t1008\t1007\t1009\t1008\t1010\t1009\t1009\t1008\t1010\t1009\t1013\t1013\r\n"
    "1003\tArtillery\tCorps\tReserve\tBn\tBtry\t1005\t1005\t1008\t1007\t1010\t1009\t1008\t1008\t1010\t1009\t1012\t"
    "1011\t1010\t1009\t1012\t1011\t1013\t1012\t1011\t1010\t1013\t1012\t1013\t1013\r\n"
    "1004\tNaval\tFlotilla\tSquadron\tBoat\tBoat\t1001\t1001\t1001\t1001\t1002\t1002\t1001\t1001\t1002\t1002\t1003\t"
    "1003\t1002\t1002\t1003\t1003\t1004\t1004\t1003\t1003\t1004\t1004\t1004\t1004\r\n";

// The shipped Infantry BRANCH row's rank slots.
inline BranchTable infantryBranchTable() {
    BranchRow b;
    b.id = 1001;
    b.maxRankId = {1005, 1006, 1007, 1008, 1005, 1007, 1008, 1009};
    b.targetRankId = {1006, 1007, 1008, 1009, 1007, 1008, 1009, 1010};
    b.minRankId = {1007, 1008, 1009, 1013, 1008, 1009, 1010, 1013};
    return BranchTable{{b}};
}

// RANK.TXT's ids 1001..1013 at indices 0..12.
inline RankTable shippedRankTable() {
    RankTable r;
    for (int id = 1001; id <= 1013; ++id) r.rows.push_back({id, {}});
    return r;
}

}  // namespace cwg2::test
