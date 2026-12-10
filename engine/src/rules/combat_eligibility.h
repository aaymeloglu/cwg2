#pragma once

#include <optional>
#include <string>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/movement.h"

namespace cwg2 {

// The attack-eligibility ladders 00490430 (ranged) and 00491260 (melee) and their
// helpers. combat.h includes this header, so every includer of combat.h sees these
// declarations.

// Bounds guard shared by every function taking a raw `attackerIdx` into
// `state.units`.
inline bool attackerIndexValid(const BattleState& state, int attackerIdx) {
    return attackerIdx >= 0 && size_t(attackerIdx) < state.units.size();
}

// DAT_004f4924 (the armed Charge) as the melee ladder sees it (00491260 rungs 6 and 8, combat.md Q1).
enum class ChargeIntent {
    kNone,      // ordinary attack
    kArmed,     // armed, 00464a70 not yet run: rung 6 runs planCharge (codes 7/5), then rung 8
    kAccepted,  // 00464a70 already returned 0 for this order (resolveAttack replaying an accepted or
                // free Charge): rung 6 is not re-run, rung 8 still demands the extra supply point
};

// The eligibility inputs that are not unit or table state. The shell fills EVERY field
// through its one builder
// (eligibilityOptionsForRules); resolveAttack reads AttackOptions::eligibility; rules tests
// that mean "rules defaults" pass `AttackEligibilityOptions{}` explicitly.
struct AttackEligibilityOptions {
    // The Line of Fire preference (prefs.ini; rules default off; Prefs default on). Code 0xc.
    // The shell passes Prefs::lineOfFire (the headless --ai-side runner sets it on);
    // attack_grind passes false.
    bool lineOfFire = false;
    // Night: TURNTIME column 2 == 1 at the current schedule row (combat.md Q11).
    // Both ladders refuse code 0xd first. The shell, headless runner included, passes
    // TurnController::isNight; attack_grind passes false.
    bool night = false;
    // Prefs::difficulty (DAT_005f3df8: 0 Beginner, 1 Intermediate, 2 Advanced; other values
    // refuse): the melee ladder's 004651c0 rung (combat.md Q3). The shell passes
    // difficultyForRules() (the headless runner sets Beginner); attack_grind passes 0.
    int difficulty = 0;
    // The armed Charge (melee only; 00490430 never reads DAT_004f4924). The shell plans with
    // kArmed from the arm gesture or the AI's own decision; shading leaves kNone. resolveAttack
    // takes kAccepted (a charged attack) or kNone, and refuses kArmed (AttackOptions).
    ChargeIntent charge = ChargeIntent::kNone;
};

// 00416c10 (raw 416c48..416c52, combat.md Q13): weapon Range >= 2 takes the ranged
// ladder 00490430, everything else the melee ladder 00491260 -- on Range, not distance.
bool attackUsesRangedLadder(const BattleUnit& unit, const SpreadTable& weapons);
// A rejected OrderResult carrying `code` and the 00490330 table's message text
// (empty for codes without one) -- the one constructor every ladder rung uses.
OrderResult attackRefusal(AttackRefusal code);

// 00464e50 (raw 464e50..464f6d, combat.md Q13), split so the strict comparisons
// are testable with literal doubles.
// Threshold: 1.1 when weapon Range > 1 (464e96) or the unit is class 5 in
// formation 0 (464eb9, 464ec0); otherwise 1.2.
double worthinessThreshold(int weaponRange, int unitClass, int formation);
// The decision: attackNumber > threshold passes (fcom; test ah,0x41; jne, strict);
// else troopsInHex == 0 fails (004694d0); else effectiveStrength / troopsInHex
// > 4.0 passes (4ea230, strict, floating division).
bool worthinessPasses(double attackNumber, double threshold, int effectiveStrength, int troopsInHex);
// 00464e50(unit, targetHex, fromHex): reuses calcAttackNumberAtHex,
// organizationStrength (00475180) and sumTroopsInHex (004694d0). `fromHexId` as
// calcAttackNumberAtHex documents. The ranged ladder's rung 6 and the melee
// ladder's rung 5 both call this; there is no other copy.
bool attackWorthy(const BattleState& state, int attackerIdx, int targetHexId, int fromHexId,
                  const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx);
// 00464d50(unit, margin): the hex-free test, attackNumberInPlace (00464e00) > margin + worthinessThreshold
// (base 1.2, 1.1 on the same two arms: 464d8b, 464db5/464dbc; strict, 464dd9). No strength escape. The
// morale meter colour (0047a030) passes 0.0 and 0.2; the AI's unported 00439740 passes 0.1.
bool attackNumberClears(const BattleState& state, int unitIdx, double margin, const SpreadTable& unitTypes,
                        const SpreadTable& weapons);

// 004651c0 "too beat up" (raw 4651c0..465367, combat.md Q3, B): true = pass. `u7`/`u8`
// are the leader block 0044aed0's +0x6c/+0x70, which 0044aed0 clamps to [1, 99] (port:
// leaderInfluenceValue, the own or attached-org commander's record without 0044aed0's
// difficulty != 0 blending -- which applies that clamp). A unit without a leader reads 1, so
// Intermediate needs a stat sum above 159 and Advanced uses u7 = 1.
// 0 Beginner: stat7, stat8, stat9 each > 24. 1 Intermediate: the same, then
// (160 - stat7 - stat8 - stat9) < u8. 2 Advanced: each stat > t with
// t = ((4 u7 + stat10 + stat11) * (1/6) - 70) * (-1/3) + 24 (equality fails), then
// (170 - sum) < u8. Any other difficulty refuses (4651df). The original evaluates in
// x87 extended precision, the port in double.
bool meleeDifficultyGatePasses(int difficulty, int stat7, int stat8, int stat9, int stat10, int stat11, double u7,
                               double u8);

// The Attack-MP rung both ladders use (00490430 rung 3, 4905bb `sub; jns`, B; the melee
// ladder's 00491760 final Attack term, B): refused (code 1) when TERRFX "Attack" (+0x18)
// at the TARGET hex exceeds the MP. The cost is terrainEffectSum for the attacker's class
// and formation at `targetHexId`, never the launch hex (Form's cost is
// prepareAttackFormation's), keyed off a HYPOTHETICAL formation, MP and unit type so a
// ladder can test a post-move or post-reform state without mutating a live unit.
// Unresolved terrain ALLOWS: state_BuildTerrainEffects (00414c40) asserts on a miss, so a
// miss only occurs in an incomplete synthetic fixture (port choice). A pass charges
// nothing: a successful attack zeroes MP afterwards.
struct AttackMpPreview {
    bool ok = true;
    bool resolved = false;
    int cost = 0; // raw Attack budget, not final MP debit; unresolved stays 0
};
// `weaponRange` (Stage 10 Task 4, default -1/"unknown" -- see movement.h's
// own TerrainModContext citation): the attacker's weapon Range, forwarded
// into terrainEffectSum's `.TMD` overlay so the Attack column's
// Range-gated term applies (00414bc0's sixth argument).
AttackMpPreview computeAttackMpCostPreview(int targetHexId, int formation, int mpRemaining, int unitTypeIdx,
                                           const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx, int weaponRange = -1);

// The melee ladder's rung 3 (00491760, Q2): reform preview + Attack MP at `targetHexId`
// from `fromHexId` with `mpRemaining`. The port keeps the Stage 13 complete move + Form +
// Attack budget for Range 0 and 1 (the original's Range 1 exit budgets only the target's
// Attack cost; orders.md "Stage 13 T4", a standing deviation). planAttack's strict probe
// prices the entry step into the target with the same budget.
bool meleeAttackBudgetFits(const BattleUnit& attacker, int fromHexId, int mpRemaining, int targetHexId,
                           const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map,
                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx);

// Complete pure attack eligibility at a hypothetical fromHexId and MP (no
// mutation, RNG or scratch state). Port-only gates first (index, side, already
// fired, target occupancy); then the ladder chosen by attackUsesRangedLadder:
// - ranged, 00490430 (Q13): 0xd night, 10 limbered, 1 Attack MP, 0xb reach,
//   3 supply, 2 worthiness (00464e50, every target), 0xc Line of Fire (direct weapons only);
// - melee, 00491260 (Q1): 0xd night, 1 reach from the attack-from hex, 1 reform
//   preview + Attack MP (00491760; Range 0 and 1 keep the Stage 13 complete move +
//   Form + Attack budget, orders.md Stage 13 T4, Q2), 2 004651c0, 2 00464e50, 7/5
//   00464a70 when a Charge is armed, 3 supply, 6 supply minus Charge. Rung 9 (code -1,
//   the flank probe) needs the approach path and is planAttack's (AttackPlan::flankWarning).
// The first failing rung wins; the result carries its AttackRefusal and the
// table's text. resolveAttack calls this BEFORE reform so rejection spends no
// fatigue or RNG; planAttack uses it with each exact path's result MP.
OrderResult attackEligibilityFrom(const BattleState& state, int attackerIdx, int fromHexId, int mpRemainingAtFrom,
                                  int targetHexId, const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx, const AttackEligibilityOptions& opts);

// 00490430 for an indirect weapon's AIMED hex: port-only gates with an empty hex
// allowed (004161e0 never attacks a friendly hex), then the ranged ladder above
// for both an empty and an occupied hex. 0xc never stands for an indirect weapon
// (Q13); an empty hex then asks the 0x77 consent in the shell.
OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx,
                                      const AttackEligibilityOptions& opts);

