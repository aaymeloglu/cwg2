// Tests for rules/orders.h (Stage 6 Task 8.5): formation toggle (capability
// gate, MP cost via TerrFxRow's "Form" column, class-agnostic flavoring,
// undo), dig-in/rest (TerrFxRow's "Dig In?"/"Rest" legality gates, supply-
// pool arithmetic, undo-CLEARING), the resupply ladder's five-rung preview,
// and the end-turn bulk-resupply pass (movedThisHalf eligibility gate).
// Scaffolding shared with battle_state_test.cpp/turn_test.cpp/movement_test.
// cpp via rules_test_util.h.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include "combat_test_util.h"
#include "gamedata/game_set.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/orders.h"
#include "rules/rng.h"
#include "rules/stat_roller.h"
#include "rules/turn.h"
#include "rules_test_util.h"

using namespace cwg2;
using cwg2::rules_test::kBeginnerNoLog;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUniformMap;
using cwg2::rules_test::makeTwoRowTerrain;
using cwg2::rules_test::TwoRowTerrain;

namespace {

// UNITTYPE.TXT stand-in: id 9001 (class 1, "Form Change" capable), id 9002
// (class 1, NOT capable -- e.g. a class that can't reform, the
// capability-gate rejection test).
SpreadTable makeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "Class", "Form Change"};
    t.rows = {{"9001", "18", "1", "1"}, {"9002", "18", "1", "0"}};
    return t;
}

// WEAPON.TXT stand-in: id 501 (Full Supply=8, Supply Cost=5 -- Boone's
// Sharpshooters' own real corpus values, orders.h's own citation).
SpreadTable makeWeapons() {
    SpreadTable t;
    t.header = {"ID", "Full Supply", "Supply Cost"};
    t.rows = {{"501", "8", "5"}};
    return t;
}

TileInfoTable makeUniformTileInfo() {
    static std::string kTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TILEINFO.TXT");
}

TransFxTable makeUniformTransFx() {
    const std::string tsv = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
                            "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

// TERRFX.TXT stand-in: terrain id 1 (Grass), unit class 1, both formations,
// with independently controllable Form/DigIn/Rest columns (Move fixed at 1
// -- these tests are about the OTHER three fields, not movement).
const std::string kTerrFxHeader =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";

TerrFxTable makeTerrFx(int form, int digIn, int rest) {
    auto row = [&](int formation) {
        return "1\tGrass\t1\t" + std::to_string(formation) + "\tGrass\t0\t1\t" + std::to_string(form) +
               "\t0\t3\t" + std::to_string(digIn) + "\t" + std::to_string(rest) +
               "\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    };
    const std::string tsv = kTerrFxHeader + row(0) + row(1);
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// Stage 10 Task 5: the two-row [Grass id 1, Road id 6] TerrFx table for the
// DigIn/Rest ALL-ROWS-BOOLEAN gate tests below [RE 00414c40
// (_DAT_00501fd8/_DAT_00501fdc = 1 after the all-zero default-record seed)
// + 004149e0 (each folded row zeroes its own column when that row's own
// value is 0 -- never summed)]. `digInA/restA` are id 1's own two columns,
// `digInB/restB` id 6's -- independently set so a test can pick a mixed
// (1,0) or uniform (1,1) pair; Move/Form/Attack/etc. are fixed placeholders,
// not under test here. The map/tileInfo/transFx pieces that make this a
// two-row (tier-2 decomposed) hex are HOISTED (quality fold): identical to
// movement_test.cpp's own multi-bit fixture, so both now share
// `rules_test::makeTwoRowTerrain` (rules_test_util.h) rather than each
// keeping its own copy -- this TSV builder is the one piece that still
// genuinely differs per caller.
std::string twoRowTerrFxTsv(int digInA, int restA, int digInB, int restB) {
    auto row = [&](int id, int digIn, int rest, int formation) {
        return std::to_string(id) + "\tT\t1\t" + std::to_string(formation) + "\tT\t0\t1\t3\t0\t3\t" +
               std::to_string(digIn) + "\t" + std::to_string(rest) +
               "\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tT\tT\r\n";
    };
    return kTerrFxHeader + row(1, digInA, restA, 0) + row(1, digInA, restA, 1) + row(6, digInB, restB, 0) +
           row(6, digInB, restB, 1);
}

// A fully-specified UnitRecord: unitTypeId/weaponId (for the capability
// gate + WEAPON.TXT join) AND raw field 14 (initial supply) all at once --
// neither rules_test::makeUnit (no weaponId) nor makeUnitWithStats (no
// unitTypeId) covers this file's own needs, so this stays local rather than
// widening either shared builder for a one-off shape (matching movement_
// test.cpp's own precedent of file-local fixtures alongside the shared
// util).
UnitRecord makeUnit(int id, int side, int hexId, int unitTypeId, int weaponId, int supply,
                    int movePoints = 18, int men = 100, int origMen = 100) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.hexId = hexId;
    u.arrivalTurn = 0;
    u.unitTypeId = unitTypeId;
    u.weaponId = weaponId;
    u.movePoints = movePoints;
    u.men = men;
    u.origMen = origMen;
    u.u7 = 82;  // a representative stat7/stat8 pair (effectiveStrength's own
    u.u8 = 85;  // multiplicand -- Boone's Sharpshooters' real corpus values)
    u.raw.assign(35, "0");
    u.raw[14] = std::to_string(supply);
    return u;
}

// A Grass/class-1 TerrFx table with all four rest/dig-in recovery columns
// (O-digin/H-digin/O-Rest/H-Rest) independently set -- makeTerrFx above fixes
// them; the Task 15 stat-buff tests need to vary them. Dig In?/Rest legality
// gates are both 1 so the orders pass their terrain gate.
TerrFxTable makeTerrFxRecovery(int oDigin, int hDigin, int oRest, int hRest) {
    auto row = [&](int formation) {
        return "1\tGrass\t1\t" + std::to_string(formation) +
               "\tGrass\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t" + std::to_string(oDigin) + "\t" +
               std::to_string(hDigin) + "\t" + std::to_string(oRest) + "\t" + std::to_string(hRest) +
               "\t0\t0\t8\t14\tGrass\tGrass\r\n";
    };
    const std::string tsv = kTerrFxHeader + row(0) + row(1);
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// Like `rules_test::makeSet`, but wires every unit to a leader whose u7 never
// lets the FUN_00466640 rest/dig-in cap (Stage 9 Task 10, `orders::
// applyRestDigInCap`) bind -- the Rest/dig-in stat-buff tests below exercise
// the binomial recovery roll itself and predate the cap; without a leader
// (`rules_test::makeSet`'s own `{}`), `leaderU7For` reads 1 (0044aed0's clamp)
// and the cap would crush every one of them to 1. The cap's own dedicated tests build a LOW-u7
// leader on purpose instead (see "The leader/strength cap" section below).
ScenarioSet makeSetWithLeader(std::vector<UnitRecord> units, const SpreadTable& unitTypes,
                              const SpreadTable& weapons) {
    const LeaderRecord leader = rules_test::makeCapNeverBindsLeader();
    for (UnitRecord& u : units) u.leaderId = leader.id;
    ScenarioSet set;
    set.roster = resolveRoster(std::move(units), {leader}, {}, unitTypes, weapons);
    return set;
}

}  // namespace

// ---- Formation ----

TEST_CASE("applyFormationToggle flips formation and spends the TerrFxRow Form-column MP cost") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(/*form=*/3, /*digIn=*/1, /*rest=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    REQUIRE(st.units[0].formation == 0);
    const OrderResult r = applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo, kBeginnerNoLog);
    REQUIRE(r.ok);
    CHECK(st.units[0].formation == 1);
    CHECK(st.units[0].mp == 18 - 3);  // Form=3 at formation 0 (pre-toggle)
    CHECK_FALSE(undo.empty());
}

TEST_CASE("applyFormationToggle clears dug-in, and undo restores it (Stage 6 pass 5 item 4)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(/*form=*/3, /*digIn=*/1, /*rest=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].dugIn = true;  // entrenched before the toggle
    UndoStack undo;

    REQUIRE(applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo, kBeginnerNoLog).ok);
    CHECK_FALSE(st.units[0].dugIn);  // state_ApplyFormationChange 0045dc00:90 -- reforming breaks entrenchment

    REQUIRE(undo.undoLast(st));
    CHECK(st.units[0].formation == 0);
    CHECK(st.units[0].dugIn);  // undo restores the pre-toggle dug-in state along with formation
}

TEST_CASE("applyFormationToggle rejects a unit whose type can't change formation") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    // unitTypeId 9002: "Form Change" == 0.
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9002, 501, 8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    const OrderResult r = applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo, kBeginnerNoLog);
    CHECK_FALSE(r.ok);
    CHECK(st.units[0].formation == 0);
    CHECK(st.units[0].mp == 18);
    CHECK(undo.empty());
}

TEST_CASE("applyFormationToggle rejects when the Form cost exceeds remaining MP") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(/*form=*/99, 1, 1);  // costs far more than any unit's MP
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    const OrderResult r = applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo, kBeginnerNoLog);
    CHECK_FALSE(r.ok);
    CHECK(st.units[0].formation == 0);
    CHECK(st.units[0].mp == 18);
}

