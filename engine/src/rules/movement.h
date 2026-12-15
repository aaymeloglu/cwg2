#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/rule_tables.h"
#include "rules/stat_roller.h"

namespace cwg2 {

std::array<int, 7> mhxCodeDigits(int code);  // 00499de0, centre then six sides

// (col, row) lies on `map`'s board (S15-D24: the one neighbour/hex bounds test).
inline bool inMapBounds(const ScenarioMap& map, int col, int row) {
    return col >= 0 && col < map.info.xsize && row >= 0 && row < map.info.ysize;
}

// The result of an issued order: `ok` false means the order was rejected
// and did nothing; `reason` is a message-strip/rejection-modal string (may
// be empty -- some rejections have no captured verbatim text yet, matching
// battle_screen.cpp's own "" fallback convention for uncaptured hints).

// The original attack refusal code -- the key 00490330 switches on (jump table
// 4903f4). A rejected attack carries it so ONE table
// (rules/presentation.h attackRefusalFeedback) decides the feedback. kNone: no
// original code -- a port-only gate (invalid index, wrong side, already fired,
// target occupancy) or a non-attack order. Codes 4, 8 and 9 have no live
// producer and no enumerator; 11 and 12 none either.
enum class AttackRefusal : int {
    kNone = 0,
    kNoPath = 1,             // string 40: melee no path / 00491760; ranged Attack MP
    kNotWorthy = 2,          // string 41: 00464e50; melee also 004651c0
    kNoSupply = 3,           // string 42: supply <= 0
    kChargeRefused = 5,      // 00464a70's own modal (pool short / confirm declined), then No_sir
    kChargeNoSupply = 6,     // string 44: supply - Charge - 1 < 0
    kChargeLosingHeart = 7,  // string 39
    kLimbered = 10,          // silent (bare ret at 4903f3)
    kOutOfReach = 0xb,       // No_sir only
    kLineOfFire = 0xc,       // No_sir only
    kNight = 0xd,            // string 187
    kNoSafeFallback = -1,    // melee flank probe; WARNING 0x65 not answered Yes, then No_sir
};

struct OrderResult {
    bool ok = false;
    std::string reason;
    AttackRefusal refusal = AttackRefusal::kNone;
};

// state_MoveStepLegalCost's own "infinite/blocked" sentinel (0045e900,
// orders.md "Stacking gate"): a step this expensive can never be affordable
// (no unit's MP pool reaches five digits), so it doubles as "impassable" for
// every caller here, matching the original's own reuse of one sentinel for
// both "blocked by stacking" and "blocked by unresolved terrain".
inline constexpr int kBlockedMoveCost = 99999;

// Stage 13 T1 pin, orders.md: UNITTYPE.MP is the configured allotment;
// unresolved, noninteger or nonpositive values never grant a both-ZOC step.
std::optional<int> configuredUnitFullMp(const BattleUnit&, const SpreadTable&);
// 0045d950: the first occupant is visible and belongs to the other side.
bool enemyOccupied(const BattleState&, int side, int hexId);
// 0045d7c0/0045d860: first-occupant ownership (enemyOccupied), then any qualifying projector.
bool isZocHex(const BattleState&, int side, int hexId,
              const SpreadTable&, const ScenarioMap&);
// Precondition: 0 <= cost <= mp. Executor 0045c1e0 collapses remainder 1 to 0.
int mpAfterDebit(int mp, int cost);
// Shared axial distance; unchanged arithmetic hoisted from combat.cpp.
int hexDistance(int fromHexId, int toHexId);

// 00475620: the original's playable test (row <= H-2, col <= W-2, odd column row >= 1).
bool originalHexOnMap(const ScenarioMap& map, int col, int row);

// The hex id encoding every reader shares, col*100 + row (00475510 composes,
// 00475530 splits with idiv: truncating, so -1 splits to (0, -1)).
inline std::pair<int, int> hexColRow(int hexId) { return {hexId / 100, hexId % 100}; }
inline int hexIdOf(int col, int row) { return col * 100 + row; }

enum class MoveAdmission { blocked, transitOnly, open };
struct MoveStepContext {
    int fromHexId = -1;
    int toHexId = -1;
    int originalOriginHexId = -1;
    int remainingMp = 0;
};
struct MoveStepPreview {
    MoveAdmission admission = MoveAdmission::blocked;
    int terrainCost = kBlockedMoveCost;
    int resultMp = 0;
};
// Ordinary movement only: immutable state, fixed command origin, actual MP.
MoveStepPreview evaluateMoveStep(const BattleState&, int unitIdx,
    const SpreadTable&, const ScenarioMap&, const TileInfoTable&,
    const TerrFxTable&, const TransFxTable&, const MoveStepContext&);
struct MovePathPreview {
    OrderResult result;
    int originHexId = -1;
    int destinationHexId = -1;
    std::vector<int> path; // excludes origin; exact supplied order
    int terrainCost = 0; // raw cost, excluding collapsed one MP
    int executionDebit = 0;
    int resultMp = 0;
};
MovePathPreview previewMovePath(const BattleState&, int unitIdx,
    std::span<const int> path, const SpreadTable&, const ScenarioMap&,
    const TileInfoTable&, const TerrFxTable&, const TransFxTable&);

// The MP cost of the CURRENTLY-selected unit stepping from `fromHexId` ONTO
// `toHexId` -- state_ComputeHexMoveCost(unit, D=toHexId, S=fromHexId), per
// re/notes/orders.md's "STATIC PIN (Stage 9, 2026-09-08)" (Stage 10 Task 2
// closes the model; superseding the earlier "sums per-hex Move, no road/
// climb term" reading this comment carried through Stage 9). Order of
// operations, matching the pin's own numbered steps exactly:
//
//  1. SEED = terrainEffectSum(..., toHexId, &TerrFxRow::move) (state_Build-
//     TerrainEffects(unit, D), 00414c40): decomposes D's terrain word
//     MapHex::u2 (hex +0xc; Stage 14 Lane D),
//     sums every decomposed id's own Move (the port's pre-Stage-10 model,
//     now CONFIRMED correct for the seed step -- pin Headline 2 point 1:
//     "Move/Form/Attack/Flee/... all +=" for every resolved id).
//  2. LEGALITY (stepAdmits, shared with fleeStepCost): first 00415520, the
//     hexside test (414e9e; #232): a land unit may not cross a side of D
//     whose two digits of MapHex::u12 facing S are both water, unless D's
//     .TMD row has column 1 > 0. Then 00415680 (414ec8) with flag 0: the
//     seed's Move must be in [1, 19] inclusive (a seed of 20+ is real
//     shipped data too, e.g. some Unlimbered-formation rows), and D must
//     pass the coast ladder on its 7-digit u12 (#258; coastLadderAdmits,
//     4156fd..): every step refuses ENTERING a hex the ladder refuses, not
//     just stopping on it. Either refusal gives kBlockedMoveCost.
//  3. ROAD-FOLLOWING (pin step 3, `FUN_00415200(D, S)`): `directionToward
//     (toHexId, fromHexId)` finds the direction FROM D TOWARD S (nullopt
//     for a non-adjacent pair: no road-following then; step 2's hexside test
//     refuses such a pair except on its .TMD col-1 arm, and evaluateMoveStep
//     requires adjacency before calling). Read D's
//     `MapHex::roadCode` 7-digit field at that side (leading digit = road
//     TYPE, not a side; side k = digit at 10^(5-k) of the trailing six); if
//     that digit is nonzero, resolve the TERRFX id via the first bit
//     present in D's terrain word `MapHex::u2` (00415200's param_1[3] =
//     hex +0xc; Stage 14 Lane D) in probe order Road -> Major
//     Road -> Sunken Road -> City (`kTerrFxRoadBit` etc., gamedata/
//     terrfx.h); else the same probe over `MapHex::railCode` with Rail ->
//     Un-Rail; else no road/rail id -- cost stays the seed.
//  4. THE ROAD LOOP (414f09..415099, 00414b30; #233): with a road/rail id,
//     the cost is rebuilt over the ids of D's word without Stream and
//     River: the road's own row adds its Contig (unless 0 or 888), and any
//     row whose Contig is 888 (Abatis) adds 2. A total below 1 restores
//     the seed. So an abatis on a road costs Contig + 2. Shared with
//     fleeStepCost (roadFoldedCost).
//  5. ZOC is enforced by evaluateMoveStep (00414e30; Stage 13 T1 pin):
//     both endpoints in ZOC require configured full MP and destination
//     distance <= 1 from the fixed command origin.
//  6. Enemy occupation is handled by evaluateMoveStep's admission gate;
//     this function stays pure terrain cost, also used by displacement.
//  7. CLIMB (pin step 7): if the (possibly road-overridden) cost is nonzero
//     and D's elevation exceeds S's (`MapHex::elevGrid`), add the
//     difference; descending is free. Requires both `fromHexId` and
//     `toHexId` to resolve to a real hex -- an unresolved `fromHexId`
//     (out-of-bounds, a synthetic-test placeholder, etc.) skips the climb
//     term rather than inventing an elevation delta.
//
// Retreat-candidate ADMISSION reads Flee via `retreatAdmits` (#37), never
// this function. The Flee column's PARALLEL treatment in 00414e30 (the
// executor's useFlee slot) is `fleeStepCost` (Stage 44); the two share the
// legality (stepAdmits) and the road loop.
//
// Final result: `cost > 0 ? cost : kBlockedMoveCost` -- kBlockedMoveCost
// semantics are preserved everywhere a prior stage's caller already relied
// on them (never throws, never invents a number for an unresolved hex/
// unit/class/row).
int moveCost(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
            const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
            int fromHexId, int toHexId);

// The result of resolving+summing one TerrFxRow field across `hexId`'s
// resolved terrain id(s) (see terrainEffectSum below): `resolved` false means
// the hex/unit/class didn't resolve to ANY row (never invent a value in that
// case -- moveCost's own "never invent a missing row's cost" contract);
// `total` and `allRowsNonZero` are only meaningful when `resolved` is true.
//
// Stage 10 Task 5: `allRowsNonZero` is populated by the SAME per-row walk
// that builds `total` (no second resolution pass) -- true iff every folded
// row's own `field` value was nonzero. This is the shape the Dig In?/Rest
// TERRFX.TXT columns actually need: [RE 00414c40] `state_BuildTerrainEffects`
// copies an all-zero default record (`DAT_004edb10`, confirmed zero at raw
// PE file offset 0xebf10) into the seed, then sets `_DAT_00501fd8`
// (Dig In?, record +0x20) and `_DAT_00501fdc` (Rest, +0x24) to 1 -- i.e. the
// seed STARTS true; [RE 004149e0] the per-row fold zeroes each of those two
// fields when THAT row's own value is 0 (`if (in_stack_0000008c == 0)
// _DAT_00502178 = 0;` for Dig In?, the same shape for Rest) and never adds
// to either -- an all-rows BOOLEAN, not a sum. Every other field (Morale
// included, `_DAT_00502190 += in_stack_000000a4` in the same function) IS
// summed, matching `total` above unchanged.
struct TerrainEffectSum {
    int total = 0;
    bool resolved = false;
    bool allRowsNonZero = true;
};

// The Dig In?/Rest legality predicate (Stage 10 Task 5): see
// TerrainEffectSum::allRowsNonZero's own citation above for why this is an
// all-rows boolean rather than `sum.total != 0`. False whenever the hex/
// unit/class didn't resolve to any row -- never invent a value for an
// unresolved case (matching every other reader's contract in this file).
bool terrainAllRowsNonZero(const TerrainEffectSum& sum);

// Stage 10 Task 4: the extra context terrainEffectSum's own [RE 00414bc0]
// `.TMD` overlay needs beyond what its other parameters already carry. Only
// the Attack column's overlay term is conditional on it (`if (weaponRange ==
// 0) Attack += col2`, FUN_00414bc0:27-29 -- the original's own sixth call
// argument, state_BuildTerrainEffects's own attacker-weapon Range read at
// `00414c40.c:44`); every other column applies unconditionally. Default
// `-1` ("unknown range") means "no Attack overlay" -- matching the original
// exactly for a caller that genuinely has no weapon context (e.g. the
// dig-in/rest/formation-toggle/morale readers below, none of which ever
// resolve `&TerrFxRow::attack`), and safe for combat.cpp's own Attack
// reader to override with the attacker's REAL weapon Range (0 = melee, this
// codebase's own established reading -- combat.cpp's `Melee weapons read
// Range==0` citation).
struct TerrainModContext {
    int weaponRange = -1;
};

// Shared core of moveCost's own terrain-id resolution (MapHex::u2 ->
// terrFxIdsForMask -> per-id TerrFxTable::find, SUMMED across every resolved
// id per terrFxIdsForMask's own tier-2 fallback contract), generalized to ANY
// TerrFxRow field via pointer-to-member rather than moveCost's own hardcoded
// `->move` read -- Task 8.5 needs the SAME resolution walk for the "Form"
// column (formation-toggle MP cost, terrfx.h's own citation on why Form
// lines up with Move at the next 4-byte stride) and moveCost's own `move`
// field is now just one caller of this. Unlike moveCost, this does NOT apply
// Move's own "strictly positive or blocked" gate -- that's movement-specific
// (a >0 requirement doesn't make sense for a formation-change cost, where 0
// is a perfectly legal "free to toggle here" reading); callers apply their
// own field-specific interpretation of `resolved`/`total`/`allRowsNonZero`.
//
// Stage 10 Task 4: AFTER the tier-2 sum above (and before ANY caller-side
// gate, e.g. moveCost's own `max(seed, 0)`/[1,19] clamp), applies `hexId`'s
// own `.TMD` terrain-mod row as a flat per-field overlay -- [RE 00414bc0]
// (the caller-frame layout: the 25-dword effects record at frame +0x8, the
// 5-column `.TMD` row at +0x6c..+0x7c, the weapon Range at +0x80) called
// from [RE 00414c40:99-121] (the `terrModIdx` range check `[0, 0x48)` off
// hex-record +0x94, i.e. MapHex::terrModIdx in [0,71]; 99999 and 72+ both
// fail this check and get no overlay). `map.terrainMods[terrModIdx].raw`
// columns 0-4 map to six struct fields (re-derived directly from
// FUN_00414bc0's own `_DAT_0050203x = _DAT_0050203x + in_stack_xxx` stores
// against the frame layout above):
//   col 0 -> Morale               (+0x38 = _DAT_00502058 += col0)
//   col 1 -> Move (unconditional) (+0x10 = _DAT_00502030 += col1)
//   col 1 -> Flee (unconditional) (+0x1c = _DAT_0050203c += col1) --
//     ported (Stage 14 #37, TerrFxRow::flee; consumer: retreatAdmits).
//     Stage 13 T1's raw-byte pin confirms +0x1c: 0045c1e0 selects that slot
//     when useFlee is set (0045c511; see terrfx.h).
//   col 2 -> Attack, ONLY when `ctx.weaponRange == 0` (+0x18 =
//     _DAT_00502038 += col2, gated by `in_stack_00000080 == 0` -- the
//     caller's sixth argument, the attacker's weapon Range)
//   col 3 -> coverNatural          (+0x2c = _DAT_0050204c += col3)
//   col 4 -> coverPrepared         (+0x28 = _DAT_00502048 += col4)
// digIn/rest/form are untouched -- FUN_00414bc0 never writes those record
// offsets. A row with fewer than 5 columns (a malformed/hand-built test
// fixture) is treated the same as "no overlay", never invents a value.
//
// Stage 14 Lane D [RE 00414c40 -> 004147a0(hex+0xc)]: the decomposed word is
// the hex's own MHX field-2 terrain word `MapHex::u2`, never the TILEINFO-
// derived `effectiveTerrFxMask` (which drops the Grass bit on every shipped
// tree hex, e.g. u2 32769 Grass|Tree vs tile mask 32768). `u2 == 0` resolves
// nothing. `tileInfo` is no longer read: after Lane D no rules code reads
// TileInfoTable at all (every rules/ mention only forwards it). It stays in
// the signature to avoid a large signature sweep, tracked as a ledger WATCH
// row (added at T8).
// The hex a melee attacker carries while lifted (004974c0 writes +0x8c/+0x90/+0x94 = -1; spec B7). Its
// terrain record is the original's cell -1 (and, for the cavalry block's (-1, -1) read, cell -101): zero on
// shipped data, so terrainEffectSum resolves it as the all-zero template with .TMD row 0 overlaid (combat.md
// Stage 16 T1 Q15). hexAt(kLiftedHexId) is null, so its elevation reads 0. A unit never leaves resolveAttack
// lifted. The melee retreat check no longer reads it (#125 DEVIATION) except under the oracle replay's
// AttackTestSeam::originalLiftedRetreatCheck.
inline constexpr int kLiftedHexId = -1;

TerrainEffectSum terrainEffectSum(const BattleUnit& unit, const SpreadTable& unitTypes,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo,
                                  const TerrFxTable& terrFx, const TransFxTable& transFx, int hexId,
                                  int TerrFxRow::*field, TerrainModContext ctx = {});

// UNITTYPE "Class" 0xb/0xc (Frigate/Gunboat): the naval classes every
// original naval test reads (00415680 41581c..415830, retreatCheck's
// 00463f20 reprieve exclusion, ai_DrlGroupHasNavalUnit). Lives here, the
// cycle-free shared home (combat.h and ai_planner include movement.h).
constexpr bool isNavalClass(int unitClass) { return unitClass == 0xb || unitClass == 0xc; }

// 0045acf0 chooses the water variant for supply icons on this terrain.
bool usesWaterSupplyIcon(const ScenarioMap& map, const MapHex& hex);

// Retreat-candidate terrain admission, FUN_00415680 called with flag 1 by the
// live retreat search (0048a490 -> 004dca30). Pure: Flee (+0x1c, plus .TMD
// col 1) must lie in [1,19]; Move is never read. Then the routine's naval and
// coast-code guards on MapHex::u12 (MHX field 12, hex +0x6c+0xc) and the .TMD
// land override, in original order (re/notes/orders.md Stage 14 pin, P-1).
// Unresolved terrain refuses. Occupancy/stacking are admitsOnOriginalMap's job.
bool retreatAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                   const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                   int hexId);
// The same routine called with flag 0 (reinforcement arrival, 004c0320 -> 004dca30(..., 0)): Move
// (effect +0x10) must lie in [1,19] instead of Flee (4156cb je 4156e7..4156f3); the tail is shared.
bool arrivalTerrainAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                          const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                          int hexId);

