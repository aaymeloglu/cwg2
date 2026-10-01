#pragma once

#include <optional>
#include <string>
#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/indirect_fire.h"
#include "rules/movement.h"
#include "rules/presentation.h"
#include "rules/rng.h"

namespace cwg2 {

// Live DRL combat formulas, composed by resolveAttack. Original addresses
// and current evidence are in re/notes/combat.md, "Live combat formula family".
// BattleState, immutable game tables and RNG are explicit inputs.

// Opposite-direction lookup for `hexNeighbors`' own fixed 6-slot ordering
// (movement.h) -- NOW INDEX-FAITHFUL to the ORIGINAL's own direction
// numbering (Stage 7 Task 9 hex-parity reconciliation, spec-review fix
// round; movement.h's own citation has the full byte trail). `hexNeighbors`
// returns each direction 0-5 in the SAME order `FUN_004747e0`'s own
// `local_48` table does; `kOppositeDir` (combat.cpp) is the clean rotation
// `(d+3)%6`, own-verified programmatically for both column parities.
int hexDirection(int fromCol, int fromRow, int toCol, int toRow);  // -1 if not adjacent
int oppositeHexDirection(int direction);

// The position-dependent half of canAttackHex's own reach test: whether an
// attacker whose WEAPON.TXT "Range" value is `weaponRange`, standing on
// `fromHexId`, has `targetHexId` within weapon reach.
//
// FIX (Stage 7 Task 9 Wave 2 item C, owner bugs #3/#4/#6, combat.md T15
// backlog item 1's "canAttackHex hex-dist simplification"): re-derived from
// TWO click-time legality functions, not one -- `combat_DrlCanWeAttack`
// (00491260) and `FUN_00490430`, both raw-PE/decomp-read this pass:
//
// - Range<=1 (melee AND "medium"/short, e.g. a Specialist's Sharpshooter
//   weapon -- WEAPON.TXT corpus-verified EVERY id-1003 weapon row carries
//   Range=1) dispatches through `combat_DrlCanWeAttack` (00416c10's `else`
//   branch, gated `weaponRangeClass<=1`; 00491260's own assert --
//   `if(1<rangeClass) AssertFail("range<1")` -- proves this). That function
//   computes a REAL `state_ComputeMovePath` walk whose last hex is the
//   target and whose PENULTIMATE hex (`DAT_004f9ed4`, 00491260:47) is the
//   "attack from" hex the unit moves to -- i.e. even a Range==1 unit must
//   end up EXACTLY ADJACENT to fire, not 2 hexes out. Range==1 is "fires
//   without closing to hand-to-hand", not a standoff distance. The prior
//   `weaponRange+1` bound wrongly let a Specialist attack from 2 hexes away
//   (owner #3) and, since the port's Euclidean bound has no path-blocking
//   check, "through" an inaccessible intervening hex (owner #4) -- exact
//   adjacency reuses the move-and-attack orchestration's own moveRange_
//   (already path/terrain-aware), closing both.
// - Range>1 (true long-range/artillery) dispatches through `FUN_00490430`
//   instead (00416c10's own `if(1<rangeClass)` branch) -- a SEPARATE
//   function with NO `state_ComputeMovePath` call at all: it reads the
//   attacker's CURRENT hex only (no move-up) and gates legality on
//   `if (weaponRangeClass < hexDistance) reject` (00490430:58) -- i.e. legal
//   iff `distance <= Range`, no "+1" slack. This IS the actual cap on
//   artillery range (owner #6) -- the port's own inflated "infinite range"
//   symptom came from a DIFFERENT bug (move-and-attack wrongly generalized
//   to long-range units in the shell layer, battle_screen_input.cpp; see
//   that file's own citation), not from this bound being absent, but the
//   prior `+1` slack here was still an unpinned generosity now corrected to
//   the exact pinned cap.
bool withinWeaponReach(int fromHexId, int targetHexId, int weaponRange);

// Small shared readers, promoted out of this file's own anonymous namespace
// (Stage 6 Task 11 -- fire_estimate.cpp needs the SAME class/weapon-column/
// rounding readings firePowerCore already uses, and the DRY directive rules
// out a second copy). unitClassOf: UNITTYPE.TXT "class" column (1=Infantry
// 2=Engineer 3=Specialist 4=HQ 5=Cavalry 6=Scout 7=Artillery 9/10=Heavy
// Artillery/Mortar, combat.md's own corpus-verified legend). weaponIntCol:
// any named WEAPON.TXT column off the unit's own resolved weapon row,
// `fallback` on an unresolved index/column. roundHalfAway: round-half-away-
// from-zero (combat.md: "matches std::lround" -- also `combat_DrlRoundToInt`/
// `FUN_00475250`'s own confirmed behavior, combat.md's "Dyntrace" cross-check).
int unitClassOf(const BattleUnit& u, const SpreadTable& unitTypes);
// unitStackOf (UNITTYPE.TXT "Stack" column) moved to movement.h (Stage 7
// Wave 5 Task S) -- movement.cpp's own stack-pair admission gate needs it
// too, and this file already includes movement.h (`cwg2_rules`'s own
// layering has combat.h depend on movement.h, not the reverse), so movement
// is the only cycle-free shared home. Still reachable from here via that
// include; resolveAttack's own defender-slot-ordering use is unchanged.
int weaponIntCol(const BattleUnit& u, const SpreadTable& weapons, const char* header, int fallback);
// WEAPON "Indirect?" (+0x90) != 0 -- the Line of Fire 0xc exemption and mark 2
// (and every later #10 gate) test != 0. The mortar-only cover rule in
// attackSeverity (Indirect == 1) is a different original test and stays separate.
bool weaponIsIndirect(const BattleUnit& unit, const SpreadTable& weapons);
int roundHalfAway(double x);

// Stage 8 W3 -- combat_DrlRollStatDamage (`00466b80`)'s own two directions:
// mode 0 (`kSubtract`) is the per-attack org/health DECREMENT package below
// (`applyTerrainStatDamage`/`applyHotLeadStatDamage`); mode 1 (`kAdd`) is the
// pre-existing Rest/DigIn stat buff's own "restore" direction
// (`orders.cpp`'s `applyRestDigInStatBuff`, hoisted to share this SAME
// roller rather than keeping a second private copy -- combat.md's own
// citation on this function names both callers). Kept as the original's own
// numeric encoding (0/1), not an arbitrary enum ordering, since
// `statDamageSuccessProbability`'s own difficulty-2 arm branches on the
// LITERAL `mode != 0` test below (raw-PE-verified) -- renaming/reordering
// the values would silently change that branch's meaning.
enum class StatDamageMode {
    kSubtract = 0,
    kAdd = 1,
};

// combat_DrlRollStatDamage's own difficulty-keyed per-point success
// probability P (combat.md's Stage 8 W3 section): difficulty 0 (Beginner,
// the owner's own confirmed setting) -> 65; 1 -> 50; 2 takes a real formula
// this pass grounds (raw-PE-confirmed constants), superseding the prior
// "DEFERRED, falls back to 65" reading (orders.cpp's own now-stale comment,
// updated alongside this): `rearAttackBonus - 20 +
// round((leaderU7 * g_FormulaSeverityRatioBias[2.0, 004ea1c0] + stat10 +
// stat11) * g_FormulaSeverityRatioScale[0.25, 004ea238])`.
// `rearAttackBonus` is 15 when ALL of: `mode != kSubtract` (the bonus is a
// mode==kAdd/restore-direction-only term in the real bytes -- it structurally
// never fires for this task's own decrement-package callers, which always
// pass kSubtract; kept faithful rather than special-cased away, since a
// future kAdd caller, e.g. the routed-rally settle bonus, legitimately needs
// it), `rearAttackEligible` (the caller's own pre-resolved "recent-attack
// hex-direction check via FUN_00434080" -- this port reuses the SAME
// `rearAttack` flag `combat_DrlCheckRearAttack`/`checkRearAttack` already
// produces elsewhere, not a fresh hex-direction recomputation), and the
// OTHER unit's formation==1 (also caller-resolved, since this function has
// no opponent handle of its own) -- else 0. `leaderU7` is
// `LeaderRecord::u7`/`LeaderState::u7` (roster.h's own citation: this
// function is u7's SECOND live reader, superseding the "sole reader...
// stays unported" note there), read via `combat_DrlBuildLeaderInfluenceBlock`
// the SAME way `leaderInfluenceValue` reads u6/u8 for its own slots. `stat10`/
// `stat11` are the unit's own roster +0x84/+0x88 fields.
int statDamageSuccessProbability(int difficulty, StatDamageMode mode, bool rearAttackEligible, int stat10,
                                 int stat11, int leaderU7);

// The shared per-point binomial itself (combat_DrlRollStatDamage's own
// Bernoulli loop, reused from orders.cpp's pre-existing binomialSuccesses):
// `n` independent `rng.roll(0,99) < p` trials, direction per `mode`.
// `kSubtract` floor-clamps the result at 1 (combat.md's own "floor-clamp 1
// on every write, no exceptions found across any of the 6 stat-writing
// functions" port-rule); `kAdd` has no ceiling here. The separate
// `FUN_00466640` leader/strength cap is ported as `applyRestDigInCap` in orders.cpp.
int rollStatDamage(int currentValue, int n, int p, StatDamageMode mode, Rng& rng);

// Stage 8 W3 component 1 -- combat_DrlApplyTerrainOrgDamage/HealthDamage
// (`00466730`/`00466870`), keyed by the original's own `severityClass`
// argument (combat.md's own citation): `kFormFatigue` (2) reads TERRFX
// O-Form/H-Form UNSCALED (state_ApplyFormationChange's own formation-toggle
// cost, wired into `applyFormationToggle`, NOT a combat path); `kDefend` (3)
// reads O-Defend/H-Defend, `kAttack` (4) reads O-Attack/H-Attack, BOTH scaled
// by `g_FormulaSeverityCap` (0.5) before rounding. Terrain is read at
// `unit`'s own CURRENT hex in every case -- by the time any caller in this
// port runs (resolveAttack, always after any move-to-attack step;
// applyFormationToggle, in place), an attacker's `hexId` is already its
// post-move destination, matching combat.md's own "ordering note for the
// port" (the origin hex gives a hard N=0 contradiction against the oracle).
enum class TerrainDamageClass {
    kFormFatigue = 2,
    kDefend = 3,
    kAttack = 4,
};
void applyTerrainStatDamage(BattleState& state, int unitIdx, TerrainDamageClass cls, const SpreadTable& unitTypes,
                            const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                            const TransFxTable& transFx, int difficulty, int timeOfDayBonus, Rng& rng);

// Stage 8 W3 component 2 -- combat_DrlApplyHotLeadOrgDamage/HealthDamage
// (`00467640`/`004674e0`, own debug strings `DRL_f_org_hot_lead for unit#`/
// `DRL_f_health_hot_lead for unit#`). `casualtySeverityRatio` is the SAME
// per-hit ratio `attackSeverity`/`applyCasualtySeverity` already compute for
// casualties (0..0.5), fed here directly rather than reconstructed --
// combat.md's own open item 1. NOT formula-identical between stats
// (spec-review catch, byte-verified both decompiles side by side): health's
// own final multiplier is `g_FormulaSeveritySatDenomWeight` (3.0,
// `004ea228`), org's is a DIFFERENT constant,
// `g_FormulaSeverityLongRangeBonus` (1.5, `004ea258`) -- a shared multiplier
// would double the org decrement relative to the real bytes. The
// alternate-branch gate (`DAT_004ffe2c`, combat.md's own open item 4,
// possibly a night-combat flag) is UNCHARACTERIZED -- this port always takes
// the normal division branch, never inventing the unpinned alternate.
void applyHotLeadStatDamage(BattleState& state, int unitIdx, double casualtySeverityRatio, int difficulty,
                            int timeOfDayBonus, Rng& rng);

// FUN_00466190 ("morale-ish" term, non-autoplay branch -- the only one
// relevant to human hotseat play): `(stat8 + 210.0) * 0.01`, bias raw-PE-
// verified (`_DAT_004ea368`). Shared between firePowerCore's own term1 and
// fire_estimate.cpp's identical call to the SAME address (combat.md's "Fire
// estimate" section + Task 11's own callgraph read: 00465b50/00465df0 both
// call 00466190 directly).
double fireEstimateBaseTerm(const BattleUnit& u);

// FUN_00466350's weapon-power term, param_3==0 branch, flat sub-case ONLY
// (Range<=1): the weapon's own "Power" column * 0.01. fire_estimate.cpp's
// own two wrappers (fireEstimateForOwnUnit/ForEnemyUnit) have no live
// target/distance concept at all (fire_estimate.h's own citation --
// `fireEstimateForOwnUnit` doesn't even take a target parameter), so THEIR
// call keeps this flat reading regardless of the queried unit's own weapon
// Range -- a documented, bounded simplification specific to that no-target
// call site, not a claim that FUN_00466350 itself is flat for Range>1
// (Wave 6 Task B closed that claim for firePowerCore's own term3, see
// `rangedWeaponPowerTerm` below and combat.md's own backlog item 1
// resolution note).
double weaponPowerTerm(const BattleUnit& u, const SpreadTable& weapons);

// FUN_00466350's weapon-power term, param_3==0 branch, FULL port (Wave 6
// Task B [RE FUN_00466350 raw disasm 0x466350-0x466490, decomp/
// 00466350_FUN_00466350.c] -- firePowerCore's own term3, forward round
// only; the return-fire round's `param_3==1` branch is the separate,
// unconditionally-flat "HandtoHand" reading firePowerCore already has
// inline, see its own citation there):
//   Range<=1 (melee AND "medium"/short) -> Power column * 0.01 (SAME
//     reading as the flat `weaponPowerTerm` above -- both branches of the
//     real function converge here at Range<=1, so no distance is needed).
//   Range>1 (true long-range/artillery), `distance` <= Range -> the
//     WEAPON.TXT "0".."15" per-distance column (named `std::to_string
//     (distance)`, RAW column value, distance is NOT distance-1 -- own
//     objdump read of FUN_00466350:26-27, the row-relative `+0x9c +
//     distance*4` offset the decompiler renders as a flattened weaponIdx*
//     0x37+distance multiply-add; corpus-verified against WEAPON.TXT's own
//     real "0".."15" headers and three real weapon rows' worth of values,
//     e.g. Napoleon SB id 303 Range 8 col "3"==12). UNSCALED -- no `*0.01`
//     anywhere in this branch, unlike the Range<=1 case above.
//   Range>1, `distance` > Range -> the Power column RAW/UNSCALED (the
//     SAME no-`*0.01` reading, just the flat column instead of an indexed
//     one) -- own disasm-verified reachable code in FUN_00466350 itself,
//     but LIKELY UNREACHABLE via any live call this port makes: every real
//     attack already passed `canAttackHex`/`withinWeaponReach`'s own
//     `distance <= Range` legality gate before firePowerCore ever runs, so
//     no live `distance` this function receives should ever exceed the
//     firing unit's own Range. Implemented faithfully (not asserted away)
//     because FUN_00466350 itself has no such precondition -- a future
//     caller without that gate would still get the right number.
//   `distance` is unused entirely at Range<=1 (the flat branch reads it
//   never touches the caller-supplied value) -- callers may pass any
//   placeholder (0, an unresolved hexDistance, etc.) for a melee/short
//   attacker without consequence.
double rangedWeaponPowerTerm(const BattleUnit& attacker, const SpreadTable& weapons, int distance);

// The mounted/long-range strength scale-ups, shared (Stage 6 Task 11
// quality-review fold-in -- combat.cpp's firePowerCore and
// fire_estimate.cpp's fireEstimateCore had the SAME two lines byte-
// identical, the drift-prone kind of duplication): both raw-PE-verified,
// _DAT_004ea340 = 1/9 (long-range attacker, weaponRange > 1), _DAT_004ea348
// = 0.8 (cavalry mounted, unitClass == 5 && formation == 1). Returns the
// scaled strength (round-half-away at each step this applies, matching
// both prior call sites' own order: long-range scale first, then mounted).
int applyMountedLongRangeScale(int strength, int weaponRange, int unitClass, int formation);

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
// (`weaponIntCol(attacker, weapons, "Range", 0)`, this file's own established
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
// `lineOfFire` (the Line of Fire preference, rules default off): last of all,
// code 0xc (00490430:69-72) rejects a Range > 1, non-indirect attack whose
// target has no terrain LOS from `fromHexId` -- `beepOnly` with an EMPTY
// reason (00490330 default: No_sir.wav only, no message). Indirect weapons
// are never blocked (their no-LOS hex is attackRangeMark's mark 2).
OrderResult attackEligibilityFrom(const BattleState& state, int attackerIdx, int fromHexId, int mpRemainingAtFrom,
                                  int targetHexId, const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx, bool lineOfFire = false);

// 00490430's legality ladder for an indirect weapon's AIMED hex: side/fired/
// supply/unlimber (attackGates with empty targets allowed), not friendly-
// occupied (004161e0 never attacks a friendly hex), reach (0xb), Attack MP
// (1), 00464e50 for an empty hex (P-10). Line of Fire never applies (0xc
// cleared for indirect weapons). Enemy-occupied aimed hexes use the full
// attackEligibilityFrom with lineOfFire=false.
OrderResult indirectTargetEligibility(const BattleState& state, int attackerIdx, int aimedHexId,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                                      const TerrFxTable& terrFx, const TransFxTable& transFx);

// Wave 5 Task M -- the combat-choice modal. Both real-game dialogs this
// enum answers (Arm A "fish in a barrel" / Arm B the Specialist target
// picker, stackChoiceRequired's own citation below) share ONE underlying
// global in the original, `DAT_004f9ee8` -- default 1 (own raw-PE-verified
// rest state before the modal's own setup runs is 0, but combat_DrlCanWeAttack
// 00491260:93-94/FUN_00490430:141 both write 1 FIRST, unconditionally, before
// their own conditional write-back-to-0; a real click always sees that
// unconditional 1 as its baseline), flipped to 0 ONLY by the FIRST/right-hand
// button of either dialog's two-button table (FUN_0047d0b0's own case
// 0x276a/0x276b bodies: both declare their first button at the SHARED
// control id 0x929, string_16 #247/#249 "Just Artillery" in both dialogs) --
// the SECOND/left-hand button (string_16 #248 "Both Units" for Arm A, #250
// "Just Combat" for Arm B) is what FUN_00477660's own AI-message handler
// returns for both topics (case 0x69->0x92b, case 0x68->0x92a), i.e. the
// AI's answer is ALWAYS the flag-stays-1 button in both dialogs. kNone
// (unresolved) collapses to the SAME "stays 1" reading a real modal's own
// unclicked rest state produces -- see resolveAttack's own per-arm citations
// for exactly where each value is consumed.
enum class StackTargetChoice { kNone, kBothUnits, kJustArtillery, kJustCombat };

// Which of the two combat-choice dialogs (if either) a HUMAN attacker must
// answer before resolveAttack can run -- the query a UI calls BEFORE
// resolving, so it can open the right modal (or none) first. Mirrors the two
// real trigger gates exactly, both read off `state.unitsAt`'s LIVE (corpse-
// evicted, Wave 5 Task C) occupancy of `targetHexId`, never a raw hex-slot
// count:
// - kFishInBarrel: attacker weapon Range>=2 AND live occupancy==2
//   [RE FUN_00490430:139-144 -- `if (g_MapHexGrid[...].unitOccupancy==2)
//   {FUN_00483e50(0x69,3,0x276b,...); ...}`, reached only after the
//   function's own earlier `if (iVar2<2) AssertFail("range>2")`, i.e. this
//   whole call site is unreachable below Range 2 -- Range>=2 is the real
//   gate, matching this port's own withinWeaponReach Range<=1-vs->1 split].
// - kSpecialistTarget: attacker UNITTYPE class==3 (Specialist) AND live
//   occupancy==2 [RE combat_DrlCanWeAttack 00491260:91-92 -- `if (class==3
//   && occupancy==2) {FUN_00483e50(0x68,3,0x276a,...); ...}`].
// The two are mutually exclusive in real play (a Specialist's own weapon is
// always Range 1, WEAPON.TXT corpus-verified every id-1003 row -- see
// withinWeaponReach's own citation), so this checks class first purely
// defensively; kNone when neither trigger fires (single defender, a
// non-Specialist melee/short attacker, etc.) -- the caller resolves
// normally, no modal.
enum class StackChoiceModal { kNone, kFishInBarrel, kSpecialistTarget };
StackChoiceModal stackChoiceRequired(const BattleState& state, int attackerIdx, int targetHexId,
                                     const SpreadTable& unitTypes, const SpreadTable& weapons);

// combat_DrlCheckRearAttack (00463840, combat.md "Task 10 dig" section):
// mutates `state.units[...].attackedFromDir` for the target hex's own
// occupants (marks the CURRENT direction into every occupant's log, skipped
// when the attacker's weapon Range column is >1 -- long-range attacks don't
// count toward facing history, matching the pinned gate), and returns true
// iff the FIRST occupant's OPPOSITE-direction slot was already logged (a
// pincer/flanking mechanic: land two attacks on opposite sides of the same
// stack, the second answers "rear attack"). Ported as a single upfront call
// against the hex's first occupant (matching combat_DrlCanWeAttack's own
// single call before its per-defender loop), not re-evaluated per defender.
bool checkRearAttack(BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& weapons);

// combat_DrlAttackFirePowerTotal (`FUN_004654d0`, combat.md's own addition
// pinning it at Task 10's own request -- every CONSTANT is now raw-PE-
// byte-verified, and "Power"/"Range"/"Indirect?" are corpus-pinned real
// WEAPON.TXT columns, team-lead's Commit B guardrails 2/3). `elevGate` (the
// RNG-noise term's own gate) is CONFIRMED always-1 -- raw disasm at all 8
// real call sites across the four `do_the_combat` wrappers, Stage 7 Task 9
// Wave 2's own audit, no exceptions -- so "always consumed" below is a
// CONFIRMED reading, not a guess (closes that half of combat.md's "Task 15
// fidelity backlog" item 1). Stage 12's raw-PE pin (`re/notes/combat.md`,
// "firepower cover context") settles the sixth-argument cover mode: mode 0
// selects Prepared/Natural from attack-wide rear state and the SHOOTER's
// dug-in flag; mode 1 has a narrower Natural term and a separate cavalry
// adjustment keyed to the OPPONENT's dug-in flag. This is separate from
// `attackSeverity`'s own cover gate.
// `rng` supplies the noise sub-term -- `attackFirePowerTotal`'s own citation
// has the full derivation; THE decompiler mangled this term's shape
// entirely (rendered a remainder+FADD+FMUL x87 sequence as a plain integer
// divide), the actual root cause of the owner's "casualties seem whacked"
// report (Stage 7 Task 9 Wave 2 fix round, item #8) -- always consumed,
// same confirmed-always-1 elevGate as above.
//
// `isReturnFire` selects the separate HandtoHand formula family
// (FUN_00465830, raw-disasm-verified at 0x48b94a and 0x48bbe4), which
// differs from FUN_004654d0 in THREE confirmed ways: no
// long-range/9 strength discount, the weapon-power term reads "HandtoHand"
// instead of "Power" (a defender fighting back uses its close-combat rating,
// not its firing power), and an out-of-supply shooter is scaled by 1/6
// rather than hard-zeroed. Ordinary ranged defender shots still use
// FUN_004654d0, with `isReturnFire=false` and cover mode 0. `true` selects
// FUN_00465830 for the melee/rear defender HandtoHand shots modeled here --
// see firePowerCore's own per-divergence citations in combat.cpp.
//
// `twoDefenderStack`/`stackChoice` (Wave 5 Task M, Arm A "fish in a
// barrel"): both default to the no-op reading (false/kNone) so every
// pre-existing call site (melee, single-defender, return-fire) is
// unaffected. resolveAttack's own kRangedMutual FORWARD per-defender loop is
// the ONLY call site that ever passes `twoDefenderStack=true` -- the pinned
// mechanic [RE FUN_0048e740:112-130] lives entirely inside that wrapper's
// own forward loop, never its return-fire round (no `DAT_004f9ee8` read
// anywhere in 0048e740's own return-fire block, lines 196-291). See
// firePowerCore's own citation for the exact multiplier table and the raw
// disasm this task re-derived it from.
// Original FUN_004654d0 sixth argument: 0 or 1; FUN_00465830 fixes mode 1.
enum class FirePowerCoverMode { kPreparedOrNatural, kNaturalForMelee };

struct FirePowerContext {
    bool rearAttack = false;
    // Selects the 00465830 formula family, not every defender shot.
    bool isReturnFire = false;
    bool twoDefenderStack = false;
    StackTargetChoice stackChoice = StackTargetChoice::kNone;
    FirePowerCoverMode coverMode = FirePowerCoverMode::kNaturalForMelee;
    // DAT_004ee810 lasts for the whole rear-attack resolution, including return shots.
    bool coverRearState = false;
    // 0048e740:136-155 (indirectFireMultiplier, indirect_fire.h): set only on the
    // FORWARD shot of an indirect attack; the return-fire context keeps 1.0
    // (the counter-fire multipliers :245-260 are #11, out of scope).
    double indirectFireMultiplier = 1.0;
};

int attackFirePowerTotal(const BattleState& state, int attackerIdx, int defenderIdx,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                         const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                         Rng& rng, const FirePowerContext& context);

// Deterministic core of attackFirePowerTotal, with the SAME multiplication
// chain minus the `rngTerm` sub-term (added Task 10 polish round -- team-
// lead's own review item, ahead of Task 11's fire-estimate preview reusing
// this seam): `attackFirePowerTotal` always consumes an Rng& roll, which a
// non-committal preview call must NOT do (it would perturb the live combat
// rng_ stream and fold random noise into a displayed estimate). Since
// `rngTerm` is purely MULTIPLICATIVE in the real formula, this function
// plugs in `1.0` in its place -- literally "everything except rngTerm"
// (excluded from the product), not an expected-value substitute -- and
// returns the raw, UNROUNDED, UNCLAMPED double (attackFirePowerTotal's own
// `roundHalfAway`+upper-only `0x26ac` cap are that function's own concern, not
// repeated here). Task 11 decides at ITS OWN call site whether its fire
// estimate wants an expected rngTerm folded back in before rounding/
// display, or the bare deterministic value as-is -- this seam only
// guarantees the CHOICE is available without a mandatory Rng& dependency.
double firePowerDeterministic(const BattleState& state, int attackerIdx, int defenderIdx,
                              const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                              const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                              const FirePowerContext& context);

// combat_DrlAttackSeverity (`00462700`, combat.md's own "Live combat formula
// family" section): the casualty-severity RATIO (0..0.5) applied to
// `defenderIdx`'s current strength by applyCasualtySeverity. `firePower` is
// attackFirePowerTotal's own result, unmodified (the function's own ORIGINAL
// firePower use, both in the numerator and denominator -- the spec-review
// fix this port already carries forward). Cover-gate (Stage 6 Task 15 Batch
// C2, combat.md backlog item 3 RESOLVED): FUN_00462700 selects Prepared cover
// iff `param_5==0 && param_6==0 && victim.dugIn` (combat.md's own FUN_00462700
// pseudocode). A raw-disasm probe pinned the two rounds' param_5/param_6: the
// MAIN/forward round (defender is the victim) passes 0/0 at all 6 sites (incl.
// 0048e740's `xor ebx,ebx`), the RETURN-FIRE round (attacker is the victim)
// passes param_5=1 at all 4 sites (Natural forced). `preparedCoverEligible`
// carries that per-round bit: true on the main round (a dug-in defender then
// gets Prepared cover), false on the return-fire round (always Natural). The
// prior port forced Natural on both rounds, under-protecting dug-in defenders.
double attackSeverity(const BattleState& state, int defenderIdx, int attackerIdx, int firePower,
                      const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                      const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                      bool preparedCoverEligible);

// combat_DrlApplyCasualtySeverity (`00462a60`): decrements `state.units
// [unitIdx].men` by round-half-away-from-zero(strength*severity) (floored
// to 1 when strength>1 and the rounded result is 0 -- NOT strength>0 like
// gamedata::effectiveMen's own floor), writes the deterministic 1/3-killed
// (rounded) / 2/3-wounded (rounded) split into `state.losses.killed`/
// `wounded` (the LIVE report-feeding accumulators per combat.md's own
// "Independent cross-check"),
// increments `*roleCasualties` (the caller-owned per-attack set-1 role
// total, `g_AttackerCasualties`/`g_DefenderCasualties`'s live write path --
// resolveAttack's own AttackResult fields are this port's CombatContext-
// equivalent scratch, per the plan's "explicit params over globals"
// restructuring principle), and conditionally rolls a leader casualty
// (rollLeaderCasualty) when `arrivalHexOrSentinel` is 0 or 99999 -- every
// live wrapper call site passes literal 0 for an on-board resolution, so
// resolveAttack always does; the sentinel value is a signpost for a future
// caller (e.g. reinforcement-arrival combat, if that ever exists) more than
// something Task 10 itself exercises differently.
struct CasualtyResult {
    int menKilled = 0;
    bool leaderRolled = false;
    bool leaderReplaced = false;  // Commit C: a health-band-forced replacement actually landed
};
CasualtyResult applyCasualtySeverity(BattleState& state, int unitIdx, double severity, int* roleCasualties,
                                     int arrivalHexOrSentinel, bool rearAttack, const SpreadTable& unitTypes,
                                     Rng& rng);

// combat_DrlAccumulateComboMoraleAndVp (`00462190`, combat.md's own full
// unpack section, Stage 8 W1-B/W2-A): the aggregate feeding the attack-result
// modal's "Morale/VPs" row (`FUN_00429a10` reads `g_AttackerGlobalMoraleChange`/
// `g_DefenderGlobalMoraleChange` directly, no arithmetic -- the modal shows
// this RAW signed pair). The original sums TWO ADDITIVE sub-terms per side:
//
// (1) Casualty-ratio half (W2-A corrected pin -- W1-B wrongly declared this
// half dead; combat_DrlApplyCasualtySeverity's (`00462a60`) own 7th argument
// is an `int*` out-param Ghidra drops from every printed call site, and it IS
// the writer W1-B's grep missed). For each unit `u` on a side: `ratioTerm(u)
// = round(lifetimeRatio(u) * thisAttackCas(u)) + thisAttackCas(u)`, where
// `lifetimeRatio(u) = (origMen(u) - men(u)) / origMen(u)` read POST this
// attack's own casualty application, and `thisAttackCas(u)` is this attack's
// own men-lost for that unit (the SAME value `applyCasualtySeverity`'s own
// `roleCasualties` out-param accumulates). `ratioSum_side = sum_u
// ratioTerm(u)` over that side's real participating units this attack.
//
// (2) Outcome-class half (W1-B, unchanged): each side's outcome-class -- the
// SAME `CombatOutcomeKind` this port already resolves per attack
// (kNone/kRetreat/kRout/kSurrenderDestroy map onto the original's roster
// `+0xac` 0/1/2/5 tri-state-plus-escalation exactly, one-to-one) -- weights
// that side's current strength (`men`). Two raw-PE-verified weight tables
// exist, `low` {kRetreat:0.1, kRout:0.15, kSurrenderDestroy:0.2} and `high`
// {kRetreat:0.2, kRout:0.3, kSurrenderDestroy:0.4} (exactly 2x `low` per
// class) -- but which table applies to which SIDE'S data depends on which
// global is being written, not on attacker-vs-defender fixedly: each write
// target applies `low` to THAT side's own data (subtracted) and `high` to
// the OTHER side's own data (added).
//
// Combined (`00462190.c:164-165` for the attacker write, `:263-264` for the
// defender write; the `0.75` dampen -- `g_FormulaSeverityDampenFactor`,
// `004ea1f0` -- is ALWAYS applied to the WRITING side's own ratioSum, never
// the opponent's, mirroring the outcome-class half's own own-side/opponent-
// side asymmetry):
//   attackerDelta = defRatioSum - round(atkRatioSum * 0.75)
//                  + [round(defenderMen*high(defenderOutcome)) - round(attackerMen*low(attackerOutcome))]
//   defenderDelta = atkRatioSum - round(defRatioSum * 0.75)
//                  + [round(attackerMen*high(attackerOutcome)) - round(defenderMen*low(defenderOutcome))]
// NOT `-attackerDelta` for the defenderDelta (an earlier pass here claimed a
// "perfect zero-sum transfer"; that reading only checked the first half's
// raw bytes and assumed the second half mirrored it with the SAME table-per-
// data-source pairing -- it doesn't. A full raw-disasm cross-check of the
// second half caught the mistake before any code shipped: the table pairing
// is per WRITE TARGET, and both deltas can land positive simultaneously --
// matching the oracle screenshot's own Attacker +22 / Defender +24, which a
// strict negation could never produce).
//
// `men`/`origMen`/`thisAttackCas` are read at whatever moment the caller
// passes in; `resolveAttack` reads them at the SAME "after everything this
// attack does" moment `attackerFirePowerDelta`/`defenderFirePowerDelta`
// already use -- for a side whose outcome is kSurrenderDestroy, `men` is
// already 0 by then (`resolveRetreatOrDestroy`'s own zero-out), so a
// destroyed unit contributes 0 to the OPPOSITE side's outcome-class term
// (unchanged from W1-B) but its own real `thisAttackCas` still feeds the
// ratio half. The original's own `g_ComboDefenderUnits`/`g_ComboAttackerUnit`
// arrays can in principle hold more than one unit per side (a friendly-combo
// edge case, `g_ComboAttackerCount`'s own annotation) that this port's
// single-attacker/small-defender-stack model doesn't represent -- the
// `defenderCasualtyRatios` vector below sums over whatever REAL defenders
// this port's own per-defender loop actually processed (never a fabricated
// per-unit split), a disclosed, bounded APPROXIMATION for that edge case
// only, not a fabrication -- see combat.md's own citation.
struct CasualtyRatioInput {
    int origMen = 0;               // roster +0xb8, this unit's starting TOE
    int men = 0;                   // roster +0xbc, POST this attack's own casualties
    int thisAttackCasualties = 0;  // applyCasualtySeverity's own roleCasualties accumulation, this unit only
};
// combat-severity VP accrual + per-side morale pool (Stage 10 Task 8, closes
// GH #21) -- the VP half of `00462190` (previously left as an explicit,
// disclosed follow-up backlog item, re/notes/combat.md's own "VP double-
// count DIVERGENCE CHECK" -- confirmed NOT a double-count against the
// port's existing hex-capture VP source, `rules/movement.cpp`, which stays
// untouched) is now ported alongside the per-side morale pool
// (`BattleState::moralePool`, the Task 7 pin's own `g_SideMoralePool`).
//
// Both halves reuse the SAME per-side `delta` this function already
// computes (`attackerDelta`/`defenderDelta` above) -- `00462190.c:165-172`
// (attacker) / `:267-270` (defender): `pool[side] += delta` (raw, unscaled)
// and `vp[side] += roundHalfAway(delta * 10.0 * 0.01)` (`_DAT_004ea1f8`=10.0
// @ `004ea1f8`, `_g_FormulaSeverityCoverScale`=0.01 @ `004ea200`, both raw-
// PE-verified). The DEFENDER write is unconditional; the ATTACKER write is
// gated `delta<0 || param_1==0` (`:165`, raw bytes `0x46242e`-`0x462432`
// cross-checked: `add esi,edi` / `js` straight to the write, fall-through
// `cmp param_1,0 / jne <skip>` -- confirmed correct polarity, no bug).
//
// `param_1`'s meaning, resolved (Task 8's own contribution -- the prior
// pass's "not traced this pass" note undersold what the decompile already
// shows): 5 of the 6 real call sites push a literal `0`
// (`0048aba0`/`0048c510`, both dispatches, plus `0048dee0`'s sole call).
// The 6th, `0048e740` (the kRangedMutual/artillery-duel wrapper), pushes
// `DAT_004f9ef8` -- NOT an opaque untraced global: that same shard
// (`0048e740_FUN_0048e740.c:40,51`) shows it initialized to `0` at function
// entry and set to `1` ONLY when `g_ComboDefenderUnits[0].side ==
// g_ComboAttackerUnit[0].side` -- i.e. a same-side ("friendly-fire") combo
// flag. Stage 14 #10 (P-12): an indirect miss can scatter onto a FRIENDLY-
// occupied hex, so the flag is live -- the real call site (`resolveAttack`)
// passes `AttackResult::friendlyFire` (the first defender's side equals the
// attacker's): TRUE on friendly fire, where the attacker pool/VP write then
// survives only when the attacker delta is negative, and false for every
// ordinary attack, which only ever targets an enemy-occupied hex. Every other
// DAT_004f9ef8-gated site in 0048e740 (00467c80 credit, roster +0xd4
// counter, rout/retreat attribution, g_DefendingUnitNum) has no port
// counterpart.
//
// `attackerDelta`/`defenderDelta` themselves stay UNGATED: they are the raw
// per-side terms. `g_AttackerGlobalMoraleChange += iVar4` sits inside the
// same gate (00462190:166-175), so the reported attacker change is
// `attackerPoolDelta` (resolveAttack's AttackResult::attackerMoraleChange),
// which carries the gate -- 0 on friendly fire unless the delta is negative.
struct MoraleDelta {
    int attackerDelta = 0;
    int defenderDelta = 0;
    // Pool/VP outputs (Task 8): zeroed by this function itself when the
    // attacker gate is closed, so the apply site is a plain "add these to
    // state" with no re-derivation of the gate (combat.cpp's own apply-site
    // citation). The defender pair is never gated.
    int attackerPoolDelta = 0;  // raw, unscaled -- BattleState::moralePool[attacker.side] +=
    int defenderPoolDelta = 0;  // raw, unscaled -- BattleState::moralePool[defender.side] +=
    int attackerVp = 0;         // roundHalfAway(attackerPoolDelta * 0.1) -- vpHexValue/vpAccrued[attacker.side] +=
    int defenderVp = 0;         // roundHalfAway(defenderPoolDelta * 0.1) -- vpHexValue/vpAccrued[defender.side] +=
};
MoraleDelta comboMoraleAndVp(int attackerMen, CombatOutcomeKind attackerOutcome, int defenderMen,
                            CombatOutcomeKind defenderOutcome, const CasualtyRatioInput& attackerCasualtyRatio,
                            const std::vector<CasualtyRatioInput>& defenderCasualtyRatios,
                            bool attackerDefenderSameSide = false);

// combat_DrlLeaderHealthBandCheck's own three health bands (combat.md's
// "Leader replacement" section -- Task 9b's follow-up pass confirms the
// LIVE engine shares them): <=0 (dead) or 1-40 (badly wounded) force a
// replacement outright; 41-60 ("mortally wounded") is a real player CHOICE
// in the original (a confirm modal, "The defending general received mortal
// wound...") -- Commit C's rules layer has no UI to ask, so it defaults to
// the SAME outcome the "replace" choice produces (Commit D's presentation
// layer owns surfacing this as an actual modal later; this is a documented
// simplification, not a guess at the original's own default); 61-100 is a
// no-op.
enum class LeaderHealthBand { kNoEffect, kMortallyWounded, kForcedReplacement };
LeaderHealthBand leaderHealthBand(int health);

// combat_DrlSelectAndReplaceLeader (`FUN_00463600`+ family): picks the first
// health>60 candidate from `unit`'s own `leaderPoolIdx` (battle_state.h's
// own citation on why this is the ONE tier of the original's own multi-tier
// search this port reproduces) other than the current leader, reassigns
// `unit.leaderIdx` to it, and marks the old leader unassigned. No-op
// (false, no state change) when no such candidate exists -- the original's
// own further fallback tiers (a same-side-database scan, minting a fresh
// default leader) are NOT ported, matching combat.md's own "Open/bounded
// items" list #5 (the tiered-search internals stay unpinned) and this
// port's own "never invent a leader id/portrait" posture.
bool selectAndReplaceLeader(BattleState& state, int unitIdx);

// combat_DrlRollLeaderCasualty (`00462b80`, combat.md's Task 9b follow-up
// pass): rolls `unit`'s own commanding leader's wound chance off `severity`
// (the SAME per-hit ratio attackSeverity/applyCasualtySeverity already
// computed) and `rearAttack` (a flat +0.05 bump), via the CRT RNG stream
// (`rng`, per this port's own single-Rng-seam reading -- see
// attackFirePowerTotal's own citation). `unit`'s own class==4 (HQ) halves
// pctWound (combat.md's pinned `*0.5` multiplier, Task 10 fix round: the
// SpreadTable this needed was threaded in from applyCasualtySeverity's own
// call site rather than left as an unimplemented gap -- team-lead's own
// review item). On a hit: decrements `state.leaders[leaderIdx].health`
// (floored at 0) by a second CRT roll, increments
// `state.losses.leadersLost[unit.side]`, and (Commit C) applies
// `leaderHealthBand`'s own verdict -- `kForcedReplacement`/`kMortallyWounded`
// both call `selectAndReplaceLeader`, `kNoEffect` does nothing further.
// Returns whether a wound/kill roll landed at all (`rolled`) and whether a
// replacement actually happened (`replaced`, always false if `!rolled`).
// No-op (both false) when `unit.leaderIdx` doesn't resolve to a real
// `state.leaders` slot.
struct LeaderCasualtyOutcome {
    bool rolled = false;
    bool replaced = false;
};
LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng);