TEST_CASE("applyFormationToggle HARD-BLOCKS a resolved Form total < 1 -- it is NOT a free toggle "
          "[RE FUN_00491760:67 \"if (Form < 1) iVar6 = -1\" / state_ApplyFormationChange 0045dc00:33 "
          "\"if (iVar2==0) refuse\", Wave 5 Task T]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TransFxTable transFx = makeUniformTransFx();

    // Form=0 (the exact sentinel state_ApplyFormationChange's own gate
    // catches -- corpus-real, e.g. TERRFX.TXT id 1/class 3/formation 0's
    // real Form value): the OLD port clamped this to a FREE (0 MP) toggle,
    // wrongly succeeding. Mutation guard: reverting `cost.total < 1` to the
    // old `cost.total > 0 ? cost.total : 0` clamp flips this CHECK_FALSE to
    // a REQUIRE(r.ok) pass, plus a real MP charge of 0.
    {
        const TerrFxTable terrFx = makeTerrFx(/*form=*/0, 1, 1);
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8, /*movePoints=*/18)}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        UndoStack undo;

        const OrderResult r = applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo, kBeginnerNoLog);
        CHECK_FALSE(r.ok);
        CHECK(st.units[0].formation == 0);  // no partial/free reform
        CHECK(st.units[0].mp == 18);         // nothing charged
        CHECK(undo.empty());
    }
    // Form=-50 (River's real corpus sentinel, terrfx.h's own Move=-50
    // citation applies identically to Form): hard-blocked regardless of the
    // unit's own MP, not merely "unaffordable" -- a unit with abundant MP
    // (18, far more than |Form|) still refuses.
    {
        const TerrFxTable terrFx = makeTerrFx(/*form=*/-50, 1, 1);
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8, /*movePoints=*/18)}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        UndoStack undo;

        const OrderResult r = applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, &undo, kBeginnerNoLog);
        CHECK_FALSE(r.ok);
        CHECK(st.units[0].formation == 0);
        CHECK(st.units[0].mp == 18);
    }
}

TEST_CASE("applyFormationToggle's own trajectory matches the observed 13->10->6->0 shape "
         "(three successive toggles, cost read fresh each time)") {
    // gameplay.md §4: an infantry unit's formation toggle cost 3, then 4,
    // then 6 across three successive presses -- NOT a flat constant. This
    // reproduces that shape structurally (not the exact 13/10/6/0 numbers,
    // which depend on terrain/MP context this fixture doesn't try to
    // replicate byte-for-byte) by giving formation 0 and formation 1
    // DIFFERENT Form costs and toggling back and forth.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx;
    {
        const std::string tsv = kTerrFxHeader +
            "1\tGrass\t1\t0\tGrass\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
            "1\tGrass\t1\t1\tGrass\t0\t1\t4\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
        terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
    }
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8, /*movePoints=*/7)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    REQUIRE(applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, nullptr, kBeginnerNoLog).ok);
    CHECK(st.units[0].mp == 4);   // 7 - Form(formation0)=3
    CHECK(st.units[0].formation == 1);
    REQUIRE(applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, nullptr, kBeginnerNoLog).ok);
    CHECK(st.units[0].mp == 0);   // 4 - Form(formation1)=4
    CHECK(st.units[0].formation == 0);
}

TEST_CASE("applyFormationToggle is class-agnostic -- the same function flavors cavalry "
         "mount/dismount too (orders.md: folded into ONE storage bit, no separate code path)") {
    SpreadTable unitTypes = makeUnitTypes();
    unitTypes.rows[0][2] = "5";  // class 5, the cavalry class combat.md cites
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx;
    {
        const std::string tsv = kTerrFxHeader +
            "1\tGrass\t5\t0\tGrass\t0\t1\t6\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
            "1\tGrass\t5\t1\tGrass\t0\t1\t6\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
        terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
    }
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    REQUIRE(applyFormationToggle(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, nullptr, kBeginnerNoLog).ok);
    CHECK(st.units[0].formation == 1);  // "mounted" <-> "dismounted", same 0/1 bit as infantry line/march
    CHECK(st.units[0].mp == 18 - 6);
}

// ---- Attack-time auto-formation-change (prepareAttackFormation) ----
//
// input_HandleAttackClick (00416c10:128-153) auto-changes a non-cavalry,
// melee-range attacker to formation 1 (line) before it fires; it never rejects
// on formation, only on an unaffordable form-toggle MP cost. These pin each arm
// of that gate directly.

TEST_CASE("prepareAttackFormation flips a melee infantry from march (0) to line (1) and "
          "charges the Form MP cost") {
    const SpreadTable unitTypes = makeUnitTypes();  // 9001: class 1, Form Change 1
    const SpreadTable weapons = makeWeapons();       // no "Range" column -> Range 0 (melee)
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(/*form=*/3, /*digIn=*/1, /*rest=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units[0].formation == 0);

    const OrderResult r = prepareAttackFormation(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, kBeginnerNoLog);
    CHECK(r.ok);
    CHECK(st.units[0].formation == 1);   // now in line -- fires from the deployed formation
    CHECK(st.units[0].mp == 18 - 3);     // charged the Form=3 cost
}

TEST_CASE("prepareAttackFormation leaves cavalry (class 5) alone -- it attacks mounted OR "
          "dismounted, so no forced change") {
    SpreadTable unitTypes = makeUnitTypes();
    unitTypes.rows[0][2] = "5";  // 9001 -> class 5 (cavalry), still Form Change 1
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const OrderResult r = prepareAttackFormation(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, kBeginnerNoLog);
    CHECK(r.ok);
    CHECK(st.units[0].formation == 0);  // untouched -- dismounted (0) is its fighting stance
    CHECK(st.units[0].mp == 18);        // no MP spent
}

TEST_CASE("prepareAttackFormation leaves a ranged attacker (weapon Range > 1) alone -- artillery "
          "takes the other click-handler branch") {
    const SpreadTable unitTypes = makeUnitTypes();  // 9001: class 1, Form Change 1
    SpreadTable weapons;
    weapons.header = {"ID", "Range", "Full Supply", "Supply Cost"};
    weapons.rows = {{"501", "5", "8", "5"}};  // Range 5 -> ranged, exempt
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const OrderResult r = prepareAttackFormation(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, kBeginnerNoLog);
    CHECK(r.ok);
    CHECK(st.units[0].formation == 0);  // ranged units aren't auto-reformed here
    CHECK(st.units[0].mp == 18);
}

TEST_CASE("prepareAttackFormation skips (does NOT reject) a unit whose type can't change formation") {
    const SpreadTable unitTypes = makeUnitTypes();  // 9002: class 1, Form Change 0
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9002, 501, 8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const OrderResult r = prepareAttackFormation(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, kBeginnerNoLog);
    CHECK(r.ok);  // the attack still proceeds -- the original only inserts the 'F' command when able
    CHECK(st.units[0].formation == 0);
    CHECK(st.units[0].mp == 18);
}

TEST_CASE("prepareAttackFormation is a no-op for a unit already in formation 1 (line)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].formation = 1;  // already deployed

    const OrderResult r = prepareAttackFormation(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, kBeginnerNoLog);
    CHECK(r.ok);
    CHECK(st.units[0].formation == 1);
    CHECK(st.units[0].mp == 18);  // no second toggle
}

TEST_CASE("prepareAttackFormation refuses the attack when the reform cost exceeds the attacker's MP "
          "(the original's only formation-driven block)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(/*form=*/3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    // Only 2 MP left -- less than the Form=3 cost.
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 8, /*movePoints=*/2)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const OrderResult r = prepareAttackFormation(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, kBeginnerNoLog);
    CHECK_FALSE(r.ok);
    CHECK(r.reason == "Sir, there is no chance of attacking that enemy at this range.");
    CHECK(st.units[0].formation == 0);  // no partial reform
    CHECK(st.units[0].mp == 2);         // no MP spent
}