// UNITTYPE.TXT "Stack" column. Originally combat.cpp's own reader (Stage 7
// Task 9 Wave 2, resolveAttack's defender-slot-ordering citation: corpus-
// verified 2 for Artillery/Horse Artillery/Heavy Mortar (classes 7/8/10), 0
// for Heavy Artillery (class 9) and the two naval classes (11/12), 1 for
// every land arm (classes 1-6)) -- HOISTED here (Stage 7 Wave 5 Task S):
// movement.cpp's own stack-pair admission gate below needs the identical
// accessor, and `cwg2_rules`'s layering (combat.h includes THIS header, not
// the reverse) means this is the only cycle-free shared home. combat.cpp
// keeps using it via that include.
int unitStackOf(const BattleUnit& u, const SpreadTable& unitTypes);

// [RE 0045bd70:30] state_ValidateMoveOrder's own first check, before any
// path work: a routed unit (BattleUnit::outcomeCode==2) is refused a move
// order outright via FUN_00483e50(0x66,3,0,DAT_005e10ac,DAT_005e0d4c).
// DAT_005e0d4c is g_ResourceStringCache slot (0x5e0d4c-0x5e0ab0)/4 = 0xa7;
// re/export/decomp/0041a570_FUN_0041a570.c:203's own loader call,
// FUN_0041cb10(0xa7,0xa7), gives resourceId 0xa7(167) too -- RT_STRING
// block 167/16+1=11, string_11.txt id 167 (its own embedded line break
// collapsed to the literal whitespace already there, per the source file).
inline constexpr const char* kRoutedMoveRefusal =
    "Sorry, General. We love our country so much, we are running back to it!";

