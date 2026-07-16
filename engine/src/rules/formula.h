#pragma once

#include <array>
#include <bit>
#include <cstdint>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// FORMULA.C's exact combat math (Stage 6 Task 9), ported against the LIVE
// engine's operand SOURCE (the roster/`BattleUnit`, per combat.md's Dyntrace
// 2026-07-11 verdict) but the DEAD Combat.c engine's own instruction stream
// (`004c5e40`+), since that side was the one raw-disassembly actually read
// first (combat.md's own note: "easiest to raw-disassemble at the time").
// Every constant below was INDEPENDENTLY re-verified this task by reading
// the raw PE file bytes at both the Combat.c-side AND the DRL-side (twin)
// data addresses directly (bypassing the Ghidra decompiler's own float
// rendering, which combat.md's "double k1" finding already proved
// unreliable for this exact class of question) -- not merely trusted from
// combat.md's naming-symmetry extrapolation (its own caveat: "only 2 of the
// pairs were actually spot-checked"). See formula.cpp's own per-constant
// citations for the DRL address and this task's verdict per pair, and this
// header's own bottom section for the full DRL-twin verification table.
//
// Every constant is a named `constexpr double` holding the EXACT IEEE-754
// bit pattern the original loads (not retyped from decimal -- `std::bit_cast`
// + `static_assert` below prove the round-trip), per the plan's own
// convention (docs/superpowers/plans/2026-07-10-stage6-core-gameplay.md,
// Task 9 Step 1).
namespace formula_detail {
// Constructs a double from its exact 8-byte little-endian hex representation
// (as read directly from the PE file / combat.md's own hex column), so a
// constant's declaration reads as "the bytes", not "a decimal I typed" --
// the same anti-retyping discipline the plan's own Task 9 Step 1 mandates.
inline constexpr double fromBits(uint64_t bits) { return std::bit_cast<double>(bits); }
}  // namespace formula_detail

// k1 -- casualty cover-discount / global scale, applied TWICE (once inside
// the numerator, once on the whole quotient -- combat.md's "double k1"
// finding, instruction-confirmed via two separate FMUL sites against the
// same address). Combat.c `_DAT_004ea080` (`7b 14 ae 47 e1 7a 84 3f`); DRL
// twin `combat_DrlTakeEffectOfBeingShot` (`00493a80`) uses its own pool at
// `004ea520` -- BOTH independently read from the raw PE file this task,
// byte-for-byte identical (0.01).
inline constexpr double kCasualtyK1 = formula_detail::fromBits(0x3f847ae147ae147bULL);
static_assert(kCasualtyK1 == 0.01);

// k2 -- casualty denominator scale. Combat.c `_DAT_004ea088`
// (`9a 99 99 99 99 99 d9 3f`); DRL twin at `004ea528`, identical (0.4).
inline constexpr double kCasualtyK2 = formula_detail::fromBits(0x3fd999999999999aULL);
static_assert(kCasualtyK2 == 0.4);

// menKilled amplifier -- Combat.c `_DAT_004ea0a0` (`00 00 00 00 00 00 04
// 40`); DRL twin at `004ea530`, identical (2.5). combat.md: "NEW, not in
// any prior pass's shape notes".
inline constexpr double kCasualtyMenKilledAmplifier = formula_detail::fromBits(0x4004000000000000ULL);
static_assert(kCasualtyMenKilledAmplifier == 2.5);

// Stat-sum percent scale -- the single most-reused constant in this file
// (combat.md: "reused ~4-5x per variant, always the same constant" --
// confirmed this task to be reused ACROSS variants too, not just within
// one: every one of the four firepower functions, the casualty formula's
// killed/wounded split, and the morale-value formula all load the SAME
// address). Combat.c `_DAT_004ea700`; DRL side reuses `004ea200` for every
// DRL firepower variant (confirmed this task: `FUN_00468eb0`,
// `FUN_004690c0`, `FUN_0046ab00`, `combat_DrlFpCavDismounted` all load
// `004ea200`, never a per-function copy).
inline constexpr double kStatSumPercentScale = formula_detail::fromBits(0x3f847ae147ae147bULL);
static_assert(kStatSumPercentScale == 0.01);