// ---- Dig-in ----

TEST_CASE("applyDigIn sets dugIn, zeroes MP, and clears the undo stack") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, /*digIn=*/1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/4)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;  // ample pool
    UndoStack undo;
    UndoEntry stale;
    stale.unitIdx = 0;
    stale.before = st.units[0];
    undo.push(stale);
    REQUIRE_FALSE(undo.empty());

    // These tests assert supply/MP/undo/cost, not the Task 15 stat buff (covered by its own tests below).
    const OrderResult r =
        applyDigIn(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, kBeginnerNoLog,
                   &undo);
    REQUIRE(r.ok);
    CHECK(st.units[0].dugIn);
    CHECK(st.units[0].mp == 0);
    CHECK(undo.empty());  // dig-in CLEARS, never pushes
    // Automatic Full-tier resupply: supply 4 -> capacity 8, pool debited.
    CHECK(st.units[0].supply == 8);
    CHECK(st.supplyPool[0] < 10000);
}

TEST_CASE("applyDigIn rejects on terrain where Dig In? is 0, no state change") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, /*digIn=*/0, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 4)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r =
        applyDigIn(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, kBeginnerNoLog, nullptr);
    CHECK_FALSE(r.ok);
    CHECK_FALSE(st.units[0].dugIn);
    CHECK(st.units[0].mp == 18);
    CHECK(st.units[0].supply == 4);
}

TEST_CASE("applyDigIn still digs in (entrenchment) even when the pool can't afford the automatic "
         "resupply -- opportunistic, not a blocking gate") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 0;  // empty pool -- can't afford anything

    const OrderResult r =
        applyDigIn(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].dugIn);
    CHECK(st.units[0].mp == 0);
    CHECK(st.units[0].supply == 0);  // resupply silently didn't happen
    CHECK(st.supplyPool[0] == 0);
}

TEST_CASE("applyDigIn refuses when ONE folded row's Dig In? is 0, even though the OTHER folded row's "
         "is 1 -- ALL-ROWS BOOLEAN, never summed [RE 00414c40 default-record seed + 004149e0 "
         "zero-if-row-zero]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // Row A (id 1) Dig In?=1, row B (id 6) Dig In?=0 -- a sum would read 1
    // (nonzero, wrongly allowed); the original zeroes on ANY zero row.
    TwoRowTerrain fx = makeTwoRowTerrain(twoRowTerrFxTsv(1, 1, 0, 1));

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/1, 9001, 501, /*supply=*/4)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyDigIn(st, 0, unitTypes, fx.map, fx.tileInfo, fx.terrFx, fx.transFx, weapons,
                                     SupplyTier::kFull, kBeginnerNoLog, nullptr);
    CHECK_FALSE(r.ok);
    CHECK_FALSE(st.units[0].dugIn);
    CHECK(st.units[0].mp == 18);
    CHECK(st.units[0].supply == 4);
}

TEST_CASE("applyDigIn allows dig-in when BOTH folded rows' Dig In? are nonzero") {
    // [RE 004149e0]: neither row's own Dig In? value is 0, so
    // `allRowsNonZero` stays true (the seed's own 00414c40-set 1, never
    // zeroed) -- the complement of the mixed-row refusal test above.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    TwoRowTerrain fx = makeTwoRowTerrain(twoRowTerrFxTsv(1, 1, 1, 1));

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/1, 9001, 501, /*supply=*/4)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyDigIn(st, 0, unitTypes, fx.map, fx.tileInfo, fx.terrFx, fx.transFx, weapons,
                                     SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].dugIn);
}

TEST_CASE("applyDigIn refuses when the hex's terrain mask doesn't resolve to any TerrFx row "
         "(unresolved, unchanged behavior)") {
    // [INV] terrainAllRowsNonZero requires `resolved` (movement.h's own
    // "never invent a value for an unresolved hex" contract) -- unchanged
    // by this task's rewrite from `gate.total == 0`; regression guard only.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable emptyTileInfo;
    for (MapHex& h : map.hexes) h.u2 = 2;  // no TRANSFX entry for this nonzero word
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/4)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyDigIn(st, 0, unitTypes, map, emptyTileInfo, terrFx, transFx, weapons,
                                     SupplyTier::kFull, kBeginnerNoLog, nullptr);
    CHECK_FALSE(r.ok);
    CHECK_FALSE(st.units[0].dugIn);
    CHECK(st.units[0].mp == 18);
}

// ---- Rest ----

TEST_CASE("applyRest applies the chosen ladder tier, debits the pool, zeroes MP, clears undo") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, /*rest=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;
    UndoStack undo;
    UndoEntry stale;
    stale.unitIdx = 0;
    stale.before = st.units[0];
    undo.push(stale);

    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, &undo);
    REQUIRE(r.ok);
    CHECK(st.units[0].supply == 8);  // Full == weapon's own capacity
    CHECK(st.units[0].mp == 0);
    CHECK(undo.empty());
    const int spent = 10000 - st.supplyPool[0];
    CHECK(spent > 0);
    // Formula: SupplyCost(5) * deficit(8) * effectiveStrength / FullSupply(8).
    const auto f = [](int x) { return (x + (100.0 - x) * 0.25) * 0.01; };
    const int strength = static_cast<int>(std::lround(f(82) * f(85) * 100));
    CHECK(spent == (5 * 8 * strength) / 8);
}

TEST_CASE("applyRest cost reads a DAMAGED unit's CURRENT men, not origMen "
          "(Stage 6 Task 15 F1 fold-in regression guard)") {
    // effectiveStrength (resupply cost's organization-strength multiplicand)
    // ports FUN_004bd870/004bda70 -> FUN_00475180, which unconditionally reads
    // .strength (roster +0xbc = CURRENT men, types.h:144). So the resupply-cost
    // path reads current men in the original -- the IDENTICAL confirmed
    // FUN_00475180 reading as combat.cpp's six sites (combat.md item 10). A
    // DAMAGED unit (men < origMen) must therefore cost LESS to resupply than a
    // fresh one, since cost scales linearly with the strength term. On the
    // pre-fix origMen reading this unit would cost the fresh-strength price.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, /*rest=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    // men=40 of origMen=100, supply=0 -> a Full-tier rest with deficit=8.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0, /*movePoints=*/18, /*men=*/40, /*origMen=*/100)},
        unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    const int spent = 10000 - st.supplyPool[0];
    // Formula: SupplyCost(5) * deficit(8) * effectiveStrength / FullSupply(8),
    // effectiveStrength keyed off CURRENT men=40 (NOT origMen=100).
    const auto f = [](int x) { return (x + (100.0 - x) * 0.25) * 0.01; };
    const int strengthMen = static_cast<int>(std::lround(f(82) * f(85) * 40));
    const int strengthOrig = static_cast<int>(std::lround(f(82) * f(85) * 100));
    REQUIRE(strengthMen < strengthOrig);          // the two readings really do differ here
    CHECK(spent == (5 * 8 * strengthMen) / 8);    // fails on origMen (would be the strengthOrig price)
}