// FUN_004dca30's occupancy==1 branch (Stage 7 Wave 5 Task S, [RE
// FUN_004dca30] + owner ruling -- see `legalMoves`' own citation for the
// full wiring story, corrected by Stage 10 Task 2b below): whether a unit
// whose UNITTYPE "Stack" value is `moverStack` may ENTER (as a move's own
// DESTINATION -- Task 2b's own correction, see `legalMoves`) a hex that
// already holds exactly ONE FRIENDLY unit whose Stack value is `occStack`
// (the caller has already separately resolved the occupancy==2 cap and the
// enemy-occupant/same-unit cases -- FUN_004dca30's own earlier branches,
// both already ported before this predicate runs). The original:
// occStack==0 -> refuse; moverStack==0 -> refuse; moverStack==occStack ->
// refuse; else allow. Net, from unitStackOf's own corpus values:
// infantry+cavalry blocked (1==1), artillery+artillery blocked (2==2),
// infantry+artillery allowed (1 vs 2), Heavy Artillery/naval never pair
// with anything (Stack==0 always refuses, on either side of the pair). A
// negative Stack reading (unitStackOf's own -1 "column/row unresolved"
// sentinel) never gates -- a fixture/scenario that doesn't model the Stack
// column isn't evidence the original found the pair incompatible, and the
// real corpus always resolves.
//
// NAVAL-CLAUSE CHECK (Task S's own brief asked this be verified before
// wiring the gate in; re-verified unaffected by Task 2b's own transit/
// endpoint split): orders.md's "Stage 7 Task 1 full re-read" separately
// documents a DIFFERENT class-conditioned clause in the original
// (state_MoveStepLegalCost, keyed on the MOVER's own class==0xb/0xc under a
// mode flag never live for an ordinary move) that blocks naval movers from
// ANY occupied friendly hex. This port never ported that clause -- grepped,
// confirmed absent -- so there was nothing to fold here; the Stack==0 rule
// above SUBSUMES its effect for an ordinary move regardless (a naval
// mover's own Stack is always 0, so `moverStack == 0` alone refuses it
// against ANY friendly occupant, matching-and-then-some what the unported
// clause did) and additionally reaches the occupant-is-naval direction the
// original clause never modeled (occStack==0), which the owner's own
// endpoint ruling below already sanctions.
bool stackPairAllowed(int moverStack, int occStack);