// Cover-term scale (`combat_FpInfDefendAndCavalry` only). Combat.c
// `_DAT_004ea708`; DRL twin `FUN_00468eb0` loads `004ea308` -- both read
// this task, identical (0.02).
inline constexpr double kCoverScale = formula_detail::fromBits(0x3f947ae147ae147bULL);
static_assert(kCoverScale == 0.02);

// Cover-term bias (`combat_FpInfDefendAndCavalry` only). Combat.c
// `_DAT_004ea6e8`; DRL twin `FUN_00468eb0` loads `004ea208` -- the SAME
// address `combat_FireEstimateElevationFactor`'s own bias constant uses (one
// shared 1.0 literal in the data pool, not a separate per-function copy;
// both read this task, identical, 1.0).
inline constexpr double kCoverBias = formula_detail::fromBits(0x3ff0000000000000ULL);
static_assert(kCoverBias == 1.0);

// Body-term scale, DEFEND variant (`combat_FpInfDefendAndCavalry`). Combat.c
// `_DAT_004ea710`; DRL twin `FUN_00468eb0` loads `004ea2f8` -- both read
// this task, identical (1.2). ALSO reused, unmodified, as the morale-value
// formula's "attacker normal morale check" threshold (`FUN_004c7e40`'s own
// `_g_FormulaBodyScaleDefend` reference) -- not a coincidence of value, a
// literal shared symbol.
inline constexpr double kBodyScaleDefend = formula_detail::fromBits(0x3ff3333333333333ULL);
static_assert(kBodyScaleDefend == 1.2);

// Body-term scale, ATTACK/DISMOUNTED/CHARGE variants
// (`combat_FpInfAttackAndCavalry`, `combat_FpCavDismountedAttack`,
// `combat_FpInfCharge`). Combat.c `_DAT_004ea718`; DRL twins load
// `004ea260` (`FUN_004690c0`, defend... attack variant) -- both read this
// task, identical (1.1). ALSO reused, unmodified, as the morale-value
// formula's "morale level defend" threshold (`FUN_004c81a0`'s own
// `_g_FormulaBodyScaleAttack` reference).
inline constexpr double kBodyScaleAttack = formula_detail::fromBits(0x3ff199999999999aULL);
static_assert(kBodyScaleAttack == 1.1);

// Men-count scale, DISMOUNTED/CHARGE variants
// (`combat_FpCavDismountedAttack`, `combat_FpInfCharge`). Combat.c
// `_DAT_004ea790`; DRL twins load `004ea348` (`combat_DrlFpCavDismounted`,
// `FUN_0046ab00`) -- both read this task, identical (0.8).
inline constexpr double kMenCountScale = formula_detail::fromBits(0x3fe999999999999aULL);
static_assert(kMenCountScale == 0.8);

// Surrender/desertion outnumbered-ratio threshold (shared trigger,
// combat.md "Surrender & desertion": `trunc(numThem/numUs) > threshold`).
// Combat.c `_DAT_004ea750`; DRL twin `FUN_0046a490` (`DRL_f_surrender_
// check`) loads `004ea1c0` -- both read this task, identical (2.0).
inline constexpr double kSurrenderRatioThreshold = formula_detail::fromBits(0x4000000000000000ULL);
static_assert(kSurrenderRatioThreshold == 2.0);

// Leader-death wound-chance base factor when `DAT_005f3df8==0` (the normal
// combat context) -- a bare `0.5` immediate at both sites (not a `_DAT_`
// load; verified identical in both `combat_LeaderDeathCheck`'s and
// `combat_DrlLeaderDeathCheck`'s own decompiled C this task).
inline constexpr double kLeaderDeathBaseFactorNormal = 0.5;

