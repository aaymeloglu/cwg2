#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <unordered_map>
#include <vector>

#include "gamedata/map.h"
#include "gamedata/tileinfo.h"

namespace cwg2 {

// Typed view of SPREAD/TERRFX.TXT (docs/formats/spread.md: "Terrain-effect
// rules per (terrain, formation) pair: movement/formation-change/attack/
// flee/entrenchment costs"), 29 columns x 503 rows -- the on-disk source of
// the original's `gTerrFX` table (newterr.c, assert
// "gTerrFX[id][unit_class][formation].ID==id" 004edcf0, re/notes/orders.md
// "MP cost"). Each row is keyed by the triple (ID, Class, Formation); ID is
// the terrain-type id (1=Grass .. 24=Un-Rail Gap, `TerrFxRow::id`), Class is
// SPREAD/UNITTYPE.TXT's own "class" column value (record +0x2c, spread.md's
// UNITTYPE offset map), Formation is BattleUnit::formation's 2-way value
// (orders.md §3b).
//
// "Move"/"Form"/"Dig In?"/"Rest" are typed here (state_ComputeHexMoveCost's
// own `+0x10` "normal-movement cost" result field per orders.md's citation,
// PLUS the three fields Stage 6 Task 8.5's formation/dig-in/rest orders
// pinned by reading state_BuildTerrainEffects's callers directly): the
// result record's `+0x14` field (orders.md §3b: "state_BuildTerrainEffects's
// own +0x14 field -- terrain-context-dependent, NOT a flat constant" is the
// formation-toggle's own MP cost) lines up EXACTLY with column 8 "Form" at
// the same 4-byte stride as Move's own `+0x10`/col 7 (0x10,0x14,0x18,0x1c,
// 0x20,0x24 -> Move,Form,Attack,Flee,"Dig In?",Rest, one dword per column in
// header order -- Attack's own +0x18 position is NOW CONFIRMED (Wave 5 Task
// T, own read of FUN_00491760:81-83/FUN_00490430:43-56 and
// state_BuildTerrainEffects/00414c40 directly): both live eligibility checks
// read this SAME struct offset off a `state_BuildTerrainEffects` call keyed
// on the ATTACKER's class and CURRENT formation against the TARGET hex
// (never the attacker's own hex -- that's Form's job, above), and the
// resolved value matches TERRFX.TXT's "Attack" column exactly (corpus:
// Grass/class1/formation1 Attack=7, matching `state_BuildTerrainEffects`'s
// own formation-1-row read after a march-formation melee attacker's
// transient reform). Flee's +0x1c position is confirmed by Stage 13 T1's
// raw-byte pin: 0045c1e0 selects that slot when useFlee is set (0045c511).
// BULL1's TERRFX.TXT data also confirms that "Dig In?"/
// "Rest" are boolean-shaped (0/1) matching orders.md §3c's own
// `state_BuildTerrainEffects`'s `+0x20` (dig-in)/`+0x24` (rest) "assert
// move_cost==1" LEGALITY-GATE framing (not a cost), while "Form" carries
// real varying small integers (2-10 range in the corpus) matching the
// formation-toggle's own observed 13->10->6->0 MP trajectory. The table
// also carries "O-Move "/"H-Move" (ordered/hidden variants) and further
// per-action columns (Attack, Flee, Prepared and several O-/H- pairs are
// now promoted below; the rest stay unread until a task needs them) --
// WHICH of Move/O-Move/H-Move exactly backs state_ComputeHexMoveCost's
// `+0x10` field is not disassembly-pinned (orders.md: "the result struct's own... column-to-
// semantics mapping... is left as an open question -- not chased further
// this pass"); "Move" (the plain, unqualified column, matching the result
// field's own "normal" framing) is this port's documented reading -- same
// tolerance applies to Form/DigIn/Rest below (the plain, unqualified
// columns, not their O-/H- siblings).
struct TerrFxRow {
    int id = 0;          // col 0 (header " ID" -- note the leading space,
                          // see parseTerrFx's own citation), TERRFX.TXT's
                          // own 1-24 terrain-type id
    int unitClass = 0;    // col 2 "Class"
    int formation = 0;    // col 3 "Formation", 0/1
    // col 5 "Contig?" [RE TERRFX.TXT:1 header] -- Stage 10 Task 1, the
    // road-following step cost. re/notes/orders.md "STATIC PIN (Stage 9,
    // 2026-09-08)" step 4: when a step follows a road/rail (movement.cpp's
    // own road/rail-id resolution finds a match), the step costs THIS row's
    // Contig value INSTEAD of the summed terrain Move (e.g. Cavalry mounted:
    // 2 on Road/Major Road/Sunken Road, 3 on Rail); any of D's rows whose
    // Contig is 888 (Abatis) adds 2 on top (#233, movement_cost.cpp
    // roadFoldedCost). Contig == 0 adds nothing for the road row: with no
    // Abatis row the fold is below 1 and the seed Move applies (41507a), but
    // with one the step costs 2. Layout-derived, not inferred: TERRFX.TXT's
    // dword layout is ID/Class/Formation/Contig?/Move/... (25 dwords, Move
    // at +0x10 as terrfx.h already established), so dword 3 (this column)
    // is Contig? by construction.
    int contig = 0;
    int move = 0;          // col 6 "Move", the movement-cost reading above
    int form = 0;           // col 7 "Form" -- formation-toggle MP cost (Task 8.5)
    // col 8 "Attack" -- per-attack MP cost (Wave 5 Task T): resolved for the
    // ATTACKER's class/CURRENT formation against the TARGET hex (rules/
    // combat_eligibility.h's computeAttackMpCostPreview), separate from Form's own attacker-hex
    // reform cost above. A melee attacker that reforms (formation 0->1) via
    // prepareAttackFormation pays THIS row's formation-1 value, matching
    // FUN_00491760's own transient formation force-to-1 before the read.
    int attack = 0;
    // col 9 "Flee" (+0x1c). 00415680 reads this slot instead of Move when the
    // retreat search calls it with flag 1 (0048a490 -> 004dca30 -> 00415680,
    // raw 004156cd..004156e5; Stage 14 #37).
    int flee = 0;
    int digIn = 0;           // col 10 "Dig In?" -- dig-in legality gate, 0/1 (Task 8.5)
    int rest = 0;             // col 11 "Rest" -- rest legality gate, 0/1 (Task 8.5)
    // Live cover values from TERRFX (+0x28/+0x2c in the effects record).
    // Selection depends on the attack role and rear-attack context; see
    // rules/combat.cpp's firePowerCore and attackSeverity (combat.md).
    int coverPrepared = 0;  // col 12 "Prepared"
    int coverNatural = 0;   // col 13 "Natural"

