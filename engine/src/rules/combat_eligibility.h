#pragma once

#include <string>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/movement.h"

namespace cwg2 {

// The attack-eligibility ladder (Stage 15 T2, QUALITY-LEDGER S14-3): moved out
// of combat.{h,cpp} as a behaviour-neutral split. combat.h includes this header,
// so every existing includer of combat.h still sees these declarations.

// Bounds guard shared by every function taking a raw `attackerIdx` into
// `state.units` (moved from combat.cpp's anonymous namespace; unchanged).
inline bool attackerIndexValid(const BattleState& state, int attackerIdx) {
    return attackerIdx >= 0 && size_t(attackerIdx) < state.units.size();
}

// The eligibility inputs that are not unit or table state (S14-2 fold of the
// former trailing `bool lineOfFire = false`). The shell fills EVERY field through its one builder
// (eligibilityOptionsForRules); resolveAttack derives its own from AttackOptions; rules tests
// that mean "rules defaults" pass `AttackEligibilityOptions{}` explicitly.
struct AttackEligibilityOptions {
    // The Line of Fire preference (prefs.ini; rules default off). Code 0xc.
    bool lineOfFire = false;
    // Night: TURNTIME column 2 == 1 at the current schedule row (combat.md Q11).
    // Both ladders refuse code 0xd first. The shell passes TurnController::isNight;
    // headless callers pass false explicitly.
    bool night = false;
};

// 00416c10 (raw 416c48..416c52, combat.md Q13): weapon Range >= 2 takes the ranged
// ladder 00490430, everything else the melee ladder 00491260 -- on Range, not distance.
bool attackUsesRangedLadder(const BattleUnit& unit, const SpreadTable& weapons);
// A rejected OrderResult carrying `code` and the 00490330 table's message text
// (empty for codes without one) -- the one constructor every ladder rung uses.
OrderResult attackRefusal(AttackRefusal code);

// The terrain-free subset of the two ladders, in ladder order, for callers that
// hold no terrain tables (Stage 15 T3; QUALITY-LEDGER S15-A2): port-only gates,
// then -- ranged -- limber (10), reach (0xb), supply (3); melee -- supply (3),
// reach (1). No night, MP, worthiness, difficulty or Line of Fire rung: use
// attackEligibilityFrom for a complete answer. resolveAttack no longer calls it.
OrderResult canAttackHex(const BattleState& state, int attackerIdx, int targetHexId,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map);

// Refuses with code 1 (attackRefusal(AttackRefusal::kNoPath)) when the Attack cost exceeds the live MP.
// Attack MP cost gate (Wave 5 Task T [RE FUN_00491760/FUN_00490430]): the
// original charges a per-attack MP requirement off TERRFX.TXT's "Attack"
// column BEFORE letting an attack (melee OR ranged) through, completely
// unported before this task. `terrainEffectSum` resolves `TerrFxRow::attack`
// for the ATTACKER's class/CURRENT formation against the TARGET hex (own
// read of state_BuildTerrainEffects's args at both call sites -- the target
// hex's terrain, never the attacker's own launch hex, which is Form's job
// via applyFormationToggle/prepareAttackFormation instead). This live
// wrapper reads already-settled formation; resolveAttack instead validates
// the complete pure preview BEFORE prepareAttackFormation. A melee
// reformer is already in formation 1 afterward (matching FUN_00491760's transient
// force-to-1 before its own identical read, so this needs no formation
// override of its own); ranged/cavalry/already-deployed attackers
// (prepareAttackFormation's own exemptions) read whatever formation they're
// actually in, matching FUN_00490430's own unmodified-formation read.
// Unresolved terrain (`!TerrainEffectSum::resolved`) does NOT refuse --
// unlike moveCost/applyFormationToggle/applyDigIn/applyRest's own "never
// invent a value, so refuse" precedent, this gate degrades to ALLOWING the
// attack: the real TERRFX.TXT corpus always resolves for every unit
// class/terrain/formation triple a live unit can actually occupy (state_
// BuildTerrainEffects itself asserts on a miss, 00414c40's own util_
// AssertFail calls -- an unresolved triple in the port only ever means an
// INCOMPLETE synthetic test fixture, never a real in-game gap), and
// refusing here would silently soft-lock an otherwise-legal attack
// (already gated by the ladder's port-only gates and earlier rungs) on a
// missing DATA row rather than a real MP shortfall. This is FUN_00491760's own
// combined eligibility gate for its FINAL "Attack" term (local_10=1 return,
// the "Sir, there is no chance of attacking..." modal) -- not a real
// deduction: a successful attack already zeroes the unit's mp afterward
// (Stage 7 Task 3's own pin), so nothing is charged here on success.
//
// `weapons` (Stage 10 Task 4): resolves the attacker's LIVE weapon Range
// (`weaponIntCol(attacker, weapons, "Range", 0)`, combat.h's own established
// accessor) to feed terrainEffectSum's TerrainModContext -- the `.TMD`
// overlay's Attack-column term only applies when Range==0 (movement.h's own
// citation), matching the original's sixth FUN_00414bc0 argument exactly.
OrderResult checkAttackMpCost(const BattleState& state, int attackerIdx, int targetHexId,
                              const SpreadTable& unitTypes, const SpreadTable& weapons,
                              const ScenarioMap& map, const TileInfoTable& tileInfo,
                              const TerrFxTable& terrFx, const TransFxTable& transFx);

// Pure half of checkAttackMpCost (Wave 6 Task C, attack-eligibility
// centralization): the SAME "Attack" terrainEffectSum resolution
// checkAttackMpCost itself gates on above (read at `targetHexId`, the
// attacker's formation/class -- see checkAttackMpCost's own citation on why
// the terrain read targets the DEFENDER's hex, never the attacker's launch
// hex), keyed off HYPOTHETICAL fields (formation/mpRemaining/unitTypeIdx)
// rather than a live state.units[idx] -- lets a caller preview "would the
// Attack-MP gate pass for an attacker in THIS formation, with THIS much MP
// left" without a live unit whose mp/formation have already been mutated by
// a real reform (attackEligibilityFrom below is why this exists).
// checkAttackMpCost is now a thin wrapper: reads the attacker's LIVE
// (already-reformed, if prepareAttackFormation just ran) state and forwards
// here -- byte-identical behavior.
struct AttackMpPreview {
    bool ok = true;
    bool resolved = false;
    int cost = 0; // raw Attack budget, not final MP debit; unresolved stays 0
};
// `weaponRange` (Stage 10 Task 4, default -1/"unknown" -- see movement.h's
// own TerrainModContext citation): the attacker's weapon Range, forwarded
// into terrainEffectSum's `.TMD` overlay so the Attack column's
// Range-gated term applies exactly like checkAttackMpCost's own live read.
AttackMpPreview computeAttackMpCostPreview(int targetHexId, int formation, int mpRemaining, int unitTypeIdx,
                                           const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx, int weaponRange = -1);

// Complete pure attack eligibility at a hypothetical fromHexId and MP (no
// mutation, RNG or scratch state). Port-only gates first (index, side, already
// fired, target occupancy); then the ladder chosen by attackUsesRangedLadder:
// - ranged, 00490430 (Q13): 0xd night, 10 limbered, 1 Attack MP, 0xb reach,
//   3 supply, 2 worthiness (T4), 0xc Line of Fire (direct weapons only);
// - melee, 00491260 (Q1): 0xd night, then (until T5) 3 supply, 1 reach,
//   1 reform preview, 1 Attack MP. Range 0 and 1 keep the Stage 13 complete
//   move + Form + Attack budget (orders.md Stage 13 T1; Q2).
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

}  // namespace cwg2