// state_FloodFillMoveRange (0045e520, orders.md §3a): a Dijkstra flood-fill
// from the unit's own hex, budget = its CURRENT `mp`. Returns hexId -> the
// cheapest total cost to reach it (the origin hex is always included, cost
// 0, even though the original never "moves" onto it -- callers that need
// "destinations excluding the origin" filter that out themselves). Equal
// costs leave the open list in insertion order (0045e340, #231), so an
// equal-cost route takes the predecessor expanded first (movement_flow.cpp).
//
// STAGE 10 TASK 2b -- TRANSIT vs. ENDPOINT, corrected wiring: a hex already
// at the 2-unit stacking cap (state.unitsAt().size() >= 2, all-friendly
// since occupants of one hex are always the same side -- map_renderer.cpp's
// own comment) is blocked OUTRIGHT, as both transit and endpoint -- this,
// plus the separate enemy-occupied block below, is the ORIGINAL's own
// COMPLETE admission gate for reachability (`state_MoveStepLegalCost`
// 0045e900, orders.md:183-189 "Stacking gate -- enforced INSIDE
// reachability"; the exhaustive "Stage 7 Task 1 full re-read" found no
// occupant-CLASS/Stack-pair read anywhere in that function, only this
// class-agnostic cap-2). A hex holding exactly ONE friendly occupant that
// `stackPairAllowed` refuses (Stage 7 Wave 5 Task S's own gate, [RE
// FUN_004dca30] + owner ruling) is a REAL, ENTERABLE hex -- the real
// terrain cost from `moveCost` still applies, a path may freely TRANSIT it
// -- but it is EXCLUDED from this function's own returned map: it may never
// be a move's own DESTINATION. Task S's original framing wired
// `stackPairAllowed` as a uniform ADMISSION gate (blocking transit too);
// Andy's 2026-09-09 ruling ("movement should operate like the original")
// corrects that -- the original's own `FUN_004dca30` pair predicate is
// wired only into AI movement, combat displacement, reinforcement arrival,
// and the editor, never into the human click-move reachability flood at
// all, so a uniform TRANSIT block was never faithful; a uniform ENDPOINT
// block is the owner's own deliberate generalization of the SHIPPED game's
// observed "two infantry cannot stack" refusal (play-verified, the actual
// class-pair gate's own code site remains unfound -- GH #15) onto every
// destination this port's admission gate can reach, without inventing a
// transit rule the original never had. A step (of either kind) is only
// taken if the running total still fits the unit's `mp` budget.
//
// PORT DIVERGENCE (disclosed, not chased -- GH #15): the original's own
// flood marks a transit-only hex REACHED (state_FloodFillMoveRange's own
// "reached" flag has no endpoint/transit distinction at all), so it would
// render SHADED reachable in the original, with only the actual CLICK
// refused by whatever unfound site enforces the class-pair rule. This
// port's `legalMoves` instead omits a transit-only hex from its own result
// set outright, so the shading overlay (map_renderer.cpp, keyed off this
// same map) greys it out along with every other non-destination -- a
// deliberate simplification (this port has no separate "shaded but
// unclickable" render state to reproduce the original's finer distinction
// with), not a fidelity claim about the original's own shading.
//
// AI CONSUMER (ai_turn_driver.cpp's `closestReachableHexToward`, via
// `devMoveRangePtr()`): reads this SAME destinations-only map to pick a
// candidate hex, so its own candidate set shrinks by exactly the
// transit-only exclusion above too -- unchanged semantics, no separate
// wiring for the AI seat.
//
// Enemy-occupied hexes are blocked for ordinary movement. Stage 13 T1
// pins FUN_00415420 as the terminal attack/form cost, not an ordinary-move
// exception; 00414e30's fourth argument bypasses ZOC for displacement.
// Range/path use raw costs for ranking but actual post-debit MP for every
// edge: unlike original flood 0045e520, they stop at collapsed remainder 1.
// ROUTED UNITS (Stage 10 Task 9, [RE 0045bd70:30]): a routed unit
// (BattleUnit::outcomeCode==2) gets an EMPTY map -- not even its own origin
// hex. The original never runs its own flood-fill at all for a routed unit
// (state_ValidateMoveOrder's hard block above is the FIRST thing it does,
// before state_ComputeMovePath is ever called), so there is no original
// "reached set" to match byte-for-byte here; an empty map is this port's
// own choice for "nothing reachable" (cleanest for the shading overlay,
// which greys out every hex when the map is empty -- matching a routed
// unit's own real-game unselectability for movement purposes) rather than
// inventing a single-origin-hex reading the original never produces. Both
// `legalMoves` and `computeMovePath` share this gate via their common
// `floodFillMoveRange` core (movement.cpp) -- so does the AI seat's
// `closestReachableHexToward` (ai_turn_driver.cpp), which reads this SAME
// map via `devMoveRangePtr()`, with no separate wiring needed.
std::unordered_map<int, int> legalMoves(const BattleState& state, int unitIdx,
                                        const SpreadTable& unitTypes, const ScenarioMap& map,
                                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                        const TransFxTable& transFx);