    // col 16 "Morale" [RE +0x38, Stage 7 Wave 8 Task H]: the AI defensive-
    // value scorers (`FUN_004369e0`/`FUN_00436e90`, re/export/decomp) read a
    // `state_BuildTerrainEffects` result dword at `+0x38`, weighted by
    // `AiPrefs::defensiveMoraleWeight`. Offset math against the ALREADY-
    // pinned run above (`+0x28`=Prepared/col12, `+0x2c`=Natural/col13, one
    // dword per column, same stride terrfx.h's own citation establishes for
    // the whole record): `+0x30`=O-Move/col14, `+0x34`=H-Move/col15,
    // `+0x38`=col16 -- confirmed TWO ways, not just the offset arithmetic:
    // (1) TERRFX.TXT's own shipped header row (`iso/CWG2DATA/SPREAD/
    // TERRFX.TXT`) names column 16 literally "Morale"; (2) terrfx_test.cpp's
    // own corpus test re-reads that SAME live file directly (Swamp/class1,
    // both formations) and confirms the parsed column matches column 16's
    // values exactly. Not previously promoted (no `rules/` consumer needed
    // it before this task).
    int morale = 0;  // col 16 "Morale"

    // The rest/dig-in per-point stat-recovery amounts (Stage 6 Task 15
    // fidelity fix -- orders.md §9's "Per-unit dig-in/rest stat effects"
    // dead-end, now RESOLVED). ui_ApplyRestEffects (004bb760)/
    // ui_ApplyDigInEffects (004bc690) both call the SAME two stat-effect
    // appliers FUN_004669a0 (roster +0x74 = .UDT col 7 = BattleUnit::stat7)
    // and FUN_00466a80 (roster +0x78 = .UDT col 8 = BattleUnit::stat8), each
    // reading N = abs(recovery amount) from a state_BuildTerrainEffects result
    // dword and adding 00466b80's fixed f(N, p) to that stat (orders.cpp's
    // applyRestDigInStatBuff; rules/stat_roller.h). The result struct's own +0x10-stride
    // dword-per-numeric-column pattern (terrfx.h's Move/Form/.../Prepared/
    // Natural citation above) continues past Natural's +0x2c: O-Move(+0x30)/
    // H-Move/Morale/O-Form/H-Form/O-digin(+0x44)/H-digin(+0x48)/O-Rest(+0x4c)/
    // H-Rest(+0x50), so the four appliers' own sources are exactly TERRFX.TXT
    // columns 19-22 "O-digin"/"H-digin"/"O-Rest"/"H-Rest":
    //   REST : stat7 <- terrainFX+0x4c = O-Rest (col 21) ; stat8 <- +0x50 = H-Rest (col 22)
    //   DIGIN: stat7 <- terrainFX+0x44 = O-digin (col 19); stat8 <- +0x48 = H-digin (col 20)
    // Live-oracle cross-check: the REST session's Bonham stood on hex 6136 in
    // column, where O-Rest = H-Rest = -9 -> N = 9 and f(9, 65) = 6, matching
    // Org 80->86 / Hlth 79->85. orders.md's "Grass -8" is a separate corpus
    // row check: TERRFX id 1, class 1, formation 0 carries O-Rest = H-Rest = -8
    // (formation 1: -7). The "7"/"8"
    // suffixes name the BattleUnit stat each feeds, NOT a semantic stat name
    // (the .UDT col 7/8/9 -> experience/health/morale/... order stays OPEN,
    // battle_state.h's own "do not invent" note).
    int digInRecover7 = 0;  // col 19 "O-digin" -> stat7 on dig-in
    int digInRecover8 = 0;  // col 20 "H-digin" -> stat8 on dig-in
    int restRecover7 = 0;   // col 21 "O-Rest"  -> stat7 on rest
    int restRecover8 = 0;   // col 22 "H-Rest"  -> stat8 on rest