// combat_DrlRecomputeUnitMorale (`FUN_00467860`, combat.md's Stage 8 Task 2
// "CR 0x1c/0x1d dispatch topology + FUN_00467860 full unpack" section --
// read that section's own PORT-RULE before touching this function). This is
// the REAL per-unit morale/readiness refresh the original dispatches (CR
// 0x1c/0x1d) after EVERY attack round's casualty application, for the
// attacker once and each defender once -- NOT `fireEstimateForOwnUnit`
// (00465b50), which orders.md/combat.md both flag as a PRIOR "==" claim that
// does not survive contact with the bytes (that function is opponent-
// DEPENDENT and reads a live elevation term; this one is opponent-
// INDEPENDENT and reads none). Making this call live is issue #16's whole
// fix: `retreatCheck`'s existing `stat9<2` escape hatch (this file's own
// citation) was dead code until stat9 could actually move from repeated
// attrition.
//
// Formula (every constant raw-PE-verified, combat.md's own term table):
//   weightedAvg = round(0.20*stat11 + 0.15*stat10 + 0.25*stat8 +
//                        0.15*leaderBlend + 0.25*stat7)
//   attritionTerm = round((1.0 - men/origMen) * 25.0)   -- the load-bearing
//     term for issue #16: repeated casualties shrink `men` below `origMen`,
//     driving this term up and the final score down over time.
//   terrainMorale = TerrFxRow::morale (TERRFX.TXT col 16 "Morale") at the
//     unit's OWN hex -- already-ported gamedata (Stage 7 Wave 8 Task H),
//     read via the SAME terrainEffectSum walk moveCost/
//     applyRestDigInStatBuff already use.
//   historyTerm = round(historyStat * 0.2)
//   weaponTerm = weaponIntCol(unit, weapons, "Morale effect", 0) (RAW/UNSCALED)
//   result = clamp(1, 99, weightedAvg - attritionTerm + terrainMorale +
//                   historyTerm + weaponTerm)
// Written to `stat9`; also returned, so a caller/test can read the computed
// value without a second roster lookup.
//
// `weaponTerm` (Stage 8 W2-E, replaces the prior TODO/0 placeholder):
// WEAPON.TXT column 8 "Morale effect" (`iso/CWG2DATA/SPREAD/WEAPON.TXT:1`'s
// own header row), corpus range -4..+4 median 0 (common/obsolete infantry
// small arms -1..-4, e.g. the Farmer Musket's own -4; standard rifles 0;
// rare late-war upgrades +1..+4). `loader_ReadWeaponTable`'s (`00406960`)
// own case 7 writes this to the weapon record's `+0x64` (`param_1[0x19]`,
// `*4`); `combat_DrlRecomputeUnitMorale`'s (`00467860`) own read (NOT the
// SAME `+0x64` as the ROSTER's own `weaponId` field it dereferences to get
// there -- two different structs sharing a numeric coincidence, kept
// straight here on purpose) adds this raw int DIRECTLY into the final sum,
// no scale, no round, no gate. Ported via `weaponIntCol` (this file's own
// existing WEAPON.TXT-by-header-name reader, already used by every other
// weapon-table read in this file) rather than a hardcoded offset.
//
// `historyTerm` (Stage 9 Task 9, replaces the prior hardcoded-0/TODO):
// `BattleUnit::historyStat` (roster `unk_0xd4+4`) is written by
// `resolveAttack`'s own CR 0x18 site (that function's own citation has the
// full RE trail: the ONLY live dispatch, discriminant, clamp, and CR 0x19's
// confirmed-dead status); by `orders::commitManualRally`'s own 'Y'/'B' pair
// (`+= rollsUsed*4`, `input_ApplyRallyCommand`/`input_ApplyRallyFailCommand`'s
// shared effect, orders.md's own citation, Stage 10 Task 11); and, as of
// Stage 11 Task 4, by `resolveAttack`'s own `AttackOptions::charge` path
// (`+= opts.chargeRolls` on `units[0]`, `0044d2b0:29-30`'s own attack-command
// subtype-3/HTHCF writer -- the unit-zero pricing quirk lands here too, per
// that field's own citation). Those three writers are ported. Stage 14 T1
// found a fourth live writer that is NOT ported: `00467c80` -> `00467a60`,
// an org-blended credit called from every combat wrapper and from
// move/rest/dig-in/supply (combat.md "Stage 14 T1 pins"; follow-up issue).
//
// `origMen<=0` is a defensive fixture guard only (never happens for a real
// unit -- `origMen` is always > 0 in real data): the attrition ratio
// defaults to 1.0 (no attrition) rather than dividing by zero.
// `leaderBlend` (Stage 8 W2-D, replaces the prior health-based stand-in):
// `combat_DrlBuildLeaderInfluenceBlock` (`0044aed0`) builds a 40-dword
// (0xa0-byte) scratch copy of ONE `g_LeaderTable` record and returns three
// parallel output slots from it (`+0x68`/`+0x6c`/`+0x70`, each clamped to
// `[1,99]` by that function itself). Direct read of `0044aed0`'s own body
// (`re/export/decomp/0044aed0_combat_DrlBuildLeaderInfluenceBlock.c`):
// the function's FIRST step is a straight positional loop-copy of the
// unit's own leader record (indexed by roster `unk_0x4+0x6c`, i.e. absolute
// roster `+0x70` -- inside `re/types.h`'s still-unnamed `unk_0x4[0x88]`
// blob; this is the roster's OWN per-unit leader-index slot, the same value
// this port's `UnitRecord::leaderId`/`BattleUnit::leaderIdx` already carry,
// NOT the same offset as the leader RECORD's own internal `+0x6c` slot
// below -- combat.md's own prior draft conflated the two, corrected there)
// into that 40-dword scratch, so
// `+0x68`/`+0x6c`/`+0x70` (dword indices 26/27/28) land on whichever raw
// `.LDR` columns the loader placed there -- confirmed by
// `combat_DrlCalcAttackNumber` (`00464f70:29-31`) itself reading
// `combat_DrlBuildLeaderInfluenceBlock(unitIdx)+0x70` directly, matching
// `ldr.md`'s own triad columns 6/7/8 by position (fields 0-5 -- id, the two
// variable-length name/unitName strings, `u3`, `branchId`, `rankId` --
// occupy dwords 0-25 given the record's fixed 0xa0-byte size, landing the
// triad at exactly 26/27/28): `+0x68`->`u6` (field 6), `+0x6c`->`u7` (field
// 7), `+0x70`->`u8` (field 8). This resolves ldr.md's own "which of the
// three is which" ambiguity for STRUCTURAL slot assignment (which raw
// column feeds which +offset) even though the three columns' own semantic
// identity (influence vs. organization vs. loyalty) stays unpinned -- the
// slot mapping and the semantic naming are different questions, and only
// the first was needed to port this.
//
// PORTED (real data, not an approximation): this port's `leaderInfluenceValue`
// reads the unit's OWN leader's real `u6`/`u7`/`u8` (`LeaderState`, copied
// from `LeaderRecord` at `buildBattleState` time) for the `+0x68`/`+0x6c`/
// `+0x70` slots respectively -- `LeaderInfluenceSlot` selects which. `+0x6c`/
// `u7` has TWO live port-side consumers as of Stage 9 Task 10:
// `statDamageSuccessProbability`'s difficulty-2 arm (Stage 8 W3) and the
// rest/dig-in leader/strength cap (`orders::applyRestDigInCap`,
// `combat_DrlRestDigInLeaderStrengthCap`/`FUN_00466640` -- orders.cpp's own
// citation has the full disasm trail), its ORIGINAL, first-in-the-binary
// reader.
//
// NO-LEADER FALLBACK, framing correction (Stage 9 Task 10 spec review): the
// original's `0044aed0` itself CANNOT return a raw 0 for any of its three
// slots -- its own tail (this section's own citation above, decompile lines
// ~90-107) unconditionally clamps ALL THREE output dwords to `[1,99]`
// before returning, regardless of which `g_LeaderTable` record got copied.
// This port's `leaderInfluenceValue` returning `0.0` when `unit.leaderIdx <
// 0` is therefore a PORT-SIDE SIMPLIFICATION, not a model of any real
// original fallback -- and it is INERT for real corpus data: a
// load-time-leaderless unit is structurally unreachable in shipped data
// (corpus census: 0 of 15,943 units carry the `99999` "no leader"
// sentinel), and even a naive zero/default leader-index would resolve to
// `g_LeaderTable[0]`, a REAL leader record, in the original -- not an empty
// one. The one REACHABLE route to a genuine live `u7 == 0` in this port is
// `selectAndReplaceLeader`'s own Tier C mint (`combat.cpp`'s own citation
// there has the disclosure).
//
// APPROXIMATION (NOT ported, labeled rather than fabricated): `0044aed0`'s
// own SECOND step -- when the unit's roster `unk_0xc0` field (`re/types.h`'s
// `unk_0xc0[0x10]`, an unnamed 16-byte blob whose own "attached org id"
// semantics have never been RE'd or given a port-side field) names an
// attached org whose own `g_OrgTable+0x68`-indexed designated leader isn't
// `99999`, the WHOLE 40-dword block is overwritten with THAT leader's
// record instead of the unit's own -- and the THIRD step, an
// echelon-neighbor blend with one or two adjacent units' own leaders
// (gated on roster `unk_0xd4+8`/`+0xc` neighbor counts this port doesn't
// track, running average /2 for one neighbor, a rounded /4-weighted average
// for two). Porting either would mean inventing an unverified bridge from
// this port's own `orgNodeId`/org membership to the original's specific
// `unk_0xc0` runtime semantics, or a new echelon-adjacency hex scan (the
// brief's own `sumTroopsInHex`-shaped suggestion) neither of which this pass
// RE'd to the same address-level standard as the slot mapping above -- left
// as a disclosed gap, not silently dropped: a unit attached to an org with a
// notably better/worse designated leader, or fighting adjacent to a
// friendly unit with a very different leader, reads its OWN leader's
// unblended value here instead of the real blended one.
// Clamp asymmetry, NOTED NOT FIXED (Stage 9 Task 10 spec review): kMoraleBlend's
// own consumer (`refreshUnitMorale`) clamps this function's raw return to
// `[1,99]` at the CALL SITE before use. kSeverityBias's two consumers
// (`statDamageSuccessProbability`'s difficulty-2 arm; `applyRestDigInCap`)
// do NOT -- a raw `u7` (e.g. `0`, from a minted replacement leader --
// `combat.cpp`'s own `selectAndReplaceLeader` citation) flows through
// uncapped on both. In the ORIGINAL, this never matters: `u7`'s SOURCE
// (`0044aed0`) always pre-floors it to `[1,99]` before any reader sees it
// (this section's own citation above), so neither real consumer needed its
// own floor. This port's `u7` does NOT carry that same guarantee (a minted
// `LeaderState` can genuinely hold `u7 == 0`, this file's own
// `selectAndReplaceLeader` citation), so the two consumers here inherit a
// gap the original never had to close -- disclosed, not silently patched;
// whether to floor `leaderInfluenceValue` itself at the source (matching
// the original's own guarantee) or leave each consumer as-is is an open
// question for whoever picks up GH #27, not resolved here.
enum class LeaderInfluenceSlot {
    kMoraleBlend,   // +0x68 / u6 -- refreshUnitMorale's leaderBlend
    kSeverityBias,  // +0x6c / u7 -- statDamageSuccessProbability's difficulty-2 arm (via leaderU7For); applyRestDigInCap
    kBreakpoint,    // +0x70 / u8 -- calcAttackNumber's leaderStat, routCheck's breakPoint input
};
double leaderInfluenceValue(const BattleState& state, const BattleUnit& unit, LeaderInfluenceSlot slot);

