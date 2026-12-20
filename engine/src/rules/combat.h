#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/rout_flight.h"
#include "rules/combat_basics.h"
#include "rules/movement.h"
#include "rules/combat_types.h"
#include "rules/leader_replacement.h"  // LeaderCasualtyEvent
#include "rules/rng.h"
#include "rules/rule_tables.h"
#include "rules/stat_roller.h"  // StatRollInputs and DecrementLog in the decrement helpers and AttackResult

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

// The position-dependent reach test both attack ladders use: whether an
// attacker whose WEAPON.TXT "Range" value is `weaponRange`, standing on
// `fromHexId`, has `targetHexId` within weapon reach.
//
// FIX (Stage 7 Task 9 Wave 2 item C, owner bugs #3/#4/#6, combat.md T15
// backlog item 1, the reach simplification): re-derived from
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

// unitStackOf (UNITTYPE.TXT "Stack" column) moved to movement.h (Stage 7
// Wave 5 Task S) -- movement.cpp's own stack-pair admission gate needs it
// too, and this file already includes movement.h (`cwg2_rules`'s own
// layering has combat.h depend on movement.h, not the reverse), so movement
// is the only cycle-free shared home. Still reachable from here via that
// include; resolveAttack's own defender-slot-ordering use is unchanged.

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
                            const TransFxTable& transFx, const StatRollInputs& rolls);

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
// `role` (kDefend or kAttack, never kFormFatigue) is the decrement record's kind only: the
// original's pair takes no kind argument and the role changes no value.
void applyHotLeadStatDamage(BattleState& state, int unitIdx, TerrainDamageClass role, double casualtySeverityRatio,
                            const StatRollInputs& rolls);

// The mounted/long-range strength scale-ups, shared (Stage 6 Task 11
// quality-review fold-in -- combat.cpp's firePowerCore and
// fire_estimate.cpp's fireEstimateCore had the SAME two lines byte-
// identical, the drift-prone kind of duplication): both raw-PE-verified,
// _DAT_004ea340 = 1/9 (long-range attacker, weaponRange > 1), _DAT_004ea348
// = 0.8 (cavalry mounted, unitClass == 5 && formation == 1). Returns the
// scaled strength (round-half-away at each step this applies, matching
// both prior call sites' own order: long-range scale first, then mounted).
int applyMountedLongRangeScale(int strength, int weaponRange, int unitClass, int formation);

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

// 00490430 asks the defending side on the final impact hex after stack selection.
bool canWithdrawArtillery(const BattleState& state, int attackerIdx, int targetHexId,
                          const SpreadTable& unitTypes, const SpreadTable& weapons);
bool aiWithdrawArtillery(Rng& rng);
// 490d20..490e4d, apart from the 0x6a answer: the gun whose side answers the counter-battery question
// 0x6b, or -1 when it is not asked. The range test reads the distance to the aimed hex (49055e).
int counterBatteryCandidate(const BattleState& state, int attackerIdx, int aimedHexId, int finalHexId,
                            const SpreadTable& unitTypes, const SpreadTable& weapons);
bool aiCounterBattery(Rng& rng);

// 00463840's return value (combat.md "Stage 16 T1 pins" Q2): 0 runs 0048aba0's own body;
// 1 (rear) and 2 (surprise) both run 0048c510 (48ac87 -> 48ac97). Also the log's `reason`.
// The predicate and classifyMeleeDispatch are in rules/melee_resolution.h.
enum class MeleeDispatchReason { kOrdinary = 0, kRear = 1, kSurprise = 2 };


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
// `formula == kHandToHand` selects the separate HandtoHand formula family
// (FUN_00465830, raw-disasm-verified at 0x48b94a and 0x48bbe4), which
// differs from FUN_004654d0 in THREE confirmed ways: no
// long-range/9 strength discount, the weapon-power term reads "HandtoHand"
// instead of "Power" (a defender fighting back uses its close-combat rating,
// not its firing power), and an out-of-supply shooter is scaled by 1/6
// rather than hard-zeroed. The counter-battery shot (48ee24) uses
// FUN_004654d0 (kForward) and cover mode 0. kHandToHand selects
// FUN_00465830 for the melee wrappers' exchange-2 shots -- see firePowerCore's
// own per-divergence citations in combat.cpp.
//
// `scaleDownFlag` is F's fourth / H's third argument, a literal per call site in
// the original: the scale-down block (004654d0:51-59, 00465830:40-47), x0.1 for a
// Range > 1 shooter and x1/3 for class 1 or 2, each only for a shooter in
// formation 0 (465699, 4656c0; firePowerCore tests it). Set at 48adc4, 48c7cd,
// 48ca8c, 48ee24 (F) and 48b94a, 48d385, 48d6a5 (H); every other call passes 0.
//
// Original FUN_004654d0 sixth argument: 0 or 1; FUN_00465830 fixes mode 1.
enum class FirePowerCoverMode { kPreparedOrNatural, kNaturalForMelee };