// Leader-death wound-chance base factor when `DAT_005f3df8==1`. Combat.c
// `_DAT_004ea090`; DRL twin `combat_DrlLeaderDeathCheck` (`00492e90`) loads
// `004ea500` -- both read this task, identical (1.0).
inline constexpr double kLeaderDeathBaseFactorHigh = formula_detail::fromBits(0x3ff0000000000000ULL);
static_assert(kLeaderDeathBaseFactorHigh == 1.0);

// Leader-death wound-chance base factor for any OTHER `DAT_005f3df8` value.
// Combat.c `_DAT_004ea0a8`; DRL twin loads `004ea4f8` -- both read this
// task, identical (0.75).
inline constexpr double kLeaderDeathBaseFactorOther = formula_detail::fromBits(0x3fe8000000000000ULL);
static_assert(kLeaderDeathBaseFactorOther == 0.75);

// Leader-death chance-wounded percent scale (`baseFactor * pctCasualties *
// this`). Combat.c `_DAT_004ea0b0`; DRL twin loads `004ea508` -- both read
// this task, identical (100.0).
inline constexpr double kLeaderDeathChancePercentScale = formula_detail::fromBits(0x4059000000000000ULL);
static_assert(kLeaderDeathChancePercentScale == 100.0);

// Leader-death wound-roll scale (`leaderHealth -= round(roll*this/32768)`,
// the "0..129" range combat.md pins). An integer literal (0x82 = 130) at
// both sites, not a `_DAT_` double load -- verified identical in both
// decompiled bodies this task.
inline constexpr int kLeaderWoundRollScale = 130;

// Morale-value formula's stat-sum scale (`FUN_004c88c0`'s own
// `(leaderStat + morale*3) * this`). Combat.c `_DAT_004ea758`; DRL twin
// `FUN_00469af0` (`DRL_can_attack_calc`) loads `004ea238` -- both read this
// task, identical (0.25). NEW pin this task: combat.md's prior pass left
// the three morale-check FORMULA.C interiors ("`FUN_004c7e40`/
// `FUN_004c81a0`/`FUN_004c8010`... interiors not bit-traced") as a bounded
// dead end; this task read all three plus their shared core
// (`FUN_004c88c0`) and their DRL twins in full -- see formula.cpp's
// `moraleCheckValue`/`moraleOutcome` and this header's bottom section.
inline constexpr double kMoraleStatScale = formula_detail::fromBits(0x3fd0000000000000ULL);
static_assert(kMoraleStatScale == 0.25);

// Morale-value formula's own final scale (`val * this`, applied AFTER the
// stat-sum/height/terrain-mod combination) -- the SAME `kCoverScale`
// constant (0.02) reused a third time (firepower defend-variant cover term,
// this formula, and nothing else this task found) -- not a fresh constant,
// cited separately here only because `moraleCheckValue`'s own citation
// needs a name for it.
inline constexpr double kMoraleFinalScale = kCoverScale;

// "Defender stand-fast check" threshold (`FUN_004c8010`/`f_defender_
// stand_fast_check`) -- a THIRD, distinct morale threshold (not a reuse of
// `kBodyScaleDefend`/`kBodyScaleAttack` the way the other two checks are).
// Combat.c `_DAT_004ea738`, read this task (1.15). DRL twin
// `FUN_004697b0`'s own constant address was not independently re-derived
// this task (structural match confirmed -- identical debug-string family,
// identical branch shape -- but its own DAT_ address wasn't extracted from
// the decompile); flagged per this task's own DRL-twin caveat rather than
// silently assumed identical.
inline constexpr double kMoraleThresholdStandFast = formula_detail::fromBits(0x3ff2666666666666ULL);
static_assert(kMoraleThresholdStandFast == 1.15);

