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
};

// Attack legality (Task 10's own "canAttackHex" brief; combat_DrlCanWeAttack
// 00491260's shape). Gates ported: attacker belongs to `state.currentSide`;
// attacker has supply > 0; attacker has not already fired this half
// (`BattleUnit::fired`, orders.md's own "attacks cannot be undone... fired
// flag blocks re-attack" pin); `targetHexId` is occupied by the OPPOSING
// side (never a friendly hex); adjacency/range per the attacker's own
// WEAPON.TXT "Range" column (findColumn/cellIntAt -- the SAME named column
// combat.md's dispatch-key section cites by raw offset, `g_WeaponTable
// [+0x8c]`) via withinWeaponReach -- Range<=1 (melee AND "medium"/short)
// requires exact adjacency (rules::hexDirection resolves, -1 otherwise),
// Range>1 (true long-range/artillery) requires hex-distance <= Range -- see
// withinWeaponReach's own citation (Stage 7 Task 9 Wave 2 fix), a documented
// simplification of `combat_DrlCanWeAttack`'s own `state_ComputeMovePath`-
// based reachability probe, not a literal port of it.
// NOT individually reproduced (bounded, combat_DrlCanWeAttack's own body):
// the function's finer rejection codes (2/3/6/-1, retreat-hex/path-length
// edge cases) -- this port collapses every non-supply/non-fired/non-range
// failure to one generic "out of range" reason string.
OrderResult canAttackHex(const BattleState& state, int attackerIdx, int targetHexId,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap& map);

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
// (already gated by canAttackHex's own adjacency/supply/fired checks) on a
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
    std::string reason;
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

// Complete pure attack eligibility at a hypothetical fromHexId and MP.
// Shares whole-set gates (side/fired/supply/enemy target/ranged deployment)
// with canAttackHex, then checks reach, formation preview, and Attack cost.
// Post-form MP is AttackFormationPreview::resultMp, including the pinned
// one-MP collapse, rather than raw MP minus Form. Range0 and Range1 both
// require complete affordability (the latter deliberately improves on the
// original 00491760's target-Attack-only budget; orders.md Stage 13 T1).
// resolveAttack calls this BEFORE reform so rejection spends no fatigue/RNG;
// planAttack uses the same gates with each exact path's actual result MP.
// No mutation, RNG, or scratch BattleState is needed.
// `opts.lineOfFire` (the Line of Fire preference, rules default off): last of all,
// code 0xc (00490430:69-72) rejects a Range > 1, non-indirect attack whose
// target has no terrain LOS from `fromHexId` -- `beepOnly` with an EMPTY
// reason (00490330 default: No_sir.wav only, no message). Indirect weapons
// are never blocked (their no-LOS hex is attackRangeMark's mark 2).
OrderResult attackEligibilityFrom(const BattleState& state, int attackerIdx, int fromHexId, int mpRemainingAtFrom,
                                  int targetHexId, const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx, const AttackEligibilityOptions& opts);

// 00490430's legality ladder for an indirect weapon's AIMED hex: side/fired/
// supply/unlimber (attackGates with empty targets allowed), not friendly-
// occupied (004161e0 never attacks a friendly hex), reach (0xb), Attack MP
// (1), 00464e50 for an empty hex (P-10). Line of Fire never applies (0xc
// cleared for indirect weapons). Enemy-occupied aimed hexes use the full
// attackEligibilityFrom with default options (Line of Fire off).
OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx);

}  // namespace cwg2