// Small shared reader (Stage 8 W3; Stage 9 ledger 8+12 fold): `unit`'s own
// commanding leader's `LeaderState::u7` (roster.h's own `LeaderRecord::u7`
// citation -- `statDamageSuccessProbability`'s difficulty-2 arm is this
// field's SECOND live reader), 0 when `unit.leaderIdx` doesn't resolve to a
// real `state.leaders` slot. Thin `int` wrapper over `leaderInfluenceValue`'s
// `kSeverityBias` slot -- the bounds check itself now lives in exactly ONE
// place (`leaderInfluenceValue`'s own body), not duplicated here.
int leaderU7For(const BattleState& state, const BattleUnit& unit);

int refreshUnitMorale(BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
                      const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
                      const ScenarioMap& map);

// combat_DrlAttemptRally (`00463b40`): BOTH the automatic single-roll
// variant (`param_2 != 0`, re/annotations/functions.d/sweep.tsv's own
// citation -- `orders::sweepRoutedUnitsForRally` uses this, passing
// `roll=0`) AND, as of Stage 10 Task 11's fix round, the player-driven
// 5-attempt manual loop (`param_2 == 0`, GH issue #20/orders.md's own "1a.
// Manual Rally" pin -- `orders::rallyCost`/`orders::planManualRally` call
// this once per rung, `roll=1..5`). Success iff `calcAttackNumber(...) >
// threshold`, `threshold` from `FUN_00463a00`'s own class-keyed table
// (raw-PE-verified immediates): 0.95 for class 4/5/6 (HQ/Cavalry/Scout),
// 1.1 for the artillery family (7/8/9/10/11/12), 1.05 otherwise.
//
// `roll` (PORTED, Stage 10 T11 fix round -- previously a DISCLOSED GAP):
// objdump of the raw bytes at BOTH call shapes confirms `roll` is pushed as
// `calcAttackNumber`'s own `rallyRollBonus` (5th arg, `param_5`) AND that
// `param_4==7` (`indirectFire=true`) is forced at every one of these calls
// -- Ghidra's decompile drops these two arguments at every
// `combat_DrlCalcAttackNumber` call site in this function family (the same
// "dropped args" hazard flagged throughout), so this is Capstone/objdump
// raw-byte recovery, not a decompiled read:
//   - Manual loop (`00463bf9`-`0x463c3d`, `ebx` = roll, init 1, `<6` bound):
//     `463c0c: push ebx` / `463c12: push 0x7` / `463c14: push -0x1` /
//     `463c1d: push ecx(=unit's own hexId)` / `463c1e: push esi(=unit)` /
//     `463c1f: call 0x464f70` -- cdecl right-to-left, so the FIRST-pushed
//     `ebx` (roll) lands as the LAST parameter, `param_5`.
//   - Automatic single-roll branch (`param_2 != 0`, the code that falls
//     through when `cmp dword ptr [esp+0xdc],0` / `je 0x463bf9` does NOT
//     take the manual branch): `463b6d: push 0x0` / `463b72: push 0x7` /
//     `463b7c: push -0x1` / `463b85: push edx(=unit's own hexId)` /
//     `463b86: push esi(=unit)` / `463b87: call 0x464f70` -- the SAME shape,
//     with the roll slot pushed as a literal `0x0`. Confirms
//     `sweepRoutedUnitsForRally`'s own automatic attempt must pass `roll=0`
//     (contributing nothing extra to `friendlyCount`), not `roll=1`.
//   - Cost-ladder call (`combat_DrlCalcRallyCost`, `00463aa0`, orders.h's
//     own `rallyCost` citation) uses the IDENTICAL push shape with `edi`
//     (its own roll counter) in the `param_5` slot -- independently
//     confirms `rallyCost`'s ladder and this manual loop share one formula.
//
// `opponentIdx` (disclosed approximation, UNCHANGED by the roll/indirectFire
// port above): `00463b40`'s own call passes the unit's OWN index as
// `calcAttackNumber`'s `opponentIdx` (no live combat opponent exists for a
// routed unit rallying at half-start) -- `opponent.hexId == unit.hexId`
// makes the elevation term 0 by construction regardless of `indirectFire`,
// and `indirectFire=true` (forced by the raw bytes above, `param_4==7`)
// zeroes it a second, independent way -- belt and suspenders, not a
// contradiction. Terrain still reads the unit's own hex's Morale column
// (self-as-opponent), unchanged from the original disclosure.
bool attemptRally(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
                  const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
                  const ScenarioMap& map, int roll);