TEST_CASE("applyRest refuses (no state change) when the chosen tier's cost exceeds the pool") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 1;  // far too little for a Full-tier refill

    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    CHECK_FALSE(r.ok);
    CHECK(st.units[0].supply == 0);
    CHECK(st.units[0].mp == 18);
    CHECK(st.supplyPool[0] == 1);
}

TEST_CASE("applyRest rejects on terrain where Rest is 0") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, /*rest=*/0);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, 0)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    CHECK_FALSE(r.ok);
    CHECK(st.units[0].mp == 18);
}

TEST_CASE("applyRest refuses when ONE folded row's Rest is 0, even though the OTHER folded row's is "
         "1 -- ALL-ROWS BOOLEAN, never summed [RE 00414c40 default-record seed + 004149e0 "
         "zero-if-row-zero]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // Row A (id 1) Rest=1, row B (id 6) Rest=0 -- a sum would read 1
    // (nonzero, wrongly allowed); the original zeroes on ANY zero row.
    const TwoRowTerrain fx = makeTwoRowTerrain(twoRowTerrFxTsv(1, 1, 1, 0));

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/1, 9001, 501, /*supply=*/0)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyRest(st, 0, unitTypes, fx.map, fx.tileInfo, fx.terrFx, fx.transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    CHECK_FALSE(r.ok);
    CHECK(st.units[0].mp == 18);
}

TEST_CASE("applyRest allows resting when BOTH folded rows' Rest are nonzero") {
    // [RE 004149e0]: neither row's own Rest value is 0, so
    // `allRowsNonZero` stays true (the seed's own 00414c40-set 1, never
    // zeroed) -- the complement of the mixed-row refusal test above.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const TwoRowTerrain fx = makeTwoRowTerrain(twoRowTerrFxTsv(1, 1, 1, 1));

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/1, 9001, 501, /*supply=*/0)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyRest(st, 0, unitTypes, fx.map, fx.tileInfo, fx.terrFx, fx.transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].mp == 0);
}

TEST_CASE("applyRest refuses when the hex's terrain mask doesn't resolve to any TerrFx row "
         "(unresolved, unchanged behavior)") {
    // [INV] terrainAllRowsNonZero requires `resolved` (movement.h's own
    // "never invent a value for an unresolved hex" contract) -- unchanged
    // by this task's rewrite from `gate.total == 0`; regression guard only.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable emptyTileInfo;
    for (MapHex& h : map.hexes) h.u2 = 2;  // no TRANSFX entry for this nonzero word
    const TerrFxTable terrFx = makeTerrFx(3, 1, 1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyRest(st, 0, unitTypes, map, emptyTileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    CHECK_FALSE(r.ok);
    CHECK(st.units[0].mp == 18);
}

// ---- Resupply ladder preview ----

// ---- #272: the Dig In and Rest pre-checks (004bb9d0 / 004bb500 and their silent twins) ----

namespace {
struct DigInRestFixture {
    SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx;
    TransFxTable transFx = makeUniformTransFx();
    BattleState st;
    explicit DigInRestFixture(int digIn = 1, int rest = 1) : terrFx(makeTerrFx(3, digIn, rest)) {
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/4)}, unitTypes, weapons);
        st = buildBattleState(set);
        st.supplyPool[0] = 10000;
        REQUIRE(st.units[0].mp == 18);  // the type's full MP
    }
    OrderResult digIn() { return checkDigIn(st, 0, unitTypes, map, tileInfo, terrFx, transFx); }
    OrderResult rest() { return checkRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx); }
};
}  // namespace

TEST_CASE("#272 [RE 004bb9d0, 004bb8b0]: Dig In refuses a routed unit, a dug-in unit, terrain with Dig In? 0, "
          "MP 0 and MP short of the type's full MP; it passes at full MP", "[stage54]") {
    {
        DigInRestFixture f;
        CHECK(f.digIn().ok);
    }
    {
        DigInRestFixture f;
        f.st.units[0].outcomeCode = kOutcomeRouted;  // roster +0xac == 2
        CHECK_FALSE(f.digIn().ok);
    }
    {
        DigInRestFixture f;
        f.st.units[0].dugIn = true;  // +0xd0 != 0
        CHECK_FALSE(f.digIn().ok);
    }
    {
        DigInRestFixture f(/*digIn=*/0);
        CHECK_FALSE(f.digIn().ok);
    }
    {
        DigInRestFixture f;
        f.st.units[0].mp = 0;
        CHECK_FALSE(f.digIn().ok);
    }
    for (const int mp : {17, 19}) {  // `!=`: neither short nor over the type's MP passes
        CAPTURE(mp);
        DigInRestFixture f;
        f.st.units[0].mp = mp;
        CHECK_FALSE(f.digIn().ok);
    }
}

TEST_CASE("#272 [RE 004bb500, 004bb690]: Rest refuses a routed unit, terrain with Rest 0, MP 0 and MP short "
          "of full; a dug-in unit may rest", "[stage54]") {
    {
        DigInRestFixture f;
        CHECK(f.rest().ok);
        f.st.units[0].dugIn = true;  // 004bb500 has no dug-in test
        CHECK(f.rest().ok);
    }
    {
        DigInRestFixture f;
        f.st.units[0].outcomeCode = kOutcomeRouted;
        CHECK_FALSE(f.rest().ok);
    }
    {
        DigInRestFixture f(/*digIn=*/1, /*rest=*/0);
        CHECK_FALSE(f.rest().ok);
    }
    {
        DigInRestFixture f;
        f.st.units[0].mp = 0;
        CHECK_FALSE(f.rest().ok);
    }
    {
        DigInRestFixture f;
        f.st.units[0].mp = 12;
        CHECK_FALSE(f.rest().ok);
    }
}

TEST_CASE("#306 [RE 0045d9c0 -> 0045db30 45db58, 0045dc00]: the pre-check refuses a routed unit; the applier "
          "has no routed test and still reforms it",
          "[stage56]") {
    DigInRestFixture f;
    const RuleTables tables{f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx};
    CHECK(checkFormationToggle(f.st, 0, tables).ok);
    f.st.units[0].outcomeCode = kOutcomeRouted;  // roster +0xac == 2
    CHECK_FALSE(checkFormationToggle(f.st, 0, tables).ok);
    UndoStack undo;
    CHECK(applyFormationToggle(f.st, 0, tables, &undo, kBeginnerNoLog).ok);
    CHECK(f.st.units[0].formation == 1);
    CHECK(f.st.units[0].mp == 18 - 3);  // the Form cost at formation 0
    CHECK_FALSE(undo.empty());

    // The attack click's reform (00416c10, 416e31..416e7c) calls the applier with no routed test either.
    DigInRestFixture g;
    g.st.units[0].outcomeCode = kOutcomeRouted;
    REQUIRE(g.st.units[0].formation == 0);
    CHECK(prepareAttackFormation(g.st, 0, tables, kBeginnerNoLog).ok);
    CHECK(g.st.units[0].formation == 1);
}

TEST_CASE("#272 [RE 0044cda0 -> 004bb9d0, 0044cbf0 -> 004bb690]: the appliers re-ask the gate; a brigade that "
          "has moved can neither dig in nor rest, and nothing changes", "[stage54]") {
    DigInRestFixture f;
    f.st.units[0].mp = 16;  // moved one hex
    const BattleUnit before = f.st.units[0];
    UndoStack undo;
    UndoEntry stale;
    stale.unitIdx = 0;
    stale.before = before;
    undo.push(stale);
    CHECK_FALSE(applyDigIn(f.st, 0, f.unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx, f.weapons, SupplyTier::kFull, kBeginnerNoLog,
                           &undo).ok);
    CHECK_FALSE(applyRest(f.st, 0, f.unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx, f.weapons,
                          SupplyTier::kFull, kBeginnerNoLog, &undo).ok);
    CHECK_FALSE(f.st.units[0].dugIn);
    CHECK(f.st.units[0].mp == 16);
    CHECK(f.st.units[0].supply == before.supply);
    CHECK(f.st.units[0].stat7 == before.stat7);
    CHECK(f.st.supplyPool[0] == 10000);
    CHECK_FALSE(undo.empty());  // a refusal leaves the undo stack alone
}