// combat_MyRandom's (`004c9200`, `f_my_random`) own noise table
// (`DAT_004fd810`, combat.md "FORMULA.C interiors"): a ±20% noise factor
// centered at 100, indexed by `roll(0,32767)` scaled to 0..9 via the SAME
// truncating "round-by-32768" idiom `myRandomPercent` below ports (NOT a
// genuine round-to-nearest -- see that function's own citation). Consumed
// as `combat_MyRandom()*0.01` by `fpCavDismountedAttack`/`fpInfCharge`.
inline constexpr std::array<int, 10> kMyRandomTable = {80, 90, 90, 100, 100, 100, 100, 110, 110, 120};

// ---- Effective-men helper (`FUN_00486a10`, combat.md's Casualty formula
// citation: "an `effective men` figure, NOT the roster's raw origMen
// column") ----

// `origMen(unit) = (health*strength)/100`, floored to 1 when `strength>0`
// (combat.md's own citation) -- the casualty formula's own `origMen`/
// `numThem` operand, computed fresh from CURRENT health/strength at the
// moment of the shot, not read from `BattleUnit::origMen` (a different,
// load-time-fixed quantity the roster separately tracks). `health` and
// `strength` are plain ints here (not `BattleUnit` fields directly) so
// callers can compute it for either the unit being shot OR (when the
// ATTACKER is being shot by return fire) a different unit's own numbers --
// combat.md's own citation on the two distinct `numThem` sources.
int effectiveMen(int health, int strength);

// ---- combat_MyRandom (`004c9200`) ----

// The ±20% noise roll `fpCavDismountedAttack`/`fpInfCharge` consume as
// `myRandomPercent(rng)*0.01`. Ports the roll->table-index idiom literally:
// `idx = (roll*10)/32768` using INTEGER truncating division (the same
// idiom `combat_LeaderDeathCheck`'s own `(iVar*100 + signcorrection)>>0xf`
// reduces to for a non-negative roll -- verified this task by reading that
// site's actual instructions: the "round(...)" wording combat.md/the plan
// use for this class of site describes a truncating divide-by-32768
// compiler idiom, not genuine round-to-nearest; ported as truncation here
// to match, per the plan's own "port the IDIOM faithfully since it biases
// the distribution" instruction).
int myRandomPercent(Rng& rng);

// ---- Cover (TERRFX.TXT's `Prepared`/`Natural` columns, terrfx.h's own
// citation, Task 9 -- the DRL engine's actual cover source, superseding
// combat.md's older Combat.c-side UNITTYPE-record reading, dead-engine per
// the Dyntrace verdict). Both functions below share `movement.h`'s
// `terrainEffectSum` resolution walk rather than re-implementing hex/
// terrain-id lookup a second time (DRY directive), and both degrade to 0
// (never invented, never a hard failure) when the hex/terrain/class doesn't
// resolve -- matching `terrainEffectSum`'s own "never invent a missing
// row's cost" contract, applied here as "assume no cover" rather than
// blocking the whole calculation on an unresolved terrain lookup.
//
// TWO DISTINCT SELECTION CONDITIONS, NOT ONE (Task 9 fix round, spec
// review: an earlier pass of this port conflated them under one
// `coverValue()` using only `unit.dugIn`, dropping BOTH real gates below --
// corrected reading two call sites' raw decompile again, condition by
// condition, not the note's own paraphrase). ----

// The CASUALTY formula's own cover selection
// (`combat_TakeEffectOfBeingShot` `004231c0`, lines ~58-65 / DRL twin
// `combat_DrlTakeEffectOfBeingShot` `00493a80`): Natural cover applies when
// the ATTACKER is taking return fire (`defenderIsBeingShot==false`,
// `param_3==0` in the original), OR `combatType==10`, OR the unit isn't dug
// in; Prepared applies ONLY when ALL THREE of (defender being shot AND
// combatType!=10 AND dugIn) hold. `combatType` is `g_CombatType`
// (`004ee800`, combat.md's own g_CombatType table) -- caller-resolved
// (this pure-math layer has no board/combat-sequencing state).
int coverForCasualty(const BattleUnit& unit, bool defenderIsBeingShot, int combatType,
                     const SpreadTable& unitTypes, const ScenarioMap& map,
                     const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                     const TransFxTable& transFx);