// FUN_00465100 (Stage 11 Task 3, orders.md "1b. Charge"): the Charge order's
// own readiness scalar -- `combat_DrlCheckAttackMoraleAffordable`'s
// (`00464a70`) `ready < threshold - 0.3` gate reads this BEFORE anything
// else runs (planCharge, orders.h). Raw disasm:
//   `util_HexIdToColRow(param_3, ...)` resolves `fromHexId` (param_3, the
//   ATTACK-FROM hex -- the same convention `calcAttackNumber`'s own new
//   `ownHexOverride` below now carries) and `util_HexIdToColRow(param_2,
//   ...)` resolves `targetHexId` (param_2); `uVar2 = target.+0x38 -
//   from.+0x38` -- the SAME `MapHex::elevGrid` field `calcAttackNumber`'s
//   own elevation term reads (combat.h's own citation just below has the
//   full trail), differenced TARGET minus FROM (the opposite direction of
//   `calcAttackNumber`'s own opponent-minus-own convention -- this formula
//   has no opponent, just a target hex and a from hex, so there is no
//   ambiguity to reconcile). `combat_DrlBuildLeaderInfluenceBlock(param_1)`
//   (the SAME leader-block builder `leaderInfluenceValue` already wraps) +
//   `0x6c` is the `u7`/`kSeverityBias` slot. The return is
//   `((stat7*4 + u7) * FriendlyScale - abs(elev)*elev) * FinalScale` --
//   `stat7` at `unk_0x4+0x70`, which (per this file's own repeated +0x4
//   roster translation, `retreatCheck`'s own citation) is ABSOLUTE roster
//   `+0x74` = `BattleUnit::stat7`, NOT a different stat. `abs(elev)*elev` is
//   the SAME signed-magnitude square `calcAttackNumber`'s own elevation term
//   uses (branchless-abs bit trick in the disasm), not a plain `abs`.
//   `FriendlyScale`/`FinalScale` are the SAME 0.2/0.02 constants
//   `calcAttackNumber` uses (this file's own citation there) -- shared, not
//   re-literaled. `unitTypes` is accepted for signature parity with every
//   other formula reader in this pair (`calcAttackNumber`/
//   `calcAttackNumberThresholds`) even though `FUN_00465100` itself never
//   joins UNITTYPE.TXT -- the class/formation threshold selection is a
//   SEPARATE step in `00464a70`, done by the caller (`orders::planCharge`),
//   not by this formula. An unresolvable hex (shouldn't happen for a live
//   battle hex) contributes elevation 0 for that side -- same "never invent
//   a value" convention every other hex reader in this file uses.
double chargeReadiness(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                       const SpreadTable& unitTypes, const ScenarioMap& map);