// ---- #281: the Dig In / Rest ladder is asked below Full Supply + 2; tier No consumes nothing ----

TEST_CASE("Rest and Dig In credit the schedule period only on success", "[history42]") {
    struct Period {
        int bonus, rest, digIn;
    };
    for (const auto period : {Period{0, 4, 1}, Period{2, 4, 2}, Period{4, 8, 2}}) {
        for (bool digIn : {false, true}) {
            CAPTURE(period.bonus, digIn);
            DigInRestFixture f;
            const StatRollInputs rolls{0, period.bonus, nullptr};
            const auto issue = [&] {
                return digIn ? applyDigIn(f.st, 0, f.unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx,
                                          f.weapons, SupplyTier::kNo, rolls, nullptr)
                             : applyRest(f.st, 0, f.unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx,
                                         f.weapons, SupplyTier::kNo, rolls, nullptr);
            };
            REQUIRE(issue().ok);
            CHECK(f.st.units[0].historyStat == (digIn ? period.digIn : period.rest));
            const auto after = f.st.units[0];
            REQUIRE_FALSE(issue().ok);
            CHECK(f.st.units[0] == after);
        }
    }
}

TEST_CASE("Idle Rest and handover reproduce the eight-point history gain of HARDEE1 unit 1000", "[history42]") {
    DigInRestFixture f;
    f.st.units[0].supply = 8;
    REQUIRE(sweepIdleUnitsForAutoRest(f.st, 0, f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx,
                                      SupplyTier::kOver, kBeginnerNoLog).unitsRested == 1);
    CHECK(f.st.units[0].historyStat == 12);
    TurnController::closeHalf(f.st, {f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx}, true);
    CHECK(f.st.units[0].historyStat == 8);
    CHECK(f.st.units[0].supply == 10);
}

TEST_CASE("Over Supply credits the request even when the grant falls to Full", "[history42]") {
    DigInRestFixture f;
    for (auto tier : {SupplyTier::kNo, SupplyTier::kQrtr, SupplyTier::kHalf, SupplyTier::kFull, SupplyTier::kOver}) {
        CAPTURE(int(tier));
        auto state = f.st;
        const auto result = endTurnBulkResupply(state, 0, f.map, f.weapons, tier);
        REQUIRE(result.unitsResupplied == 1);
        CHECK(state.units[0].historyStat == (tier == SupplyTier::kOver ? 8 : 0));
        if (tier == SupplyTier::kOver) CHECK(state.units[0].supply == 8);
    }
    f.st.supplyPool[0] = 0;
    CHECK(endTurnBulkResupply(f.st, 0, f.map, f.weapons, SupplyTier::kOver).unitsResupplied == 0);
    CHECK(f.st.units[0].historyStat == 0);
}

TEST_CASE("Over Supply clamps arrived allies and credits only the actor", "[history42]") {
    DigInRestFixture f;
    f.st.units[0].historyStat = 95;
    BattleUnit peer = f.st.units[0];
    peer.movedThisHalf = true;  // these units receive no supply orders
    peer.hexId = 1;
    peer.historyStat = 22;
    f.st.addUnit(peer);
    peer.hexId = 2;
    peer.historyStat = 105;
    f.st.addUnit(peer);
    peer.hexId = 101;
    peer.arrivalTurn = 2;
    f.st.addUnit(peer);
    peer.hexId = 102;
    peer.arrivalTurn = 0;
    peer.side = 1;
    f.st.addUnit(peer);
    REQUIRE(endTurnBulkResupply(f.st, 0, f.map, f.weapons, SupplyTier::kOver).unitsResupplied == 1);
    CHECK(f.st.units[0].historyStat == 100);
    CHECK(f.st.units[1].historyStat == 22);
    CHECK(f.st.units[2].historyStat == 100);
    CHECK(f.st.units[3].historyStat == 105);
    CHECK(f.st.units[4].historyStat == 105);
}

TEST_CASE("The Rest morale store already sees Over Supply history", "[history42]") {
    DigInRestFixture f;
    f.st = buildBattleState(makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, 8)}, f.unitTypes, f.weapons));
    f.st.supplyPool[0] = 10000;
    auto rest = [&](SupplyTier tier) {
        auto state = f.st;
        REQUIRE(applyRest(state, 0, f.unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx, f.weapons,
                          tier, kBeginnerNoLog, nullptr).ok);
        return state.units[0].stat9;
    };
    CHECK(rest(SupplyTier::kOver) == rest(SupplyTier::kFull) + 2);
}

TEST_CASE("#281 [RE 004bad20 4baf75..4bafa8, 4bb11c..4bb145]: the buttons ask the ladder while supply is below "
          "the weapon's Full Supply + 2", "[stage54]") {
    const WeaponSupplyInfo weapon{/*fullSupply=*/8, /*supplyCost=*/5};
    BattleUnit unit;
    for (const auto& [supply, asked] : {std::pair{0, true}, {8, true}, {9, true}, {10, false}, {12, false}}) {
        CAPTURE(supply);
        unit.supply = supply;
        CHECK(resupplyLadderAsked(unit, weapon) == asked);
    }
}

TEST_CASE("#281 [RE 004bdc60]: Dig In and Rest at tier No (0x414) leave supply and the pool alone, at, below and "
          "above capacity", "[stage54]") {
    for (const int supply : {3, 8, 10}) {
        for (const bool digIn : {true, false}) {
            CAPTURE(supply, digIn);
            DigInRestFixture f;
            f.st.units[0].supply = supply;
            const OrderResult r =
                digIn ? applyDigIn(f.st, 0, f.unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx, f.weapons,
                                   SupplyTier::kNo, kBeginnerNoLog, nullptr)
                      : applyRest(f.st, 0, f.unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx, f.weapons,
                                  SupplyTier::kNo, kBeginnerNoLog, nullptr);
            REQUIRE(r.ok);
            CHECK(f.st.units[0].supply == supply);
            CHECK(f.st.supplyPool[0] == 10000);
            CHECK(f.st.units[0].mp == 0);
            CHECK(f.st.units[0].dugIn == digIn);
        }
    }
}

TEST_CASE("#281 [RE 004bc690 -> 004bdc60]: Dig In consumes the tier it is given", "[stage54]") {
    DigInRestFixture f;  // supply 4 of 8
    REQUIRE(applyDigIn(f.st, 0, f.unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx, f.weapons, SupplyTier::kHalf,
                       kBeginnerNoLog, nullptr).ok);
    CHECK(f.st.units[0].supply == 4);  // Half's target is capacity/2 = 4: nothing to buy
    DigInRestFixture g;
    REQUIRE(applyDigIn(g.st, 0, g.unitTypes, g.map, g.tileInfo, g.terrFx, g.transFx, g.weapons, SupplyTier::kFull,
                       kBeginnerNoLog, nullptr).ok);
    CHECK(g.st.units[0].supply == 8);
    CHECK(g.st.supplyPool[0] < 10000);
}