// `combat_FpInfDefendAndCavalry`'s own cover selection (`004c65a0` / DRL
// twin `FUN_00468eb0`): Prepared cover applies ONLY when the unit is dug in
// AND this is NOT a rear attack (`combat_AreWeAttackingFromTheRear`'s own
// result, `DAT_004ee810` -- combat.md's "Rear-attack question" section; the
// SAME flag `combat_TakeEffectOfBeingShot`'s own separate `a_rear_attack`
// gate reads at a DIFFERENT call site); Natural applies otherwise (a rear
// attack strips prepared cover regardless of dug-in status). **Task 10's
// own duty**: this is NOT derivable from `BattleUnit` alone -- the
// rear-attack per-direction log lives on the dead on-board struct's own
// `+0x70` field for Combat.c; the DRL equivalent offset is still OPEN per
// combat.md's own citation. `CombatResolver` MUST thread real rear-attack
// context through the CR pipeline before calling this, not default it to
// `false` silently.
int coverForFirepower(const BattleUnit& unit, bool rearAttack, const SpreadTable& unitTypes,
                      const ScenarioMap& map, const TileInfoTable& tileInfo,
                      const TerrFxTable& terrFx, const TransFxTable& transFx);

// ---- The four firepower variants (`combat_FirePowerAttackCalc`'s own
// per-class dispatch, combat.md "The four firepower variants") ----

// Every operand this struct doesn't resolve internally from `BattleUnit`
// (leader/weapon stats) is caller-supplied, ALREADY RESOLVED to a plain
// int: `Cwg2UnitRosterRec`'s own `weaponIdx`/`leaderIdx` join into
// WEAPON.TXT / the per-scenario `.LDR` roster respectively, but (a)
// WEAPON.TXT's `Power`/`HandtoHand` columns ARE typed SPREAD columns (this
// struct's own `weaponPower`/`weaponHthcf` fields could resolve internally
// given a `SpreadTable` -- kept as plain ints instead, matching the OTHER
// two fields' own constraint below, for one consistent call shape) while
// (b) leader influence has NO typed source yet: `.LDR`'s own cols 6-8 are a
// candidate triad ldr.md itself calls unresolved by POSITION ("which of the
// three is which was not established") -- the exact same class of open
// question `BattleUnit::stat7..stat11` already carries for the unit-stat
// cluster. Resolving `leaderIdx` -> influence is therefore this task's own
// boundary: formula.cpp ports the MATH (fully pinned), Task 10's
// `CombatResolver` (which has the roster/leader table in scope, this
// pure-math layer does not per the plan's library-layering rule) owns
// wiring the actual operand once that column identity lands. (Leader
// LOYALTY is a SEPARATE operand, used only by `surrenderOrDesertionCheck`
// below, which takes it as its own standalone `int` parameter rather than
// through this struct -- no firepower function reads it; an earlier
// `leaderLoyalty` field here was dead code, removed in Task 9's quality
// review fold-in.)
struct FirepowerInputs {
    int weaponPower = 0;      // WEAPON.TXT "Power" (`g_CombatWeaponPwrTable+0x2e`)
    int weaponHthcf = 0;      // WEAPON.TXT "HandtoHand" (`+0x36`) -- charge variant only;
                               // name-matched to the "Weap hthcf" debug label, not
                               // offset-confirmed against the column index (open, see .cpp)
    int leaderInfluence = 0;  // "Ldr Infl" (`+0x2e` on the leader table) -- column identity open, see above
    int cover = 0;            // `coverForFirepower()` above (NOT `coverForCasualty()` -- different
                               // gate, different call site) -- resolve with the real rear-attack
                               // context, do not default it
};

