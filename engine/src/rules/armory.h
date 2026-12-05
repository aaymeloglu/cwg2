#pragma once

// Stage 42: the Armory's logic (phase 0x3da, pc_weap.c). Pins: re/export/stage42-evidence/
// pins-armory-logic.md ("AL"). The rules read one org table type, std::vector<OrgRecord>: between
// battles run.army.orgs, mid-battle a copy of the battle's set.roster.orgs whose f24 marks the screen
// recomputes (armoryFightMarks). Weapon indices are compactWeapons indices (the original's
// g_WeaponTable); org indices are the org table's.

#include <vector>

#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "rules/campaign_army.h"

namespace cwg2 {

struct BattleState;
struct CampaignRun;

// 004ae240's marks (AL §7) written into `orgs[*].f24`: every f24 zeroed, then at brigade scale
// (`scenarioLevel` 2) org[unit org] := 1 for every unit, otherwise the brigade (f17's org) of each
// unit whose org is a regiment. `unitOrgIdx` is each unit's .UDT f1 org index (-1 skipped), every unit
// in the table, pending reinforcements included. rebuildFightFlags (campaign_writeback.h) runs it over a
// BattleState; closeEndedBattle runs that on the army before the write-back.
void armoryFightMarks(std::vector<OrgRecord>& orgs, const std::vector<int>& unitOrgIdx, int scenarioLevel);

// 004ae460 (AL §3): stock by weapon index, ceilAwaySlack(count[type] x avail[year] x 0.01) for the
// side's weapons, 0 for the other side's. `yearIndex` 0..4 (1861..1865).
std::vector<int> armoryStock(const std::vector<OrgRecord>& orgs, const std::vector<CompactWeapon>& weapons,
                             const SpreadTable& unitTypes, int side, int yearIndex);

// The brigade filter modes (AL §4): 0 the division's brigades, 1..4 a UNITTYPE class (1, 5, 3, 7), the
// values being 004ae830's modes (jump table 0x4ae928: 1 class 1, 2 class 5, 3 class 3, 4 class 7).
enum class ArmoryFilter { kChain = 0, kInfantry = 1, kCavalry = 2, kSpecialist = 3, kArtillery = 4 };

// 004ae6f0 / 004ae790 / 004ae830 (AL §4): org indices in table order.
std::vector<int> armoryCorps(const std::vector<OrgRecord>& orgs, int side);
std::vector<int> armoryDivisions(const std::vector<OrgRecord>& orgs, int corpsIdx);
std::vector<int> armoryBrigades(const std::vector<OrgRecord>& orgs, const SpreadTable& unitTypes, int side,
                                int divisionIdx, ArmoryFilter filter);

// The brigade's current weapon index: resolveOrgWeapons' first match on f4 (AL §5.2), or -1.
int armoryCurrentWeapon(const OrgRecord& brigade, const std::vector<CompactWeapon>& weapons);

// 004cde90 / 004ce1f0 (AL §4): the brigade's cards, weapon indices in compact order. A weapon is
// listed when its type and side are the brigade's and its stock is nonzero, or it is the current one.
std::vector<int> armoryCards(const OrgRecord& brigade, const std::vector<int>& stock,
                             const std::vector<CompactWeapon>& weapons);

// 004ae690 (AL §2): (cost[current] - cost[newWeapon]) x men. Positive is a refund.
int armoryTradeIn(const OrgRecord& brigade, int newWeapon, const std::vector<CompactWeapon>& weapons);
// 004ae650 (AL §2): men x Supply Cost of `weapon`.
int armoryFullSupplyCost(const OrgRecord& brigade, int weapon, const std::vector<CompactWeapon>& weapons);

// 004cf560 (AL §5.1). kDone: money += trade-in, f4 := the new weapon's id, stock[old]++,
// stock[new]--. The refusals write nothing: 681 mid-battle, 220 when money + trade-in < 0.
enum class ArmoryPurchase { kDone, kRefusedMidBattle /*681*/, kRefusedFunds /*220*/ };
ArmoryPurchase armoryPurchase(OrgRecord& brigade, int newWeapon, std::vector<int>& stock, int& money,
                              const std::vector<CompactWeapon>& weapons, bool midBattle);

// The dismiss gates 004ce9d0/004cea30/004cea90 (AL §6.1): false mid-battle, for an org of -1, or
// when the org's OrgDelta::dismissed is already set.
bool armoryCanDismiss(const CampaignRun& run, int orgIdx, bool midBattle);
// 004cea00 family (AL §6, plan ruling 3): 00462e60(org, -1) on the parked state with no f18 write,
// OrgDelta::dismissed := true, then the fold into run.army. Returns false when the gate refuses.
bool armoryDismiss(CampaignRun& run, int orgIdx);

}  // namespace cwg2