TEST_CASE("resupplyLadder: Half/Qrtr cost 0 once current supply already meets that threshold "
         "(gameplay.md's own 'Half Supply - 0' / 'Qrtr Supply - 0' observation)") {
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8)}, makeUnitTypes(), weapons);
    BattleState st = buildBattleState(set);

    const WeaponSupplyInfo w = weaponSupplyInfo(st.units[0], weapons);
    REQUIRE(w.fullSupply == 8);
    REQUIRE(w.supplyCost == 5);

    const auto ladder = resupplyLadder(st, st.units[0], map, w);
    // index 0=Over,1=Full,2=Half,3=Qrtr,4=No (orders.h's own kTiers order).
    CHECK(ladder[1].cost == 0);  // already at capacity -- Full costs nothing
    CHECK(ladder[2].cost == 0);  // already >= half(4)
    CHECK(ladder[3].cost == 0);  // already >= quarter(2)
    CHECK(ladder[4].cost == 0);  // No Supply is always free
    CHECK(ladder[0].available);  // AT capacity -- Over becomes selectable
}

TEST_CASE("resupplyLadder: Over is unavailable ('Full Supply required') below capacity") {
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/3)}, makeUnitTypes(), weapons);
    BattleState st = buildBattleState(set);
    const WeaponSupplyInfo w = weaponSupplyInfo(st.units[0], weapons);

    const auto ladder = resupplyLadder(st, st.units[0], map, w);
    CHECK_FALSE(ladder[0].available);
    CHECK(ladder[1].cost > 0);  // Full is NOT free -- current(3) < capacity(8)
    CHECK(ladder[1].newSupply == 8);
}

TEST_CASE("#391 Supply counts adjacent enemy hexes even in fog, once per stack", "[supply391]") {
    const auto types = makeUnitTypes();
    const auto weapons = makeWeapons();
    const auto map = makeUniformMap(5, 5);
    for (int side : {0, 1}) {
        for (int enemies : {0, 1, 2, 3}) {
            CAPTURE(side, enemies);
            // Three occupied neighboring hexes, one of them a stack.
            // Allies are already at Over so only the center contributes to bulk costs.
            const auto other = [&](int i) { return i < enemies ? 1 - side : side; };
            auto set = makeSet({
                makeUnit(1000, side, 202, 9001, 501, 0),
                makeUnit(1001, other(0), 201, 9001, 501, 10),
                makeUnit(1002, other(0), 201, 9001, 501, 10),
                makeUnit(1003, other(1), 203, 9001, 501, 10),
                makeUnit(1004, other(2), 302, 9001, 501, 10),
            }, types, weapons);
            BattleState st = buildBattleState(set);
            st.currentSide = side;
            st.supplyPool[side] = 800;
            st.fogOfWar = true;
            for (auto& unit : st.units) unit.spotted = false;
            REQUIRE(st.unitsAt(201).size() == 2);
            const auto ladder = resupplyLadder(st, st.units[0], map, weaponSupplyInfo(st.units[0], weapons));
            CHECK(ladder[1].limited == (enemies >= 2));
            CHECK(ladder[2].limited == (enemies >= 3));
            const auto first = enemies < 2 ? SupplyTier::kFull : enemies == 2 ? SupplyTier::kHalf : SupplyTier::kNo;
            CHECK(unitResupplyDefault(ladder, 800) == first);

            // Strength 77 gives Full a price of 385, Half 192. The computer's
            // budget is 200. Over below capacity uses Full's price.
            const int price = enemies < 2 ? 385 : enemies == 2 ? 192 : 0;
            CHECK(ladder[1].cost == price);
            CHECK(aggregateResupplyLadder(st, side, map, weapons)[1].cost == price);
            CHECK(aiEndTurnSupplyTier(st, types, weapons, map) ==
                  (enemies < 2 ? SupplyTier::kHalf : SupplyTier::kOver));
            const auto bulk = endTurnBulkResupply(st, side, map, weapons, SupplyTier::kFull);
            CHECK(bulk.totalCost == price);
            CHECK(st.supplyPool[side] == 800 - price);
            CHECK(st.units[0].supply == (enemies == 3 ? 0 : 8));
        }
    }
}

// ---- End-turn bulk resupply ----

TEST_CASE("endTurnBulkResupply only resupplies units that did NOT move this half") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0),   // did not move
            makeUnit(1001, 0, 1, 9001, 501, /*supply=*/0),   // moved this half
            makeUnit(2000, 1, 2, 9001, 501, /*supply=*/0),   // other side
        },
        unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[1].movedThisHalf = true;
    st.supplyPool[0] = 10000;
    st.supplyPool[1] = 10000;

    const BulkResupplyResult r = endTurnBulkResupply(st, /*side=*/0, map, weapons, SupplyTier::kFull);
    CHECK(r.unitsResupplied == 1);
    CHECK(st.units[0].supply == 8);   // unmoved Confederate unit: resupplied
    CHECK(st.units[1].supply == 0);   // moved Confederate unit: skipped
    CHECK(st.units[2].supply == 0);   // Union unit: untouched (different side)
    CHECK(r.totalCost > 0);
}

TEST_CASE("endTurnBulkResupply skips (not aborts) a unit the remaining pool can't afford") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0),
            makeUnit(1001, 0, 1, 9001, 501, /*supply=*/0),
        },
        unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 1;  // affords neither unit's Full-tier cost

    const BulkResupplyResult r = endTurnBulkResupply(st, 0, map, weapons, SupplyTier::kFull);
    CHECK(r.unitsResupplied == 0);
    CHECK(st.units[0].supply == 0);
    CHECK(st.units[1].supply == 0);
    CHECK(st.supplyPool[0] == 1);  // untouched -- nothing affordable was applied
}

TEST_CASE("AI idle supply uses a strict quarter-pool cutoff on the acting side", "[supply221]") {
    const auto types = makeUnitTypes();
    const auto weapons = makeWeapons();
    const auto map = makeUniformMap(9, 9);
    BattleState st = buildBattleState(makeSet({makeUnit(1000, 1, 101, 9001, 501, 0),
                                               makeUnit(1001, 1, 505, 9001, 501, 8),
                                               makeUnit(1002, 0, 707, 9001, 501, 0)}, types, weapons));
    st.currentSide = 1;
    st.supplyPool[0] = 100000;
    const auto pick = [&](int pool) {
        st.supplyPool[1] = pool;
        return aiEndTurnSupplyTier(st, types, weapons, map);
    };
    const auto empty = resupplyLadder(st, st.units[0], map, weaponSupplyInfo(st.units[0], weapons));
    const auto full = resupplyLadder(st, st.units[1], map, weaponSupplyInfo(st.units[1], weapons));
    const int over = empty[1].cost + full[0].cost;
    REQUIRE(over > empty[1].cost);
    CHECK(pick(4 * (over + 1)) == SupplyTier::kOver);
    CHECK(pick(4 * over + 3) == SupplyTier::kFull);
    CHECK(pick(4 * empty[1].cost) == SupplyTier::kHalf);
    CHECK(pick(4 * empty[2].cost) == SupplyTier::kQrtr);
    CHECK(pick(4 * empty[3].cost) == SupplyTier::kNo);
    CHECK(pick(-1) == SupplyTier::kNo);

    auto& unit = st.units[0];
    unit.mp--;
    CHECK(pick(4) == SupplyTier::kFull);
    unit.mp++;
    unit.arrivalTurn = 2;
    CHECK(pick(4) == SupplyTier::kFull);
    unit.arrivalTurn = 0;
    unit.outcomeCode = kOutcomeRouted;
    CHECK(pick(4) == SupplyTier::kFull);
}

TEST_CASE("aggregateResupplyLadder sums each eligible unit's own per-tier cost, "
         "excludes moved units and the other side") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0),   // eligible
            makeUnit(1001, 0, 1, 9001, 501, /*supply=*/0),   // moved -- excluded
            makeUnit(2000, 1, 2, 9001, 501, /*supply=*/0),   // other side -- excluded
        },
        unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[1].movedThisHalf = true;

    const auto single = resupplyLadder(st, st.units[0], map, weaponSupplyInfo(st.units[0], weapons));
    const auto agg = aggregateResupplyLadder(st, /*side=*/0, map, weapons);
    // Exactly one eligible Confederate unit -- the aggregate equals that
    // one unit's own ladder, not a sum over the ineligible/other-side units.
    CHECK(agg[1].cost == single[1].cost);
    CHECK(agg[2].cost == single[2].cost);
}