// Returns remaining MP per hex for legalMoves' flood in the strict-stacking mode of
// 0045e900 (DAT_004f40f8 = 1, orders.md "Stage 7 Task 1 full re-read"): a hex holding
// ANY unit of the mover's side is blocked as transit and endpoint. 00491260 rung 2
// (4912da..491379, combat.md Q1) probes this first, with the budget 0045e520 takes for
// param_3 = -1: the unit's live MP (+0xa0). The origin's entry is the unit's MP.
std::unordered_map<int, int> strictStackingMoveRange(const BattleState& state, int unitIdx,
                                                     const SpreadTable& unitTypes, const ScenarioMap& map,
                                                     const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                                     const TransFxTable& transFx);

// The six neighbors of (col,row) in this game's own staggered layout --
// movement.cpp's own private `neighborsOf`, promoted to a public API (Task
// 8.5): the supply-pool ladder's friendly-neighbor-count gate
// (FUN_00415960, orders.cpp's own citation) needs the SAME hex-topology
// walk legalMoves' flood-fill already uses, and duplicating it a second
// time in orders.cpp would violate the project's DRY directive for no
// reason -- unlike battle/hex_geometry.h (still out of reach: `cwg2_rules`
// links PUBLIC `cwg2_gamedata` ONLY), this lives in the SAME library. Out-
// of-bounds neighbors are NOT filtered here (callers already do their own
// map.info.xsize/ysize bounds check, matching floodFillMoveRange's own
// pattern) -- this is pure hex-grid arithmetic, no map awareness.
std::array<std::pair<int, int>, 6> hexNeighbors(int col, int row);

