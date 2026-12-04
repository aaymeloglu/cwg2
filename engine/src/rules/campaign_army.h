#pragma once

#include <vector>

#include "gamedata/branch_rank.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "rules/rng.h"

namespace cwg2 {

// Stage 40 (campaign PR 2): the army a campaign carries from battle to battle, and the next
// battle's reload 004aa7d0 (re/export/stage40-evidence/pins-reload.md). Seam declarations; lane A
// implements them in campaign_army.cpp.

// The carried form of g_OrgTable / g_LeaderTable: both tables whole and in table order, including
// orgs and leaders absent from the current battle (pins-reload §8). A battle's BattleState is built
// over the whole army, so army index == BattleState org and leader index. Saved in v7.
struct CampaignArmy {
    std::vector<OrgRecord> orgs;
    std::vector<LeaderRecord> leaders;
    bool operator==(const CampaignArmy&) const = default;
};

// Battle 1 seeds the army from its files: the roster's org and leader records, in file order.
CampaignArmy seedArmy(const Roster& roster);

// The SPREAD tables the reload reads, loaded once by the caller. Seam choice: one bundle, so the
// driver's signature does not grow per table.
// - unitTypes: an org's branch (.ORG f3 -> UNITTYPE +0x44), for the fill's transient BattleState;
// - weapons: the compact weapon list (regeneration, the org->unit copy) and resolveRoster;
// - branches, ranks: the fill's rank bands (buildBattleState's makeOrgStates).
struct ArmyTables {
    SpreadTable unitTypes;
    SpreadTable weapons;
    BranchTable branches;
    RankTable ranks;
};
ArmyTables loadArmyTables(const GameDataPaths& paths);

// One row of g_WeaponTable: the WEAPON.TXT rows whose atoi is 1..9999, compacted in file order
// (00406960; pins-reload §5 item 8). Its index is not the port's SpreadTable row index.
struct CompactWeapon {
    int id = 0;          // +0x00 ID
    int side = 0;        // +0x04 Side
    int unitTypeId = 0;  // +0x08 UnitType (col 2)
    int fullSupply = 0;  // +0x68 Full Supply (col 8)
};
std::vector<CompactWeapon> compactWeapons(const SpreadTable& weapons);

// 004ad770 (pins-reload §2): merge the next stem's .ORG into the army, file order, first match.
// `playerSide` is g_CampaignSideFlag (the update arm's f4 refresh test).
void mergeOrgs(CampaignArmy& army, const std::vector<OrgRecord>& next, int playerSide);

// 004ad6b0 (pins-reload §3): merge the next stem's .LDR into the army, file order, first match.
void mergeLeaders(CampaignArmy& army, const std::vector<LeaderRecord>& next);

// 004ad4d0 (pins-reload §4): every vacant org in table order (g_NumOrgs read live) refilled
// through the org-index tier entry (fillOrgCommand, rules/leader_replacement.h) on a transient
// BattleState built over the army with no units; then folded back.
void fillVacancies(CampaignArmy& army, const ArmyTables& tables, Rng& rng);

// 004acd00 -> 004acd40 -> 004ad320 (pins-reload §5, §12 item 3): brigades in table order regenerate
// their regiments.
void regenerateRegiments(CampaignArmy& army, const std::vector<CompactWeapon>& weapons, Rng& rng);

// 004ad3b0 (pins-reload §6): each unit takes its org's weapon, leader, f6/f7 (cols 7/8), f9/f10
// (cols 10/11) and the weapon's Full Supply.
void copyOrgToUnits(const CampaignArmy& army, std::vector<UnitRecord>& units,
                    const std::vector<CompactWeapon>& weapons);

// 004aa7d0 (pins-reload §1): the merges, the fill, the next .UDT, regeneration and the copy, in the
// original's order. `next` is the next stem's files (loadRosterRecords). Returns the next battle's
// units; loadCampaignBattleSet takes them with the army's records.
std::vector<UnitRecord> reloadRoster(CampaignArmy& army, const RosterRecords& next, int playerSide,
                                     const ArmyTables& tables, Rng& rng);

}  // namespace cwg2