// `combat_FpInfDefendAndCavalry` (`004c65a0`) / DRL twin `FUN_00468eb0`
// (Task 9, CONFIRMED identical constants+op-order this task). Infantry/
// cavalry DEFENDING. Reads `unit.stat9`(health)/`stat10`(organization)/
// `stat11`(morale) and `unit.men` (current strength) -- the sequential-
// position hypothesis combat.md's Dyntrace section establishes for WHERE
// each `.UDT` column lands in the roster (43/43 exact) but explicitly
// leaves open WHICH named stat sits at which position; this port assigns
// them by the on-board struct's own byte ORDER (`+0x60..+0x64` =
// experience/quality/health/organization/morale, five CONSECUTIVE bytes)
// against the roster's own five consecutive slots (`+0x74/+0x78/+0x7c/
// +0x84/+0x88`, `+0x80` confirmed NOT part of the cluster) -- the only
// hypothesis either note offers, cardinality- and order-matched, not an
// invented guess. `stat9`=health, `stat10`=organization, `stat11`=morale
// per this same assignment (see `battle_state.h`'s own field comments for
// the position table); `stat7`/`stat8` (experience/quality) are read by the
// OTHER three variants below, not this one (statTerm needs all four of
// leaderInfl+experience+quality+morale, but this variant's own bodyTerm
// only needs health+organization -- matching combat.md's exact factor
// listing).
int fpInfDefendAndCavalry(const BattleUnit& unit, const FirepowerInputs& in);

// `combat_FpInfAttackAndCavalry` (`004c6970`) / DRL twin `FUN_004690c0`
// (Task 9, CONFIRMED identical constants+op-order this task, INCLUDING the
// chained integer `heightFactor` -- `(10-abs(heightDelta)*heightDelta)*10`
// computed in INTEGER arithmetic, THEN cast to double and scaled by
// `kStatSumPercentScale` -- not a dedicated 0.1 literal, per combat.md's
// own citation and the Task 3 fix it refers to). Infantry/cavalry
// ATTACKING (no cover term; a terrain-HEIGHT delta term instead).
// `heightDelta` is CALLER-resolved (`terrHeight(hexTo)-terrHeight(hexFrom)`,
// `DAT_005e176b`'s own per-hex byte grid on the Combat.c side) since no
// gamedata table exposes per-hex terrain height yet -- an open item this
// task does not invent a source for (flagged, not guessed; Task 10/11 must
// resolve a real height source or this factor stays a caller-supplied 0,
// the "hexFrom<0"/no-movement no-op case the original itself defines).
int fpInfAttackAndCavalry(const BattleUnit& unit, const FirepowerInputs& in, int heightDelta);

// `combat_FpCavDismountedAttack` (`004ca010`) / DRL twin
// `combat_DrlFpCavDismounted` (`0046a8f0`, ALREADY spot-verified per
// combat.md's own Dyntrace cross-check pin; RE-CONFIRMED independently this
// task via raw PE bytes rather than trusted from the existing note).
// Dismounted cavalry attacking (random-modulated via `combat_MyRandom`).
int fpCavDismountedAttack(const BattleUnit& unit, const FirepowerInputs& in, Rng& rng);

// `combat_FpInfCharge` (`004ca250`, renamed from `combat_WeapHthcf` per
// combat.md's own citation) / DRL twin `FUN_0046ab00`
// (`DRL_f_fire_power_inf_charge`, Task 9 CONFIRMED identical constants+
// op-order this task via raw disassembly -- both sides elide the final
// multiply chain from their own decompiled C, a `combat_MyRandom`-adjacent
// FPU-stack-passthrough artifact matching combat.md's own "double k1"
// methodology note; this task read the actual FLD/FMUL instruction stream
// for both functions directly to recover it). The melee/charge/HTHCF
// variant. `menBeingAttacked` is the CALLER-resolved defender-hex headcount
// (`DAT_004ee858`-equivalent, combat.md's Casualty formula citation) feeding
// `menRatio = trunc(unit.men / menBeingAttacked)`, 1.0 if zero.
int fpInfCharge(const BattleUnit& unit, const FirepowerInputs& in, int menBeingAttacked, Rng& rng);