// [RE orders.md: STATIC PIN step 3 / FUN_00474650] The direction index d in
// 0..5 such that hexNeighbors(col(fromHexId), row(fromHexId))[d] ==
// (col(toHexId), row(toHexId)) -- i.e. the side of `fromHexId` that faces
// `toHexId`. std::nullopt when `toHexId` isn't one of `fromHexId`'s six
// neighbors. hexId decoding is the same col*100+row scheme hexAt uses.
// This is the STATIC PIN's own road-following step: state_ComputeHexMoveCost
// resolves this direction (its own FUN_00415200) to read the destination
// hex's roadCode/railCode side-digit at that index. NOT combat.cpp's
// kOppositeDir -- that's a fixed rotation over an ALREADY-known direction,
// not a lookup from two hex ids; do not reuse it here.
std::optional<int> directionToward(int fromHexId, int toHexId);

// Safe hexId -> MapHex lookup (col*100+row encoding, map.cpp's own
// column-major storage: index = col*ysize+row, matching every other reader
// in this codebase -- map_renderer.cpp's renderTerrain/renderUnits use the
// identical formula). nullptr on any out-of-bounds hexId rather than UB;
// rules/ never throws during play. Promoted out of movement.cpp's own
// anonymous namespace (Stage 7 Task 9): combat.cpp's AttackResult
// presentation-field population and the battle screen's video-clip bridge
// both need the SAME hexId->MapHex lookup movement.cpp's own flood-fill
// already had privately -- duplicating it a third time would violate the
// project's DRY directive for no reason.
const MapHex* hexAt(const ScenarioMap& map, int hexId);
// The same lookup on a writable map (the battle's live map: rules/abatis_strip.h).
inline MapHex* hexAt(ScenarioMap& map, int hexId) {
    return const_cast<MapHex*>(hexAt(static_cast<const ScenarioMap&>(map), hexId));
}

// The cheapest hex-by-hex path from the unit's current hex to `toHexId`
// within its current MP budget (Dijkstra, sharing legalMoves' own flood-
// fill core so the two can never disagree on reachability). Empty if
// `toHexId` isn't in `legalMoves`' own result set -- which, per that
// function's own Stage 10 Task 2b citation, now ALSO means empty when
// `toHexId` is a real, reachable hex that a path may only TRANSIT (a
// single friendly occupant `stackPairAllowed` refuses): `toHexId` itself
// is never a legal PATH ENDPOINT, even though a path to some hex beyond it
// may legitimately step through it (see the corpus route through
// 6837/6836/6835/6834 to 6931, movement_test.cpp). The caller-side
// contract this empty return already had (battle_screen_input.cpp's click
// handler, executeMove below) treats it identically either way: "not a
// legal destination", no separate error shape needed. Otherwise
// `result.back() == toHexId`; the origin hex is NOT included (every entry
// is a hex actually STEPPED INTO) -- battle_screen.cpp's own move-animation
// consumer walks this list one hex per animation tick, recentering the
// camera on any step that falls outside the viewport (orders.md's "MOVE
// EXECUTOR" per-step recenter rule).
std::vector<int> computeMovePath(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                 const ScenarioMap& map, const TileInfoTable& tileInfo,
                                 const TerrFxTable& terrFx, const TransFxTable& transFx, int toHexId);