    // Six more columns pinned, Stage 8 W3 (the per-attack org/health
    // decrement package, re/notes/combat.md's own "Stage 8 W3" section):
    // continuing the SAME +0x10-stride dword-per-column pattern past
    // Morale's own +0x38 (col 16), at +0x3c/+0x40 (cols 17/18) then, past
    // H-Rest's own +0x50 (col 22), at +0x54/+0x58/+0x5c/+0x60 (cols 23-26).
    // All six feed `combat_DrlApplyTerrainOrgDamage`/`HealthDamage`
    // (00466730/00466870, rules/combat.cpp's own per-attack decrement
    // component 1), keyed by that function's own `severityClass` argument:
    // 2 -> O-Form/H-Form (formation-toggle fatigue, state_ApplyFormationChange
    // 0045dc00 -- NOT a combat path, wired into rules::applyFormationToggle
    // instead); 3 -> O-Defend/H-Defend (the DEFENDER role); 4 -> O-Attack/
    // H-Attack (the ATTACKER role, read at the attacker's DESTINATION hex,
    // i.e. after any move-to-attack step -- combat.md's own "ordering note
    // for the port" citation: using the attacker's origin hex gives a hard
    // N=0 contradiction against the oracle). Each raw magnitude is scaled by
    // `g_FormulaSeverityCap` (0.5) before N = abs(raw) feeds 00466b80
    // (rules/stat_roller.h) -- see rules/combat.cpp's own citation on
    // applyTerrainStatDamage, not repeated here (this struct only carries
    // the raw TERRFX.TXT values, unscaled).
    int formFatigue7 = 0;    // col 17 "O-Form"   -> stat7 fatigue on formation change (severityClass 2)
    int formFatigue8 = 0;    // col 18 "H-Form"   -> stat8 fatigue on formation change (severityClass 2)
    int attackDamage7 = 0;   // col 23 "O-Attack" -> stat7 damage, attacker role (severityClass 4)
    int attackDamage8 = 0;   // col 24 "H-Attack" -> stat8 damage, attacker role (severityClass 4)
    int defendDamage7 = 0;   // col 25 "O-Defend" -> stat7 damage, defender role (severityClass 3)
    int defendDamage8 = 0;   // col 26 "H-Defend" -> stat8 damage, defender role (severityClass 3)
};

// TerrFx bitmask constants for the road/rail-id probe order (re/notes/
// orders.md "STATIC PIN (Stage 9, 2026-09-08)" step 3: probe D's mask in
// this exact order for a road bit -- 0x100 Road -> 0x200 Major Road ->
// 0x4000 Sunken Road -> 0x2 City -- then, if none present, the same order
// over rail: 0x400 Rail -> 0x800 Un-Rail). Verified against the shipped
// `iso/CWG2DATA/SPREAD/TRANSFX.TXT` bit->Name column directly (Stage 10
// Task 1): 256="Road", 512="Major road", 16384="Sunken Road", 2="City",
// 1024="Rail", 2048="Unfinished Rail" (TRANSFX.TXT's own full name for the
// pin's "Un-Rail" shorthand -- same bit, same terrain, not a mismatch).
// Distinct from ai_planner.cpp's own local bit constants (that file's
// heuristics, not to be reused here).
constexpr uint32_t kTerrFxCityBit = 0x2;
constexpr uint32_t kTerrFxRoadBit = 0x100;
constexpr uint32_t kTerrFxMajorRoadBit = 0x200;
constexpr uint32_t kTerrFxRailBit = 0x400;
constexpr uint32_t kTerrFxUnRailBit = 0x800;
constexpr uint32_t kTerrFxSunkenRoadBit = 0x4000;

class TerrFxTable {
public:
    std::vector<TerrFxRow> rows;