// 004654d0 ("F", the forward formula) or 00465830 ("H", HandtoHand).
enum class FirePowerFormula { kForward, kHandToHand };

struct FirePowerContext {
    FirePowerFormula formula = FirePowerFormula::kForward;
    bool scaleDownFlag = false;
    FirePowerCoverMode coverMode = FirePowerCoverMode::kNaturalForMelee;
    // DAT_004ee810 lasts for the whole rear-attack resolution, including return shots.
    bool coverRearState = false;
};

int attackFirePowerTotal(const BattleState& state, int attackerIdx, int defenderIdx,
                         const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                         const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                         Rng& rng, const FirePowerContext& context, int difficulty);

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
                              const FirePowerContext& context, int difficulty);

// `difficulty` (both): DAT_005f3df8, 00466190's arm (fireEstimateBaseTerm), passed by every entry point
// (resolveAttack, the morale checks); 0 = Beginner.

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
// 00462700's fourth to sixth arguments: the victim's slot outcome (param_4: x1.25 for 1, x1.5 for 2,
// 4629e6..462a00; the wrappers pass the slot cell 0x519e40.. / 0x519e48.., seeded from +0xac) and the cover
// gate (preparedCoverEligible = param_5 == 0 && param_6 == 0).
struct SeverityInputs {
    bool preparedCoverEligible = true;
    int victimSlotOutcome = 0;
};
double attackSeverity(const BattleState& state, int defenderIdx, int attackerIdx, int firePower,
                      const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                      const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map,
                      SeverityInputs inputs);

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
// It also credits the victim's enemy with `menKilled` x its Weapon Cost (00494750 mode 4 at 462b3a;
// captureWeaponCost).
struct CasualtyResult {
    int menKilled = 0;
    bool leaderRolled = false;
    bool leaderReplaced = false;  // Commit C: a health-band-forced replacement actually landed
    std::optional<LeaderCasualtyEvent> leaderCasualty;  // 00462cf0 reached a band
};
CasualtyResult applyCasualtySeverity(BattleState& state, int unitIdx, double severity, int* roleCasualties,
                                     int arrivalHexOrSentinel, bool rearAttack, const SpreadTable& unitTypes,
                                     const SpreadTable& weapons, Rng& rng);

// combat_DrlUpdateSupplyPools' (`00494750`) weapon arm (pins-armory-logic §1.2, bytes 494750..49486e): the
// victim's enemy (`side == 0 ? 1 : 0`, 49476a) gains the victim's WEAPON "Weapon Cost" (+0x70) x
// trunc(men / 2) (mode 2), x trunc(men / 8) (mode 3) or x men lost (mode 4), into
// `state.losses.weaponCostCaptured` (0x7d0fa8, 494865). Modes 0 and 1 add nothing, so their callers have no
// counterpart. `men` is the victim's men at the call (+0xbc), before any removal, or the men lost for mode
// 4. The supply arm (supply flag != 0) is captureSupply.
enum class WeaponCapture { kHalfMen = 2, kEighthMen = 3, kMenLost = 4 };
void captureWeaponCost(BattleState& state, int unitIdx, int men, WeaponCapture mode, const SpreadTable& weapons);

// 00494750's supply arm (supply flag != 0; pins-supply §1, bytes 494775..4947cd): the same capturer as
// captureWeaponCost gains trunc(W "Supply Cost" (+0x6c) x the victim's men (+0xbc) x `count` / W "Full Supply"
// (+0x68)), signed, multiplied first (494797..4947a2), into `state.losses.supplyCaptured` (0x7d0fa0, 4947a8)
// and its supply pool (0x4ec194, 4947af). `count` is the supply the caller takes from the victim; the men are
// the victim's at the call, after the attack's casualties. Returns the amount: the caller adds it to the
// attack's report cell its `counter` argument picks (AttackResult::supplyCaptured; 4947c5 / 4947cd). Port
// bound: a Full Supply <= 0 credits 0 (the original divides unguarded; every shipped row is 6..14).
int captureSupply(BattleState& state, int victimIdx, int count, const SpreadTable& weapons);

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
// already 0 by then (00498be0's trapped zero-out, retreat.cpp), so a
// destroyed unit contributes 0 to the OPPOSITE side's outcome-class term
// (unchanged from W1-B) but its own real `thisAttackCas` still feeds the
// ratio half. Each side's vector holds one entry per slot: the defenders the
// per-defender loop processed, and A0 plus, on a counterfired 0048e740 attack
// from a two-unit hex, A1 (0x519e3c; #11 ruling B).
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
// ordinary attack, which only ever targets an enemy-occupied hex. The flag
// also controls history credits, retreat supply capture and the attacker's
// counter step (stepCombatCounters).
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
// One combat slot's outcome-class input: 00462190 weighs EVERY slot's men by that slot's own outcome, each
// slot rounded on its own -- the attacker slots at 46231d..46238c / 4625f9..462668, the defender slots at
// 462390..46240e / 46257c..462668 (audit F6). Its casualty-ratio half likewise sums one term per slot
// (46224a..4622a7 attackers, 4622a9..462308 defenders).
struct SlotOutcomeInput {
    int men = 0;
    CombatOutcomeKind outcome = CombatOutcomeKind::kNone;
};
// The weight class 00462190 reads from a melee slot outcome: 1, 2 and 5 weigh; any other value (the
// 48cd74 quirk's men count included) weighs 0 (task-time pin).
CombatOutcomeKind meleeSlotOutcomeKind(int slotOutcome);
// Over the attacker slots (A0, then A1 when 0048e740 seeded one: [0x519e7c] == 2) and the defender slots.
MoraleDelta comboMoraleAndVp(const std::vector<SlotOutcomeInput>& attackerOutcomes,
                            const std::vector<SlotOutcomeInput>& defenderOutcomes,
                            const std::vector<CasualtyRatioInput>& attackerCasualtyRatios,
                            const std::vector<CasualtyRatioInput>& defenderCasualtyRatios,
                            bool attackerDefenderSameSide = false);