// combat_DrlCalcAttackNumber (`FUN_00464f70`): the "how hard is this unit
// being pressed" scalar `retreatCheck`'s own threshold compares against.
// `indirectFire` zeroes the elevation-delta term (the weapon's own
// "Indirect?" WEAPON.TXT column, per the pinned `param_4==7` gate's shape).
// `map`'s `MapHex::elevGrid` is now what that term actually reads (Stage 10
// Task 6, closes issue #23/#17) -- see the elevation-term paragraph below.
// `transFx`/`tileInfo`/`map` (Wave 3 fix, issue #23 terrain half): needed to
// resolve the terrain-penalty term below via the SAME `terrainEffectSum`
// walk `refreshUnitMorale`/`retreatCheck` already use -- every existing
// caller (`retreatCheck`, `predictBreakOutcome`, `--grind-unit`) already
// carries these three in scope, so this is a pure signature-widening, no
// new state.
//
// Terrain term (raw disasm `00464f70:16-28`, combat.md's own
// `combat_DrlCalcAttackNumber` formula pin; Wave 3 FIX ROUND, spec-review
// correction): `state_BuildTerrainEffects(unit, OPPONENT's hex)`'s `+0x38`
// field, SUBTRACTED before the final 0.02 scale -- **the OPPONENT's hex,
// NOT the unit's own**. `00464f70`'s own raw reads resolve `param_3` (the
// unit's own hex) into `local_14/local_8` and `param_2` (the opponent's hex)
// into `local_10/local_c`, then call `state_BuildTerrainEffects` with
// `local_10/local_c` -- the opponent's hex -- while the acting unit
// (`param_1`) still supplies the class/formation context. Both call sites
// (`00463f20:66-68` retreatCheck, `00464760:45-47` predictBreakOutcome) pass
// `(unitIdx, opponent's currentHex, unit's own currentHex, ...)` in that
// param order, independently confirming the convention. The elevation term
// just below correctly differences BOTH hexes (opponent's minus unit's
// own) -- this is a local-variable mixup isolated to the terrain term
// specifically in the ORIGINAL, not a call-site ambiguity, and the bytes
// are the behavior this port reproduces. DIFFERENT from
// `refreshUnitMorale`'s own terrain term, which resolves at the unit's OWN
// hex -- two distinct formulas, two distinct hexes, both cited, by
// design-or-bug in the original. `+0x38` is the SAME accumulator slot
// `combat_DrlRecomputeUnitMorale` (`refreshUnitMorale`) reads at that exact
// offset -- **`TerrFxRow::morale`, TERRFX.TXT column 16 "Morale"**
// (combat.md's own citation on `refreshUnitMorale`'s terrainMorale term) --
// already-ported gamedata, no new RE needed. Unresolved terrain contributes
// 0 (never invent a value, same convention as every other
// `terrainEffectSum` caller).
//
// Elevation term (Stage 10 Task 6, closes issue #23's elevation half and
// issue #17 -- `MapHex::elevGrid`, Task 1's static pin, IS the per-hex
// height source that was missing): raw disasm `00464f70:16-26`. `uVar3 =
// opponent.elevGrid - unit's-own.elevGrid` (`local_10/local_c` = opponent
// via `param_2`, `local_14/local_8` = the unit's own via `param_3` --
// SAME resolution the terrain term above uses, just the OTHER direction of
// subtraction), zeroed when `indirectFire` (`param_4==7`). THEN, only if
// the ACTING unit's own weapon (`param_1`, i.e. `unit`, NOT `opponent`) has
// WEAPON.TXT "Range" < 2 (this file's own `weaponIntCol` reader, same
// column every other Range read in this file uses): `uVar3 = abs(uVar3) *
// uVar3` -- a branchless-abs bit-trick (`(x ^ (x>>31)) - (x>>31)`)
// multiplied back by the UNABSOLUTE `uVar3`, i.e. `abs(x) * x`, a
// signed-magnitude SQUARE, NOT a plain `abs(x)` (a plain abs would erase
// the delta's sign, which the raw bytes visibly keep -- see the port's own
// mutation-tested unit tests). Weapon Range >= 2 skips this gate and
// subtracts the RAW signed delta unmodified. Either way the term is then
// SUBTRACTED in the same bracket as `terrainTerm` above, before the final
// 0.02 scale. An unresolvable hex (shouldn't happen for a live battle hex)
// contributes elevation 0 for that side -- same "never invent a value"
// convention as the terrain term.
//
// `rallyRollBonus` (PORTED, Stage 10 T11 fix round -- `attemptRally`'s own
// citation above has the full raw-byte recovery): `friendlyCount = unit's
// own stat9 + rallyRollBonus`, added BEFORE the `*4.0` scale -- raw disasm
// `00464f70`'s own `param_5`, pushed as the Rally ladders' own roll counter
// at every `combat_DrlCalcAttackNumber` call site inside
// `combat_DrlCalcRallyCost`/`combat_DrlAttemptRally` (`0` at the automatic
// single-roll site, `1..5` at the manual loop/cost-ladder sites) and as a
// literal `0` (`retreatCheck`/`predictBreakOutcome`'s own call sites,
// `00463f20:66`/`00464760:45`) everywhere else. Since
// `attackNumber(roll) = attackNumber(0) + roll * 4.0 * FriendlyScale(0.2) *
// FinalScale(0.02) = attackNumber(0) + roll * 0.016`, this is what actually
// makes the Rally ladders' later rolls more likely to clear the class
// threshold than the first -- the mechanic this term models. Defaults to 0
// so every pre-existing caller (`retreatCheck`, `predictBreakOutcome`, the
// direct-call combat_morale_test.cpp fixtures, `--grind-unit`) is
// byte-identical without updating a call site.
//
// `ownHexOverride` (Stage 11 Task 3, `orders::planCharge`'s own gate ladder
// `00464a70` citation): `param_3`, the elevation term's "ACTING unit's own
// hex" side, is NOT always the unit's LIVE `hexId` in the original -- the
// Charge affordability call (`00464a70:16,45`) passes the attack-FROM hex
// (the hex the move-and-attack orchestration will land the unit on BEFORE
// it fires, which a prospective plan evaluates before any move actually
// commits), not `g_UnitDataTable[unit].hexId`. `-1` (every pre-existing
// caller's default) means "use `unit.hexId`", byte-identical to the
// function's behavior before this parameter existed -- only `planCharge`
// passes a real override. Affects ONLY the elevation term's own-hex read
// (`ownHex` below); the terrain term still keys off `opponent.hexId`
// unconditionally, per that term's own citation above (a DIFFERENT hex read
// in the ORIGINAL, untouched by this parameter).
double calcAttackNumber(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                        const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                        const TileInfoTable& tileInfo, const ScenarioMap& map, bool indirectFire,
                        int rallyRollBonus = 0, int ownHexOverride = -1);