// Which order ladder a notice belongs to (00416c10: Range >= 2 -> 00490430, else 00491260).
enum class LadderKind { kRanged, kMelee };
// Whether a ladder refusal zeroes the armed Charge (DAT_004f4924). Only the melee ladder
// 00491260 writes it, on four rungs: night, code 0xd (:24); 004651c0 == 0 and 00464e50 == 0,
// code 2 (:52, :58); 00464a70 != 0, codes 5 and 7 (:74; a "No" on its 0x70 confirm is code 5).
// Every other refusal keeps the flag: melee codes 1, 3, 6 and -1 (the declined flank prompt),
// every 00490430 refusal (it never writes the flag), and the port-only gates (refusal kNone).
bool refusalDisarmsCharge(LadderKind ladder, AttackRefusal code);
// One success-path notice: title and body string ids (presentation.h ladderNoticeTitle/Body).
struct LadderNotice {
    int titleId = 0;
    int bodyId = 0;
    bool operator==(const LadderNotice&) const = default;
};
// The order ladders' success-path notice (490817 in 00490430, 4915be in 00491260; Q2): over the
// target cell's occupants in stack order, 00463840(occ, fromHexId, targetHexId, mark = 0,
// attacker); the first non-zero result decides: 1 -> {382, 20}; 2 -> {385, 21}, except the melee
// ladder's {385, 48} when that occupant's weapon Range > 1 (491644). `fromHexId` is the ladder's
// DAT_004f9ed4: the melee ladder's path[n-2] (AttackPlan::fromHexId), the ranged ladder's
// attacker hex (490502..490509). The direction is 00434230 (hexFacingDirection), so a distant
// ranged attacker has one. No marking, no RNG. The caller asks only on code 0 (never after the
// flank WARNING) and, for the ranged ladder, only for a hostile target hex (4907cc).
std::optional<LadderNotice> orderLadderNotice(const BattleState& state, int fromHexId, int targetHexId,
                                              LadderKind ladder, const SpreadTable& unitTypes,
                                              const SpreadTable& weapons, const ScenarioMap& map);

}  // namespace cwg2