// One undoable action's restoration data: a full BattleUnit snapshot (the
// ORIGINAL restores its whole 62-dword roster record wholesale rather than
// a hand-picked position+MP subset -- orders.md §4's own "the original is
// simpler than a bespoke undo stack: it snapshots everything and restores
// everything" framing, mirrored here at BattleUnit granularity) plus every
// vpOwner hex-ownership flip the action caused, so undo can roll those back
// too (state_ExecuteMoveOrder's own VP-ownership writer, orders.md's "MOVE
// EXECUTOR" section -- unconditional, immediate, no message, so a move that
// steps through 3 hexes can flip up to 3 owners).
struct UndoEntry {
    int unitIdx = -1;
    BattleUnit before;
    // hexId -> the owner it had BEFORE this action (nullopt = unowned
    // before). Replayed in order at undo time.
    std::vector<std::pair<int, std::optional<int>>> vpOwnerBefore;
};

// Multi-level undo stack -- Andy's port directive (orders.md §4: "prefer
// full multi-level undo (a stack), cleared by the same barrier orders
// (attack/dig-in/rest)... falling back to the original's faithful single-
// level model only if the clearing semantics prove unsound for a stack").
// A stack is sound here: every entry is a self-contained snapshot of the
// ONE unit it moved/re-formed plus that action's own vpOwner deltas, so
// popping entries newest-first restores each action's precondition exactly
// regardless of how many other units acted in between (unlike the
// original's single 25-dword command-record slot, this port's stack never
// needs to "flush a stale pending command" -- push always succeeds).
// Owned by the UI layer (BattleScreen), NOT BattleState itself -- Task 8's
// own brief frames undo as this task's concern, and BattleState stays the
// lean "board + accumulators" authority Task 5/7 established; Task 10's
// attack handler and Task 8.5's dig-in/rest handlers call clear() on the
// SAME instance BattleScreen already owns.
class UndoStack {
public:
    void push(UndoEntry entry) { entries_.push_back(std::move(entry)); }
    bool empty() const { return entries_.empty(); }
    // Attack/dig-in/rest barrier orders (orders.md §4's exhaustive clearing-
    // condition pin) call this -- Task 10/8.5 own the actual call sites;
    // this class only owns the mechanism.
    void clear() { entries_.clear(); }

    // Pops and replays the most recent entry's restoration data onto
    // `state`. No-op (returns false) when empty -- matches
    // g_UndoSnapshotPending's own "gated, refused silently" contract
    // (orders.md §4's undo-restore citation): the port's own undo BUTTON
    // greys out on empty() rather than ever calling this with nothing to
    // undo, but this stays defensive regardless.
    bool undoLast(BattleState& state);
    // The unit undoLast would restore (g_UndoUnitIndex), or nullopt when empty.
    std::optional<int> lastUnit() const {
        return entries_.empty() ? std::nullopt : std::optional<int>(entries_.back().unitIdx);
    }

private:
    std::vector<UndoEntry> entries_;
};

// 0044a670, "can this unit still do anything" (stage45-pins-unit-cycling.md Q11): false at MP 0; true
// when, on its own hex, the Attack cost (state_BuildTerrainEffects 00414c40 +0x18, with the unit's own
// weapon Range for the .TMD term) or the Form cost (+0x14) lies in 1..MP, or a step onto one of the six
// neighbours costs 1..MP (state_ComputeHexMoveCost 00414e30(unit, neighbour, own hex, 0) +0x10: terrain,
// road, ZOC, enemy occupation, climb). No test of the Form Change capability or of routed state.
// Port bound: the neighbour test is evaluateMoveStep, which also applies 0045e900's two-unit cap, so a
// unit whose only affordable neighbours are full friendly stacks reads as spent here and not there.
bool unitCanStillAct(const BattleState& state, int unitIdx, const RuleTables& tables);

// The block the order tails share (Move 0044d4e0, Attack 0044d2b0, Rest 0044cbf0, Dig In 0044cda0,
// Formation 0044cee0, Rally 0044c850 / 0044ca90; Q10): a unit that can do nothing more loses its
// leftover MP. For every seat: the write is not under g_AiAutoPlay. Returns true when the unit is spent.
bool closeUnitOrder(BattleState& state, int unitIdx, const RuleTables& tables);

// Left-click move order: validates via legalMoves (rejects immediately, no
// state change, if `toHexId` isn't reachable -- the "No, sir" rejection
// voice's code path, orders.md §"Legality"), then spends MP hex-by-hex
// along computeMovePath's cheapest path, writes each stepped-into hex's
// vpOwner to the unit's own side (state_ExecuteMoveOrder's unconditional
// VP-ownership writer), and finally calls `state.moveUnit` ONCE to land the
// unit on its destination hex (battle_state.h's own citation on why this
// pure-logic layer doesn't need to model each intermediate hex as a real
// board position -- that's an animation/camera concern the caller's own
// computeMovePath-driven UI loop owns). Pushes one UndoEntry onto `undo`
// when `undo` is non-null and the move succeeds (Task 8.5/10 pass nullptr
// from contexts that don't want undo tracked, e.g. AI-issued orders in a
// future stage). NO preview/confirm -- immediate commit on success, per
// gameplay.md §1.
//
// ROUTED UNITS (Stage 10 Task 9, [RE 0045bd70:30]): refused with
// kRoutedMoveRefusal (this header's own citation) BEFORE any path work,
// defensively re-checked here even though computeMovePath already returns
// empty for a routed unit via the SAME floodFillMoveRange gate -- matching
// the original's own check ORDER (the roster +0xac test is
// state_ValidateMoveOrder's literal first statement, before it ever calls
// state_ComputeMovePath) rather than relying on the empty-path branch below
// to produce an equivalent-but-differently-worded rejection. `state` is
// byte-unchanged on this refusal (no path computed, no MP spent, no undo
// entry pushed) -- the port's prior "a completed move clears outcomeCode"
// deviation (GH #20) is gone now that a routed unit can no longer reach the
// end of this function at all.
//
// STAT9 (Stage 28, #104): a completed move stores a refreshed stat9 for the mover at the hex
// it ends on (0045c1e0's tail, 45cbaf / 45cbc7), after the undo snapshot, so an undo restores
// the pre-move value with the rest of the record. A refused order stores nothing.
void applyMarchFatigue(BattleState& state, int unitIdx, int from, int to, const RuleTables& tables,
                       const StatRollInputs& rolls);