// ---- Casualty formula (`combat_TakeEffectOfBeingShot` `004231c0` / DRL
// twin `combat_DrlTakeEffectOfBeingShot` `00493a80`, ALREADY verified per
// combat.md's own Dyntrace cross-check pin) ----

// `menKilled` is the CAPPED total this attack removes from the shot unit's
// strength (`min(origMen, trunc(rawMenKilled))`, combat.md's own citation);
// `killed`/`wounded` are the 6-way-split sub-totals (combat.md "Killed-vs-
// wounded split") that sum to `menKilled` (NOT `menKilled+1` -- the "+1"
// combat.md documents is applied by the CALLER, to the per-attack
// `g_AttackerCasualties`/`g_DefenderCasualties` bookkeeping total, not to
// this struct's own fields; Task 10 owns that addition).
struct CasualtyResult {
    int menKilled = 0;
    int killed = 0;
    int wounded = 0;
};

// `firePower`/`cover`/`numThem`/`origMen` are all CALLER-resolved plain
// ints (the pre-adjustment passes combat.md documents -- rear-attack/
// artillery-class multipliers, the defender-hex firepower "average-then-
// reapply" normalization -- are Task 10's `CombatResolver` concern, not
// this pure-math layer's; this function starts from the ALREADY-adjusted
// `firePower` value). `cover` MUST come from `coverForCasualty()` above
// (NOT `coverForFirepower()` -- a different gate, Task 9 fix round).
// `origMen` here is the EFFECTIVE-men figure (`effectiveMen()` above), not
// `BattleUnit::origMen`. One `Rng::roll` call, matching the original's
// single `rng_RandGame()` site for the whole split.
CasualtyResult applyCasualties(int firePower, int cover, int numThem, int origMen, Rng& rng);

// ---- Supply gate (`combat_FirePowerAttackCalc`'s own first check,
// combat.md "The four firepower variants": `unit+0x68==0 -> 0, "Out of
// supply"` on the on-board struct; the SAME test on the roster's own
// `+0x9c` per combat.md's Dyntrace section) ----

inline bool hasSupply(const BattleUnit& unit) { return unit.supply != 0; }

// ---- Surrender/desertion (`FUN_004c9b70`/`combat_SurrenderCheck`, shared
// trigger for CR 0xa/0x23 -- DRL twin `FUN_0046a490`/`DRL_f_surrender_
// check`, Task 9 CONFIRMED identical constants+op-order this task) ----

// `numUs`/`numThem` are the per-hex unit counts `FUN_004c7d40` (Combat.c)/
// its DRL twin resolve -- caller-supplied (this pure-math layer has no
// board/stacking awareness). `leaderLoyalty`/`morale`/`organization`/
// `health` are the checked unit's own stats (organization/health read
// straight off `BattleUnit`'s stat-cluster fields per the SAME positional
// assignment `fpInfDefendAndCavalry`'s own citation documents;
// `leaderLoyalty` ("Ldr Loyl", `+0x33` on the leader table) shares
// `FirepowerInputs::leaderInfluence`'s own open-column caveat (`.LDR`'s
// cols 6-8 unresolved-by-position triad) -- a standalone parameter here,
// NOT threaded through `FirepowerInputs` (this is the only formula that
// reads leader LOYALTY rather than influence).
bool surrenderOrDesertionCheck(int numUs, int numThem, int leaderLoyalty, int morale, int organization,
                               int health);

// ---- Leader-death check (`combat_LeaderDeathCheck` `00423af0` / DRL twin
// `combat_DrlLeaderDeathCheck` `00492e90`, Task 9 CONFIRMED identical
// constants this task) ----

// `DAT_005f3df8`'s own three-way context value (0/1/other -- combat.md's
// own citation: 0 is "normal combat context"; 1 and "other" are unnamed by
// any note read this task, kept as an opaque enum rather than invented
// labels).
enum class LeaderDeathContext { kNormal, kHigh, kOther };