// One attacker slot.
inline MoraleDelta comboMoraleAndVp(int attackerMen, CombatOutcomeKind attackerOutcome,
                                   const std::vector<SlotOutcomeInput>& defenderOutcomes,
                                   const CasualtyRatioInput& attackerCasualtyRatio,
                                   const std::vector<CasualtyRatioInput>& defenderCasualtyRatios,
                                   bool attackerDefenderSameSide = false) {
    return comboMoraleAndVp({{attackerMen, attackerOutcome}}, defenderOutcomes, {attackerCasualtyRatio},
                            defenderCasualtyRatios, attackerDefenderSameSide);
}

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
// historyTerm reads roster +0xd8. Melee CR 0x18, Rally and Charge update it.
// See re/notes/history.md for order credits, decay and the combat wrappers'
// formation and side terms (00467c80 -> 00467a60).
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
// reads the chosen leader's real `u6`/`u7`/`u8` (`LeaderState`, copied
// from `LeaderRecord` at `buildBattleState` time) for the `+0x68`/`+0x6c`/
// `+0x70` slots respectively -- `LeaderInfluenceSlot` selects which. `+0x6c`/
// `u7` has TWO live port-side consumers as of Stage 9 Task 10:
// `statDamageSuccessProbability`'s difficulty-2 arm (Stage 8 W3) and the
// rest/dig-in leader/strength cap (`orders::applyRestDigInCap`,
// `combat_DrlRestDigInLeaderStrengthCap`/`FUN_00466640` -- orders.cpp's own
// citation has the full disasm trail), its ORIGINAL, first-in-the-binary
// reader.
//
// CLAMP: `0044aed0`'s tail clamps all three output dwords to `[1,99]` before
// returning (44b197..44b209), whichever `g_LeaderTable` record it copied, so
// no reader ever sees 0. `leaderInfluenceValue` applies the same clamp, so a
// unit without a resolved leader (only hand-built fixtures; 0 of 15,943 shipped
// units carry the 99999 "no leader" sentinel) reads 1 in every slot, and no
// consumer clamps again.
//
// ATTACHED-ORG OVERRIDE (PORTED, Stage 16 T2d): when the unit's `.UDT` f22
// (roster `+0xc0`) names an org (`BattleUnit::attachedOrgIdx`, roster `+0xc4`),
// `0044aed0` copies that org's commander's whole record over the own leader's
// (`44af19..44af54`), so all three slots come from the commander, re-resolved on
// every call. A commanderless attached org reads as no leader (1 in every slot).
// HEALTH RESCALE (PORTED, Stage 28, #54 part 1): `0044b8b0` (called at `44af63`,
// unconditional, after the copy and the attached override, before the blends and
// the clamp) rescales the copied record's u6/u7/u8 by that record's own health
// (`+0x78`, `LeaderState::health`): `leaderHealthRescale`. Identity at health
// 98..100. The stored record is not changed.
// At Intermediate and Advanced, blend each nearby echelon before clamping.
// See re/notes/commanders.md for the distance snapshots and display gates.
enum class LeaderInfluenceSlot {
    kMoraleBlend,   // +0x68 / u6 -- refreshUnitMorale's leaderBlend
    kSeverityBias,  // +0x6c / u7 -- statDamageSuccessProbability's difficulty-2 arm (via leaderU7For); applyRestDigInCap
    kBreakpoint,    // +0x70 / u8 -- calcAttackNumber's leaderStat, routCheck's breakPoint input
};
// 0044b8f0: `stat * (100 + (health - 99) / 2) / 100`, both divisions truncating toward zero. Not
// clamped (0044aed0 clamps after its blends).
int leaderHealthRescale(int stat, int health);
// leaderHealthRescale clamped to [1, 99]: one leader stat as 0044aed0 / 0044b220 hand it
// out at difficulty 0.
int leaderStatInfluence(int stat, int health);
// Which leader record a unit reads, as a BattleState::leaders index (-1 = none): its own
// leader, or its attached org's commander. kAttachedAlways is 0044aed0 (combat); the
// unit panel's 0044b220 / 0044b7a0 take the commander only for a current-side unit
// (kAttachedOwnSide; unitLeaderRecordIdx's body has the gate).
enum class LeaderPick { kAttachedAlways, kAttachedOwnSide };
int unitLeaderRecordIdx(const BattleState& state, const BattleUnit& unit, LeaderPick pick);