TEST_CASE("#76 bulk resupply skips an exited unit: no Over from it, no resupply", "[stage38-c]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, 0, 9001, 501, /*supply=*/0),  // live, below capacity
            makeUnit(1001, 0, 1, 9001, 501, /*supply=*/8),  // exits at capacity
            makeUnit(1002, 0, 2, 9001, 501, /*supply=*/0),  // exits below capacity
        },
        unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;
    for (const int idx : {1, 2}) {  // as applyBoardExit leaves it: 0046c670 deleted the record
        st.evictUnit(idx);
        st.units[size_t(idx)].outcomeCode = kOutcomeExited;
        st.units[size_t(idx)].men = 0;
    }
    CHECK_FALSE(aggregateResupplyLadder(st, 0, map, weapons)[0].available);  // Over needs a unit at capacity

    const BulkResupplyResult r = endTurnBulkResupply(st, 0, map, weapons, SupplyTier::kFull);
    CHECK(r.unitsResupplied == 1);
    CHECK(st.units[0].supply == 8);
    CHECK(st.units[2].supply == 0);
}

TEST_CASE("#391 Two enemy neighbors price Full at Half and grant Quarter at Half", "[supply391][ai303]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, /*rest=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 9001, 501, /*supply=*/0),
            makeUnit(1001, 1, /*hexId=*/201, 9001, 501, 0),
            makeUnit(1002, 1, /*hexId=*/203, 9001, 501, 0),
        },
        unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    SECTION("Full") {
        REQUIRE(applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                          SupplyTier::kFull, kBeginnerNoLog, nullptr).ok);
        CHECK(st.units[0].supply == 8);
        CHECK(st.supplyPool[0] == 10000 - 192);
    }
    SECTION("Computer Full remains available at the actual price") {
        st.aiControlled[0] = true;
        st.supplyPool[0] = 192;
        REQUIRE(applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                          SupplyTier::kFull, kBeginnerNoLog, nullptr).ok);
        CHECK(st.units[0].supply == 8);
        CHECK(st.supplyPool[0] == 0);
    }
    SECTION("Computer Full falls back to Quarter at Quarter's price with Half's grant") {
        st.aiControlled[0] = true;
        st.supplyPool[0] = 96;
        REQUIRE(applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                          SupplyTier::kFull, kBeginnerNoLog, nullptr).ok);
        CHECK(st.units[0].supply == 4);
        CHECK(st.supplyPool[0] == 0);
    }
    SECTION("Quarter") {
        REQUIRE(applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                          SupplyTier::kQrtr, kBeginnerNoLog, nullptr).ok);
        CHECK(st.units[0].supply == 4);
        CHECK(st.supplyPool[0] == 10000 - 96);
    }
}

TEST_CASE("applyRest: No Supply grants nothing with two enemy neighbors", "[stage54][supply391]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFx(3, 1, /*rest=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 9001, 501, /*supply=*/0),
            makeUnit(1001, 1, /*hexId=*/201, 9001, 501, 0),
            makeUnit(1002, 1, /*hexId=*/203, 9001, 501, 0),
        },
        unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kNo, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].supply == 0);
    CHECK(st.supplyPool[0] == 10000);
}

// ---- Rest/dig-in stat buff (Stage 6 Task 15, orders.md §9's now-RESOLVED
// "Per-unit dig-in/rest stat effects" dead-end) ----
//
// Both orders apply the fixed f(N, P) recovery (00466b80, srand(0) per call) to stat7 (.UDT col 7)
// and stat8 (col 8), then recompute stat9 (col 9) via the Task 11 fire
// estimate. N = abs(the O-Rest/H-Rest [rest] or O-digin/H-digin [dig-in]
// TERRFX recovery amount). All these tests give the unit supply=8 (== its
// weapon's Full Supply) and an ample pool so the resupply applies for free
// (cost 0) and the order reaches the buff -- the buff runs on the affordable
// path only. Baseline stat7=82, stat8=85 (makeUnit's own representative pair).

TEST_CASE("applyRest: stat7/stat8 each rise by f(N, 65), N the abs of the O-Rest/H-Rest recovery amount "
          "(00466b80's fixed roller)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(/*oDigin=*/-3, /*hDigin=*/-3, /*oRest=*/-8, /*hRest=*/-8);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].stat7 == 82 + 5);  // O-Rest = -8 -> N=8, f(8, 65) = 5
    CHECK(st.units[0].stat8 == 85 + 5);  // H-Rest = -8 -> N=8, f(8, 65) = 5
}

TEST_CASE("applyRest: a zero O-Rest/H-Rest recovery amount (N = 0) leaves stat7/stat8 unchanged") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(-3, -3, /*oRest=*/0, /*hRest=*/0);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].stat7 == 82);
    CHECK(st.units[0].stat8 == 85);
}

TEST_CASE("applyRest: each field gains f(its own N) -- stat7 from O-Rest, stat8 from H-Rest "
          "(mutation-sensitive)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(-3, -3, /*oRest=*/-8, /*hRest=*/-12);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    // Each call reseeds (srand(0)), so each field's gain is f(N) of its own column: f(8, 65) = 5 and
    // f(12, 65) = 9. Swapping the columns, or carrying one sequence across both fields, moves these.
    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].stat7 == 82 + 5);
    CHECK(st.units[0].stat8 == 85 + 9);
}

TEST_CASE("applyDigIn: buffs stat7/stat8 from the O-digin/H-digin columns -- a DIFFERENT source "
          "than rest's O-Rest/H-Rest (dig-in gain 3 here, where rest would give 5)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    // O-digin/H-digin = -3 (N=3), O-Rest/H-Rest = -8 (N=8) -- deliberately
    // distinct so "which column feeds the buff" is observable.
    const TerrFxTable terrFx = makeTerrFxRecovery(/*oDigin=*/-3, /*hDigin=*/-3, /*oRest=*/-8, /*hRest=*/-8);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    // f(3, 65) = 3.
    const OrderResult r =
        applyDigIn(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, kBeginnerNoLog,
                   nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].dugIn);
    CHECK(st.units[0].mp == 0);
    CHECK(st.units[0].stat7 == 82 + 3);  // O-digin = -3 -> N=3, NOT rest's O-Rest=-8
    CHECK(st.units[0].stat8 == 85 + 3);  // H-digin = -3 -> N=3
}

TEST_CASE("applyRest: the night time-of-day bonus adds 4 to N before the roll") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(-3, -3, /*oRest=*/-8, /*hRest=*/-8);  // base N=8
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;

    const StatRollInputs night{/*difficulty=*/0, /*timeOfDayBonus=*/4, /*log=*/nullptr};
    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, night, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].stat7 == 82 + 9);  // N = 8 + 4 (night) = 12, f(12, 65) = 9 (f(8, 65) would be 5)
    CHECK(st.units[0].stat8 == 85 + 9);
}

TEST_CASE("applyRest: difficulty 1 lowers P from 65 to 50 -- the same N gains f(8, 65) = 5 at "
          "difficulty 0 and f(8, 50) = 4 at difficulty 1") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(-3, -3, -8, -8);  // N=8
    const TransFxTable transFx = makeUniformTransFx();

    // The fifth value after srand(0) is 55: below 65, not below 50 -> pins the P mapping.
    ScenarioSet setEasy = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, 8)}, unitTypes, weapons);
    BattleState easy = buildBattleState(setEasy);
    easy.supplyPool[0] = 10000;
    REQUIRE(applyRest(easy, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull,
                      kBeginnerNoLog, nullptr).ok);
    CHECK(easy.units[0].stat7 == 82 + 5);

    ScenarioSet setHard = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, 8)}, unitTypes, weapons);
    BattleState hard = buildBattleState(setHard);
    hard.supplyPool[0] = 10000;
    REQUIRE(applyRest(hard, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull,
                      StatRollInputs{/*difficulty=*/1, /*timeOfDayBonus=*/0, /*log=*/nullptr}, nullptr).ok);
    CHECK(hard.units[0].stat7 == 82 + 4);
}