OrderResult executeMovePath(BattleState&, int unitIdx, std::span<const int> path, const RuleTables&, UndoStack*,
                            const StatRollInputs& rolls = {});

OrderResult executeMove(BattleState& state, int unitIdx, int toHexId, const RuleTables& tables, UndoStack* undo,
                        const StatRollInputs& rolls = {});

// ---- The rout flight's movement (Stage 44, #45; pins-rout-target.md §3-§4) ----
//
// Which 0045c1e0 caller a flee walk is (pins: re/export/stage51-evidence/pins-s51-rules.md P4, P5). The
// value is 0045c1e0's fifth argument; 0045d600 passes it on as 0045e520's mode, 0045e900 and the walk as
// 00414e30's fourth argument.
//   - kRoutFlight (0): 00497760's flight (497d68) and its decision flood (497865). Budget -1 (UNITTYPE
//     MP), 00415680 on Move, ZOC zero on, the walk stops at MP - cost < 0 and debits.
//   - kRetreat (1): 00498be0's retreat through 0044d710 (44d785). Budget 30 (45d608..45d610), 00415680
//     on Flee (414ea9..414ec8), no ZOC zero (41509e; 45c52f), no MP stop or debit (45c5d7, 45c608 /
//     45c620); the 1 -> 0 MP collapse (45c659..45c66a) still runs.
enum class FleeMode { kRoutFlight, kRetreat };

// 0045e520(unit, 0, budget, mode, flee=1): the flee flood. Dense tables indexed by hexId (col*100+row),
// like the original's 0x529350 (+0 cost, +0xc predecessor): cost 99999 = unreachable, pred -1 = none.
// The origin's entry is cost 0 with itself as predecessor (0045e340's sixth argument for the seed is
// the origin, 45e68a). `budget` is 1000 for 00497760's decision flood, -1 for the flight's executor
// (UNITTYPE full MP), or 30 for the retreat's executor (0045d600, 45d610).
struct FleeReach {
    std::vector<int> cost;
    std::vector<int> pred;
    int costAt(int hexId) const {
        return hexId >= 0 && size_t(hexId) < cost.size() ? cost[size_t(hexId)] : 99999;
    }
    int predAt(int hexId) const { return hexId >= 0 && size_t(hexId) < pred.size() ? pred[size_t(hexId)] : -1; }
};
// The attack the flood runs inside: g_AttackInProgress ([0x4f2794]) set, with g_ComboAttackerHex
// (0x519e74) and g_ComboDefenderHex (0x519e70), the setup hexes (MeleeContext::attackerHex / targetHex).
// A step into either costs 99999 (45e7c0..45e7d9). std::nullopt: no attack (the half-start sweep).
struct FleeAttackHexes {
    int attackerHex = -1;
    int defenderHex = -1;
};
FleeReach floodFleeRange(const BattleState& state, int unitIdx, int budget, const RuleTables& tables,
                         std::optional<FleeAttackHexes> attack, FleeMode mode);
// 004975e0's decision flood, 0045d5d0(unit, 0, 1000, 0, 0): same table with Move costs.
FleeReach floodWithdrawalRange(const BattleState& state, int unitIdx, const RuleTables& tables);
// 00414e30(U, D=to, S=from, mode)'s Flee (+0x1c) and Attack (+0x18) entries for one step, as 00498000
// reads them; `mp` is the live MP the ZOC test reads (00498000 debits it as it walks). The ZOC
// distance is measured from the unit's own hex (+0x8c). kRetreat: 00415680 on Flee and no ZOC test.
struct FleeStepCost {
    int flee = 0;
    int attack = 0;
};
FleeStepCost fleeStepCost(const BattleState& state, int unitIdx, int fromHexId, int toHexId, int mp,
                          const RuleTables& tables, FleeMode mode);
// 0045d650 over a FleeReach: the path from `fromHexId` to `toHexId`, start excluded; empty = none, or
// `toHexId == fromHexId` (the original's n == 1, path[0] the start).
std::vector<int> fleePath(const FleeReach& reach, int fromHexId, int toHexId);
// 0045c1e0(unit, stop, 0, useFlee=1, mode): the executor's own flee flood (the flight: budget -1,
// UNITTYPE MP, the ZOC operand the unit's MP as stored; the retreat: budget 30), the path to `stopHexId`
// from it, walked with the executor's flee step rules in `mode`. `attack` as for floodFleeRange. Returns
// the hex the unit ends on: its own when there is no path. No undo, no dugIn clear (not 0044d4e0), no
// movedThisHalf, no board exit. `stepped`, when given, receives the hexes the unit stepped into, in
// order: the steps 0045cdd0 ran, each one preceded by the executor's off-screen centre (45c68b / 45c829).
int walkFleePath(BattleState& state, int unitIdx, int stopHexId, const RuleTables& tables,
                 std::optional<FleeAttackHexes> attack, FleeMode mode, std::vector<int>* stepped = nullptr,
                 const StatRollInputs& rolls = {});

}  // namespace cwg2
