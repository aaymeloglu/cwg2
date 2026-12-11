#pragma once

#include <array>
#include <unordered_map>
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

// The .ORG f20 echelon levels (org +0xd4). In their own namespace: tests use these names for org indices.
namespace org_level {
inline constexpr int kCorps = 0, kDivision = 1, kBrigade = 2, kRegiment = 3;
}  // namespace org_level
// The .SCF level= scales ([0x4ec18c]): brigade-scale and regiment-scale battles.
inline constexpr int kBrigadeScale = 2, kRegimentScale = 3;

// 00408b70's org joins by id (unit +0x08; org +0x94/+0x9c/+0xa4): the LAST org with the id, as its
// loops have no break. Shared by the reload, growth and the Armory.
std::unordered_map<int, int> lastOrgIndexById(const std::vector<OrgRecord>& orgs);
// Each org's resolved corps, division and brigade indices (+0x94, +0x9c, +0xa4) from f15/f16/f17
// through lastOrgIndexById. Port bound: an id naming no org leaves the original's index as it was;
// here it is -1, and every reader skips it. Every shipped ancestor resolves (pins-interlude §3.1).
std::vector<std::array<int, 3>> orgAncestorIndices(const std::vector<OrgRecord>& orgs);

// One row of g_WeaponTable: the WEAPON.TXT rows whose atoi is 1..9999, compacted in file order
// (00406960; pins-reload §5 item 8). Its index is not the port's SpreadTable row index.
struct CompactWeapon {
    int id = 0;          // +0x00 ID
    int side = 0;        // +0x04 Side
    int unitTypeId = 0;  // +0x08 UnitType (col 2)
    int fullSupply = 0;  // +0x68 Full Supply (col 8)
    // Stage 42 (pins-armory-logic.md §2): the Armory's columns.
    int bulletCost = 0;         // +0x6c Supply Cost (col 9)
    int cost = 0;               // +0x70 Weapon Cost (col 10)
    std::array<int, 5> avail{}; // +0x78.. the 1861..1865 columns (cols 12..16), percent
    int tableRow = -1;          // this weapon's row in SPREAD/WEAPON.TXT, for the painter's other columns
};
std::vector<CompactWeapon> compactWeapons(const SpreadTable& weapons);

// What the reload's steps did, counted under reload_corpus.py --counts' keys (pins-reload §10), so
// the corpus test can pin the model's lines. Diagnostics only: no step reads it.
struct ReloadCounts {
    // mergeOrgs: the arm each next-file row takes (org_update/org_replace/org_append).
    int orgUpdate = 0, orgReplace = 0, orgAppend = 0;
    // The commander relink, both arms: a leader new to the campaign, an unavailable one.
    int cmdrNewLeader = 0, cmdrUnavailable = 0;
    // The update/replace arm's available leader: already this org's (by 004addd0's index), named
    // nowhere, a pool hit, commanding another org (kept).
    int cmdrSelf = 0, cmdrFree = 0, cmdrPoolHit = 0, cmdrOtherKept = 0;
    // The append arm's available leader: named nowhere, a pool hit, taken from another org.
    int appendFree = 0, appendPoolHit = 0, appendTake = 0;
    // The pool relink: appended (of which already in the pool), dropped from a full pool.
    int poolAdd = 0, poolDup = 0, poolFull = 0;
    // mergeLeaders.
    int ldrKept = 0, ldrReplaceMinted = 0, ldrAppend = 0;
    // regenerateRegiments: level-2 orgs by regiment count n, the 6n - 1 draws of each n >= 2, and
    // brigades whose collected list disagrees with n (assert 0x44a).
    int brigades = 0, brigN0 = 0, brigN1 = 0, brigN2plus = 0, draws = 0, assert44a = 0;
    // copyOrgToUnits: units, those on a level-3 org, those whose org id resolves nowhere (they copy org 0).
    int units = 0, unitsOnLevel3 = 0, unitOrgUnresolved = 0;
    bool operator==(const ReloadCounts&) const = default;
};

// 004ad770 (pins-reload §2): merge the next stem's .ORG into the army, file order, first match.
// `playerSide` is g_CampaignSideFlag (the update arm's f4 refresh test). The commander and pool
// relinks read the army's leaders as they stand, before mergeLeaders (4aa7d0's order).
void mergeOrgs(CampaignArmy& army, const std::vector<OrgRecord>& next, int playerSide,
               ReloadCounts* counts = nullptr);

// 004ad6b0 (pins-reload §3): merge the next stem's .LDR into the army, file order, first match. A
// kept leader keeps his whole record; a minted one is replaced whole; a new id is appended.
void mergeLeaders(CampaignArmy& army, const std::vector<LeaderRecord>& next, ReloadCounts* counts = nullptr);

// 004ad4d0 (pins-reload §4): every vacant org (commander id 99999) in table order refilled through
// the org-index tier entry (fillOrgCommand, rules/leader_replacement.h) on a transient BattleState
// built over the army with no units, so no org has a unit; then folded back through
// foldBattleIntoArmy (rules/campaign_writeback.h). An f18 id naming no leader row stays occupied.
void fillVacancies(CampaignArmy& army, const ArmyTables& tables, Rng& rng);

// DEVIATION (#201, deviations row 32): run between mergeLeaders and fillVacancies. Every org whose f18
// names an available leader (004adbf0: not out of action, health > 0) who is no org's commander and in
// no org's pool takes its current commander as f18 (99999 when vacant), so tier 5 can place him.
void releaseBenchedF18(CampaignArmy& army);

// 00408b70's weapon join by id: the first compactWeapons row with the id (it breaks), or -1.
int firstWeaponRowById(const std::vector<CompactWeapon>& weapons, int id);

// Org +0x60, each org's index into compactWeapons: 00408b70's weapon join by f4, first match (it
// breaks); -1 when f4 names no row. The original re-derives it at every resolve. Regeneration
// writes a regiment's drawn row, which the org->unit copy then reads before the next resolve.
std::vector<int> resolveOrgWeapons(const CampaignArmy& army, const std::vector<CompactWeapon>& weapons);

// 004acd00 -> 004acd40 -> 004ad320 (pins-reload §5, §12 item 3): brigades in table order regenerate
// their regiments. `orgWeapons` is resolveOrgWeapons' column, updated for each regenerated
// regiment. Returns the regenerated regiments' org indices, in regeneration order.
std::vector<int> regenerateRegiments(CampaignArmy& army, const std::vector<CompactWeapon>& weapons,
                                     std::vector<int>& orgWeapons, Rng& rng, ReloadCounts* counts = nullptr);

// 004ad3b0 (pins-reload §6): each unit takes its org's weapon, leader, f6/f7 (cols 7/8), f9/f10
// (cols 10/11) and the Full Supply of the org's weapon row (`orgWeapons`, as regeneration left it).
void copyOrgToUnits(const CampaignArmy& army, const std::vector<int>& orgWeapons, std::vector<UnitRecord>& units,
                    const std::vector<CompactWeapon>& weapons, ReloadCounts* counts = nullptr);

// 004aa7d0 (pins-reload §1): the merges, the fill, the next .UDT, regeneration and the copy, in the
// original's order. `next` is the next stem's files (loadRosterRecords). Returns the next battle's
// units; loadCampaignBattleSet takes them with the army's records.
std::vector<UnitRecord> reloadRoster(CampaignArmy& army, const RosterRecords& next, int playerSide,
                                     const ArmyTables& tables, Rng& rng);

}  // namespace cwg2