double leaderInfluenceValue(const BattleState& state, const BattleUnit& unit, LeaderInfluenceSlot slot,
                            LeaderPick pick = LeaderPick::kAttachedAlways);

// Small shared reader (Stage 8 W3; Stage 9 ledger 8+12 fold): `unit`'s own
// commanding leader's `LeaderState::u7` (roster.h's own `LeaderRecord::u7`
// citation -- `statDamageSuccessProbability`'s difficulty-2 arm is this
// field's SECOND live reader), clamped to [1,99] like every 0044aed0 slot, so 1
// when `unit.leaderIdx` doesn't resolve to a real `state.leaders` slot. Thin
// `int` wrapper over `leaderInfluenceValue`'s `kSeverityBias` slot -- the bounds check itself now lives in exactly ONE
// place (`leaderInfluenceValue`'s own body), not duplicated here.
int leaderU7For(const BattleState& state, const BattleUnit& unit);

int refreshUnitMorale(BattleState& state, int unitIdx, const RuleTables& tables);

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

// The hex-free pair the morale meter colour reads (0047a030; re/notes/unit-panel-strip.md "Stage 37
// pins"), each the same scaled sum as its hex form with no terrain and no elevation:
//   00464e00: ((4 stat9 + u8) * 0.2) * 0.02 (464e1e, 464e25) -- calcAttackNumberAtHex's expression;
//   004650b0: ((4 stat7 + u7) * 0.2) * 0.02 (4650ce, 4650d5) -- chargeReadiness's.
double attackNumberInPlace(const BattleState& state, int unitIdx);
double chargeReadinessInPlace(const BattleState& state, int unitIdx);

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
// 00464e50's read: combat_DrlCalcAttackNumber(unit, targetHex, fromHex, 4, 0) -- the same
// formula as calcAttackNumber, keyed by a HEX (no opponent unit needed). `fromHexId` is
// DAT_004f9ed4, the elevation term's own hex: the attacker's hex on the ranged ladder, the
// attack-from hex on the melee ladder (combat.md Q1/Q13). Required, no default (S11-1).
double calcAttackNumberAtHex(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                             const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                             const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map);

// The three numbers `retreatCheck`'s own attackNumber-vs-threshold band
// compares (00463f20:1-73's own class/opponent-keyed routMod/retreatMod
// selection, +0.05 for a non-routed unit out of supply, then calcAttackNumber) --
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
                           const TileInfoTable& tileInfo, const ScenarioMap& map, int difficulty,
                           bool coverRearState = false);

// combat_DrlPredictBreakOutcome (`00464760`, combat.md's own W1-B fix-round
// full unpack -- raw-disasm byte-verified end to end after an earlier pass's
// polarity worry, cross-validated structurally against `retreatCheck`'s own
// already-proven shape). A cheap, escalate-only sibling of `retreatCheck`,
// called from the kMelee/kRearAttack wrappers ONLY (`0048aba0`/`0048c510` --
// confirmed absent from `0048dee0`/`0048e740` by grep over the whole
// decompiled corpus). Its result ratchets the attacker's slot outcome
// (0x519e48: max of the +0xac seed and this, when some defender's 00464330
// stood), which scales the attacker's fire, gates the post-volley rout pass
// and decides the attacker's consequences: a 2 writes formation 0 and +0xac
// (2, or 0048c510's 48cd74 cell), any non-zero value relocates the attacker
// through 00498990, and 00462190 reads the slot (Stage 16 T5/T7).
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
                                  const TileInfoTable& tileInfo, const ScenarioMap& map, int difficulty,
                                  bool coverRearState = false);

// 00464330(U, O, F): a defender's pre-fire outcome, decided before either volley (CR 1's slot 0x519e40+4i;
// combat.md Stage 16 T1 V-melee M3). U's stat8, stat7 or stat9 <= 1 -> rout. Thresholds 1.2 / 0.9 plus the
// class modifier table retreatCheck uses; both +0.05 when F (1 at both call sites) and Charge
// (DAT_004ee808, `charge`); both +0.05 when U's outcome code != 2 and its supply <= 0. Attack number at
// or above the retreat threshold -> stand fast; then the checked unit's support ratios (retreatCheck's
// pair): supported -> stand fast; unsupported -> rout under the rout threshold, else retreat. No RNG.
// `coverRearState` is the wrapper's DAT_004ee810 (both ratio shots read it).
MoraleOutcome predictDefenderPreFire(const BattleState& state, int unitIdx, int opponentIdx, const RuleTables& tables,
                                     int difficulty, bool charge, bool coverRearState);