// `chanceWounded = baseFactor(ctx) * pctCasualties * 100.0`, clamped
// [0,100] by the original's own assert pair (combat.md's own citation;
// ported here as a plain clamp rather than an assert, matching this
// codebase's "rules/ never throws during play" contract). The cavalry-class
// (`unitClass==3`) `roll>=95` sub-mechanic combat.md's own rand-call-site
// table flags as "not fully characterized" is DELIBERATELY NOT ported here
// -- this task's own read of the branch (`00423af0` lines ~58-68) suggests
// it forces the wound roll to always succeed for a rare high roll rather
// than gating eligibility as the existing note assumes, a reading strong
// enough to distrust the note but not strong enough to port with claimed
// fidelity; flagged as an explicit open item for whoever next touches this
// function, not silently dropped.
double leaderDeathChanceWounded(LeaderDeathContext ctx, double pctCasualties);

// The wound roll: `roll(0,99) < trunc(chanceWounded)`. Two separate
// `Rng::roll` calls total across a caller's own leader-death sequence (one
// here, one inside `leaderWoundAmount` below) -- matching the original's
// own two-`rng_RandGame()`-call shape (combat.md's rand call-site table:
// "leader-death/wound chance roll, PLUS a second roll sizing the wound").
bool leaderDeathRoll(double chanceWounded, Rng& rng);

// The wound-severity roll, only meaningful when `leaderDeathRoll` returned
// true: `round(roll*130/32768)` via the SAME truncating idiom
// `myRandomPercent` ports (0..129, combat.md's own citation) -- the amount
// `leaderHealth` (floor-clamped to 0 by the caller) drops by.
int leaderWoundAmount(Rng& rng);

// ---- Morale-value formula (`FUN_004c88c0`/`f_can_attack_calc` -- shared
// core of all three morale-check callers below; DRL twin `FUN_00469af0`/
// `DRL_can_attack_calc`, Task 9 CONFIRMED identical constants+op-order this
// task -- a NEW pin, not previously bit-traced per combat.md's own "Morale
// check dispatch" section) ----

// `leaderStat` is `leaderInfluence` for an ARTILLERY unit (`unitClass==2`)
// or `leaderLoyalty` otherwise -- the ORIGINAL's own branch selects which
// leader stat feeds this formula (`FUN_004c88c0`'s own artillery/non-
// artillery split), so the CALLER must pass the right one for `isArtillery`
// (this function does not itself know the unit's class). `heightDelta`
// shares `fpInfAttackAndCavalry`'s own open terrain-height-source caveat
// (caller-resolved, 0 if unavailable). `terrainModMoraleBoost` is the
// per-hex `.TMD` terrain-modifier "Morale" boost (`DAT_005e176c`-indexed on
// the Combat.c side, combat.md's own citation) -- NOT sourced from any
// gamedata table this task adds (no `.TMD` parser exists yet); 0 (the
// "no terrain mod applies" default the original itself uses) unless a
// caller resolves one.
double moraleCheckValue(int leaderStat, int morale, int heightDelta, int terrainModMoraleBoost,
                        bool isArtillery);

// The tri-state outcome every one of the three callers shares (combat.md
// "Morale check dispatch": "0 = no morale event, 1 = must retreat, 2 = a
// distinct 'critical' state"). `threshold` is `kBodyScaleDefend`
// (`FUN_004c7e40`, "attacker normal morale check"), `kBodyScaleAttack`
// (`FUN_004c81a0`, "morale level defend"), or `kMoraleThresholdStandFast`
// (`FUN_004c8010`, "defender stand-fast check") depending on which of the
// three original callers this port-side call site corresponds to (Task 10's
// own concern: which check fires for which CR step, per combat.md's morale
// dispatch section).
enum class MoraleOutcome { kNoEvent, kMustRetreat, kCritical };
MoraleOutcome moraleOutcome(double value, double threshold);

}  // namespace cwg2