TEST_CASE("#56 applyRest / applyDigIn: flag 1, so the difficulty-2 +15 applies when the commanding HQ is within "
          "3 hexes in formation 1") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(-3, -3, -8, -8);
    const TransFxTable transFx = makeUniformTransFx();
    const auto ps = [&](bool digIn, int hqHex) {
        ScenarioSet set = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, 8)}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.supplyPool[0] = 10000;
        rules_test::addCommandingHq(st, 0, hqHex, /*formation=*/1, /*pending=*/true);
        DecrementLog log;
        const StatRollInputs rolls{/*difficulty=*/2, /*timeOfDayBonus=*/0, &log};
        const OrderResult r =
            digIn ? applyDigIn(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, rolls, nullptr)
                  : applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, rolls,
                              nullptr);
        REQUIRE(r.ok);
        REQUIRE(log.size() == 2);
        CHECK(log[0].p == log[1].p);
        return log[0].p;
    };
    for (const bool digIn : {false, true}) {
        INFO("dig-in " << digIn);
        CHECK(ps(digIn, /*hqHex=*/2) == ps(digIn, /*hqHex=*/1010) + 15);
    }
}

TEST_CASE("applyRest: stat9 is RECOMPUTED by refreshUnitMorale (clamped [1,99]), not carried over "
          "or binomially rolled [RE combat_DrlRecomputeUnitMorale/FUN_00467860, Stage 8 Task 3 "
          "reconciliation -- this call site previously read fireEstimateForOwnUnit under the SAME "
          "now-corrected '==' claim orders.md's Task 2 RE-verify disproved]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(-3, -3, -8, -8);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSetWithLeader({makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8)}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;
    REQUIRE(st.units[0].stat9 == 0);  // makeUnit's raw[9] == "0" -> initial stat9 0

    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    // stat9 now holds refreshUnitMorale's own result for the freshly-buffed
    // unit (stat7/stat8 already rolled by applyRest above), clamped to
    // [1,99]. Recomputing it independently on the FINAL post-buff state must
    // match (the formula reads stat7/8/10/11, not stat9 itself), and it must
    // have left the initial 0.
    const BattleUnit& u = st.units[0];
    // Stage 8 W2 quality review, ledger item 3: shared re-derivation helper
    // (combat_test_util.h) -- `makeSetWithLeader`'s leader (Stage 9 Task 10,
    // wired only to keep the new FUN_00466640 cap from binding here) leaves
    // u6 at its own default (0), so `leaderBlend` still clamps to 1.0
    // exactly as the prior "no leader" fixture did; this test's own weapon
    // table carries no "Morale effect" column (weaponTerm defaults to 0),
    // matching this site's prior inline computation exactly.
    const int expected = rules_test::expectedRefreshedMorale(u, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(st.units[0].stat9 == expected);
    CHECK(st.units[0].stat9 >= 1);
}

// ---- The leader/strength cap (FUN_00466640, Stage 9 Task 10 pin) ----
//
// `applyRestDigInCap` (orders.cpp's own citation has the full RE trail):
// cap = clamp(round(leaderU7 * strengthFactor * 1.4), 1, 99), strengthFactor
// = ((origMen-men)*0.5+men)/men, applied as an INDEPENDENT ceiling to each of
// stat7/stat8 after the binomial recovery rolls above, before refreshUnitMorale
// reads them. The tests above all use `makeSetWithLeader` (u7=99) so the cap
// stays a no-op there; these tests deliberately pick a LOW u7 so it binds.

TEST_CASE("applyRest: the FUN_00466640 leader/strength cap clamps a stat DOWN when its binomial "
          "gain would push it past the cap, but leaves a field that stays under the cap alone "
          "[RE 466704-466718's two independent ceiling clamps]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(-3, -3, /*oRest=*/-8, /*hRest=*/-8);  // N=8 each
    const TransFxTable transFx = makeUniformTransFx();

    LeaderRecord commander;
    commander.id = 9000;
    commander.u7 = 50;  // +0x6c severity-bias slot
    UnitRecord unit = makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8);  // men=origMen=100 (default)
    unit.leaderId = commander.id;
    ScenarioSet set;
    set.roster = resolveRoster({unit}, {commander}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.supplyPool[0] = 10000;
    // strengthFactor = ((100-100)*0.5+100)/100 = 1.0; cap = round(50*1.0*1.4)
    // = round(70.0) = 70.
    st.units[0].stat7 = 68;  // below the cap before the roll
    st.units[0].stat8 = 60;  // below the cap before the roll

    // N = 8 each: f(8, 65) = 5.
    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].stat7 == 70);  // 68+5=73 > cap(70) -> clamped DOWN to the cap
    CHECK(st.units[0].stat8 == 65);  // 60+5=65 <= cap(70) -> NOT clamped, rolled value stands
}

TEST_CASE("applyRest: a damaged unit's strengthFactor > 1 raises the cap -- the SAME leader u7 "
          "and the SAME roll bind at a LOWER ceiling for a full-strength unit than for a damaged "
          "one [RE 466663-46668c's strengthFactor term, mutation-sensitive: dropping it collapses "
          "both cases to the SAME leaderU7*K cap]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeTerrFxRecovery(-3, -3, /*oRest=*/-8, /*hRest=*/-8);  // N=8 each
    const TransFxTable transFx = makeUniformTransFx();

    auto runOnce = [&](int men, int origMen) {
        LeaderRecord commander;
        commander.id = 9000;
        commander.u7 = 50;  // the SAME leader in both runs
        UnitRecord unit =
            makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8, /*movePoints=*/18, men, origMen);
        unit.leaderId = commander.id;
        ScenarioSet set;
        set.roster = resolveRoster({unit}, {commander}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.supplyPool[0] = 10000;
        st.units[0].stat7 = 90;  // the SAME baseline and gain (N=8, f(8, 65) = 5) in both runs

        REQUIRE(applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons, SupplyTier::kFull, kBeginnerNoLog, nullptr).ok);
        return st.units[0].stat7;
    };

    // Full strength (men=origMen=100): strengthFactor = ((100-100)*0.5+100)/100
    // = 1.0; cap = round(50*1.0*1.4) = 70. 90+5=95 > cap(70) -> clamped DOWN.
    CHECK(runOnce(/*men=*/100, /*origMen=*/100) == 70);
    // Half strength (men=50, origMen=100): strengthFactor = ((100-50)*0.5+50)/50
    // = (25+50)/50 = 1.5; cap = round(50*1.5*1.4) = round(105.0) = 105, clamped
    // to 99. 90+5=95 <= cap(99) -> NOT clamped, the SAME gain now stands.
    CHECK(runOnce(/*men=*/50, /*origMen=*/100) == 95);
}

TEST_CASE("restDigInCap: the shared FUN_00466640 cap value applyRestDigInCap clamps to "
          "(full strength, damaged, the 1..99 clamp, and no cap at men 0)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    auto capFor = [&](int leaderU7, int men, int origMen) {
        LeaderRecord commander;
        commander.id = 9000;
        commander.u7 = leaderU7;
        UnitRecord unit = makeUnit(1000, 0, 0, 9001, 501, /*supply=*/8, /*movePoints=*/18, men, origMen);
        unit.leaderId = commander.id;
        ScenarioSet set;
        set.roster = resolveRoster({unit}, {commander}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        if (men == 0) st.units[0].men = 0;
        return restDigInCap(st, st.units[0]);
    };
    CHECK(capFor(50, 100, 100) == 70);  // the applyRest cap tests' own value
    CHECK(capFor(40, 50, 100) == 84);   // round(40 * 1.5 * 1.4) = 84
    CHECK(capFor(50, 50, 100) == 99);   // 105, clamped
    CHECK(capFor(81, 43, 43) == 99);    // Beauregard / BULL1 1003 (oracle 48): 113, clamped
    CHECK(capFor(50, 0, 100) == std::nullopt);
}