// One 00498be0 found-branch move (0044d710 -> 0045c1e0, 44d785), for presentation: the unit and the hexes
// it stepped into, in order (RetreatResolution::walkedHexes).
struct RetreatMove {
    int unitIdx = -1;
    std::vector<int> hexes;
    bool operator==(const RetreatMove&) const = default;
};

// One defender's nonzero outcome, in the order the wrappers resolve the slots.
// Only 00498be0's trapped branch announces a surrender or desertion. Losing the
// last man to fire shares its clips but has no trapped notice.
struct DefenderBreak {
    int unitIdx;
    CombatOutcomeKind kind;
    int retreatHexId = -1;
    bool trapped = false;
    bool fled = false;  // 497cdc in this resolution, independent of any other exchange
    // Exclusive ends in AttackResult's three ordered lists. A slot can have a retreat notice
    // without a walk, a flight without a notice, or break twice in different exchanges (#304).
    std::size_t retreatMovesEnd = 0;
    std::size_t routFlightsEnd = 0;
    std::size_t routNoticesEnd = 0;
};

// Top-level: resolves ONE full attack order against every occupant of
// `targetHexId` (combat.md's "Live per-attack call sequence", steps 1-6).
// Short and long fire share one forward amount across the target hex. Each
// defender gets its own scaling, severity and casualty roll before the morale
// pass. Long fire hits the attacker only through the counter-battery block,
// when the defending side answered 0x6b Yes (#11). Melee follows its own exchange sequence.
// A successful attack sets
// `BattleUnit::fired`/`movedThisHalf` on the attacker on success (orders.md/
// gameplay.md's own "fired flag blocks re-attack"/"attack also counts as
// this half's action" pins) and clears `undo` (gameplay.md §5: "attacks
// cannot be undone" -- Task 9's own dyntrace-confirmed
// `input_BuildAttackCommand` non-undoable stamp). Legality (the attack
// ladder, attackEligibilityFrom) is checked first; a rejection leaves `state`
// untouched.
struct AttackResult {
    bool ok = false;
    std::string reason;
    // The ladder's refusal code when `ok == false` (kNone for a port-only gate
    // or a rejection from outside the ladder); the shell's 00490330 table
    // (rules/presentation.h attackRefusalFeedback) presents it.
    AttackRefusal refusal = AttackRefusal::kNone;
    // 00463840 reason 1 only. Ranged and short fire record whether any defender was hit from behind.
    bool rearAttack = false;
    // The report's "Firepower" row (0048fb20: 48fe0f attacker, 48ff8c defender): each side's
    // reportFirepowerSums (attack_steps.h) after the attack minus before it (#97). Not
    // attackFirePowerTotal, the per-shot total.
    int attackerFirePowerDelta = 0;
    int defenderFirePowerDelta = 0;
    // The "Casualties" row: men lost to fire this attack (the defenders', and the attacker's from return
    // fire), plus the trapped-strength adds below.
    int defenderCasualties = 0;
    int attackerCasualties = 0;
    // The part of each Casualties total that 0048f7a0 adds at the tail (#93): the effective strength of
    // every slot trapped this attack (+0xac 5), already included in the two totals above.
    int defenderTrappedStrength = 0;
    int attackerTrappedStrength = 0;
    // 00497760's notices raised during this attack, in order (Stage 44, #45).
    std::vector<RoutNotice> routNotices;
    // One entry per 00497760 call, in call order (presentation).
    std::vector<RoutFlight> routFlights;
    // The defenders 00498be0's found branch moved this attack, in call order: its 0044d710 runs 0045c1e0
    // with fleeing_unit 1 (44d785), which plays the Rout voice (45c3e0..45c3f3; #235) when its flee flood
    // has a path (#266) and re-centres on each stepped hex that is off screen (#260). Presentation.
    std::vector<RetreatMove> retreatMoves;
    // count of leader-casualty rolls that landed at all, INCLUDING the 61-99
    // "no effect, no notice" band (combat.md's leader-replacement section) --
    // NOT a display source: the oracle's "Leaders Killed" row tracks REPLACEMENTS
    // (leadersReplaced below), not every landed roll -- using this field for a
    // UI count was owner bug #5 (Wave 3 fix, battle_screen.cpp's own citation).
    int leadersCasualty = 0;
    int leadersReplaced = 0;     // Commit C: count of those that also forced/triggered a replacement
    // Which role's leader was replaced this attack: the "Leaders Killed" row and the combat log.
    bool defenderLeaderReplaced = false;
    bool attackerLeaderReplaced = false;
    // Which role's leader the wound roll hit (00462b80 returned his index, not 99999; 00462a60
    // passes it on): the wrappers' leaderkilled clip flag (48af1c, 48f078 -> 48f084, read at
    // 48f0c3). Set for every band, including 61..99 and a 0x67 No.
    bool defenderLeaderHit = false;
    bool attackerLeaderHit = false;
    // Every 00462cf0 call that reached a band, in volley order: the 0x78 notices and the 0x67
    // questions the battle screen presents (#48).
    std::vector<LeaderCasualtyEvent> leaderCasualties;
    // The first event a human owner was asked with no answer supplied, if any. The shell
    // discards such a result, asks, and resolves again with the answer.
    const LeaderCasualtyEvent* unansweredLeaderQuestion() const {
        for (const auto& e : leaderCasualties)
            if (e.unanswered) return &e;
        return nullptr;
    }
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
    // maps to (CombatDispatch, av.md's per-wrapper
    // table) -- derived from the attacker's weapon Range column (the SAME
    // named column the ladders/attackFirePowerTotal already read) plus
    // 00463840's reason (meleeReason): Range<=0 (melee) with reason 0 -> kMelee
    // (0048aba0); Range<=0 with reason 1 (rear) or 2 (surprise) -> kRearAttack
    // (0048c510, 48ac97); Range==1 -> kShortNoReturn; Range>1 -> kRangedMutual.
    CombatDispatch dispatch = CombatDispatch::kMelee;
    // 0048e740's counter-battery block, one entry per Range > 1 slot that fired, in slot order. Each queues
    // its own counter-fire clip 00403650(D[i], e70, 0) (48ee06) and, when its shots replaced the attacker's
    // leader, the attacker's leaderkilled clip 00403650(A0, e74, 6) (48f0c3..48f0d9).
    struct CounterBatteryShot {
        int gunIdx = -1;
        bool attackerLeaderKilled = false;
    };
    std::vector<CounterBatteryShot> counterBatteryShots;
    bool counterBatteryFired() const { return !counterBatteryShots.empty(); }
    // The second attacker slot A1 (0x519e3c): the attacker's stack mate, seeded only when this attack's own
    // 0x6b answer was Yes and the attacker's hex holds two units (49601e..4960b8; #11 ruling B, DEVIATION
    // #470). -1 otherwise. It shares the duel, checks and resolves after A0, and counts in 00462190, 0048f7a0
    // and the Casualties row (attackerCasualties is the sum over both slots).
    int secondAttackerIdx = -1;
    // A1's own post-combat outcome, as attackerOutcomeKind is A0's: kSurrenderDestroy when the duel's
    // casualties zeroed its men (it is then neither checked nor resolved, and queues no clip: no attacker
    // surrender or destroy clip site exists in the original, #474), otherwise its 00498990 kind (48f4bd), or
    // kNone. 00462190 weighs A1 by it (46231d..46238c).
    CombatOutcomeKind secondAttackerOutcomeKind = CombatOutcomeKind::kNone;
    // Echo of the resolveAttack call's own attackerIdx, and the PRIMARY
    // defender (defenders[0] -- the SAME single-defender convention
    // attackerFirePowerDelta/defenderFirePowerDelta already use, combat.cpp's
    // own citations).
    // -1 when no defender existed: on the ok==true path only an indirect
    // order whose final hex is empty (Stage 14 #10, P-4: 0048e740 with zero
    // defenders); every other attack's target is enemy-occupied
    // (the port-only gates), or friendly-occupied after an indirect scatter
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
    // (destroy) by the time this result is read. The defender's Rout,
    // Surrender, Destroy and Retreat clips all use this STATIC pre-combat hex
    // e70 (00498be0 queues its Retreat clip at 498f58 before the move, #279);
    // only the attacker's Retreat clip reads attackerRetreatHexId.
    int attackerHexIdAtStart = -1;
    int defenderHexIdAtStart = -1;
    // Clips and trapped notices follow every break, including a secondary
    // defender in exchange 1 before the primary breaks in exchange 2.
    std::vector<DefenderBreak> defenderBreaks;
    // Each attacker slot 00498990 broke, in slot order (A0's 48b3c4 / 48cd46 / 48e549 / 48f4bd, then A1's
    // 48f4bd): its outcome after the call, the hex 00497550 left it on and the ends of its entries in
    // routFlights and routNotices, so the shell can present each slot's withdrawal (string 29, 498b53) or
    // flight (498bc6) in turn. attackerOutcomeKind / attackerRetreatHexId below stay A0's.
    struct AttackerBreak {
        int unitIdx = -1;
        CombatOutcomeKind kind = CombatOutcomeKind::kNone;  // kRetreat (slot 1) or kRout (slot 2)
        int retreatHexId = -1;
        bool fled = false;  // 497cdc in this resolution
        std::size_t routFlightsEnd = 0;
        std::size_t routNoticesEnd = 0;
    };
    std::vector<AttackerBreak> attackerBreaks;
    // The log and grind display the primary. Morale weighs each defender separately.
    CombatOutcomeKind defenderOutcomeKind = CombatOutcomeKind::kNone;
    int defenderRetreatHexId = -1;
    bool defenderTrappedDestroyed = false;
    // The ATTACKER's own post-combat outcome. kSurrenderDestroy: casualties
    // zeroed its men, or the wrapper tail deleted it (+0xac 5). kRout/kRetreat:
    // from 00498990 after the attacker's slot outcome broke -- 0048e740's
    // attacker slot (48f42f..48f4bd; seeded or checked against the last
    // standing Range > 1 defender) or a melee wrapper's
    // (48b3c4 / 48cd46, Stage 16 T7; also a held melee attacker relocated on a
    // still-held hex when step 3 forces outcome 2). kRout when the slot is 2 or
    // step 3 ran, kRetreat when it stayed 1 (string 29). A kRout attacker then
    // runs 00497760 (498bc6), which can move it on or, at its flee target, remove
    // it at the attack's tail (#224); the kind stays kRout. Q6, Q8.
    CombatOutcomeKind attackerOutcomeKind = CombatOutcomeKind::kNone;
    // When attackerOutcomeKind is kRout or kRetreat: the hex 00498990 left the
    // attacker on -- usually its own hex (a lone attacker on the original map
    // always stays), before any flight. -1 otherwise.
    int attackerRetreatHexId = -1;
    // The attacker's own supply paid this attack: every wrapper's flat -1 (CR 0xd; payOneSupply), so 1
    // when the attack resolves (`ok==true`) and the attacker had any, 0 otherwise -- a melee exchange 2
    // charges a second point (48bed2 / 48d673, Stage 16 T8): 2. The combat log's; the report's "Supply"
    // row is supplyCaptured below (pins-supply §0.2).
    int supplyCost = 0;
    // Stage 43 (#210): the after-combat report's "Supply" row, 0048fb20's [0x6026cc] (index 0, the Attacker
    // column) and [0x6026d0] (index 1, the Defender column). CR 1 zeroes both every attack (496142..496166);
    // 00494750's supply arm adds the supply it captures to the cell its `counter` argument picks: 0 where the
    // victim is a defender (the attacker captured it), 1 where the victim is the attacker. Pins:
    // re/export/stage43-evidence/pins-supply.md §3.2.
    std::array<int, 2> supplyCaptured{};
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
    // True for a committed Charge, including a free one. Short and ranged
    // orders cannot carry the Charge command (orders.md #114).
    // `chargeCost` is the positive magnitude debited from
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