// 00464e50's own read: combat_DrlCalcAttackNumber(unit, targetHex, unit's hex, 4, 0) --
// the same formula as calcAttackNumber, keyed by a HEX (no opponent unit needed).
double calcAttackNumberAtHex(const BattleState& state, int unitIdx, int targetHexId, const SpreadTable& unitTypes,
                             const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                             const TileInfoTable& tileInfo, const ScenarioMap& map);

// The three numbers `retreatCheck`'s own attackNumber-vs-threshold band
// compares (00463f20:1-73's own class/opponent-keyed routMod/retreatMod
// selection, the supply<1 +0.05 bump, then calcAttackNumber itself) --
// split out of retreatCheck (Stage 8, main.cpp's own --grind-unit dev
// harness) so a caller that wants to WATCH this band across repeated
// attacks (the "how hard is this unit being pressed, and against what
// threshold" trajectory) doesn't have to re-derive the class-modifier table
// as a second copy; retreatCheck below now calls this and only adds its own
// ratio1/ratio2 well-supported gate on top of `attackNumber`/`routConstant`/
// `retreatConstant` -- byte-identical behavior, no duplicated logic. Does
// NOT reproduce retreatCheck's own leading `{stat7,stat9,stat8}<2` escape
// hatch (that's a full-outcome short-circuit, not part of the threshold
// band itself) -- callers that need the escape hatch's own kRout verdict
// still call retreatCheck, not this.
struct AttackNumberThresholds {
    double attackNumber = 0.0;
    double routConstant = 0.0;
    double retreatConstant = 0.0;
};
AttackNumberThresholds calcAttackNumberThresholds(const BattleState& state, int unitIdx, int opponentIdx,
                                                  const SpreadTable& unitTypes, const SpreadTable& weapons,
                                                  const TerrFxTable& terrFx, const TransFxTable& transFx,
                                                  const TileInfoTable& tileInfo, const ScenarioMap& map);

// Outcomes shared by the live rout, retreat and destruction functions (combat.md).
enum class MoraleOutcome { kStandFast = 0, kRetreat = 1, kRout = 2 };

// combat_DrlSumTroopsInHex (`004694d0`): the sum of `organizationStrength`
// (this port's own `combat_DrlEffectiveStrength`) over every unit occupying
// `hexId` -- the "how much org-strength/support does this hex have" scalar
// both `retreatCheck`'s own org/strength ratio gate and `routCheck`'s own
// overwhelming-force ratio gate divide by (Stage 8 W1-A gaps 2/3).
int sumTroopsInHex(const BattleState& state, int hexId);

// combat_DrlRoutCheck (`00463df0`): the simpler pre-check, a pure integer/
// threshold gate (no float formula of its own beyond one ratio compare).
MoraleOutcome routCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes);

// combat_DrlRetreatCheck (`00463f20`): the fuller class-keyed rout/retreat
// bias check against calcAttackNumber's own threshold, plus directed
// firepower and strength support ratios below retreatConstant. When both
// are no greater than their caps (0.5/0.75), the unit stands fast; either
// ratio exceeding its cap allows the threshold band to retreat or rout it.
// Needs `transFx`/`tileInfo`/`map` (new params, W1-A) to
// compute the ratio gates' own `firePowerDeterministic` term. Class-number
// legend per combat.md's own corpus-verified table (1=Infantry 2=Engineer
// 3=Specialist 4=HQ 5=Cavalry 6=Scout 7=Artillery 9/10=Heavy Artillery/
// Mortar).
MoraleOutcome retreatCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                           const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState = false);

// combat_DrlPredictBreakOutcome (`00464760`, combat.md's own W1-B fix-round
// full unpack -- raw-disasm byte-verified end to end after an earlier pass's
// polarity worry, cross-validated structurally against `retreatCheck`'s own
// already-proven shape). A cheap, escalate-only sibling of `retreatCheck`,
// called from the kMelee/kRearAttack wrappers ONLY (`0048aba0`/`0048c510` --
// confirmed absent from `0048dee0`/`0048e740` by grep over the whole
// decompiled corpus) to feed a scratch outcome-class slot that
// `comboMoraleAndVp` reads for the ATTACKER's own input -- this predictor's
// result is AGGREGATE-INPUT ONLY, never persisted to the roster's own
// `+0xac` field (that write only ever happens for the literal value `2`,
// from a DIFFERENT, unrelated call site -- see combat.md's own corrected
// persistence note) and never touches `AttackResult::attackerOutcomeKind`
// (which correctly stays kNone for a real melee attacker -- Stage 7's own
// pin that the original never routs one for real).
//
// Algorithm (attacker plays the "unit being evaluated" role, defender the
// "opponent" role -- opposite of retreatCheck's own unitIdx/opponentIdx
// framing, since this predicts the ATTACKER's own risk from initiating the
// attack): attacker.stat7/8/9 < 2 (any) -> kRout immediately (the SAME
// escape hatch retreatCheck's own unit-side check uses, applied here to the
// attacker). Two raw-immediate constant pairs (compiled directly into the
// function, not `.rdata` reads -- confirmed via the literal `mov`
// instructions' own hex operands): routConstant/retreatConstant default to
// 0.9/1.2, OVERRIDDEN to 0.1/0.2 when defender.class==3 (Specialist) AND
// the defender's hex holds exactly one occupant AND attacker.class is NOT
// IN {2 (Engineer), 3 (Specialist), 4 (HQ), 6 (Scout)}. attackNumber =
// calcAttackNumber(attacker, defender, ..., indirectFire=false) (param_4=4
// at the real call site vs retreatCheck's own param_4=3 -- see the
// calcAttackNumber citation for the live terrain/elevation terms).
// attackNumber >= retreatConstant -> kStandFast. Otherwise, the two ratios
// use the original directed operands: mode-0 firepower from
// each defender-hex occupant against the attacker, rounded and capped per
// occupant, over the attacker's mode-1 firepower against the primary
// defender; and defender-hex organization strength over attacker strength.
// Both must be at or below 0.5/0.75 respectively, with unordered 0/0
// admitted by the original x87 comparison. An under-threshold attack number
// then stands fast; otherwise the existing rout/retreat band applies.
//
// ATTACKER CASUALTY-TIMING NOTE (non-blocking; distinct from the
// calcAttackNumber stat9-refresh timing note at combat.md:3480-3511): the
// port's predictBreakOutcome always evaluates a PRE-return-fire-casualty
// attacker, while the original 0048aba0's own first call site can already
// be post-return-fire in some rounds -- inherited from the port's
// forward-then-return-fire round ordering (an earlier stage's choice), not
// introduced by this function. See combat.md's FUN_00464760/
// predictBreakOutcome section for the fuller derivation.
MoraleOutcome predictBreakOutcome(const BattleState& state, int attackerIdx, int defenderIdx,
                                  const SpreadTable& unitTypes, const SpreadTable& weapons,
                                  const TerrFxTable& terrFx, const TransFxTable& transFx,
                                  const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState = false);

// combat_DrlFindRetreatHexSearch (`0048a490`, resolved by combat.md's Task
// 9b follow-up pass). Candidate terrain admission goes through retreatAdmits
// (movement.h: the Flee rule of 00415680, flag 1; #37). A small flood-fill for a legal retreat hex -- the 5
// hex directions other than the one facing `awayFromHex`, first legal hex
// wins immediately (an EMPTY hex or a Stack-COMPATIBLE friendly-occupied hex
// -- see the RESOLVED note below, they are admitted at the same priority),
// a friendly hex that fails that admission (cap-2 full, or same-Stack
// incompatible) is a fallback root for one more ring's search (up to a
// 10-ring budget). The search itself is the port's own (kept by Stage 14
// spec Lane A): `hexNeighbors`' order re-sorted farthest-from-`awayFromHex`
// first (Stage 6 playtest bug 11), skipping the direction facing it on ring
// 0. It is not the original's five-direction recursive search (budget 10,
// fallback only through a hex holding exactly one friendly occupant); that
// difference is a Stage 14 close-out follow-up issue (combat.md "Stage 14
// close-out"). nullopt = no legal hex found within budget (trapped).
//
// RESOLVED (issue #9, Stage 8 Task 4 -- was "KNOWN DISCREPANCY, NOT FIXED
// THIS TASK", Stage 7 Wave 5 Task S): that task's own raw-disassembly read
// of `FUN_0048a490` (re/export/decomp/0048a490_combat_DrlFindRetreatHex
// Search.c) found the ORIGINAL calling `FUN_004dca30` (movement.h's own
// stack-pair gate, `re/export/decomp/004dca30_FUN_004dca30.c`) on EVERY
// candidate hex uniformly, empty or occupied, and returning that hex
// IMMEDIATELY the moment the gate passes -- i.e. the original CAN retreat a
// unit directly onto a Stack-COMPATIBLE friendly hex (e.g. infantry
// retreating onto a hex already holding artillery), not only an empty one;
// the occupancy==1-same-side check further down in `FUN_0048a490`'s body
// only fires as a FALLBACK when the gate already refused, queuing that hex
// as a deeper-ring search root instead. This port's `findRetreatHex` below
// now admits `occ.size()==1 && side==unit.side &&
// stackPairAllowed(unitStackOf(mover), unitStackOf(occupant))` at the same
// priority as an empty hex (combat.md's Stage 8 Task 4 note has the full
// citation, including confirmation there is no separate empty-first
// preference -- direction/away-distance order is the only tie-break).
std::optional<int> findRetreatHex(const BattleState& state, int unitIdx, int awayFromHex,
                                  const SpreadTable& unitTypes, const ScenarioMap& map,
                                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx);