    // (id, unitClass, formation) -> row pointer, nullptr if that exact
    // triple isn't in the table (some unit classes have no defined cost for
    // some terrain types -- e.g. naval-only terrain vs a land unit class;
    // movement.cpp treats a miss as impassable for that unit rather than
    // guessing a cost, matching rules/'s "never invent a number" contract).
    const TerrFxRow* find(int id, int unitClass, int formation) const;

private:
    friend TerrFxTable parseTerrFx(const uint8_t*, size_t, const std::string&);
    std::unordered_map<int64_t, int> keyToRow_;
};

TerrFxTable parseTerrFx(const uint8_t* data, size_t size, const std::string& name);
TerrFxTable loadTerrFx(const std::filesystem::path& path);

// A TILEINFO-derived per-hex terrain-fx bitmask: an OR of the hex's BASE
// tile row's TileInfoRow::terrFx bit plus every resolving overlay row's bit
// (mhx.md field 3's list3, 99999-sentinel-skipped) -- the "per-hex effective
// mask" formula tileinfo.md establishes. No game code reads it: the original's
// state_BuildTerrainEffects (00414c40), road-following (00415200), the AI
// structure tests, the LOS lookup (Stage 14 Lane D, re/notes/orders.md) and
// the unit panel's terrain thumbnail (FUN_0049b720, Stage 35) all read hex
// +0xc = MapHex::u2 (MHX field 2, verbatim), not this mask -- which drops the
// Grass bit on every shipped tree hex (u2 32769 Grass|Tree vs this mask's
// 32768). Tests use it to build u2 from tile fixtures. nullopt
// if the hex's own base tile id doesn't resolve in `tileInfo` (never a
// crash -- the same tolerance every other unresolved-id read in this
// codebase gets).
std::optional<uint32_t> effectiveTerrFxMask(const MapHex& hex, const TileInfoTable& tileInfo);

// Typed view of SPREAD/TRANSFX.TXT (docs/formats/spread.md: "Terrain-
// transition/overlay graphics"; 7 columns x 309 rows). Spec-review fix
// round (Stage 6 Task 8): this table -- NOT a name-matching heuristic --
// is the real on-disk source of the bitmask -> TERRFX.TXT-id join
// `terrFxIdsForMask` below performs. Column 0 ("TerrFX ID") is the raw
// lookup key: for the 20 rows where it's a single bit (a power of two,
// matching TileInfoRow::terrFx's own domain), column 1 ("Index") is the
// corresponding TERRFX.TXT numeric id (verified: all 20 non-zero, all
// distinct, 1-20). Most of the other 289 rows are pre-authored MULTI-BIT
// combos with Index==0 (e.g. raw=33="Grass/Stream") -- NOT a valid
// TERRFX.TXT id (per FUN_004147a0's `(0 < iVar1) && (iVar1 < 99999)` gate,
// re/export/decomp research), so a mask matching one of THESE falls
// through to per-bit decomposition. **ROUND-2 CORRECTION**: 52 of the
// multi-bit rows carry a NONZERO Index -- these are real bridge/ford
// combos (e.g. raw=577 "Grass/River/Major Road" -> Index 22 "Maj Rd
// Bridge"; raw=328 "Swamp/River/Road" -> Index 21 "Road Bridge") where the
// original resolves the FULL combined mask DIRECTLY to one id, bypassing
// decomposition entirely -- this is how a river hex WITH a bridge overlay
// stays passable while a plain river hex is impassable (movement.h's own
// River/Move=-50 citation). 4 real BULL1 hexes hit this path.
struct TransFxRow {
    uint32_t rawValue = 0;  // col 0 "TerrFX ID" -- a bitmask/combo value, NOT a small id
    int index = 0;          // col 1 "Index" -- the real TERRFX.TXT id; 0 for most (but not all) combo rows
    int graphicId = 0;      // col 2 "Graphic id" -- the unit panel's terrain thumbnail cell (0049b720 row +8)
    bool losBlock = false;  // col 3 "LOS Block?" -- 00414750 returns row+0xc != 0 (blank cell -> 0)
};

class TransFxTable {
public:
    std::vector<TransFxRow> rows;