    // ---- Stage 16 melee diagnostics (spec "Verification design" (a); filled for kMelee /
    // kRearAttack only, defaults otherwise -- except defenderPreFireOutcome, defenderCount and decrementLog, set for
    // every dispatch).
    // Logged by CombatLog's MELEE| line and the grind's GRIND-MELEE| line (shell/combat_log.h
    // meleeLogFields).
    // 00463840 as dispatched (T2: kRear iff rearAttack; T4: all three values).
    MeleeDispatchReason meleeReason = MeleeDispatchReason::kOrdinary;
    // Diagnostic: the full predicate on the cell's first occupant before the attack marks.
    MeleeDispatchReason meleeReasonOriginal = MeleeDispatchReason::kOrdinary;
    // 00464330's pre-fire outcome per defender slot (0x519e40 + 4i); -1 = not computed / empty.
    std::array<int, 2> defenderPreFireOutcome{-1, -1};
    // Melee: each defender slot's final outcome (0x519e40 + 4i) as 00462190 reads it; -1 = no slot.
    std::array<int, 2> defenderSlotOutcome{-1, -1};
    std::array<bool, 2> defenderOutAfterFirst{};  // melee out flags (0x519e80), by slot
    // The attacker's slot outcome (0x519e48). T2: predictBreakOutcome's value at the early call.
    int attackerSlotOutcome = 0;
    bool captured = false;          // B10 row 2 (T7)
    int attackerFinalHexId = -1;    // the attacker's hex when resolveAttack returns
    int exchanges = 0;              // 1 or 2 for melee (T2: 2 when the old decrement re-roll ran)
    int defenderSupplyCost = 0;     // sum of the defenders' -1s (T5)
    int defenderCount = 0;          // defender slots after fixupDefenderSet (0x519e78); every dispatch
    // Every stat-decrement call of the attack in call order, every dispatch (CombatLog DEC|,
    // grind GRIND-DEC|): terrain and hot-lead pairs, found-branch rolls, the reform's fatigue.
    DecrementLog decrementLog;
};