// combat_DrlResolveRetreatOrDestroy (`00498be0`, RESOLVED in combat.md's
// Task 9b follow-up pass): consumes routCheck/retreatCheck's own tri-state
// result. kStandFast is a no-op (should not be called with it; callers only
// invoke this on a nonzero outcome, matching every live wrapper's own gate).
// kRetreat: pays a supply cost (combat_DrlUpdateSupplyPools, this port's own
// simplified flat-cost reading -- the pinned retreat-count-keyed cap isn't
// individually walked, bounded), clears the unit's `attackedFromDir` log
// ("retreating resets facing history"), and moves it via findRetreatHex; a
// "trapped" outcome (no legal hex, or the only candidate is the unit's own
// current hex) escalates to destruction just like kRout. kRout / trapped:
// the unit's remaining strength is tallied into `state.losses.eliminated`
// (combat.md's set-3, the live replacement for the WHOLE dead surrender/
// desertion CR family per Task 9b's own confirmation) and the unit is
// removed from the board. The destroyed-vs-surrendered presentation selector
// is RESOLVED (00498be0's adjacency test 004748a0; battle_screen.cpp's
// trapped-notice block shows the surrender text from this result's
// `destroyed` flag plus attacker adjacency). This rules layer tallies both
// into state.losses.eliminated (Task 9's own dead-pipeline set 3, reused as
// the LIVE elimination tally per the "one bucket catches both" framing).
struct RetreatResolution {
    bool retreated = false;
    bool destroyed = false;
    // The hex the unit actually moved to, whenever `retreated` is true (a
    // legal hex existed, whether the underlying MoraleOutcome was kRetreat
    // OR kRout-with-a-legal-hex -- resolveRetreatOrDestroy moves the unit
    // either way, this file's own citation on the kRout branch). -1 when
    // `retreated` is false (trapped/destroyed, or the unit stood fast).
    // Stage 7 Task 9: the video-clip presentation layer needs this hex's own
    // terrain for the Retreat clip (av.md: "0048be0's retreat clip uses...
    // the freshly-computed retreat hex", as opposed to Rout/Surrender/
    // Destroy, which use the unit's STATIC pre-combat hex instead).
    int destinationHexId = -1;
};
RetreatResolution resolveRetreatOrDestroy(BattleState& state, int unitIdx, int attackFromHex,
                                          MoraleOutcome outcome, const SpreadTable& unitTypes,
                                          const ScenarioMap& map, const TileInfoTable& tileInfo,
                                          const TerrFxTable& terrFx, const TransFxTable& transFx);

// The full routCheck -> retreatCheck -> resolveRetreatOrDestroy -> outcome-
// kind orchestration, shared by resolveAttack's defender-side per-defender
// loop and its attacker-side kRangedMutual mirror (Stage 7 Quality fold
// ledger item 1 -- the two call sites were a near-verbatim ~15-line dup).
// `unitIdx` is the unit whose morale is being checked, `opponentIdx` the
// unit it's checking morale AGAINST (routCheck/retreatCheck's own
// `opponentIdx` param), `awayFromHex` the hex a legal retreat flees (the
// opponent's own hex at the moment of the check -- resolveRetreatOrDestroy's
// own `attackFromHex` param). kRetreat/kRout mirror the tri-state
// MoraleOutcome the checks return; a legal-hex kRout still MOVES the unit
// (resolveRetreatOrDestroy's own reading) but is a DIFFERENT VIDEO.TXT
// action than kRetreat (av.md: action 3 Rout vs action 2 Retreat) -- kept
// distinct via the tri-state `outcome` this function computes internally.
// Safe to call unconditionally (never needs an `outcome != kStandFast`
// guard at the call site): resolveRetreatOrDestroy's own kStandFast branch
// is a no-op return, so kind stays kNone and retreatHexId stays -1.
struct MoraleOutcomeResult {
    CombatOutcomeKind kind = CombatOutcomeKind::kNone;
    int retreatHexId = -1;
    // The raw RetreatResolution, exposed so callers that also track the
    // coarser retreated/destroyed booleans (AttackResult::defenderRetreated/
    // defenderDestroyed) don't need a second resolveRetreatOrDestroy call.
    RetreatResolution retreat;
};
MoraleOutcomeResult resolveMoraleOutcome(BattleState& state, int unitIdx, int opponentIdx, int awayFromHex,
                                         const SpreadTable& unitTypes, const SpreadTable& weapons,
                                         const TerrFxTable& terrFx, const TransFxTable& transFx,
                                         const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState = false);