    // rawValue -> row pointer, nullptr if that exact value never appears in
    // column 0. Every one of TILEINFO.TXT's 20 shipped single-bit values
    // resolves; an unresolved value degrades to "can't determine this
    // hex's terrain-fx id" at the caller (terrFxIdsForMask), never a crash.
    const TransFxRow* find(uint32_t rawValue) const;

private:
    friend TransFxTable parseTransFx(const uint8_t*, size_t, const std::string&);
    std::unordered_map<uint32_t, int> valueToRow_;
};

TransFxTable parseTransFx(const uint8_t* data, size_t size, const std::string& name);
TransFxTable loadTransFx(const std::filesystem::path& path);

// Resolves a per-hex TerrFx BITMASK (the rules pass the hex's terrain word
// MapHex::u2 -- Stage 14 Lane D)
// to the TERRFX.TXT numeric id(s) (TerrFxRow::id) it maps to, following
// FUN_004147a0's own two-tier algorithm EXACTLY (re/export/decomp's
// 004147a0_FUN_004147a0.c, round-2 correction):
//   1. Try the FULL mask directly against TransFxTable. If it resolves to
//      a row with index>0 (a single-bit terrain OR one of the 52 real
//      multi-bit bridge/ford combos, TransFxRow's own citation), return
//      exactly that ONE id -- no decomposition, no summing. This is how a
//      river hex WITH a bridge overlay resolves to "Maj Rd Bridge" (22)
//      etc. instead of decomposing into Grass+River+MajorRoad and being
//      blocked by River's own Move=-50.
//   2. Otherwise (miss, or a combo row with index==0) fall through to
//      per-bit decomposition: one entry per SET BIT of `effectiveMask` via
//      TransFxTable::find(bitValue)->index, silently skipping any bit with
//      no row or index<=0 rather than inventing one. Order is ascending
//      bit value; movement.cpp's moveCost SUMS each resolved id's own
//      TerrFxTable row in this case (the original's own accumulation for
//      an unauthored combo, see that file's citation) -- caller-visible
//      order doesn't matter for a sum.
std::vector<int> terrFxIdsForMask(uint32_t effectiveMask, const TransFxTable& transFx);

}  // namespace cwg2