// One attacker slot's final outcome, for the combat log's BRK lines and the invariants.
struct AttackerSlotOutcome {
    int unitIdx = -1;
    CombatOutcomeKind kind = CombatOutcomeKind::kNone;
    int retreatHexId = -1;  // the hex 00498990 left it on; -1 for kSurrenderDestroy
};
// A0's then A1's outcome, leaving out a slot that did not break: kSurrenderDestroy when the slot's kind
// (attackerOutcomeKind / secondAttackerOutcomeKind) says so, otherwise the slot's last 00498990 entry in
// attackerBreaks. The entry also covers 0048dee0's seeded-2 attacker, whose attackerOutcomeKind stays kNone
// (48e549).
std::vector<AttackerSlotOutcome> attackerSlotOutcomes(const AttackResult& result);

struct AttackTestSeam;  // rules/attack_test_seam.h: the oracle replay's test-only injection (Stage 16 T2a)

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
// `opts.eligibility.difficulty`/`opts.timeOfDayBonus` (see `AttackOptions`): thread
// straight through to the new per-attack org/health decrement package's own
// `statDamageSuccessProbability`/`applyTerrainStatDamage`/
// `applyHotLeadStatDamage` calls below, AND (via this function's own internal
// `prepareAttackFormation` call) the melee-reform formation-fatigue
// decrement. Matches the rest/dig-in orders' convention (`StatRollInputs`,
// stat_roller.h) of a caller-supplied difficulty/day-phase pair rather than
// resolveAttack reaching into `Prefs`/`GameDataPaths` itself. WIRED (Stage 9
// Task 11): `BattleScreenInput::finalizeAttack` -- the one shell call site,
// covering every human/AI attack path via `issueAttackOrder`/`devIssueAttack`
// -- now threads the real `Prefs::difficulty` + turn-schedule day-phase
// boost through (setPaths/setPrefs's own citation); the dev grind harness
// (`shell/attack_grind.cpp`) deliberately keeps the literal-0 defaults --
// a fixed-condition test tool, not a real player-facing surface.
//
// `AttackOptions` holds `choice`, `timeOfDayBonus`, `chargeRolls`, `indirect`
// and `eligibility` (the ladder inputs, the Charge intent and difficulty included):
// callers build it with named-field assignment or C++20 designated initializers,
// and the trailing default `= {}` serves callers that need none.
//
// The Charge: `eligibility.charge` is its one spelling. `ChargeIntent::kAccepted`
// is a charged attack (00464a70 already returned 0 for this order: the caller ran
// `orders::planCharge`'s gate ladder, `orders.md` "1b. Charge (Stage 11 Task 2
// pin)", and any 0x70 confirm), `kNone` an ordinary one. `kArmed` (00464a70 not yet
// run) is refused (ok=false, empty reason, state untouched): resolveAttack never
// runs 00464a70 itself. A charged attack mirrors `DAT_004f4924` at the command
// (`00416c10:186-213`); the preflight still runs rung 8 (the extra supply point,
// code 6). `chargeRolls` is `ChargePlan::rollsUsed` (`payload[8]` in the
// original's own attack command, `0044d2b0:24-27`/`0044d2b0:29-30`) -- the roll
// count the affordability ladder cleared on, used for BOTH the pool debit's own
// multiplier and the historyStat credit. The Charge's effects apply when the
// dispatch resolves to melee OR rear-attack (`0048aba0`'s own domain -- it
// forwards a rear attack to `0048c510` with `param_4` still intact, combat.cpp's
// own charge-debit citation has the trail). The order builder emits type 1
// for Range 1 and type 0 for Range > 1 (orders.md #114), so neither reaches
// the type 3 debit or credit. See this file's own debit call site and
// resolveMeleeAttack for the effects (the pool debit + historyStat credit; the
// melee wrappers' exchange 2 for a held Charge on a still-held hex, spec B10,
// `g_HthcfMode` = param_4 == 3).
//
// `eligibility`: the ladder inputs (Line of Fire, night, difficulty, the Charge)
// the preflight passes to attackEligibilityFrom / indirectTargetEligibility. The
// shell fills it from eligibilityOptionsForRules() and sets the Charge; attack_grind
// fills every field explicitly. `eligibility.difficulty` is also the per-attack
// decrement package's difficulty (Prefs::difficulty, one field).
struct ApproachStats {
    int org, health, morale;
};