// Top-level: resolves ONE full attack order against every occupant of
// `targetHexId` (combat.md's "Live per-attack call sequence", steps 1-6).
// Order: (1) rear-attack determination; (2) for EACH defender occupying the
// hex, in `state.unitsAt` order: firepower total -> severity -> apply
// casualties (+ conditional leader roll) -> rout/retreat check -> resolve;
// (3) a RETURN-FIRE round (the defender(s) firing back at the attacker) --
// gated on the attacker's own weapon Range column != 1 (this port's own
// reading of the brief's "return-fire round applies to 0048aba0/e740/c510"
// pin, i.e. every wrapper EXCEPT the medium-range one, 0048dee0) AND on the
// FIRST defender being within its OWN weapon reach of the attacker's hex
// (Stage 6 Task 15 Batch C3: melee keeps mutual fire, out-of-reach artillery
// duels stay one-sided -- a behavioral range-reach gate, NOT the full
// WEAPON.TXT range-accuracy array, which stays unported) -- using
// the FIRST defender's own stats as the "shooter" role, and passing
// rearAttack=false (rear-attack is a FORWARD-round-only mechanic -- Stage 6
// Task 15 F2 raw-disasm of all three return-fire wrappers, combat.md backlog
// item 8: the original neither recomputes nor reuses the rear flag on the
// return-fire round). Sets
// `BattleUnit::fired`/`movedThisHalf` on the attacker on success (orders.md/
// gameplay.md's own "fired flag blocks re-attack"/"attack also counts as
// this half's action" pins) and clears `undo` (gameplay.md §5: "attacks
// cannot be undone" -- Task 9's own dyntrace-confirmed
// `input_BuildAttackCommand` non-undoable stamp). Legality (canAttackHex) is
// checked first; a rejection leaves `state` untouched.
struct AttackResult {
    bool ok = false;
    std::string reason;
    // Echo of canAttackHex's own OrderResult::beepOnly (Wave 5 Task U) --
    // only meaningful when `ok==false`; see that field's own citation for
    // the modal-vs-beep trail. Defaults false (unchanged for every
    // pre-existing rejection reason).
    bool beepOnly = false;
    bool rearAttack = false;
    // "Firepower" row (two-column modal): each side's OWN fire-estimate
    // (fireEstimateForOwnUnit) delta across the attack -- snapshotted before
    // any casualties and again after all of them, after-minus-before. This is
    // the DOCUMENTED Task 3/10 HYPOTHESIS for what the modal's Firepower row
    // shows (combat.md's own caveat: oracle-plausible -- small per-side values
    // matching the owner's -1/-3 capture -- but NOT instruction-confirmed as
    // the modal's real source). Replaces the prior `firePower` field, which
    // printed attackFirePowerTotal's CLAMPED internal TOTAL (0x26ac saturating
    // for big units) -- an internal per-hit total, never a per-side delta
    // (Stage 6 playtest bug: the modal was showing that raw saturated number).
    int attackerFirePowerDelta = 0;
    int defenderFirePowerDelta = 0;
    int defenderCasualties = 0;  // "Casualties" row -- defender's own role total this attack
    int attackerCasualties = 0;  // return-fire role total (0 when no return-fire round ran)
    // count of leader-casualty rolls that landed at all, INCLUDING the 61-100
    // "no effect, no notice" band (combat.md's leader-replacement section) --
    // NOT a display source: the oracle's "Leaders Killed" row tracks REPLACEMENTS
    // (leadersReplaced below), not every landed roll -- using this field for a
    // UI count was owner bug #5 (Wave 3 fix, battle_screen.cpp's own citation).
    int leadersCasualty = 0;
    int leadersReplaced = 0;     // Commit C: count of those that also forced/triggered a replacement
    // Pass-4 item 4: which SIDE's leader was replaced this attack, so the battle
    // screen can queue the correct oracle modal. The wording is side-specific:
    // the DEFENDER's leader (forward round) uses string_1 entry 14 ("The
    // defending general received mortal wound, and has been replaced by his
    // second-in-command.") and the ATTACKER's (return-fire round) entry 15 ("The
    // attacking general fell to a lucky shot, and was replaced by his aide.") --
    // gameplay.md §2's own leader-casualty capture. Kept separate from
    // leadersReplaced (a combined count) precisely because the two rounds pick
    // different strings; a mere wound with NO replacement (health band 61-100,
    // combat.md's "no effect, no notice") leaves both false.
    bool defenderLeaderReplaced = false;
    bool attackerLeaderReplaced = false;
    bool defenderRetreated = false;
    bool defenderDestroyed = false;
    // Stage 7 Task 9: presentation facts for rules/presentation.h's
    // buildCombatPresentation -- everything it needs that combat already
    // knows, so the battle screen bridge (Task 9's own shell piece) never
    // has to re-derive dispatch/outcome from scratch. Populated only when
    // `ok==true` (an unresolved/rejected attack has no presentation to
    // build); every field below stays at its default on the rejection path.
    //
    // `dispatch`: which of the four live do_the_combat wrappers this attack
    // maps to (presentation.h's own CombatDispatch, av.md's per-wrapper
    // table) -- derived from the attacker's weapon Range column (the SAME
    // named column canAttackHex/attackFirePowerTotal already read) plus
    // `rearAttack` above: Range<=0 (melee) + !rearAttack -> kMelee; Range<=0
    // + rearAttack -> kRearAttack; Range==1 -> kShortNoReturn; Range>1 ->
    // kRangedMutual.
    CombatDispatch dispatch = CombatDispatch::kMelee;
    // Echo of the resolveAttack call's own attackerIdx, and the PRIMARY
    // defender (defenders[0] -- the SAME single-defender convention
    // attackerFirePowerDelta/defenderFirePowerDelta and the return-fire
    // round's own shooter choice already use, combat.cpp's own citations).
    // -1 when no defender existed: on the ok==true path only an indirect
    // order whose final hex is empty (Stage 14 #10, P-4: 0048e740 with zero
    // defenders); every other attack's target is enemy-occupied
    // (canAttackHex), or friendly-occupied after an indirect scatter
    // (friendlyFire). Lets a caller (the video-clip bridge) re-index into
    // BattleState AFTER resolveAttack returns for unit-type/side lookups --
    // state.units is never erased (a destroyed unit keeps men==0 in place,
    // combat_invariants.h's own A1a/A5 citation), so these indices stay
    // valid post-resolution even through a retreat or a destroy.
    int attackerIdx = -1;
    int defenderIdx = -1;
    // The attacker's and PRIMARY defender's own hex at the START of this
    // attack resolution, before any Charge/retreat notionally moves either
    // unit (av.md's "e74"/"e70" notation) -- snapshotted up front since a
    // retreat/destroy mutates hexId (retreat) or removes hex occupancy
    // (destroy) by the time this result is read. Rout/Surrender/Destroy
    // clips use this STATIC pre-combat hex (av.md: "0048be0's retreat clip
    // uses... the STATIC pre-combat hex e70"); only the Retreat clip itself
    // uses the freshly-computed destination (defenderRetreatHexId, below).
    int attackerHexIdAtStart = -1;
    int defenderHexIdAtStart = -1;
    // The primary defender's own post-combat resolution outcome, in
    // presentation.h's own CombatOutcomeKind domain (kNone/kRout/kRetreat/
    // kSurrenderDestroy) -- a finer-grained sibling of defenderRetreated/
    // defenderDestroyed above (which those two booleans intentionally don't
    // distinguish: "retreated" covers BOTH a kRetreat outcome and a
    // kRout-with-a-legal-hex outcome, matching resolveRetreatOrDestroy's own
    // reading that a legal-hex rout still moves the unit). The video clip
    // table needs the finer distinction (Rout and Retreat are DIFFERENT
    // VIDEO.TXT actions, 3 vs 2) -- this field carries it without changing
    // defenderRetreated/defenderDestroyed's existing (modal-text-facing)
    // semantics. kSurrenderDestroy covers BOTH destroy paths this port has
    // (casualties alone zeroing the defender's men, and resolveRetreatOrDestroy's
    // own trapped/no-legal-hex branch) -- av.md's clip table queues the same
    // Surrender+DestroyEnemyUnit pair either way, so the two paths are
    // presentation-equivalent even though this port reaches them differently.
    CombatOutcomeKind defenderOutcomeKind = CombatOutcomeKind::kNone;
    // Only meaningful when defenderOutcomeKind==kRetreat: the hex the
    // defender actually retreated to (RetreatResolution::destinationHexId's
    // own echo). -1 otherwise.
    int defenderRetreatHexId = -1;
    // Stage 8 (owner report fix round, review narrowing): distinguishes
    // defenderOutcomeKind==kSurrenderDestroy's TWO origins -- true only when
    // it came from resolveMoraleOutcome's own resolveRetreatOrDestroy call
    // (RetreatResolution::destroyed, the morale-broke-then-trapped branch,
    // combat_DrlResolveRetreatOrDestroy/00498be0), false when it came from
    // the men<=0 short-circuit just above (casualties alone zeroing the
    // defender, no morale check ever ran). combat_DrlApplyCasualtySeverity
    // (00462a60, read directly this pass) only decrements strength/tallies
    // casualties -- no modal, no board removal -- so there is no RE evidence
    // the original announces THAT case; only the trapped-retreat case is
    // proven to show a modal (battle_screen.cpp's own citation). Kept
    // separate from defenderOutcomeKind rather than overloading it, since
    // the video-clip queue's own existing "presentation-equivalent either
    // way" reading (this struct's defenderOutcomeKind citation, above)
    // stays correct and unchanged for clips -- only the NEW notice cares
    // about this finer distinction.
    bool defenderTrappedDestroyed = false;
    // The ATTACKER's own post-combat outcome. Stage 7 Task 9 FIX ROUND
    // (spec-review correction -- the original Task 9 pass claimed no live
    // attacker-side morale/retreat mechanic exists anywhere; that claim was
    // WRONG, caught by reviewer disasm and independently re-verified against
    // the decompiled bodies of all four do_the_combat wrappers this pass):
    // `0048e740` (the ranged/artillery-mutual wrapper -- this port's own
    // kRangedMutual dispatch, keyed off the SAME attacker-weapon-Range>1
    // column) uniquely carries a SECOND rout/retreat check, run against the
    // ATTACKER, that the other three wrappers structurally do not have (their
    // own `combat_DrlRoutCheck`/`RetreatCheck` calls only ever take the
    // DEFENDER as the unit being checked, attacker as the opponent arg --
    // grepped all three decompiled bodies, zero counter-examples). In
    // `0048e740`: after the defender's own rout/retreat resolves (this port's
    // own per-defender loop, unchanged), a SECOND check runs against the
    // attacker, gated on the PRIMARY DEFENDER's own weapon Range column being
    // >1 AND that defender's own outcome having resolved to "still standing"
    // (kNone) -- i.e. an artillery duel where the defending battery held its
    // ground also risks breaking the attacking one. Matches av.md's own
    // VIDEO.TXT legend comment ("Arty Duel = attacker fires, defender eats a
    // shell, then defender fires..., then original attacker eats a shell") --
    // that comment already hinted the duel narrative reaches the attacker's
    // own fate, not just its casualties. Resolved via the SAME routCheck/
    // retreatCheck/resolveRetreatOrDestroy pipeline the defender loop uses
    // (DRY reuse -- `combat_DrlResolveRetreatOrDestroy`/00498be0's own
    // formula family is what this port already ports; the original's own
    // attacker-side resolver is the sibling `FUN_00498990`, structurally
    // similar but not byte-identical to 00498be0's own retreat-hex search --
    // reusing the port's existing resolveRetreatOrDestroy for both sides is a
    // documented, bounded simplification, not a fabrication: see
    // combat.cpp's own citation at the call site). So this field CAN be
    // kRout/kRetreat now (previously claimed impossible), on top of the
    // existing kNone/kSurrenderDestroy paths.
    CombatOutcomeKind attackerOutcomeKind = CombatOutcomeKind::kNone;
    // Only meaningful when attackerOutcomeKind==kRetreat: the hex the
    // attacker actually retreated to (RetreatResolution::destinationHexId's
    // own echo, symmetric with defenderRetreatHexId). -1 otherwise.
    int attackerRetreatHexId = -1;
    // Symmetric with defenderTrappedDestroyed above, for the attacker's own
    // kSurrenderDestroy (either the return-fire round's men<=0 short-circuit,
    // or kRangedMutual's second morale check reaching resolveRetreatOrDestroy's
    // trapped branch) -- same distinction, same rationale.
    bool attackerTrappedDestroyed = false;
    // "Supply" row -- the dead pipeline's own CR 0xd (`unit.supply -= 1`)
    // ported literally onto the attacker (Task 9b's own live-family note:
    // `combat_DrlUpdateSupplyPools` is called from `combat_DrlApplyCasualty
    // Severity` but its own `param_6`-keyed internals were never opened,
    // combat.md's "Open/bounded items" #4) -- this port applies the ONE
    // piece that IS pinned (a flat per-attack ammo consumption) rather than
    // guess the unopened cases 1/2/3. Always 1 when the attack resolves
    // (`ok==true`), 0 otherwise.
    int supplyCost = 0;
    // "Morale/VPs" row -- SUPERSEDED (Stage 8 W1-B, 2026-07-26): the prior
    // note here ("no live VP-accumulator write path has actually been found
    // reachable from a real attack") was correct about the function it was
    // looking at (CR `0x1a`'s own `FUN_0046a660`, confirmed dead) but
    // incomplete -- a DIFFERENT function, `combat_DrlAccumulateComboMoraleAndVp`
    // (`FUN_00462190`), is called UNCONDITIONALLY by all four `do_the_combat`
    // wrappers (no CR-dispatch gate at all) and IS the modal's real source
    // (`FUN_00429a10` reads `g_AttackerGlobalMoraleChange`/
    // `g_DefenderGlobalMoraleChange` directly). See `comboMoraleAndVp`'s own
    // citation, above, for the full term table and the DIVERGENCE CHECK
    // against the port's existing VP accounting (verdict: not a
    // double-count -- CONFIRMED, Stage 10 Task 8 now ports the VP-side
    // writes too, applied at the same call site into `BattleState::
    // vpAccrued`/`vpHexValue`/`moralePool`; `comboMoraleAndVp`'s own citation
    // has the full pin). Split into
    // per-side fields (mirrors `attackerFirePowerDelta`/`defenderFirePowerDelta`)
    // now that the source is known to be per-side, not one shared scalar --
    // NOT a zero-sum pair (`comboMoraleAndVp`'s own citation has the
    // corrected cross-term derivation); both can land positive at once.
    int attackerMoraleChange = 0;
    int defenderMoraleChange = 0;
    // Stage 11 Task 4: echo of `AttackOptions::charge`, but only ever true
    // when the charge actually applied its own debit -- a ranged/short
    // dispatch clears the flag at wrapper entry (`0048e740:38-39`/
    // `0048dee0:34-35`, `AttackOptions::charge`'s own citation), so a
    // charge requested against a Range>1/Range==1 attacker leaves this
    // false with no side effects, matching the original's own unconditional
    // zero. `chargeCost` is the POSITIVE magnitude debited from
    // `moralePool[attacker.side]` this attack (`units[0].men * rolls / 5`,
    // truncating -- the same unit-zero pricing quirk `orders::planCharge`'s
    // own citation documents; the pool write itself is the NEGATIVE
    // `units[0].men * rolls / -5`, `0044d2b0:24-27`) -- 0 when `charged` is
    // false.
    bool charged = false;
    int chargeCost = 0;
    // Stage 14 #10: echo of AttackOptions::indirect when an IndirectShot drove
    // this resolution (set only on the ok==true path).
    std::optional<IndirectShot> indirect;
    bool friendlyFire = false;  // DAT_004f9ef8: final hex's first occupant is the attacker's side
};
// `opts.choice` (Wave 5 Task M): the combat-choice modal's answer, when
// stackChoiceRequired flagged one is needed -- kNone otherwise (every
// pre-existing call site). A trigger firing (Arm A's Range>=2/2-defenders
// gate inside the per-defender loop below, or Arm B's class==3/2-defenders
// collapse) with `choice==kNone` is NOT a rejection -- it collapses to the
// SAME "stays 1" default a real modal's own unclicked rest state produces
// (StackTargetChoice's own citation): kBothUnits for Arm A, kJustCombat for
// Arm B. A real UI caller should always resolve a concrete choice via
// stackChoiceRequired + its own modal before calling this for a HUMAN
// attacker; the AI driver passes its pinned constant explicitly instead of
// relying on the kNone fallback (clarity/testability, even though the
// fallback would produce the identical value) -- see ai_turn_driver.cpp's
// own citation.
// `opts.difficulty`/`opts.timeOfDayBonus` (Stage 8 W3, folded into
// `AttackOptions` Stage 11 Task 4 -- see that struct's own citation): thread
// straight through to the new per-attack org/health decrement package's own
// `statDamageSuccessProbability`/`applyTerrainStatDamage`/
// `applyHotLeadStatDamage` calls below, AND (via this function's own internal
// `prepareAttackFormation` call) the melee-reform formation-fatigue
// decrement. Matches `RestDigInStatParams`'s own established convention
// (orders.h) of a caller-supplied difficulty/day-phase pair rather than
// resolveAttack reaching into `Prefs`/`GameDataPaths` itself. WIRED (Stage 9
// Task 11): `BattleScreenInput::finalizeAttack` -- the one shell call site,
// covering every human/AI attack path via `issueAttackOrder`/`devIssueAttack`
// -- now threads the real `Prefs::difficulty` + turn-schedule day-phase
// boost through (setPaths/setPrefs's own citation); the dev grind harness
// (`shell/attack_grind.cpp`) deliberately keeps the literal-0 defaults --
// a fixed-condition test tool, not a real player-facing surface.
//
// `AttackOptions` (Stage 11 Task 4, folds the prior three trailing
// parameters -- `choice`/`difficulty`/`timeOfDayBonus`, each kept as a
// same-named field so every existing reader of those locals inside
// resolveAttack's own body needed no rename, just an `opts.` prefix -- plus
// the new `charge`/`chargeRolls` pair): C++17 has no designated
// initializers, so a caller builds this with named-field assignment (a
// default-constructed `AttackOptions` then per-field `=`) rather than
// aggregate-initializer syntax; every pre-existing call site keeps compiling
// unchanged via the trailing default `= {}`.
//
// `charge`/`chargeRolls`: the melee/rear-attack Charge option (`orders.md`
// "1b. Charge (Stage 11 Task 2 pin)", `orders::planCharge`'s own citation
// has the full gate ladder a caller runs BEFORE setting these -- resolveAttack
// itself only applies the option's OWN effects once the attack is otherwise
// legal, it does not re-run the affordability/readiness gates). `charge`
// mirrors `input_HandleAttackClick`'s own `DAT_004f4924` toggle
// (`00416c10:186-213`, orders.md's own citation); `chargeRolls` is
// `ChargePlan::rollsUsed` (`payload[8]` in the original's own attack
// command, `0044d2b0:24-27`/`0044d2b0:29-30`) -- the roll count the
// affordability ladder cleared on, used here for BOTH the pool debit's own
// multiplier and the historyStat credit. Applies when `charge` is true AND
// the dispatch resolves to melee OR rear-attack (`0048aba0`'s own domain --
// it forwards a rear attack to `0048c510` with `param_4` still intact,
// combat.cpp's own charge-debit citation has the trail) -- a Range>1/
// Range==1 attacker zeroes the option at wrapper entry in the original
// (`0048e740:38-39`/`0048dee0:34-35`) and this port matches that: no debit,
// no historyStat credit, `AttackResult::charged` stays false. See this
// file's own `secondExchangeFires`/supply-gate/debit call sites for the
// exact placement of each of the option's three effects (the two-supply
// gate, the pool debit + historyStat credit, and the melee/rear-attack
// "defender still standing" second-exchange skip).
//
// `kChargeSupplyMinimum` (Stage 11 Task 4 quality round -- DRY fold): the
// same `2` both `resolveAttack`'s own two-supply gate and
// `orders::planCharge`'s own `kNotEnoughSupply` gate compare `supply`
// against -- a SHARED CONSTANT, not a shared predicate (the two gates have
// different shapes: `planCharge`'s own ladder evaluates it unconditionally
// after affordability regardless of dispatch, `resolveAttack`'s own copy is
// additionally keyed on the attacker's weapon Range<=1).
inline constexpr int kChargeSupplyMinimum = 2;

struct AttackOptions {
    StackTargetChoice choice = StackTargetChoice::kNone;
    int difficulty = 0;
    int timeOfDayBonus = 0;
    bool charge = false;
    int chargeRolls = 0;
    // The Line of Fire preference, forwarded to attackEligibilityFrom (code
    // 0xc). Rules default off; the shell passes prefs.lineOfFire.
    bool lineOfFire = false;
    // Stage 14 #10: the caller's already-rolled indirect order (rollIndirectShot).
    // `aimedHexId` must equal resolveAttack's `targetHexId` (a mismatch is
    // rejected: ok=false, empty reason, state untouched). Legality is
    // indirectTargetEligibility on that hex; resolution runs at `finalHexId`
    // (empty -> zero defenders; friendly -> friendly fire).
    std::optional<IndirectShot> indirect;
};
AttackResult resolveAttack(BattleState& state, int attackerIdx, int targetHexId, const SpreadTable& unitTypes,
                           const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                           const TileInfoTable& tileInfo, const ScenarioMap& map, Rng& rng, UndoStack* undo,
                           const AttackOptions& opts = {});

}  // namespace cwg2