struct AttackOptions {
    StackTargetChoice choice = StackTargetChoice::kNone;
    int timeOfDayBonus = 0;
    int chargeRolls = 0;
    AttackEligibilityOptions eligibility;
    // A charged attack (eligibility.charge == kAccepted).
    bool chargeAccepted() const { return eligibility.charge == ChargeIntent::kAccepted; }
    // Stage 14 #10: the caller's already-rolled indirect order (rollIndirectShot).
    // `aimedHexId` must equal resolveAttack's `targetHexId` (a mismatch is
    // rejected: ok=false, empty reason, state untouched). Legality is
    // indirectTargetEligibility on that hex; resolution runs at `finalHexId`
    // (empty -> zero defenders; friendly -> friendly fire).
    std::optional<IndirectShot> indirect;
    // Stage 16 T2a: the oracle replay's seam (AttackTestSeam); null outside tests.
    const AttackTestSeam* testSeam = nullptr;
    // 00416c10 runs the ladder before M. Replay its stat inputs only during revalidation.
    std::optional<ApproachStats> beforeApproach;
    bool withdrawArtillery = false;  // 0x6a, defending side's answer
    bool counterBattery = false;     // 0x6b ([0x4f9ee4]), defending side's answer
    // 0x67, the human owners' answers in the order the attack's leader rolls ask them
    // (BattleState::leaderAnswersThisAttack).
    std::vector<bool> leaderReplacementAnswers;
};
// `liveTables.map` is the battle's live map: a capture or a broken side strips that hex's Abatis (#61,
// stripAbatisAt).
AttackResult resolveAttack(BattleState& state, int attackerIdx, int targetHexId, const LiveRuleTables& liveTables, Rng& rng,
                           UndoStack* undo, const AttackOptions& opts = {});

}  // namespace cwg2
