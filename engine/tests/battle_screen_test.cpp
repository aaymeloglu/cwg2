// Tests for BattleScreen (shell/screens/battle_screen.h, Stage 5 Task 10):
// palette install, the opening turn modal + auto-select, keyboard scroll,
// Escape/previousPhase, and the shared turnScheduleIsNight/battleTurnCount
// helpers. Screens are testable without SDL (Stage 4 precedent) — the
// Harness below builds a full synthetic PICS/SPREAD tree in a TempDir so
// BattleScreen::enter() exercises its real loaders end to end, and a
// synthetic ScenarioSet/roster built directly as C++ structs (map_renderer_
// test.cpp's pattern) so no .SCF/.MHX/.UDT parsing is needed for the model.
#include <catch2/catch_test_macros.hpp>
#include "rules/attack_plan.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>

#include "assets/indexed_image.h"
#include "assets/lbm.h"
#include "battle/battle_model.h"
#include "battle/hex_geometry.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/resolve_sibling.h"
#include "gamedata/soundfx.h"
#include "gamedata/tileinfo.h"
#include "gamedata/turn_schedule.h"
#include "platform/framebuffer.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/org_chart.h"
#include "rules/stat_roller.h"
#include "shell/battle_restore.h"
#include "shell/combat_log.h"
#include "shell/music_player.h"
#include "shell/prefs.h"
#include "shell/save_file.h"
#include "shell/sfx_player.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell/screens/command_tent_screen.h"
#include "shell/screens/load_save_screen.h"
#include "shell_test_util.h"
#include "battle_screen_test_util.h"
#include "ui/cursor.h"
#include "ui/font_atlas.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::buildFixtureModel;
using cwg2::test::corpusDataRoot;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;
using cwg2::test::selectKeepingStat9;
using cwg2::test::pressEnter;
using cwg2::test::finishWalks;
using cwg2::test::writeMinimalLbm;
using cwg2::test::writeTextFile;
// Stage 11 T5a DRY fold: the base PICS/SPREAD fixture text, Harness,
// makeTestModel, and the panel-click/menu-font/combat-log-line helpers moved
// to battle_screen_test_util.h once charge_screen_test.cpp became a second
// consumer (battle_screen_test_util.h's own citation has the full list).
using cwg2::test::kTileInfoText;
using cwg2::test::kUnitTypeText;
using cwg2::test::kWeaponText;
using cwg2::test::kTerrFxText;
using cwg2::test::kTransFxText;
using cwg2::test::kTurnTimeText;
using cwg2::test::kSoundFxText;
using cwg2::test::kVideoText;
using cwg2::test::Harness;
using cwg2::test::makeBareMap;
using cwg2::test::resolveTestRoster;
using cwg2::test::makeSet;
using cwg2::test::makeTestModel;
using cwg2::test::confedModeIcon;
using cwg2::test::clickConfedModeIcon;
using cwg2::test::pressDigIn;
using cwg2::test::pressHudButton;
using cwg2::test::typeOrderKey;
using cwg2::test::clickMenuItem;
using cwg2::test::installMenuFont;
using cwg2::test::readLines;
using cwg2::test::linesWithPrefix;

namespace {

// Stage 10 Task 12: kUnitTypeText plus an "MP" column (rules::unitFullMp's
// own UNITTYPE.MP reader, battle_state.cpp's own citation). kUnitTypeText
// above carries NO such column -- every pre-existing test's own movePoints
// value is authored directly on the UnitRecord, decoupled from UNITTYPE.TXT
// entirely -- which makes ManualRallyRefusal::kNotEnoughMp UNREACHABLE
// against it (unitFullMp's own no-such-column fallback reads back unit.mp
// ITSELF, so `unit.mp < unitFullMp(...)` is always false regardless of
// movePoints). An ADDITIVE variant, used ONLY by the manual-Rally screen
// tests below -- mirroring kArtilleryStackWeaponText's own "additive
// variant, not a shared-fixture edit" precedent above, so no pre-existing
// test (many of which set movePoints to values other than 5, and some of
// which run a half transition that would otherwise reset mp via this SAME
// unitFullMp reader) is affected. Same 4 rows/column order, MP=5 appended
// throughout -- only 9001 (the type every fixture below actually uses) needs
// a real value, but keeping every row's column count aligned avoids a
// ragged table.
const std::string kUnitTypeTextWithMp =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\r\n"
    "9001\t1\t4\t1\t0\tInfantry\t1\t5\r\n"
    "9002\t1\t1\t1\t0\tCavalry\t1\t5\r\n"
    "9003\t1\t7\t2\t0\tArtillery\t1\t5\r\n"
    "9004\t1\t3\t1\t0\tSpecialist\t1\t5\r\n";

// Wave 5 Task M: kWeaponText plus a "Power" column (both rows 50, matching
// combat_test.cpp's own hand-computed-vector fixtures) -- the combat-choice
// modal's screen-level tests need a real, nonzero firepower magnitude to
// distinguish "casualties landed roughly equal" (Both Units) from "landed
// 5x apart" (Just Artillery); kWeaponText's own missing Power column (every
// OTHER test's weaponPowerTerm fallback reads 0) would floor every attack's
// casualties to the SAME "at least 1" minimum regardless of which choice
// resolved, defeating both assertions.
//
// "0".."5" columns on 505 (Wave 6 Task B fix round [RE FUN_00466350]): once
// firePowerCore's ranged term3 started indexing WEAPON.TXT's own per-distance
// column instead of a flat Power*0.01, this row's Power=900 with NO distance
// columns fell back to rangedWeaponPowerTerm's own "column unresolved -> raw
// Power" reading -- 900 RAW instead of the old 9.0 flat -- and saturated
// attackFirePowerTotal's own 9900 clamp for BOTH defenders under EITHER Arm A
// choice (makeArtilleryStackTestModel's own attacker/defenderArty sit at hex
// 505/507, hexDistance==2 always -- both stacked defenders share hex 507).
// Reviewer-caught: this silently killed the AI-default screen test's own
// discriminating bound below (artyLoss/infLoss read the SAME saturated 39/21
// regardless of which Arm A branch actually ran). Column "2" (the ONLY
// distance this fixture's own attacker/defender geometry ever reaches) is
// tuned to 18 -- small enough that infLoss stays comfortably under
// attackSeverity's own 0.5 cap across the FULL x0.25..x0.75 Arm A multiplier
// range (so the split stays visible), large enough that artyLoss still
// reliably saturates its OWN cap regardless of choice (the SAME "both
// long-range" `severity*=1.5` bonus the AI-default test's own citation
// already explains, unaffected by this task). The other distance columns are
// filled with a decreasing-with-range curve for fixture completeness -- only
// "2" is ever actually read by any test against this row.
const std::string kArtilleryStackWeaponText =
    "ID\tFull Supply\tSupply Cost\tRange\tPower\t0\t1\t2\t3\t4\t5\r\n"
    "501\t8\t5\t0\t50\t\t\t\t\t\t\r\n"
    "505\t8\t5\t5\t900\t35\t26\t18\t12\t7\t4\r\n";

// Stage 9 Task 11 spec-review fix round: kTerrFxText's own O-digin/H-digin
// columns are BOTH 0 (see kTerrFxText's own column layout above), so the
// dig-in stat buff's N is ALWAYS 0 there regardless of P -- no observable
// stat7/8 signal, which is why the T11 devIssueRest wiring test uses the
// Rest order (O-Rest/H-Rest=-8/-8) instead. This is the SAME table with
// O-digin/H-digin changed to 8/6 (the only columns touched -- "Dig In?"
// stays 1, so the order's own legality gate is unaffected), written over a
// Harness's own TERRFX.TXT file (BEFORE enter(), which reads it fresh) by
// the issueDigIn wiring test below, giving THAT order the same kind of
// observable N>0 signal devIssueRest already had.
const std::string kDigInRecoveryTerrFxText =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t4\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t8\t6\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t4\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t8\t6\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t1\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t8\t6\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t1\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t8\t6\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t3\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t8\t6\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t3\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t8\t6\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n";

// makeSet() plus a second Confederate unit sharing the first one's hex (505)
// -- a 2-stack for Task 12's cycling test. Roster order is [confed0, union,
// confed2], so state.unitsAt(505) == {0, 2} (buildBattleState walks the
// roster in index order, same as buildPlacement). The full roster is
// assembled BEFORE constructing BattleModel -- Task 6's constructor builds
// `state` from whatever `set` it's handed, so a caller that still needs to
// hand-edit the roster (this fixture) must finish that first.
BattleModel makeStackedTestModel(int side = 0) {
    ScenarioSet set = makeSet();
    UnitRecord confed2;
    confed2.id = 3;
    confed2.men = confed2.origMen = 50;
    confed2.side = 0;
    confed2.hexId = 505;
    confed2.arrivalTurn = 0;
    set.roster.units.push_back(confed2);
    return buildFixtureModel(std::move(set), side);
}

// Wave 5 Task M: a fresh 3-unit fixture (not built off makeSet(), which has
// no Range>1 attacker) for the combat-choice modal's screen-level tests.
// state index 0 is the CONFEDERATE attacker (hex 505, weaponId 505 --
// kWeaponText's own Range=5 row, kFishInBarrel-eligible). State indices 1/2
// are a UNION 2-stack at hex 507 (col5,row7 -- 2 rows down the SAME column
// as the attacker, comfortably within Range 5), both unitTypeId 9001 (SAME
// class -- see the fixture body's own citation on why): index 1 is the
// "artillery" occupant (weaponId 505, Range>=2 -- the field Arm A's own
// per-defender multiplier reads), index 2 is the "non-artillery" occupant
// (weaponId 501, Range=0).
//
// `attackerFormation` (Wave 6 Task A, default 1 -- every pre-existing call
// site stays deployed/byte-identical): 0 puts the attacker in the LIMBERED
// state the ranged ladder's limber rung [RE 00490430 490588/4905a3] rejects a
// Range>1 attacker in, for the doomed-attack/no-modal regression test.
BattleModel makeArtilleryStackTestModel(int attackerFormation = 1) {
    ScenarioSet set = makeBareMap();

    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.name = "Test Confederate Corps";
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.name = "Test Union Corps";
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord attacker;
    attacker.id = 1;
    attacker.side = 0;
    attacker.hexId = 505;
    attacker.arrivalTurn = 0;
    attacker.movePoints = 5;
    attacker.unitTypeId = 9001;
    attacker.orgNodeId = confedOrg.id;
    attacker.weaponId = 505;
    // men=2000 (not the usual 100): the attacker's own weapon Range=5 (>1)
    // triggers the /9 long-range strength discount (applyMountedLongRangeScale),
    // and this fixture needs enough headroom left AFTER that discount for
    // Arm A's own x1.25/x0.25 split to produce a clearly distinguishable
    // casualty gap between the two defenders below.
    attacker.origMen = 2000;
    attacker.men = 2000;
    attacker.u7 = 82;
    attacker.u8 = 85;
    // formation=1 (deployed) by default: the ranged ladder's limber rung
    // rejects a Range>1 attacker in formation 0 that CAN change formation
    // (kUnitTypeText's "Form Change"=1 for 9001) -- see the limber rung's own
    // citation. `attackerFormation` (this function's own citation) lets a
    // caller opt INTO that rejection instead.
    attacker.formation = attackerFormation;

    // Both defenders share the SAME unitTypeId (9001) -- Arm A's own
    // multiplier gate reads ONLY the defender's WEAPON Range column, never
    // UNITTYPE class/Stack (firePowerCore's own citation); keeping the class
    // identical isolates the Arm A effect from attackSeverity's own
    // class-dependent terms, which would otherwise confound the "roughly
    // equal under Both Units" / "5x apart under Just Artillery" assertions
    // below with an unrelated class difference.
    UnitRecord defenderArty;
    defenderArty.id = 2;
    defenderArty.side = 1;
    defenderArty.hexId = 507;
    defenderArty.arrivalTurn = 0;
    defenderArty.movePoints = 5;
    defenderArty.unitTypeId = 9001;
    defenderArty.orgNodeId = unionOrg.id;
    defenderArty.weaponId = 505;  // Range=5 -- the "artillery" occupant for this fixture's own purposes
    defenderArty.origMen = 100;
    defenderArty.men = 100;
    defenderArty.u7 = 82;
    defenderArty.u8 = 85;

    UnitRecord defenderInf = defenderArty;
    defenderInf.id = 3;
    defenderInf.weaponId = 501;  // Range=0 -- the "non-artillery" occupant

    set.roster = resolveTestRoster({attacker, defenderArty, defenderInf}, {confedOrg, unionOrg});
    // BattleState::supply reads a raw UDT field this synthetic UnitRecord
    // (no .raw blob) never populates -- defaults to 0, which the ladder's
    // own supply gate rejects outright. buildFixtureModel's own supply
    // param stamps it directly on the built state, same workaround
    // combat_test.cpp's own fixtures use.
    return buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
}

// Wave 6 Task A fix round: a class-3 (Specialist) attacker ADJACENT to a
// live 2-stack, for the Arm-B deliberate-divergence regression test below
// (stackChoiceRequired's own class==3 gate needs occupancy==2 -- Arm A's
// own makeArtilleryStackTestModel fixture is Range>=2/kUnitTypeText's
// class 4, wrong shape for this). unitTypeId 9004 (Specialist, class 3,
// this file's own kUnitTypeText citation), weaponId 501 (melee, Range=0 in
// kWeaponText -- withinWeaponReach treats Range<=1 identically, exact
// adjacency required, same as the real corpus's own Range=1 Specialist
// weapon). Attacker at hex 505, defenders at hex 506 (col5,row6 --
// hexNeighbors(5,5)'s own entry, the SAME adjacent pairing the Task 10
// Commit D legal-attack test above uses). formation=1 (deployed): no
// reform needed, isolating whatever gate a caller wants to test.
BattleModel makeSpecialistStackTestModel() {
    ScenarioSet set = makeBareMap();

    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.name = "Test Confederate Corps";
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.name = "Test Union Corps";
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord attacker;
    attacker.id = 1;
    attacker.side = 0;
    attacker.hexId = 505;
    attacker.arrivalTurn = 0;
    attacker.movePoints = 5;
    attacker.unitTypeId = 9004;
    attacker.orgNodeId = confedOrg.id;
    attacker.weaponId = 501;
    attacker.origMen = 100;
    attacker.men = 100;
    attacker.u7 = 82;
    attacker.u8 = 85;
    attacker.formation = 1;

    UnitRecord defenderA;
    defenderA.id = 2;
    defenderA.side = 1;
    defenderA.hexId = 506;
    defenderA.arrivalTurn = 0;
    defenderA.movePoints = 5;
    defenderA.unitTypeId = 9001;
    defenderA.orgNodeId = unionOrg.id;
    defenderA.weaponId = 501;
    defenderA.origMen = 100;
    defenderA.men = 100;
    defenderA.u7 = 82;
    defenderA.u8 = 85;

    UnitRecord defenderB = defenderA;
    defenderB.id = 3;

    set.roster = resolveTestRoster({attacker, defenderA, defenderB}, {confedOrg, unionOrg});
    return buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
}

// Right-click / hover a hex's center pixel, given a live camera -- Task 12's
// pixelToHex is exercised through BattleScreen::handleEvent exactly as the
// app loop would call it, not invoked directly.
UiEvent rightClickHex(const Camera& cam, int col, int row) {
    const ScreenXY s = hexToScreen(cam, col, row);
    return UiEvent::mouseDown(s.x + 35, s.y + 30, /*right=*/true);
}
UiEvent hoverHex(const Camera& cam, int col, int row) {
    const ScreenXY s = hexToScreen(cam, col, row);
    return UiEvent::mouseMove(s.x + 35, s.y + 30);
}

}  // namespace

TEST_CASE("phase() is GamePhase::Battle") {
    BattleScreen s(makeTestModel());
    CHECK(s.phase() == GamePhase::Battle);
}

TEST_CASE("wantsPaletteCycle is false") {
    BattleScreen s(makeTestModel());
    CHECK_FALSE(s.wantsPaletteCycle());
}

TEST_CASE("enter() installs the battle palette and composes a frame") {
    Harness h;
    BattleScreen s(makeTestModel());
    REQUIRE_NOTHROW(s.enter(h.ctx));

    // Stage 4 rule: palette entry 0 forced black on install (PaletteManager::
    // setMaster).
    const Color black = h.ctx.palette.master()[0];
    CHECK(black.r == 0);
    CHECK(black.g == 0);
    CHECK(black.b == 0);

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    bool sawDifference = false;
    const uint8_t corner = fb.pixel(0, 0);
    for (int y = 0; y < IndexedFramebuffer::kHeight && !sawDifference; ++y) {
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) {
            if (fb.pixel(x, y) != corner) {
                sawDifference = true;
                break;
            }
        }
    }
    CHECK(sawDifference);  // terrain drew something, not a uniform frame
}

TEST_CASE("Stage 7 Task 6: devVoiceForUnit resolves a real unit's voice via the actual "
         "unitTypeIdOf + SoundFxTable::selectVoice composition") {
    Harness h;
    BattleScreen s(makeTestModel());
    REQUIRE_NOTHROW(s.enter(h.ctx));

    // makeSet()'s confed (state index 0) and union (state index 1) units both
    // carry unitTypeId 9001, formation 0 -- kSoundFxText's own "9001\t0\t0\t
    // Inf_Mv_N.wav" row. This exercises the REAL rosterIndex->UnitRecord
    // lookup (unitTypeIdOf), not a synthetic SoundFxTable in isolation
    // (soundfx_test.cpp already covers that pure layer).
    const auto confedMove = BattleScreenTestApi::devVoiceForUnit(s, 0, SoundFxAction::kMovement);
    REQUIRE(confedMove.has_value());
    CHECK(*confedMove == "Inf_Mv_N.wav");
    const auto unionMove = BattleScreenTestApi::devVoiceForUnit(s, 1, SoundFxAction::kMovement);
    REQUIRE(unionMove.has_value());
    CHECK(*unionMove == "Inf_Mv_N.wav");

    // No ArtyShellImpact row exists for unit type 9001 in kSoundFxText --
    // never invents a fallback.
    CHECK(BattleScreenTestApi::devVoiceForUnit(s, 0, SoundFxAction::kArtyShellImpact) == std::nullopt);
}

TEST_CASE("MUTATION: devVoiceForUnit reads the unit's LIVE formation, not a stale snapshot") {
    Harness h;
    BattleScreen s(makeTestModel());
    REQUIRE_NOTHROW(s.enter(h.ctx));

    // kSoundFxText carries BOTH formations for Movement: 0 -> Inf_Mv_N.wav,
    // 1 -> Inf_Mv_C.wav. Flipping the unit's own formation must flip which
    // row wins -- proving the lookup re-reads model_.state on every call
    // rather than caching the answer from some earlier point.
    CHECK(*BattleScreenTestApi::devVoiceForUnit(s, 0, SoundFxAction::kMovement) == "Inf_Mv_N.wav");
    BattleScreenTestApi::modelForTest(s).state.units[0].formation = 1;
    CHECK(*BattleScreenTestApi::devVoiceForUnit(s, 0, SoundFxAction::kMovement) == "Inf_Mv_C.wav");
}

TEST_CASE("opens with the turn modal; OK dismisses and selects the first player unit") {
    Harness h;
    BattleScreen s(makeTestModel(/*side=*/0));
    s.enter(h.ctx);

    REQUIRE(s.turnModalOpen());
    CHECK(s.turnModalMessage() ==
         "Confederate Commander: Prepare to issue orders.\nTurn 1 out of 2");
    CHECK_FALSE(s.model().selectedUnit.has_value());

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(s.turnModalOpen());
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(*s.model().selectedUnit == 0);  // the Confederate unit, index 0
}

TEST_CASE("Task 13: the open turn modal renders through WoodStyle, not Win95 plain gray") {
    // notice_test.cpp and wood_style_test.cpp both prove the mechanism in
    // isolation (setStyle reaches drawPanel; WoodStyle resolves the right
    // indices) -- this proves BattleScreen::enter() actually WIRES it: a
    // regression that forgot turnModal_->setStyle(), or resolved
    // turnModalStyle_ against the wrong palette, would pass every other test
    // in this file silently (they only check turnModalOpen()/Message()).
    Harness h;
    // NoticeBox::render early-returns with no ctx.menuFont -- a synthetic
    // solid-ink sheet, same precedent as battle_hud_test.cpp's fontSheet().
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 32;
    sheet.pixels.assign(size_t(sheet.width) * sheet.height, 1);
    for (auto& c : sheet.palette) c = Color{200, 200, 200};
    h.ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kMenuFontSpec));

    BattleScreen s(makeTestModel(/*side=*/0));
    s.enter(h.ctx);
    REQUIRE(s.turnModalOpen());

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);

    auto countIndex = [](const IndexedFramebuffer& f, uint8_t idx) {
        int n = 0;
        for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
            for (int x = 0; x < IndexedFramebuffer::kWidth; ++x)
                if (f.pixel(x, y) == idx) ++n;
        return n;
    };

    // WoodStyle::resolve() runs against this Harness's MAINSCRN.LBM, whose
    // palette is writeMinimalLbm's grayscale ramp (palette[i] = (i,i,i)) --
    // nearestIndex's squared-RGB-distance minimum for frame_'s oracle target
    // (123,51,15) against that ramp is index 63 (computed directly, not
    // eyeballed: for a gray palette the minimizing index is round(mean(r,g,b))
    // = round(189/3)). Nothing else in this test's synthetic corpus draws 63
    // (terrain fillIndex=5; the HUD's own no-SCRNPART-sheet fallback fill is
    // kWoodFillIndex=200; minimap fill 80; unit dots 135/149; viewport ink
    // 255; text ink 126) -- a real run of it in the frame can only be
    // WoodStyle's drawPanel (wood_style_test.cpp's own "resolve maps every
    // oracle-sampled target" test proves frame_ is what drawPanel's outer
    // fill uses). Win95Style's own drawPanel would instead show face_
    // (192,192,192) -> index 192 on this same ramp -- a materially different
    // value, so this one index also tells the two styles apart.
    CHECK(countIndex(fb, 63) > 100);  // the panel border alone is hundreds of px

    // Dismissing and re-rendering makes the wood frame index disappear --
    // ties the assertion to "drawn only while the modal is open", ruling out
    // a coincidental terrain/HUD pixel landing on 63 by chance.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE_FALSE(s.turnModalOpen());
    IndexedFramebuffer fb2;
    s.render(h.ctx, fb2);
    CHECK(countIndex(fb2, 63) == 0);
}

TEST_CASE("Task 11: dismissing the modal feeds the auto-selected unit to BattleHud") {
    Harness h;
    BattleScreen s(makeTestModel(/*side=*/0));
    s.enter(h.ctx);
    REQUIRE_FALSE(s.hud().lastSelected(0).has_value());

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(s.hud().lastSelected(0) == s.model().selectedUnit);
    CHECK_FALSE(s.hud().lastSelected(1).has_value());  // Union panel untouched
}

TEST_CASE("Task 11: render() draws the HUD bottom bar over the map") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss modal

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    // BattleHud::panelRect(0) top-left corner: the terrain layer never draws
    // this low (kBottomBarRect starts at y=365, battle_hud.cpp), so any
    // non-background pixel here must be the HUD's own panel fill.
    CHECK(fb.pixel(0, 365) != 0);
}

// --- Task 12: right-click selection --------------------------------------

TEST_CASE("Task 12: right-click on an enemy hex selects it and fills the "
         "Union panel, leaving Confederate's alone") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss modal; auto-selects unit 0
    REQUIRE(s.camera() != nullptr);
    REQUIRE(*s.model().selectedUnit == 0);

    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 10, 10));  // the Union unit's hex
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(*s.model().selectedUnit == 1);
    CHECK(s.hud().lastSelected(1) == 1);   // Union panel now shows it
    CHECK(s.hud().lastSelected(0) == 0);   // Confederate panel untouched
}

TEST_CASE("Task 12: repeat right-click on a stacked hex cycles occupants") {
    Harness h;
    BattleScreen s(makeStackedTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);  // auto-select picks the first roster unit

    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 5, 5));  // the stacked hex
    CHECK(*s.model().selectedUnit == 2);   // cycles to the second occupant

    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 5, 5));
    CHECK(*s.model().selectedUnit == 0);   // and wraps back to the first
}

TEST_CASE("Stage 6 BUG 3b: left-click on an OUT-OF-RANGE friendly unit A may not stack with is INERT -- no "
          "move, no attack-rejection, no selection change (right-click is the select gesture)",
          "[battle_screen]") {
    // Two Confederates at DISTINCT hexes (505 and 507) plus the Union unit. The
    // owner's report: with unit A selected, left-clicking own unit B misfired --
    // it fell through to a MOVE onto B and surfaced a "too far"/"can't attack"
    // rejection. A and B are both Infantry (Stack 1), so 0045cd40 refuses the
    // pair and the click is silent (004161e0 416a2c -> 416bfb). A stackable
    // friendly hex out of reach plays No sir instead (#455).
    ScenarioSet set = makeBareMap();
    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confedA;
    confedA.id = 1;
    confedA.side = 0;
    confedA.hexId = 505;  // col 5, row 5
    confedA.arrivalTurn = 0;
    confedA.movePoints = 1;  // only 1 MP -> B (507, 2 hexes / cost 2 away) is out of range
    confedA.unitTypeId = 9001;
    confedA.orgNodeId = confedOrg.id;
    confedA.men = 100;
    UnitRecord confedB = confedA;
    confedB.id = 3;
    confedB.hexId = 507;  // col 5, row 7 -- a SEPARATE friendly unit
    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 1010;
    unionUnit.arrivalTurn = 0;
    unionUnit.movePoints = 5;
    unionUnit.unitTypeId = 9001;
    unionUnit.orgNodeId = unionOrg.id;
    unionUnit.men = 100;

    // Roster order [A, union, B] -> B is state index 2.
    set.roster = resolveTestRoster({confedA, unionUnit, confedB}, {confedOrg, unionOrg});
    BattleModel m = buildFixtureModel(std::move(set));

    Harness h;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss modal; auto-select A (index 0)
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].hexId == 505);
    REQUIRE(s.model().state.units[2].hexId == 507);
    REQUIRE(s.hud().messageText() == "");  // no stale hint before the click below

    // Left-click B's hex: inert.
    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 7);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    CHECK(*s.model().selectedUnit == 0);            // selection UNCHANGED (still A)
    CHECK(s.model().state.units[0].hexId == 505);   // A did NOT move
    CHECK(s.model().state.units[0].mp == 1);        // A's MP unspent
    CHECK(s.undoEmpty());                            // no move order was issued
    CHECK(s.hud().messageText() == "");             // no attack/move rejection message
}

TEST_CASE("Stage 6 pass 4: left-click onto an in-range friendly unit MOVES onto it "
          "(a legal 2-unit stack), not inert", "[battle_screen]") {
    // Owner's pass-4 rule: with a unit selected, left-clicking a hex occupied by
    // ONLY a friendly unit should MOVE the selection onto it when that hex is a
    // legal move destination -- a legal 2-unit stack (orders.md §3's pinned
    // "cap 2" stacking gate). The pass-3 fix that made ALL friendly-occupied
    // hexes inert was too blunt; this proves the stack move works again. Same
    // fixture as the OUT-OF-RANGE test above, but A keeps a full 5 MP so the
    // 2-hex-distant B (cost 2) is reachable.
    //
    // FIX ROUND (Stage 7 Wave 5 Task S): B is now unitTypeId 9003 (Artillery,
    // Stack 2), not a second 9001 (Stack 1) -- the new movement stack-pair
    // gate (movement.h) refuses two Stack==1 land arms from sharing a hex
    // (the SAME "two infantry cannot stack" rule Andy's own playtest flagged,
    // orders.md's Stage 7 Task 1 citation), so this "legal 2-unit stack"
    // fixture needs a genuinely COMPATIBLE pairing (1 vs 2) to still be legal
    // under the new, owner-ruled gate; a same-type stack is no longer one.
    ScenarioSet set = makeBareMap();
    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confedA;
    confedA.id = 1;
    confedA.side = 0;
    confedA.hexId = 505;  // col 5, row 5
    confedA.arrivalTurn = 0;
    confedA.movePoints = 5;  // enough to reach B at 507 (cost 2)
    confedA.u7 = 82;  // in condition to move (004651c0)
    confedA.u8 = 85;
    confedA.unitTypeId = 9001;
    confedA.orgNodeId = confedOrg.id;
    confedA.men = 100;
    UnitRecord confedB = confedA;
    confedB.id = 3;
    confedB.hexId = 507;  // col 5, row 7 -- a SEPARATE friendly unit (ONE occupant)
    confedB.unitTypeId = 9003;  // Artillery (Stack 2) -- see this test's own fix-round citation above
    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 1010;
    unionUnit.arrivalTurn = 0;
    unionUnit.movePoints = 5;
    unionUnit.unitTypeId = 9001;
    unionUnit.orgNodeId = unionOrg.id;
    unionUnit.men = 100;

    // Roster order [A, union, B] -> B is state index 2.
    set.roster = resolveTestRoster({confedA, unionUnit, confedB}, {confedOrg, unionOrg});
    BattleModel m = buildFixtureModel(std::move(set));

    Harness h;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss modal; auto-select A (index 0)
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].hexId == 505);
    REQUIRE(s.model().state.units[2].hexId == 507);

    // Left-click B's hex: A moves onto it, forming a legal 2-unit stack.
    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 7);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    CHECK(s.model().state.units[0].hexId == 507);         // A moved onto B's hex
    CHECK(s.model().state.units[2].hexId == 507);         // B still there
    CHECK(s.model().state.unitsAt(507).size() == 2);      // a legal 2-unit stack
    CHECK(*s.model().selectedUnit == 0);                  // selection unchanged (still A)
    CHECK_FALSE(s.undoEmpty());                            // a move order WAS issued (undoable)
}

TEST_CASE("Stage 6 BUG 3b: left-click on the selected unit's own hex issues no move "
          "(does not move-onto-self, does not reject; Stage 33 toggles the panel instead)", "[battle_screen]") {
    Harness h;
    BattleScreen s(makeStackedTestModel());  // units 0 and 2 both at hex 505
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.hud().messageText() == "");

    // Left-click the selected unit's own (stacked, friendly) hex: no order.
    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 5);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    CHECK(*s.model().selectedUnit == 0);           // no cycle, no change (right-click cycles)
    CHECK(s.model().state.units[0].hexId == 505);  // nothing moved
    CHECK(s.undoEmpty());
    CHECK(s.hud().messageText() == "");            // no rejection message
}

namespace {
std::vector<std::pair<std::string, std::string>> drainTitledModals(Harness& h, BattleScreen& s);  // below

// #455: two Confederates, mover A (state index 0) at 505 and occupant B (state index 2) at `occupantHex`
// (default 507, two hexes away: cost 2 on kTerrFxText's Move 1 Grass), plus the Union unit at 1010.
// `fordMove` > 0 gives the occupant's hex a .TMD row whose column 1 adds that much Move (00414bc0).
struct FriendlyClickFixture {
    int moverType = 9001;
    int moverMp = 1;
    int moverFormation = 0;
    int moverWeapon = 0;
    int occupantType = 9003;
    int occupantHex = 507;
    int fordMove = 0;
};

// kWeaponText plus an indirect Range 5 weapon (506) and a direct Range 1 weapon (507).
const std::string kBatteryWeaponText =
    "ID\tFull Supply\tSupply Cost\tRange\tIndirect?\r\n501\t8\t5\t0\t0\r\n505\t8\t5\t5\t0\r\n506\t8\t5\t5\t1\r\n"
    "507\t8\t5\t1\t0\r\n";

BattleModel makeFriendlyClickModel(const FriendlyClickFixture& f) {
    ScenarioSet set = makeBareMap();
    if (f.fordMove > 0) {
        set.map.terrainMods.push_back({{0, f.fordMove, 0, 0, 0, 0}});
        hexAt(set.map, f.occupantHex)->terrModIdx = 0;
    }
    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.corpsOrgId = 200;
    UnitRecord mover;
    mover.id = 1;
    mover.side = 0;
    mover.hexId = 505;
    mover.movePoints = f.moverMp;
    mover.u7 = 82;  // in condition to move (004651c0)
    mover.u8 = 85;
    mover.unitTypeId = f.moverType;
    mover.formation = f.moverFormation;
    mover.weaponId = f.moverWeapon;
    mover.orgNodeId = confedOrg.id;
    mover.men = 100;
    UnitRecord occupant = mover;
    occupant.id = 3;
    occupant.hexId = f.occupantHex;
    occupant.unitTypeId = f.occupantType;
    occupant.formation = 0;
    occupant.weaponId = 0;
    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 1010;
    unionUnit.movePoints = 5;
    unionUnit.unitTypeId = 9001;
    unionUnit.orgNodeId = unionOrg.id;
    unionUnit.men = 100;
    set.roster = resolveTestRoster({mover, unionUnit, occupant}, {confedOrg, unionOrg}, kBatteryWeaponText);
    return buildFixtureModel(std::move(set));
}

std::string artilleryTerrFxRow(int terrainId, int formation, int move) {
    return std::to_string(terrainId) + "\tGrass\t7\t" + std::to_string(formation) + "\tTest\t0\t" +
           std::to_string(move) + "\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n";
}

// kTerrFxText plus Artillery (class 7) rows shaped like the shipped TERRFX.TXT: Limbered Move 1,
// Unlimbered Move 0 (every Unlimbered row of classes 7-10 there). Unlimbered Flee is 3, so only the
// Move column refuses the hex.
const std::string kArtilleryTerrFxText = kTerrFxText + artilleryTerrFxRow(1, 0, 1) + artilleryTerrFxRow(1, 1, 0);

struct ClickOutcome {
    int noSirPlays = 0;
    int moverHex = 0;
    bool undoEmpty = true;
    std::string hint;
    std::vector<std::pair<std::string, std::string>> modals;  // (title, text), drained
    bool otherModalOpen = false;  // a modal other than a notice is still up afterwards
};

ClickOutcome leftClickHex(const FriendlyClickFixture& f, int col, int row, const std::string& terrFx = kTerrFxText,
                          const std::function<void(BattleState&)>& beforeClick = {}) {
    Harness h(kBatteryWeaponText);
    writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT", terrFx);  // enter() reads it fresh
    BattleScreen s(makeFriendlyClickModel(f));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the turn modal
    // The auto-selection skips a deployed battery that cannot move; a right click selects the mover.
    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 5, 5));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.hud().lastSelected(0) == 0);  // the panel unit too, so 507 is not its panel-toggle hex
    REQUIRE(s.model().state.units[2].hexId == f.occupantHex);
    REQUIRE(s.hud().messageText() == "");
    REQUIRE_FALSE(s.turnModalOpen());
    if (beforeClick) beforeClick(BattleScreenTestApi::modelForTest(s).state);
    const int noSir = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const ScreenXY sxy = hexToScreen(*s.camera(), col, row);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));
    ClickOutcome out{BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) - noSir,
                     s.model().state.units[0].hexId, s.undoEmpty(), s.hud().messageText(), {}};
    out.modals = drainTitledModals(h, s);
    out.otherModalOpen = BattleScreenTestApi::anyModalOpen(s);
    return out;
}

const std::vector<std::pair<std::string, std::string>> kBatteryNotice{{kNoticeTitleText, kBatteryCannotMoveText}};
const std::vector<std::pair<std::string, std::string>> kRoutedNotice{{kNoticeTitleText, kRoutedMoveRefusal}};

void routMover(BattleState& st) { st.units[0].outcomeCode = kOutcomeRouted; }

// Fog on, the Union unit at 1010 unspotted: its hex is an unspotted kind 2 for the Confederate mover.
void hideUnionUnit(BattleState& st) {
    st.fogOfWar = true;
    st.units[1].spotted = false;
    REQUIRE_FALSE(st.unitVisible(1));
}

// The click straight through BattleScreenInput::handleMapLeftClick, so its return (the 416b7a attack path ran)
// is visible even when that attack is refused silently.
struct DirectClick {
    int noSirPlays = 0;
    std::string hint;
    const char* notice = nullptr;
    bool attackPathRan = false;
    AttackResult attack;
    bool fired = false;  // the mover has fired after the click
};

DirectClick handleLeftClick(const FriendlyClickFixture& f, int col, int row, const std::string& terrFx,
                            const std::function<void(BattleState&)>& beforeClick) {
    Harness h(kBatteryWeaponText);
    writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT", terrFx);
    BattleScreen s(makeFriendlyClickModel(f));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 5, 5));
    REQUIRE(*s.model().selectedUnit == 0);
    beforeClick(BattleScreenTestApi::modelForTest(s).state);
    BattleScreenInput& input = BattleScreenTestApi::input(s);
    const int noSir = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const ScreenXY sxy = hexToScreen(*s.camera(), col, row);
    const std::optional<AttackResult> atk = input.handleMapLeftClick(sxy.x + 35, sxy.y + 30);
    return {BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) - noSir, s.hud().messageText(),
            input.pendingMoveNotice(), atk.has_value(), atk.value_or(AttackResult{}),
            s.model().state.units[0].fired};
}
}  // namespace

TEST_CASE("#455 [RE 004161e0 416a20 -> 0045cd40 -> 00475a20 -> 004dca30(.., 0); 416a65 -> 0045bd70]: a left "
          "click on a friendly-held hex the mover may stack on but cannot reach plays No sir",
          "[issue455]") {
    SECTION("stackable, out of reach: 0045bd70's refusal feedback (No sir and the move hint)") {
        const ClickOutcome out = leftClickHex({/*moverType=*/9001, /*moverMp=*/1}, 5, 7);
        CHECK(out.noSirPlays == 1);
        CHECK(out.moverHex == 505);
        CHECK(out.undoEmpty);
        CHECK(out.hint == "No path");  // issueMoveOrder's refusal, as on an empty hex out of reach
        CHECK(out.modals.empty());
    }
    SECTION("control: stackable and in reach moves, with no No sir") {
        const ClickOutcome out = leftClickHex({/*moverType=*/9001, /*moverMp=*/5}, 5, 7);
        CHECK(out.noSirPlays == 0);
        CHECK(out.moverHex == 507);
        CHECK_FALSE(out.undoEmpty);
    }
    SECTION("same Stack value (Infantry onto Infantry): 0045cd40 refuses silently, in reach or not") {
        for (const int mp : {1, 5}) {
            const ClickOutcome out = leftClickHex({/*moverType=*/9001, mp, 0, 0, /*occupantType=*/9001}, 5, 7);
            CHECK(out.noSirPlays == 0);
            CHECK(out.moverHex == 505);
            CHECK(out.undoEmpty);
            CHECK(out.hint.empty());
            CHECK(out.modals.empty());
        }
    }
    SECTION("deployed battery (Range 5), shipped-shape data: Unlimbered Move 0 fails 00475a20 first, so neither "
            "No sir nor 0045bd70's battery NOTICE") {
        const ClickOutcome out = leftClickHex(
            {/*moverType=*/9003, /*moverMp=*/5, /*moverFormation=*/1, /*moverWeapon=*/505, /*occupantType=*/9001}, 5, 7,
            kArtilleryTerrFxText);
        CHECK(out.noSirPlays == 0);
        CHECK(out.moverHex == 505);
        CHECK(out.undoEmpty);
        CHECK(out.hint.empty());
        CHECK(out.modals.empty());
    }
    SECTION("deployed battery beside a friendly-held .TMD ford (column 1 = 3): 0045cd40 admits; short of MP, "
            "0045bd70's MP-bounded search finds no path and shows the battery NOTICE") {
        FriendlyClickFixture ford{/*moverType=*/9003, /*moverMp=*/2, /*moverFormation=*/1, /*moverWeapon=*/505,
                                  /*occupantType=*/9001, /*occupantHex=*/506, /*fordMove=*/3};
        const ClickOutcome out = leftClickHex(ford, 5, 6, kArtilleryTerrFxText);
        CHECK(out.noSirPlays == 0);
        CHECK(out.moverHex == 505);
        CHECK(out.hint.empty());
        CHECK(out.modals == kBatteryNotice);
        CHECK_FALSE(out.otherModalOpen);  // nothing follows the notice

        ford.moverMp = 3;  // control: the ford's Move 3 fits, so the battery stacks onto it
        const ClickOutcome moved = leftClickHex(ford, 5, 6, kArtilleryTerrFxText);
        CHECK(moved.noSirPlays == 0);
        CHECK(moved.moverHex == 506);
        CHECK(moved.modals.empty());
    }
}

TEST_CASE("#455 [RE 0045bd70 45be14..45be7b; 004161e0 41690a..416958]: an empty-hex click by a deployed battery "
          "whose weapon is not indirect shows NOTICE string 668, not No sir",
          "[issue455]") {
    const FriendlyClickFixture battery{/*moverType=*/9003, /*moverMp=*/5, /*moverFormation=*/1, /*moverWeapon=*/505};
    SECTION("deployed, Range 5, Indirect? 0: the NOTICE, and nothing else") {
        const ClickOutcome out = leftClickHex(battery, 5, 4, kArtilleryTerrFxText);
        CHECK(out.noSirPlays == 0);
        CHECK(out.moverHex == 505);
        CHECK(out.undoEmpty);
        CHECK(out.hint.empty());
        CHECK(out.modals == kBatteryNotice);
        CHECK_FALSE(out.otherModalOpen);  // nothing follows the notice
    }
    SECTION("control: a deployed indirect battery (Indirect? 1) validates with the flag cleared (416958): no "
            "NOTICE, no No sir") {
        FriendlyClickFixture indirect = battery;
        indirect.moverWeapon = 506;
        const ClickOutcome out = leftClickHex(indirect, 5, 4, kArtilleryTerrFxText);
        CHECK(out.noSirPlays == 0);
        CHECK(out.moverHex == 505);
        // It falls through to its attack on the empty hex (00416c10), whose own refusal may show.
        for (const auto& modal : out.modals) CHECK(modal.second != kBatteryCannotMoveText);
    }
    SECTION("control: the same battery limbered (formation 0), out of reach, plays No sir") {
        FriendlyClickFixture limbered = battery;
        limbered.moverFormation = 0;
        limbered.moverMp = 1;
        const ClickOutcome out = leftClickHex(limbered, 5, 2, kArtilleryTerrFxText);
        CHECK(out.noSirPlays == 1);
        CHECK(out.modals.empty());
    }
    SECTION("control: a deployed battery whose weapon has Range 1 (45be40 needs > 1) plays No sir") {
        FriendlyClickFixture shortRange = battery;
        shortRange.moverWeapon = 507;
        const ClickOutcome out = leftClickHex(shortRange, 5, 4, kArtilleryTerrFxText);
        CHECK(out.noSirPlays == 1);
        CHECK(out.modals.empty());
    }
    SECTION("control: Infantry in line (formation 1, Range 0) out of reach plays No sir") {
        const ClickOutcome out = leftClickHex({/*moverType=*/9001, /*moverMp=*/1, /*moverFormation=*/1}, 5, 2);
        CHECK(out.noSirPlays == 1);
        CHECK(out.moverHex == 505);
        CHECK(out.modals.empty());
    }
}

TEST_CASE("#455: the battery NOTICE is stashed for a human seat only, and devIssueMove (no AppContext) drops it "
          "and returns its text", "[issue455]") {
    Harness h(kBatteryWeaponText);
    writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT", kArtilleryTerrFxText);
    BattleScreen s(makeFriendlyClickModel({/*moverType=*/9003, /*moverMp=*/5, /*moverFormation=*/1,
                                           /*moverWeapon=*/505}));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 5, 5));
    REQUIRE(*s.model().selectedUnit == 0);
    BattleScreenInput& input = BattleScreenTestApi::input(s);

    const OrderResult human = s.devIssueMove(5, 4);
    CHECK_FALSE(human.ok);
    CHECK(human.reason == kBatteryCannotMoveText);
    CHECK_FALSE(input.pendingMoveNotice());
    CHECK_FALSE(BattleScreenTestApi::anyModalOpen(s));

    BattleScreenTestApi::modelForTest(s).state.aiControlled[0] = true;
    const OrderResult ai = input.issueMoveOrder(504);
    CHECK(ai.reason == kBatteryCannotMoveText);
    CHECK_FALSE(input.pendingMoveNotice());
}

TEST_CASE("#455 audit [RE 004161e0 4168d3..416958, 416b7a..416be5; 004b79b0]: a click on an unseen enemy's hex "
          "clears the feedback flag for any formation-1 unit and falls through to the attack for any weapon",
          "[issue455]") {
    // The move's own feedback is the hint and the NOTICE; the attack's refusal never writes the hint.
    const FriendlyClickFixture directBattery{/*moverType=*/9003, /*moverMp=*/5, /*moverFormation=*/1,
                                             /*moverWeapon=*/505};
    SECTION("deployed direct-fire battery: no NOTICE, then the attack path") {
        const DirectClick out = handleLeftClick(directBattery, 10, 10, kArtilleryTerrFxText, hideUnionUnit);
        CHECK(out.notice == nullptr);
        CHECK(out.hint.empty());
        CHECK(out.attackPathRan);
    }
    SECTION("deployed direct-fire battery, supplied, unseen enemy in reach: it fires (no 004b79b0 in 00490430)") {
        const DirectClick out = handleLeftClick(directBattery, 5, 8, kArtilleryTerrFxText, [](BattleState& st) {
            st.moveUnit(1, 508);
            st.units[0].supply = 8;
            hideUnionUnit(st);
        });
        CHECK(out.notice == nullptr);
        CHECK(out.attackPathRan);
        CHECK(out.attack.ok);
        CHECK(out.fired);
    }
    SECTION("control: the same battery on an empty hex gets the NOTICE and no attack") {
        const DirectClick out = handleLeftClick(directBattery, 5, 4, kArtilleryTerrFxText, hideUnionUnit);
        CHECK(out.notice == kBatteryCannotMoveText);
        CHECK_FALSE(out.attackPathRan);
    }
    SECTION("Infantry in line (formation 1), out of reach: no move feedback, then the attack path") {
        const DirectClick out =
            handleLeftClick({/*moverType=*/9001, /*moverMp=*/1, /*moverFormation=*/1}, 10, 10, kTerrFxText,
                            hideUnionUnit);
        CHECK(out.hint.empty());
        CHECK(out.attackPathRan);
    }
    SECTION("Infantry in formation 0 keeps the flag (41693c): the move's No sir and hint, then the attack path") {
        const DirectClick out = handleLeftClick({/*moverType=*/9001, /*moverMp=*/1}, 10, 10, kTerrFxText,
                                                hideUnionUnit);
        CHECK(out.noSirPlays >= 1);
        CHECK(out.hint == "No path");
        CHECK(out.attackPathRan);
    }
    SECTION("control: line Infantry on an empty hex out of reach plays No sir and stops (416bdb)") {
        const DirectClick out =
            handleLeftClick({/*moverType=*/9001, /*moverMp=*/1, /*moverFormation=*/1}, 5, 2, kTerrFxText,
                            hideUnionUnit);
        CHECK(out.noSirPlays == 1);
        CHECK(out.hint == "No path");
        CHECK_FALSE(out.attackPathRan);
    }
}

TEST_CASE("#462 [RE 00416c10, 00490430, 00491260: no 004b79b0 call]: with fog on, a computer seat's attack on "
          "a unit the viewer cannot see is not refused",
          "[issue455]") {
    Harness h(kBatteryWeaponText);
    writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT", kArtilleryTerrFxText);
    BattleScreen s(makeFriendlyClickModel({/*moverType=*/9003, /*moverMp=*/5, /*moverFormation=*/1,
                                           /*moverWeapon=*/505}));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 5, 5));
    REQUIRE(*s.model().selectedUnit == 0);
    BattleState& st = BattleScreenTestApi::modelForTest(s).state;
    st.moveUnit(1, 508);
    st.units[0].supply = 8;
    // Both seats computer, the spectator view on side 0: side 0's battery is the computer attacking an
    // unspotted side-1 unit, which 004b79b0 hides from that view.
    st.aiControlled = {true, true};
    st.spectatorSide = 0;
    hideUnionUnit(st);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 8);
    CHECK(r.ok);
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("#455 audit [RE 0045bd70 45bda9..45bdc4]: a routed unit's move gets NOTICE string 167 whatever the "
          "feedback flag, with no No sir; the click's attack path follows its dismissal",
          "[issue455]") {
    SECTION("routed Infantry, adjacent empty hex: the NOTICE only, and no move") {
        const ClickOutcome out = leftClickHex({/*moverType=*/9001, /*moverMp=*/5}, 5, 4, kTerrFxText, routMover);
        CHECK(out.noSirPlays == 0);
        CHECK(out.hint.empty());
        CHECK(out.moverHex == 505);
        CHECK(out.undoEmpty);
        CHECK(out.modals == kRoutedNotice);
        CHECK_FALSE(out.otherModalOpen);
    }
    SECTION("routed line Infantry on an unseen enemy's hex (flag cleared): still the NOTICE") {
        const ClickOutcome out =
            leftClickHex({/*moverType=*/9001, /*moverMp=*/5, /*moverFormation=*/1}, 10, 10, kTerrFxText,
                         [](BattleState& st) {
                             routMover(st);
                             hideUnionUnit(st);
                         });
        CHECK(out.hint.empty());
        REQUIRE_FALSE(out.modals.empty());
        CHECK(out.modals.front() == kRoutedNotice.front());  // then 416b7a's attack on the unseen enemy
    }
    SECTION("routed deployed indirect battery, empty hex: the NOTICE, then 416b7a's indirect attack (here refused "
            "for supply, 00490430 rung 5)") {
        const ClickOutcome out = leftClickHex({/*moverType=*/9003, /*moverMp=*/5, /*moverFormation=*/1,
                                               /*moverWeapon=*/506},
                                              5, 4, kArtilleryTerrFxText, routMover);
        CHECK(out.noSirPlays == 0);
        CHECK(out.modals == std::vector<std::pair<std::string, std::string>>{kRoutedNotice.front(),
                                                                             {"", kNoSupplyText}});
        CHECK_FALSE(out.otherModalOpen);
    }
}

TEST_CASE("Stage 33: a left click on the current side's panel unit's hex toggles all three panel rows "
          "and issues no move, also after a right-clicked enemy took model.selectedUnit",
          "[battle_screen]") {
    using Row = BattleHud::PanelRow;
    Harness h;
    BattleScreen s(makeStackedTestModel());  // units 0 and 2 at hex 505; the enemy at 1010
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.hud().lastSelected(0) == 0);
    auto rows = [&] {
        return std::array<bool, 3>{s.hud().rowExpanded(0, Row::kLeader), s.hud().rowExpanded(0, Row::kStat),
                                   s.hud().rowExpanded(0, Row::kTerrain)};
    };
    auto leftClickOwnHex = [&] {
        const ScreenXY sxy = hexToScreen(*s.camera(), 5, 5);
        s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));
    };
    REQUIRE(rows() == std::array<bool, 3>{false, false, false});

    leftClickOwnHex();
    CHECK(rows() == std::array<bool, 3>{true, true, true});
    CHECK_FALSE(s.hud().rowExpanded(1, Row::kStat));  // the other side's panel is untouched
    CHECK(s.model().state.units[0].hexId == 505);
    CHECK(s.model().state.units[0].mp == 5);
    CHECK(s.undoEmpty());

    // The stack-mate shown in the panel: the same hex, the same toggle.
    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 5, 5));
    REQUIRE(s.hud().lastSelected(0) == 2);
    leftClickOwnHex();
    CHECK(rows() == std::array<bool, 3>{false, false, false});

    // A right-clicked enemy moves model.selectedUnit but not the side-0 panel.
    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 10, 10));
    REQUIRE(*s.model().selectedUnit == 1);
    leftClickOwnHex();
    CHECK(rows() == std::array<bool, 3>{true, true, true});
    CHECK(s.model().state.units[0].hexId == 505);
    CHECK(s.model().state.units[2].hexId == 505);
    CHECK(s.undoEmpty());
}

TEST_CASE("#131: a committed march stops tracking the outgoing player at handover", "[panel131]") {
    Harness h;
    Prefs prefs;
    prefs.moveSpeed = Prefs::kMaxSpeed;
    h.ctx.prefs = &prefs;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    REQUIRE(s.devIssueMove(5, 7).ok);
    REQUIRE(s.moveAnimating());
    const int stops = BattleScreenTestApi::devWalkVoiceStopCount(s);
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);
    REQUIRE(s.model().state.currentSide == 1);
    CHECK(s.model().state.units[0].hexId == 507);
    CHECK_FALSE(s.moveAnimating());
    CHECK(BattleScreenTestApi::devWalkVoiceStopCount(s) == stops + 1);
}

TEST_CASE("#131: the outgoing selection leaves no range shading under the handover", "[panel131]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    REQUIRE(s.devMoveRangePtr());
    s.devFinishEndTurn(h.ctx);
    REQUIRE(s.turnModalOpen());
    CHECK_FALSE(s.devMoveRangePtr());
    CHECK_FALSE(s.devAttackRangePtr());
    CHECK_FALSE(BattleScreenTestApi::devIndirectBlindPtr(s));
}

TEST_CASE("#131: handover clears both panels and restores row choices only on selection", "[panel131]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    REQUIRE(s.devSelectHex(1010));
    REQUIRE(s.hud().lastSelected(0) == 0);
    REQUIRE(s.hud().lastSelected(1) == 1);
    s.handleEvent(h.ctx, UiEvent::mouseDown(263, 386));
    s.handleEvent(h.ctx, UiEvent::mouseDown(149 + 333, 398));
    REQUIRE(s.hud().rowExpanded(0, BattleHud::PanelRow::kTerrain));
    REQUIRE(s.hud().expandedView(1));
    s.handleEvent(h.ctx, UiEvent::mouseMove(40, 398));
    REQUIRE(s.hud().messageText() == "Toggle Leader Data");
    s.devFinishEndTurn(h.ctx);
    REQUIRE(s.turnModalOpen());
    CHECK_FALSE(s.model().selectedUnit);
    CHECK_FALSE(s.hud().lastSelected(0));
    CHECK_FALSE(s.hud().lastSelected(1));
    CHECK_FALSE(s.hud().rowExpanded(0, BattleHud::PanelRow::kTerrain));
    CHECK_FALSE(s.hud().expandedView(1));
    CHECK(s.hud().messageText().empty());
    pressEnter(s, h.ctx);
    REQUIRE(s.hud().lastSelected(1) == 1);
    CHECK(s.hud().expandedView(1));
    CHECK_FALSE(s.hud().lastSelected(0));
    s.handleEvent(h.ctx, UiEvent::mouseMove(40, 398));
    CHECK(s.hud().messageText().empty());
    REQUIRE(s.devSelectHex(505));
    CHECK(s.hud().rowExpanded(0, BattleHud::PanelRow::kTerrain));
    CHECK(s.hud().lastSelected(1) == 1);
}

TEST_CASE("Stage 6 pass 4: attackable-shading reflects MOVE-AND-ATTACK reachability, "
          "not just current-position reach", "[battle_screen]") {
    // Owner's rule (item 5): an enemy is UNSHADED iff the selected unit can
    // move-to-and-attack it THIS TURN. A melee unit at 505 with a full 5 MP:
    //   - E at 507 (2 hexes away) is NOT attackable from 505, but the unit can
    //     step to 506 (adjacent to 507) and attack -> UNSHADED.
    //   - G at 504 (adjacent) is attackable from the current hex -> UNSHADED.
    //   - F at 520 (15 hexes away) is beyond move+reach -> SHADED.
    // Then, after the unit has fired, NOTHING is attackable from anywhere ->
    // all enemies SHADED.
    ScenarioSet set = makeBareMap();
    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confedA;
    confedA.id = 1;
    confedA.side = 0;
    confedA.hexId = 505;  // col 5, row 5
    confedA.arrivalTurn = 0;
    confedA.movePoints = 5;
    confedA.unitTypeId = 9001;
    confedA.orgNodeId = confedOrg.id;
    confedA.weaponId = 501;  // no "Range" column in kWeaponText -> Range 0 (melee)
    confedA.men = 100;

    auto unionAt = [&](int id, int hexId) {
        UnitRecord u;
        u.id = id;
        u.side = 1;
        u.hexId = hexId;
        u.arrivalTurn = 0;
        u.movePoints = 5;
        u.unitTypeId = 9001;
        u.orgNodeId = unionOrg.id;
        u.weaponId = 501;
        u.men = 100;
        return u;
    };
    const UnitRecord enemyE = unionAt(2, 507);   // 2 hexes -- move-and-attack reachable
    const UnitRecord enemyG = unionAt(3, 504);   // adjacent -- current-position reachable
    const UnitRecord enemyF = unionAt(4, 520);   // 15 hexes -- out of move+reach

    set.roster = resolveTestRoster({confedA, enemyE, enemyG, enemyF}, {confedOrg, unionOrg});
    BattleModel m = buildFixtureModel(std::move(set));
    rules_test::passMeleeLadder(m.state.units[0]);

    Harness h;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });  // dismiss modal

    // The synthetic roster doesn't author a raw supply field (defaults 0);
    // the ladder's supply rung would empty the set. Author it, then re-select
    // A (which recomputes the shading with the new supply).
    BattleScreenTestApi::modelForTest(s).state.units[0].supply = 8;
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });  // selects A (index 0) and recomputes shading
    REQUIRE(*s.model().selectedUnit == 0);

    const std::unordered_set<int>* atk = s.devAttackRangePtr();
    REQUIRE(atk != nullptr);
    CHECK(atk->count(507) == 1);  // E: reachable by move-and-attack -> UNSHADED
    CHECK(atk->count(504) == 1);  // G: adjacent -> UNSHADED
    CHECK(atk->count(520) == 0);  // F: too far -> SHADED

    // Once the unit has fired it can't attack from anywhere: the whole set empties.
    BattleScreenTestApi::modelForTest(s).state.units[0].fired = true;
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
    const std::unordered_set<int>* atk2 = s.devAttackRangePtr();
    REQUIRE(atk2 != nullptr);
    CHECK(atk2->empty());  // fired -> every enemy SHADED
}

TEST_CASE("Stage 7 Task 9 Wave 2 (owner bug #6): a long-range (Range>1) unit's attackable-shading "
          "is NOT move-and-attack -- it stays capped by its weapon's own Range from its CURRENT "
          "hex, unlike a melee/short-range unit's shading which correctly extends over its full "
          "move range [RE combat_DrlCanWeAttack 00491260 vs FUN_00490430]",
          "[battle_screen]") {
    // Confed A at 505, an artillery-family unit (weapon 505, Range=5) with a
    // huge move budget (20 MP, Move cost 1/hex per kTerrFxText -- reaches
    // hexes far beyond its own Range=5 firing radius). Enemy H sits 8 hexes
    // from A's CURRENT hex (505->513, distance 8) -- OUT of A's Range=5, but
    // well within reach of "any hex A's own move range covers, +5 more" --
    // exactly the combination that produced the owner's "artillery appear to
    // have actual infinite range" report before this fix. Enemy G sits at
    // 509 (distance 4, inside Range=5 from A's CURRENT hex) -- genuinely
    // attackable without moving.
    ScenarioSet set = makeBareMap();
    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confedA;
    confedA.id = 1;
    confedA.side = 0;
    confedA.hexId = 505;
    confedA.arrivalTurn = 0;
    confedA.movePoints = 20;
    confedA.unitTypeId = 9001;
    confedA.orgNodeId = confedOrg.id;
    confedA.weaponId = 505;  // Range=5, long-range/artillery
    confedA.men = 100;
    // Deployed (formation 1): this test is about the Range CAP, not the
    // unlimber gate (Wave 6 Task C fix round -- attackEligibilityFrom now
    // reproduces the ranged ladder's limber rung for the SHADING overlay
    // too, not just the click lane, so a LIMBERED Range>1 attacker left at
    // the roster's default formation 0 would shade EVERY enemy here
    // regardless of Range; see the dedicated unlimber-shading test just
    // below this one for that case).
    confedA.formation = 1;

    auto unionAt = [&](int id, int hexId) {
        UnitRecord u;
        u.id = id;
        u.side = 1;
        u.hexId = hexId;
        u.arrivalTurn = 0;
        u.movePoints = 5;
        u.unitTypeId = 9001;
        u.orgNodeId = unionOrg.id;
        u.weaponId = 501;
        u.men = 100;
        return u;
    };
    const UnitRecord enemyG = unionAt(2, 509);  // distance 4 from 505 -- within Range=5, no move needed
    const UnitRecord enemyH = unionAt(3, 513);  // distance 8 -- out of Range=5, reachable only via the bug

    set.roster = resolveTestRoster({confedA, enemyG, enemyH}, {confedOrg, unionOrg});
    BattleModel m = buildFixtureModel(std::move(set));

    Harness h;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });  // dismiss modal

    BattleScreenTestApi::modelForTest(s).state.units[0].supply = 8;
    rules_test::passWorthiness(BattleScreenTestApi::modelForTest(s).state.units[0]);
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
    REQUIRE(*s.model().selectedUnit == 0);

    const std::unordered_set<int>* atk = s.devAttackRangePtr();
    REQUIRE(atk != nullptr);
    CHECK(atk->count(509) == 1);  // G: within Range=5 from the CURRENT hex -> UNSHADED
    CHECK(atk->count(513) == 0);  // H: beyond Range=5 -- move-and-attack must NOT rescue this
}

TEST_CASE("Wave 6 Task C [RE FUN_00490430:50-54, Wave 5 Task U]: a LIMBERED (formation 0) Range>1 "
          "attacker shades EVERY enemy, including one genuinely within its weapon Range -- the "
          "unlimber gate now governs the shading overlay, not just the click lane",
          "[battle_screen]") {
    // SAME fixture shape as the Range-cap test just above, but Confed A is
    // left at its roster default formation (0, limbered) -- kUnitTypeText's
    // "Form Change"=1 means it CAN deploy, so the ranged ladder's limber rung
    // (combat_eligibility.cpp, code 10, silent) refuses it
    // regardless of range. Before this task, the shading overlay never
    // ran that gate at all (it only probed withinWeaponReach), so G (well
    // within Range=5) rendered UNSHADED even though a real click on it was
    // always going to be refused -- exactly the shading/click-lane
    // disagreement this task closes.
    ScenarioSet set = makeBareMap();
    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confedA;
    confedA.id = 1;
    confedA.side = 0;
    confedA.hexId = 505;
    confedA.arrivalTurn = 0;
    confedA.movePoints = 20;
    confedA.unitTypeId = 9001;
    confedA.orgNodeId = confedOrg.id;
    confedA.weaponId = 505;  // Range=5, long-range/artillery
    confedA.men = 100;
    // confedA.formation left at its default 0 -- limbered.

    UnitRecord enemyG;
    enemyG.id = 2;
    enemyG.side = 1;
    enemyG.hexId = 509;  // distance 4 -- within Range=5
    enemyG.arrivalTurn = 0;
    enemyG.movePoints = 5;
    enemyG.unitTypeId = 9001;
    enemyG.orgNodeId = unionOrg.id;
    enemyG.weaponId = 501;
    enemyG.men = 100;

    set.roster = resolveTestRoster({confedA, enemyG}, {confedOrg, unionOrg});
    BattleModel m = buildFixtureModel(std::move(set));

    Harness h;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss modal

    BattleScreenTestApi::modelForTest(s).state.units[0].supply = 8;
    REQUIRE(s.devSelectHex(505));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].formation == 0);  // fixture precondition: limbered

    const std::unordered_set<int>* atk = s.devAttackRangePtr();
    REQUIRE(atk != nullptr);
    CHECK(atk->count(509) == 0);  // G: within Range, but limbered -- SHADED (matches the click's own refusal)

    // Matching click lane: a real attack click on G is refused the SAME way.
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK_FALSE(r.ok);
    CHECK(s.model().state.units[1].men == 100);  // untouched
}

// ---------------------------------------------------------------------------
// Wave 6 Task C -- the [INV] centerpiece: a grid-of-fixtures consistency
// check between the shading overlay (devAttackRangePtr) and the click lane
// (devIssueAttack), driven through the REAL production APIs (BattleScreen,
// same as every test above -- not a second, hand-rolled copy of
// attackEligibilityFrom's own logic). Own real-corpus-shaped TERRFX (Move=1,
// Form=3, Attack=2, both formations, class 4 -- deliberately DIFFERENT
// magnitudes than the shared kTerrFxText's Attack=0 so the Attack-MP gate is
// never inert here) so both the reform cost AND the terrain Attack cost
// genuinely bind across the MP grid below, exercising every rung of the
// combined move+reform+attack budget, not just the reform term the
// pre-existing move-and-attack tests already cover.
// ---------------------------------------------------------------------------
namespace {
const std::string kEligibilityUnitTypeText =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\r\n"
    "9001\t1\t4\t1\t0\tInfantry\t1\r\n";
const std::string kEligibilityWeaponText =
    "ID\tFull Supply\tSupply Cost\tRange\r\n501\t8\t5\t0\r\n505\t8\t5\t5\r\n";
const std::string kEligibilityTerrFxText =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t4\t0\tTest\t0\t1\t3\t2\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t4\t1\tTest\t0\t1\t3\t2\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n";

struct EligibilityHarness {
    TempDir dir{"eligibility_grid"};
    AppContext ctx{};

    EligibilityHarness() {
        fs::create_directories(dir / "PICS");
        fs::create_directories(dir / "SPREAD");
        for (const char* name : {"MAINSCRN.LBM", "NMAINSCR.LBM", "HEX1.LBM", "NHEX1.LBM",
                                  "SOUTH1.LBM", "SOUTH2.LBM", "SOUTH3.LBM", "SOUTH4.LBM",
                                  "NORTH1.LBM", "NORTH2.LBM", "NORTH3.LBM", "NORTH4.LBM",
                                  "MAPBITS.LBM", "NMAPBITS.LBM", "MODIFIER.LBM", "NMODIFIR.LBM"})
            writeMinimalLbm(dir / "PICS" / name, 70, 60, /*fillIndex=*/5);
        writeTextFile(dir / "SPREAD" / "TILEINFO.TXT", kTileInfoText);
        writeTextFile(dir / "SPREAD" / "UNITTYPE.TXT", kEligibilityUnitTypeText);
        writeTextFile(dir / "SPREAD" / "WEAPON.TXT", kEligibilityWeaponText);
        writeTextFile(dir / "SPREAD" / "BRANCH.TXT", cwg2::test::kBranchText);
        writeTextFile(dir / "SPREAD" / "RANK.TXT", cwg2::test::kRankText);
        writeTextFile(dir / "SPREAD" / "TERRFX.TXT", kEligibilityTerrFxText);
        writeTextFile(dir / "SPREAD" / "TRANSFX.TXT", kTransFxText);
        writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", kTurnTimeText);
        writeTextFile(dir / "SPREAD" / "SOUNDFX.TXT", kSoundFxText);
        writeTextFile(dir / "SPREAD" / "VIDEO.TXT", kVideoText);
        ctx.paths = GameDataPaths{dir.path()};
    }
};

// One attacker (side 0, hex 505) + one enemy (side 1, hex `enemyHex`) --
// `weaponId` selects melee (501, Range0) or ranged (505, Range5); `formation`/
// `mp` are the attacker's own starting fields (kEligibilityUnitTypeText's
// class 4/"Form Change"=1 unit type, reused by resolveTestRoster's own
// kUnitTypeText-keyed helper -- NOT applicable here, this fixture builds its
// own roster directly against kEligibilityUnitTypeText/kEligibilityWeaponText
// instead).
BattleModel makeEligibilityModel(int weaponId, int formation, int mp, int enemyHex) {
    ScenarioSet set = makeBareMap();
    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord attacker;
    attacker.id = 1;
    attacker.side = 0;
    attacker.hexId = 505;
    attacker.arrivalTurn = 0;
    attacker.movePoints = mp;
    attacker.unitTypeId = 9001;
    attacker.orgNodeId = confedOrg.id;
    attacker.weaponId = weaponId;
    attacker.men = 100;
    attacker.formation = formation;

    UnitRecord enemy;
    enemy.id = 2;
    enemy.side = 1;
    enemy.hexId = enemyHex;
    enemy.arrivalTurn = 0;
    enemy.movePoints = 5;
    enemy.unitTypeId = 9001;
    enemy.orgNodeId = unionOrg.id;
    enemy.weaponId = 501;
    enemy.men = 100;

    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kEligibilityUnitTypeText.data()), kEligibilityUnitTypeText.size(),
        "UNITTYPE.TXT");
    const SpreadTable weapons = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kEligibilityWeaponText.data()), kEligibilityWeaponText.size(),
        "WEAPON.TXT");
    set.roster = resolveRoster({attacker, enemy}, {}, {confedOrg, unionOrg}, unitTypes, weapons);
    BattleModel m = buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    rules_test::passMeleeLadder(m.state.units[0]);
    return m;
}
}  // namespace

TEST_CASE("Wave 6 Task C [INV]: attackable shading and the click lane AGREE, over a grid of "
          "melee/ranged x formation x MP x distance fixtures -- an enemy is UNSHADED if and only "
          "if the SAME click actually succeeds, driven through the real BattleScreen APIs "
          "(devAttackRangePtr / devIssueAttack), not a second copy of attackEligibilityFrom's own "
          "logic",
          "[battle_screen]") {
    // weaponId 501 (melee, Range 0): move-and-attack applies. Distance 1
    // (hex 506, adjacent -- no move needed) and distance 2 (hex 507 -- one
    // hex-hop via 506 needed). weaponId 505 (ranged, Range 5): no move-and-
    // attack; distance 3 (hex 508, within Range) and distance 8 (hex 513,
    // beyond Range -- always refused regardless of MP/formation, a fixed
    // control point in the grid).
    struct Axis {
        int weaponId;
        int enemyHex;
    };
    const std::vector<Axis> axes = {
        {501, 506}, {501, 507},  // melee: adjacent, move-required
        {505, 508}, {505, 513},  // ranged: in range, out of range
    };
    const std::vector<int> formations = {0, 1};
    const std::vector<int> mpLevels = {0, 1, 2, 3, 4, 5, 6, 7};

    int sawUnshadedSuccess = 0;
    int sawShadedFailure = 0;

    for (const Axis& axis : axes) {
        for (const int formation : formations) {
            for (const int mp : mpLevels) {
                CAPTURE(axis.weaponId);
                CAPTURE(axis.enemyHex);
                CAPTURE(formation);
                CAPTURE(mp);

                EligibilityHarness h;
                BattleScreen s(makeEligibilityModel(axis.weaponId, formation, mp, axis.enemyHex));
                s.enter(h.ctx);
                selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
                selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
                REQUIRE(*s.model().selectedUnit == 0);

                const std::unordered_set<int>* atk = s.devAttackRangePtr();
                REQUIRE(atk != nullptr);
                const bool unshaded = atk->count(axis.enemyHex) == 1;

                const AttackResult r =
                    s.devIssueAttack(h.ctx, axis.enemyHex / 100, axis.enemyHex % 100);

                // [INV] the centerpiece property: un-hatched (shading says
                // attackable) if and only if the real click succeeds.
                CHECK(unshaded == r.ok);

                if (unshaded && r.ok) ++sawUnshadedSuccess;
                if (!unshaded && !r.ok) ++sawShadedFailure;
            }
        }
    }

    // Sanity floor: the grid must exercise BOTH sides of the invariant, or
    // it would trivially pass by every case landing on the same side (e.g.
    // a fixture bug that refuses everything).
    CHECK(sawUnshadedSuccess > 0);
    CHECK(sawShadedFailure > 0);
}

// Shared fixture for the move-and-attack (pass 5 item 2) cases: Confed A at 505
// (melee, class-4 infantry that CAN reform), enemy E two hexes away at 507 --
// out of current reach, but reachable by stepping to 506 (adjacent to 507) and
// attacking. `moveP` sets A's MP so a caller can make the reform affordable or
// not.
static ScenarioSet makeMoveAndAttackSet(int moveP) {
    ScenarioSet set = makeBareMap();
    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confedA;
    confedA.id = 1;
    confedA.side = 0;
    confedA.hexId = 505;  // col 5, row 5
    confedA.arrivalTurn = 0;
    confedA.movePoints = moveP;
    confedA.unitTypeId = 9001;
    confedA.orgNodeId = confedOrg.id;
    confedA.weaponId = 501;  // no "Range" column -> Range 0 (melee)
    confedA.men = 100;
    confedA.origMen = 100;

    UnitRecord enemyE;
    enemyE.id = 2;
    enemyE.side = 1;
    enemyE.hexId = 507;  // 2 hexes from A -- move-and-attack reachable via 506
    enemyE.arrivalTurn = 0;
    enemyE.movePoints = 5;
    enemyE.unitTypeId = 9001;
    enemyE.orgNodeId = unionOrg.id;
    enemyE.weaponId = 501;
    enemyE.men = 100;
    enemyE.origMen = 100;

    set.roster = resolveTestRoster({confedA, enemyE}, {confedOrg, unionOrg});
    set.placement = buildPlacement(set.roster.units);
    return set;
}

namespace {
// A defender with the org to stand (Stage 16 T7): a zero-stat one breaks before the volleys (00464330) and
// the attacker then captures its emptied hex (spec B10), which these movement tests are not about.
void standFirm(BattleUnit& u) { u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 99; }
}  // namespace

TEST_CASE("Stage 6 pass 5 item 2: attack-clicking a DISTANT reachable enemy moves the unit "
          "adjacent and attacks in one click (move-and-attack)", "[battle_screen]") {
    Harness h;
    BattleModel m = buildFixtureModel(makeMoveAndAttackSet(5), /*playerSide=*/0, /*supply=*/8);
    rules_test::passMeleeLadder(m.state.units[0]);
    standFirm(m.state.units[1]);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });  // dismiss the turn modal
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });                       // select A, recompute shading
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].hexId == 505);
    REQUIRE(s.model().state.units[1].men == 100);

    // Wave 6 Task C pinned case: move-required, and the full move+reform+
    // attack combo IS affordable here (5 MP: Move=1 to 506, Form=3 to
    // reform, Attack=0 per kTerrFxText) -- E must render UNSHADED, matching
    // the click that's about to succeed below.
    const std::unordered_set<int>* atkBefore = s.devAttackRangePtr();
    REQUIRE(atkBefore != nullptr);
    CHECK(atkBefore->count(507) == 1);  // E: move-and-attack fully affordable -- UNSHADED

    using T = BattleScreenTestApi;
    int clips = 0;
    h.ctx.playClip = [&](const std::string&) {
        CHECK_FALSE(s.moveAnimating());
        CHECK(T::devWalkVoiceStopCount(s) == 1);
        CHECK(T::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
        ++clips;
    };
    // Left-click enemy E's distant hex (507 = col 5, row 7).
    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 7);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    // The unit walked to the approach hex (506, adjacent to 507), reformed, and
    // fought -- all in the one click.
    CHECK(s.model().state.units[0].hexId == 506);            // moved adjacent to the target
    CHECK(s.model().state.units[1].men < 100);               // and the attack landed
    CHECK(s.model().state.units[0].fired);                   // the attack marked fired
    CHECK(s.model().state.units[0].mp == 0);                 // attacking ends the turn (item 3)
    CHECK(s.moveAnimating());                                // the walk animation was started (item 2 step 3)
    // #299: the walk (including its voice) finishes before the volley and the report.
    const auto resolved = s.model().state;
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    CHECK_FALSE(s.resupplyModalOpen());
    s.update(h.ctx, 0.001);
    CHECK(s.model().state == resolved);
    CHECK_FALSE(s.turnModalOpen());
    CHECK(T::devUnitVoiceCount(s, SoundFxAction::kAttack) == 0);
    CHECK(T::devWalkVoiceStopCount(s) == 0);
    CHECK(clips == 0);
    s.update(h.ctx, 10.0);
    CHECK_FALSE(s.moveAnimating());
    CHECK(T::devWalkVoiceStopCount(s) == 1);
    CHECK(T::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
    CHECK(clips > 0);
    CHECK(s.turnModalOpen());
    CHECK(s.model().state == resolved);
}

TEST_CASE("Stage 6 pass 5 item 2: a move-and-attack whose reform is UNAFFORDABLE rejects with "
          "NO state change (the whole gesture rolls back)", "[battle_screen]") {
    // A has just 2 MP: enough to step to the approach hex 506 (Move=1) but NOT
    // enough left for the Form=3 reform the attack then needs -- so 00416c10's
    // move+form+attack budget doesn't fit and the click must be a no-op. The port
    // commits the move then rolls it back on the unaffordable attack.
    Harness h;
    BattleScreen s(BattleModel(makeMoveAndAttackSet(/*moveP=*/2)));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    BattleScreenTestApi::modelForTest(s).state.units[0].supply = 8;
    BattleScreenTestApi::modelForTest(s).state.units[0].dugIn = true;  // entrenched, so the rollback must restore dug-in
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
    REQUIRE(*s.model().selectedUnit == 0);

    // Wave 6 Task C -- the owner's own screenshot case: move-required, the
    // MOVE itself is affordable (Move=1 to reach 506), but the combined
    // reform+attack from there is NOT (Form=3 alone already exceeds the 1 MP
    // left after the move) -- E must render SHADED, matching the click's own
    // upcoming refusal below. Pre-fix, the shading loop only probed
    // withinWeaponReach over the move-flood and un-shaded E regardless of
    // this MP shortfall.
    const std::unordered_set<int>* atkBefore = s.devAttackRangePtr();
    REQUIRE(atkBefore != nullptr);
    CHECK(atkBefore->count(507) == 0);  // E: move-OK, reform/attack-not -- SHADED

    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 7);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    // Everything is exactly as it was before the click.
    CHECK(s.model().state.units[0].hexId == 505);            // did NOT move
    CHECK(s.model().state.units[0].mp == 2);                 // MP unspent
    CHECK(s.model().state.units[0].formation == 0);          // did NOT reform
    CHECK_FALSE(s.model().state.units[0].fired);             // did NOT fire
    CHECK(s.model().state.units[0].dugIn);                   // dug-in restored -- the move's clear was rolled back
    CHECK(s.model().state.units[1].men == 100);              // the enemy is untouched
    CHECK_FALSE(s.moveAnimating());                          // the aborted walk animation was cleared
    CHECK(s.turnModalOpen());                                // the "no chance..." rejection modal shows
}

TEST_CASE("Stage 6 pass 5 item 2: attack-clicking an ALREADY-adjacent enemy does NOT move the unit "
          "(direct attack, no move-and-attack)", "[battle_screen]") {
    // Same fixture but the enemy starts adjacent (506): the current hex is already
    // a firing position, so the move-and-attack branch must NOT engage.
    ScenarioSet set = makeMoveAndAttackSet(/*moveP=*/5);
    set.roster.units[1].hexId = 506;  // adjacent to A at 505
    Harness h;
    BattleModel m = buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    rules_test::passMeleeLadder(m.state.units[0]);
    standFirm(m.state.units[1]);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });

    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);  // 506 = col 5, row 6
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    CHECK(s.model().state.units[0].hexId == 505);   // never moved -- attacked in place
    CHECK_FALSE(s.moveAnimating());                 // no walk animation for a direct attack
    CHECK(s.model().state.units[1].men < 100);      // the attack still landed
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("Task 12: right-click on an empty hex does not clear the selection") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);

    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 6, 5));  // empty ground
    CHECK(*s.model().selectedUnit == 0);   // unchanged, not cleared
}

TEST_CASE("Task 12/Stage 6 Task 8/10: left-click on an out-of-range ENEMY hex attempts an "
         "attack and gets rejected -- selection/position unchanged, rejection modal shown") {
    // Superseded framing: Task 12 originally found left-click fully inert
    // (movement hadn't landed); Task 8 wired movement but left enemy hexes
    // inert pending Task 10's own gesture. Task 10 Commit D wires the real
    // attack attempt -- the enemy at (10,10) is beyond any approach the
    // unit's 5 MP reaches, so 00491260's rung 2 (no path, code 1) refuses it
    // before the supply rung (the unit carries no raw supply field) -- the
    // outcome (no move, no selection change) looks the same as the old
    // "inert" framing, but for a real reason, with real rejection feedback.
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);

    const std::string hintBefore = s.hud().messageText();
    const ScreenXY sxy = hexToScreen(*s.camera(), 10, 10);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));  // left click, the enemy hex
    CHECK(*s.model().selectedUnit == 0);       // selection unchanged
    CHECK(s.model().state.units[0].hexId == 505);  // and the unit never moved
    CHECK(s.hud().messageText() == hintBefore);  // code 1 is a message arm: modal only, strip untouched
    CHECK(s.turnModalOpen());  // presentAttackResult's own rejection modal
    CHECK(s.lastQueuedModalMessage() == kNoPathText);  // 00491260: rung 2 (no path) precedes rung 7 (supply)
}

TEST_CASE("Wave 8 Task R: a port-gate attack rejection (already fired) is a COMPLETE "
         "presentation no-op when the acting side is AI-controlled -- no modal, no hint, no No_sir "
         "[owner playtest bug: the AI's own rejected attacks were surfacing the human's "
         "rejection modal repeatedly during its half; 00490330 Q12]") {
    Harness h;
    BattleModel m = makeTestModel(/*side=*/1);  // human plays Union (side 1)
    m.state.aiControlled[0] = true;                   // AI plays Confederate (side 0) -- opens first
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.aiControlled(0));
    // The port-only "already fired" gate (kNone): for a human seat it plays
    // No_sir AND opens the modal (no refusal writes the hint strip), so both
    // halves of the AI gate below are tested, and the strip stays untouched.
    BattleScreenTestApi::modelForTest(s).state.units[0].fired = true;

    // devIssueAttack is the call ai_turn_driver.cpp's dispatchMoveOrAttack
    // makes; it bypasses the driver's own pre-filter (devAttackRangePtr()), so
    // only the presentation gates (presentRefusalCue, presentAttackResult) decide.
    const std::string hintBefore = s.hud().messageText();
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const BattleState before = s.model().state;
    const AttackResult result = s.devIssueAttack(h.ctx, /*col=*/10, /*row=*/10);
    CHECK_FALSE(result.ok);
    CHECK(result.refusal == AttackRefusal::kNone);
    CHECK(result.reason == "This unit has already fired");
    CHECK(*s.model().selectedUnit == 0);  // selection unchanged
    CHECK(s.model().state == before);     // a rejection mutates nothing

    // THE TOOTH (Q12: an AI-issued refusal shows and plays nothing).
    // turnModalOpen: guarded by presentAttackResult's aiControlsCurrentSide()
    // gate. The No_sir count: guarded by presentRefusalCue's own aiControlled
    // gate (also pinned by "Code 0xb during an AI half plays nothing").
    CHECK_FALSE(s.turnModalOpen());
    CHECK(s.hud().messageText() == hintBefore);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
}

// Both units have supply so the attack passes the ladder and needs no ammunition notice.
BattleModel makeAdjacentAttackModel() {
    ScenarioSet set = makeSet();
    set.roster.units[1].hexId = 506;
    set.roster.units[0].men = 100;
    set.roster.units[1].men = 100;
    BattleModel m = buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    rules_test::passWorthiness(m.state.units[0]);
    return m;
}

TEST_CASE("#131: only a visible defender panel stores morale", "[combat131]") {
    Harness h;
    BattleScreen s(makeAdjacentAttackModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    auto& state = BattleScreenTestApi::modelForTest(s).state;
    auto& input = BattleScreenTestApi::input(s);
    state.fogOfWar = true;
    BattleUnit& defender = state.units[1];
    defender.spotted = false;
    defender.stat9 = 90;
    const int refreshed = BattleScreenTestApi::refreshedStat9ForTest(s, 1);
    REQUIRE(refreshed != defender.stat9);
    input.noteCombatSelection(0, 1);
    CHECK(s.hud().lastSelected(1) == 1);
    CHECK(defender.stat9 == 90);
    defender.spotted = true;
    input.noteCombatSelection(0, 1);
    CHECK(defender.stat9 == refreshed);
    input.noteCombatSelection(0, -1);  // empty impact
    CHECK(s.hud().lastSelected(1) == 1);
    input.noteCombatSelection(0, 0);   // friendly impact
    CHECK(s.hud().lastSelected(1) == 1);
    CHECK(s.hud().lastSelected(0) == 0);
    state.units[0].outcomeCode = kOutcomeRemoved;
    input.noteCombatSelection(0, 1);
    CHECK_FALSE(s.hud().lastSelected(0));
    CHECK_FALSE(s.model().selectedUnit);
}

TEST_CASE("#131: committed combat replaces the inspected enemy with its primary defender", "[combat131]") {
    Harness h;
    ScenarioSet set = makeSet();
    UnitRecord other = set.roster.units[1];
    other.id = 3;
    set.roster.units[1].hexId = 506;
    set.roster.units[0].men = set.roster.units[1].men = 100;
    set.roster.units.push_back(other);
    BattleModel m = buildFixtureModel(std::move(set), 0, 8);
    rules_test::passWorthiness(m.state.units[0]);
    BattleScreen s(std::move(m), 1);
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] {
        pressEnter(s, h.ctx);
        REQUIRE(s.devSelectHex(1010));
        REQUIRE(s.devSelectHex(505));
    });
    constexpr int inspected = 2;
    REQUIRE(s.hud().lastSelected(1) == inspected);
    BattleState& state = BattleScreenTestApi::modelForTest(s).state;
    SECTION("survivor gets the post-combat morale store") {
        REQUIRE(s.devIssueAttack(h.ctx, 5, 6).ok);
        REQUIRE_FALSE(state.removedFromRoster(state.units[1]));
        CHECK(s.hud().lastSelected(1) == 1);
        CHECK(state.units[1].stat9 == BattleScreenTestApi::refreshedStat9ForTest(s, 1));
    }
    SECTION("a removed defender leaves an empty panel") {
        auto& map = BattleScreenTestApi::modelForTest(s).set.map;
        for (int hex : {405, 406, 407, 507, 605, 606, 607})
            cwg2::test::setHarnessHexTerrain(rules_test::hexRef(map, hex), -1);
        state.units[1].stat7 = state.units[1].stat8 = state.units[1].stat9 = 1;
        state.units[1].outcomeCode = kOutcomeRouted;
        REQUIRE(s.devIssueAttack(h.ctx, 5, 6).ok);
        REQUIRE(state.removedFromRoster(state.units[1]));
        CHECK_FALSE(s.hud().lastSelected(1));
    }
    SECTION("refusal leaves the inspection alone") {
        state.units[0].fired = true;
        REQUIRE_FALSE(s.devIssueAttack(h.ctx, 5, 6).ok);
        CHECK(s.hud().lastSelected(1) == inspected);
    }
    CHECK(s.hud().lastSelected(0) == 0);
}

TEST_CASE("Stage 6 Task 10 Commit D: a legal attack on an adjacent enemy reduces its strength, "
         "marks fired, clears undo, and opens the result modal") {
    Harness h;
    BattleScreen s(makeAdjacentAttackModel());
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[1].men == s.model().state.units[1].origMen);
    REQUIRE(s.undoEmpty());

    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));  // left click, the adjacent enemy hex

    CHECK(s.model().state.units[1].men < s.model().state.units[1].origMen);  // defender took casualties
    CHECK(s.model().state.units[0].fired);
    CHECK(s.undoEmpty());  // attacks clear undo (was already empty; stays empty, not re-populated)
    CHECK(s.turnModalOpen());  // presentAttackResult's own result modal (or retreat-notice first)
}

TEST_CASE("Stage 7 Task 9: a real attack click plays the bridge-matched combat clip through "
          "ctx.playClip, before the result modal opens") {
    Harness h;
    std::vector<std::string> played;
    h.ctx.playClip = [&](const std::string& name) { played.push_back(name); };

    BattleScreen s(makeAdjacentAttackModel(), 42, 43);
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(*s.model().selectedUnit == 0);

    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));  // left click, the adjacent enemy hex

    CHECK(s.model().state.units[1].men < s.model().state.units[1].origMen);  // the attack really resolved
    // kMelee's own sequence (presentation.cpp buildMelee): Defender-fires (no
    // row -- kVideoText only has a SIDE=0/Confederate row) -> Attacker-fires
    // (attackerSide=Confederate, matches) -> HandToHand (no row) -> Charge (no
    // row, kVideoText's only row is ACTION=0) -- exactly ONE clip queued.
    REQUIRE(BattleScreenTestApi::turnModalText(s) == kDefenderRetreatedText);
    CHECK(played.empty());
    pressEnter(s, h.ctx);
    finishWalks(s, h.ctx);
    REQUIRE(played.size() == 1);
    CHECK(played[0] == "Test.smk");
    CHECK(s.turnModalOpen());  // the clip callback returned BEFORE this modal opened (presentAttackResult's own order)
}

TEST_CASE("#300: the clip queue waits for the walks and a Range > 1 attack's fire and "
          "impact, then ends every sound [RE 45c3f3..45cb64 and 4909b5..490bc1 before "
          "00404260; 00403aa0 403d37 -> 004af7b0]",
          "[stage55]") {
    Harness h;
    SfxPlayer sfx(std::filesystem::path{});  // no device: voices are started through the test seam
    h.ctx.sfx = &sfx;
    std::vector<std::string> events;
    std::vector<double> holds;
    h.ctx.holdAudio = [&](double seconds) {
        events.push_back("hold");
        holds.push_back(seconds);
        CHECK(sfx.activeForTest("Atk.wav"));  // the voices sound during the hold, not cut before it
    };
    h.ctx.playClip = [&](const std::string& name) {
        events.push_back("clip " + name);
        CHECK_FALSE(sfx.activeForTest("Atk.wav"));  // video-mode entry ended it
    };
    BattleScreen s(makeAdjacentAttackModel(), 42, 43);
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    AttackResult r;
    r.ok = true;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.defenderCasualties = 1;
    r.attackerHexIdAtStart = 505;
    r.defenderHexIdAtStart = 506;

    // The walks consume their own time. The clip handler must not wait for them again.
    r.retreatMoves = {RetreatMove{1, {507, 508}}};
    r.routFlights = {RoutFlight{1, RoutExit::kFled, 508, 511, 511, {509, 510, 511}}};
    sfx.startForTest("Atk.wav", {1, 2, 3}, /*loop=*/false);
    s.presentAttackResult(h.ctx, r);
    REQUIRE(s.moveAnimating());
    CHECK(events.empty());
    s.update(h.ctx, 2 * kMoveStepSeconds + .001);
    REQUIRE(s.moveAnimating());
    CHECK(events.empty());
    s.update(h.ctx, 3 * kMoveStepSeconds + .001);
    REQUIRE_FALSE(s.moveAnimating());
    REQUIRE_FALSE(events.empty());
    CHECK(events.front().rfind("clip ", 0) == 0);
    CHECK(holds.empty());
    pressEnter(s, h.ctx);

    // No walk: no hold, and the clip queue still ends the Attack voice.
    events.clear();
    holds.clear();
    r.retreatMoves.clear();
    r.routFlights.clear();
    sfx.startForTest("Atk.wav", {1, 2, 3}, /*loop=*/false);
    s.presentAttackResult(h.ctx, r);
    REQUIRE_FALSE(events.empty());
    CHECK(events[0].rfind("clip ", 0) == 0);
    CHECK(holds.empty());
    pressEnter(s, h.ctx);

    // A Range > 1 attack: 00490430's Attack voice, 300 ms, impact, 300 ms (4909b5..490bc1) come before
    // 0048e740's clips.
    r.dispatch = CombatDispatch::kRangedMutual;
    sfx.startForTest("Atk.wav", {1, 2, 3}, /*loop=*/false);
    s.presentAttackResult(h.ctx, r);
    REQUIRE(s.shellAnimating());
    s.update(h.ctx, .300);
    CHECK(sfx.activeForTest("Atk.wav"));
    s.update(h.ctx, .300);
    CHECK_FALSE(s.shellAnimating());
    CHECK_FALSE(sfx.activeForTest("Atk.wav"));
    CHECK(holds.empty());
    pressEnter(s, h.ctx);
    r.dispatch = CombatDispatch::kMelee;

    // Clips off: 00404260 enters no video mode, so nothing waits and nothing is stopped.
    Prefs prefs;
    prefs.videoClips = false;
    h.ctx.prefs = &prefs;
    events.clear();
    r.retreatMoves = {RetreatMove{1, {507, 508}}};
    sfx.startForTest("Atk.wav", {1, 2, 3}, /*loop=*/false);
    s.presentAttackResult(h.ctx, r);
    finishWalks(s, h.ctx);
    CHECK(events.empty());
    CHECK(sfx.activeForTest("Atk.wav"));
}

TEST_CASE("Stage 7 Task 9: Prefs::videoClips==false suppresses every clip -- sounds+modal only "
          "[RE av.md g_VideoClipsEnabled toggle]") {
    Harness h;
    Prefs prefs;
    prefs.videoClips = false;
    h.ctx.prefs = &prefs;
    std::vector<std::string> played;
    h.ctx.playClip = [&](const std::string& name) { played.push_back(name); };

    BattleScreen s(makeAdjacentAttackModel(), 42, 43);
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(*s.model().selectedUnit == 0);

    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    CHECK(s.model().state.units[1].men < s.model().state.units[1].origMen);  // the attack still resolved
    REQUIRE(BattleScreenTestApi::turnModalText(s) == kDefenderRetreatedText);
    pressEnter(s, h.ctx);
    finishWalks(s, h.ctx);
    CHECK(played.empty());              // no clip -- buildCombatPresentation(enabled=false) queues none
    CHECK(s.turnModalOpen());           // the modal still opens (toggle only gates clips, not the modal)
}

TEST_CASE("Stage 7 Task 9: with ctx.playClip unset (headless, every OTHER test in this file), a "
          "real attack click still resolves and opens the modal -- the seam's own null-safe contract") {
    Harness h;  // h.ctx.playClip left default-constructed (empty std::function)
    BattleScreen s(makeAdjacentAttackModel(), 42, 43);
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(*s.model().selectedUnit == 0);

    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));  // must not crash with playClip unset

    CHECK(s.model().state.units[1].men < s.model().state.units[1].origMen);
    CHECK(s.turnModalOpen());
}

TEST_CASE("Stage 7 Task 9 FIX ROUND: the terrain bridge selects the WOODS clip, not Grass, when "
          "the defender's own hex carries the terrain bit-flag "
          "[RE av.md video_QueueCombatClip step 2 / mhx.md field-2 pin -- mutation tooth for "
          "battle_screen.cpp's terrainAt()]") {
    Harness h;
    std::vector<std::string> played;
    h.ctx.playClip = [&](const std::string& name) { played.push_back(name); };

    BattleModel m = makeAdjacentAttackModel();
    // The DEFENDER's own hex (506 = col5,row6) carries bit 0x8000 -- the
    // pinned Woods flag (docs/formats/mhx.md field 2 / gamedata::MapHex::u2,
    // Stage 7 Task 9's own RE pin) -- buildMelee's own hex convention (av.md's
    // "unreconciled asymmetry": kMelee's Attacker-fires clip is terrain-
    // classified by the DEFENDER's hex, not the attacker's) means THIS hex,
    // not the attacker's own start hex, decides which clip queues.
    m.set.map.hexes[size_t(5) * size_t(m.set.map.info.ysize) + size_t(6)].u2 = 0x8000;

    BattleScreen s(std::move(m), 42, 43);
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(*s.model().selectedUnit == 0);

    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));  // left click, the adjacent enemy hex

    CHECK(s.model().state.units[1].men < s.model().state.units[1].origMen);  // the attack really resolved
    REQUIRE(BattleScreenTestApi::turnModalText(s) == kDefenderRetreatedText);
    CHECK(played.empty());
    pressEnter(s, h.ctx);
    finishWalks(s, h.ctx);
    REQUIRE(played.size() == 1);
    // The mutation tooth: if battle_screen.cpp's terrainAt() always read
    // Grass (e.g. a dropped hexAt()/u2 lookup, or a hardcoded kGrass), this
    // would read "Test.smk" (the Grass row) instead -- proving the bridge
    // actually threads the hex's own flags through, not just the file's
    // presence.
    CHECK(played[0] == "Woods.smk");
}

TEST_CASE("Stage 6 combat-result modal is two-column with BOTH sides' casualties and a small "
          "firepower delta, not the saturated raw total (bug fix)") {
    // Before the fix the modal was single-column and printed result.firePower
    // -- attackFirePowerTotal's CLAMPED internal TOTAL (0x26ac=9900, saturating
    // for big units) -- and never showed the attacker's own casualties. This
    // asserts the new two-column layout: an "Attacker"/"Defender" header, BOTH
    // per-side casualty counts present, and the Firepower row a small signed
    // delta (never the 9900 saturation).
    // Distinct values per cell (no two share a token) so each assertion below
    // isolates ONE cell. supplyCost=2 is set so the Supply row can be shown
    // NOT to print it (Stage 43, #210): the row is the captured pair.
    AttackResult result;
    result.ok = true;
    result.attackerFirePowerDelta = -1;  // small own-fire-estimate deltas (oracle-shaped)
    result.defenderFirePowerDelta = -3;
    result.attackerCasualties = 37;
    result.defenderCasualties = 26;
    result.supplyCost = 2;
    result.supplyCaptured = {552, 41};  // a5's 552 (pins-supply.md §4); 41 only to fill the Defender column
    // Stage 8 W1-B: the owner's oracle screenshot values (Attacker 22 /
    // Defender 24) -- distinct from every other cell above, isolating this
    // row's own assertions below.
    result.attackerMoraleChange = 22;
    result.defenderMoraleChange = 24;

    const std::string msg = BattleScreen::formatAttackResultModal(result);

    // Pull one row (the "\n"-delimited line whose label matches) so assertions
    // can check WHERE within it a value sits, not just that it exists somewhere.
    auto lineWith = [&](const std::string& label) -> std::string {
        size_t start = 0;
        while (start <= msg.size()) {
            const size_t nl = msg.find('\n', start);
            const std::string line = msg.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
            if (line.find(label) != std::string::npos) return line;
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
        return {};
    };

    // Two columns, both headers present, attacker column LEFT of defender.
    const std::string header = lineWith("Attacker");
    REQUIRE(header.find("Attacker") != std::string::npos);
    REQUIRE(header.find("Defender") != std::string::npos);
    CHECK(header.find("Attacker") < header.find("Defender"));

    // The canonical four rows are present.
    CHECK(!lineWith("Firepower").empty());
    CHECK(!lineWith("Casualties").empty());
    CHECK(!lineWith("Morale/VPs").empty());
    CHECK(!lineWith("Supply").empty());

    // Casualties: BOTH sides shown (old modal showed only the defender's), and
    // POSITIONAL -- attacker 37 sits left of defender 26. A column swap
    // (37<->26) reorders them and fails here.
    const std::string casRow = lineWith("Casualties");
    REQUIRE(casRow.find("37") != std::string::npos);
    REQUIRE(casRow.find("26") != std::string::npos);
    CHECK(casRow.find("37") < casRow.find("26"));

    // Firepower: small signed deltas, NOT the saturated raw total, and again
    // positional -- attacker -1 left of defender -3 (a swap fails here too).
    const std::string fpRow = lineWith("Firepower");
    REQUIRE(fpRow.find("-1") != std::string::npos);
    REQUIRE(fpRow.find("-3") != std::string::npos);
    CHECK(fpRow.find("-1") < fpRow.find("-3"));
    CHECK(msg.find("9900") == std::string::npos);

    // Morale/VPs: per-side values (Stage 8 W1-B -- the row used to show the
    // SAME shared scalar in both cells; now it's genuinely per-side, and
    // positional like every other row -- a column swap (22<->24) fails here.
    const std::string moraleRow = lineWith("Morale/VPs");
    REQUIRE(moraleRow.find("22") != std::string::npos);
    REQUIRE(moraleRow.find("24") != std::string::npos);
    CHECK(moraleRow.find("22") < moraleRow.find("24"));

    // Supply: the supply each side captured this attack (0048fb20: [0x6026cc]
    // Attacker, [0x6026d0] Defender; pins-supply.md §3.2), positional like every
    // other row, and never the attacker's ammo cost (the old "-2").
    const std::string supplyRow = lineWith("Supply");
    REQUIRE(supplyRow.find("552") != std::string::npos);
    REQUIRE(supplyRow.find("41") != std::string::npos);
    CHECK(supplyRow.find("552") < supplyRow.find("41"));
    CHECK(supplyRow.find("-2") == std::string::npos);
}

TEST_CASE("Pass-4 item 3 / Wave 3 fix / Wave 7 fix: buildAttackResultModal is an aligned ModalTable "
          "-- headers, four rows whose cells mirror their AttackResult source, and a conditional "
          "per-side Leaders Killed ROW below a blank line") {
    // The table is the SINGLE SOURCE of the modal quantities (NoticeBox::setTable
    // right-aligns each cell for real column alignment). Distinct values per cell
    // so each assertion isolates one cell; a column swap or a mis-sourced cell
    // fails a specific check.
    AttackResult result;
    result.ok = true;
    result.attackerFirePowerDelta = -1;
    result.defenderFirePowerDelta = -3;
    result.attackerCasualties = 37;
    result.defenderCasualties = 26;
    result.supplyCost = 2;
    result.supplyCaptured = {552, 41};
    result.leadersCasualty = 2;
    result.leadersReplaced = 2;
    result.defenderLeadersKilled = 2;
    result.attackerMoraleChange = 22;   // Stage 8 W1-B: the owner's oracle screenshot values
    result.defenderMoraleChange = 24;

    const ModalTable t = BattleScreen::buildAttackResultModal(result);

    // Two headers, attacker column first.
    REQUIRE(t.headers.size() == 2);
    CHECK(t.headers[0] == "Attacker");
    CHECK(t.headers[1] == "Defender");

    // Four canonical rows, each cell right-sourced and positional.
    REQUIRE(t.rows.size() == 4);
    auto rowByLabel = [&](const std::string& label) -> const ModalTable::Row& {
        for (const auto& r : t.rows)
            if (r.label == label) return r;
        FAIL("missing row: " << label);
        return t.rows[0];
    };
    const ModalTable::Row& fp = rowByLabel("Firepower");
    REQUIRE(fp.cells.size() == 2);
    CHECK(fp.cells[0] == "-1");  // attacker source
    CHECK(fp.cells[1] == "-3");  // defender source
    const ModalTable::Row& cas = rowByLabel("Casualties");
    CHECK(cas.cells[0] == "37");
    CHECK(cas.cells[1] == "26");
    const ModalTable::Row& supply = rowByLabel("Supply");
    CHECK(supply.cells[0] == "552");  // [0x6026cc], captured by the attacker (not -supplyCost)
    CHECK(supply.cells[1] == "41");   // [0x6026d0], captured by the defender
    const ModalTable::Row& morale = rowByLabel("Morale/VPs");
    REQUIRE(morale.cells.size() == 2);
    // Wave 3 fix: bare positives, matching the owner's oracle screenshot of
    // the ORIGINAL (positives unsigned, only negatives signed) -- not "+22"/
    // "+24" as the modal used to render via its own local "+"-prefix duplicate.
    CHECK(morale.cells[0] == "22");  // attacker source (Stage 8 W1-B: genuinely per-side now)
    CHECK(morale.cells[1] == "24");  // defender source

    // 0048fb20 adds a row below the four regular rows when either side lost a leader.
    REQUIRE(t.footnotes.size() == 1);
    CHECK(t.footnotes[0].label == "Leaders Killed");
    REQUIRE(t.footnotes[0].cells.size() == 2);
    CHECK(t.footnotes[0].cells[0] == "0");
    CHECK(t.footnotes[0].cells[1] == "2");

    AttackResult stacked;
    stacked.attackerLeadersKilled = 2;
    stacked.defenderLeadersKilled = 1;
    const ModalTable both = BattleScreen::buildAttackResultModal(stacked);
    REQUIRE(both.footnotes.size() == 1);
    CHECK(both.footnotes[0].cells[0] == "2");
    CHECK(both.footnotes[0].cells[1] == "1");

    // formatAttackResultModal (the text mirror of the same table) carries the
    // row too: a blank line, then a "Leaders Killed" line with both cells
    // present -- same source, so a mutation that reverts to the old joined
    // "Leaders Killed N/M" single-string push (rather than a real Row) fails
    // the ModalTable assertions above but this catches it independently at
    // the text layer too.
    const std::string msg = BattleScreen::formatAttackResultModal(result);
    const size_t blankPos = msg.find("\n\n");
    REQUIRE(blankPos != std::string::npos);  // the blank separator line precedes the row
    const size_t leadersPos = msg.find("Leaders Killed", blankPos);
    REQUIRE(leadersPos != std::string::npos);
    REQUIRE(leadersPos > blankPos);
    const std::string leadersLine = msg.substr(leadersPos, msg.find('\n', leadersPos) - leadersPos);
    REQUIRE(leadersLine.find('0') != std::string::npos);
    REQUIRE(leadersLine.find('2') != std::string::npos);
    CHECK(leadersLine.find('0') < leadersLine.find('2'));  // attacker "0" left of defender "2"

    // No leader event -> no row at all, in either representation [RE oracle 33].
    AttackResult noLeaderEvent = result;
    noLeaderEvent.leadersCasualty = 0;
    noLeaderEvent.leadersReplaced = 0;
    noLeaderEvent.defenderLeadersKilled = 0;
    CHECK(BattleScreen::formatAttackResultModal(noLeaderEvent).find("Leaders Killed") == std::string::npos);

    // A forced replacement can leave the leader alive (health 1..40).
    result.defenderLeadersKilled = 0;
    CHECK(BattleScreen::buildAttackResultModal(result).footnotes.empty());
}

TEST_CASE("#48: 00462cf0's 0x78 notice picks its body by band and acting side; 41..60 queues none",
          "[battle_screen][leader48]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal
    REQUIRE(s.model().state.currentSide == 0);

    struct Case {
        int health, side;
        const char* text;  // nullptr: no notice
    };
    // Strings 14..17 (slots 0xd..0x10): 0 -> 14 / acting 15; 1..40 -> 17 / acting 16. 41..60 is the
    // 0x67 question, never a notice (a computer owner's Yes is silent).
    for (const Case c : {Case{0, 1, kLeaderKilledText}, Case{0, 0, kLeaderKilledActingText},
                         Case{1, 1, kLeaderWoundedText}, Case{40, 0, kLeaderWoundedActingText},
                         Case{41, 1, nullptr}, Case{60, 0, nullptr}}) {
        CAPTURE(c.health, c.side);
        AttackResult r;
        r.ok = true;
        r.defenderCasualties = 10;
        r.leadersCasualty = 1;
        r.leadersReplaced = 1;
        r.leaderCasualties = {LeaderCasualtyEvent{0, 0, c.side, c.health, false, false, true}};
        s.presentAttackResult(h.ctx, r);
        REQUIRE(s.turnModalOpen());
        if (c.text) {
            CHECK(s.lastQueuedModalMessage() == c.text);  // the leader notice opens first
            CHECK(BattleScreenTestApi::turnModalTitle(s) == kNoticeTitleText);  // 382 (462d35, 462daf)
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            REQUIRE(s.turnModalOpen());
        }
        CHECK(s.lastQueuedModalMessage() == BattleScreen::formatAttackResultModal(r));  // then the report
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    }

    // The 0x67 bodies: 18 for the side not moving, 19 for g_CurrentPlayer's own leader.
    CHECK(std::string(leaderCasualtyText(41, 1, 0)) == kLeaderReplacementQuestionText);
    CHECK(std::string(leaderCasualtyText(60, 1, 1)) == kLeaderReplacementQuestionActingText);

    // Two events in volley order: both notices, in order, before the report.
    AttackResult both;
    both.ok = true;
    both.leaderCasualties = {LeaderCasualtyEvent{0, 0, 1, 12, false, false, true},
                             LeaderCasualtyEvent{1, 1, 0, 0, false, false, true}};
    s.presentAttackResult(h.ctx, both);
    CHECK(s.lastQueuedModalMessage() == kLeaderWoundedText);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s.lastQueuedModalMessage() == kLeaderKilledActingText);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s.lastQueuedModalMessage() == BattleScreen::formatAttackResultModal(both));
}

namespace {
// Drains every remaining queued modal (dismissing via Enter), returning
// EVERY message shown along the way (the currently-open one first). Guard-
// bounded the same way the pre-existing AI-half drain loop in this file is
// (`while (s.turnModalOpen() && guard++ < 8) ...`) -- a real presentAttackResult
// sequence never queues more than a handful of modals.
std::vector<std::string> drainAllModals(Harness& h, BattleScreen& s) {
    std::vector<std::string> seen;
    finishWalks(s, h.ctx);
    int guard = 0;
    while (s.turnModalOpen() && guard++ < 8) {
        seen.push_back(s.lastQueuedModalMessage());
        cwg2::test::pressEnter(s, h.ctx);
        finishWalks(s, h.ctx);
    }
    return seen;
}
}  // namespace

TEST_CASE("#174 an exit offered on the approach waits behind the attack", "[battle_screen]") {
    using T = BattleScreenTestApi;
    Harness h;
    Prefs prefs;
    h.ctx.prefs = &prefs;
    bool yes = true;
    bool capture = false;
    bool computer = false;
    bool refuse = false;
    SECTION("Yes scores the captured hex after the report") { capture = true; }
    SECTION("Yes with reports disabled exits after the clips") { prefs.combatReport = CombatReport::Never; }
    SECTION("No leaves the attack in place") { yes = false; }
    SECTION("the computer declines without asking") {
        computer = true;
        yes = false;
    }
    SECTION("a refusal after the move does not drop the exit") { refuse = true; }
    CAPTURE(yes, capture, computer, refuse, prefs.combatReport);

    ScenarioSet set = makeMoveAndAttackSet(5);
    hexAt(set.map, 506)->list18 = {1, 0};
    hexAt(set.map, 506)->list8 = {40, 0};
    hexAt(set.map, 507)->list8 = {70, 0};
    BattleModel m = buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    rules_test::passMeleeLadder(m.state.units[0]);
    if (!capture) standFirm(m.state.units[1]);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { pressEnter(s, h.ctx); });
    auto& state = T::modelForTest(s).state;
    state.units[0].supply = computer ? 3 : 8;  // below the AI Charge threshold
    state.setVpPair(506, {45, 0});
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
    if (computer) T::setAiSide(s, 0, true);
    if (refuse) T::setAfterApproachMoveForTest(s, [](BattleState& st) { st.units[0].fired = true; });
    int clips = 0;
    h.ctx.playClip = [&](const std::string&) {
        CHECK_FALSE(T::boardExitModalOpen(s));
        CHECK(state.units[0].outcomeCode != kOutcomeExited);
        ++clips;
    };
    const auto attack = s.devIssueAttack(h.ctx, 5, 7);
    INFO(attack.reason);
    REQUIRE(attack.ok == !refuse);
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(T::boardExitModalOpen(s));
    s.update(h.ctx, 10.0);
    REQUIRE_FALSE(s.moveAnimating());
    REQUIRE(state.units[0].fired);
    REQUIRE(state.units[0].hexId == (capture ? 507 : 506));
    const int vp = state.vpAccrued[0];
    const int award = state.vpValueAt(s.model().set.map, state.units[0].hexId, 0);
    if (capture) REQUIRE(award != 45);
    if (!computer) {
        REQUIRE(T::boardExitModalOpen(s));
        CHECK(T::boardExitModal(s)->message() == "Do you wish to exit the board for 45 victory points?");
        CHECK(T::devWalkVoiceStopCount(s) == 1);
        CHECK(T::devUnitVoiceCount(s, SoundFxAction::kAttack) == 0);
        CHECK(clips == 0);
        s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
    }
    CHECK_FALSE(T::boardExitModalOpen(s));
    if (!refuse && prefs.combatReport == CombatReport::Always) {
        REQUIRE(s.turnModalOpen());
        CHECK(state.units[0].outcomeCode != kOutcomeExited);
    }
    drainAllModals(h, s);  // retreat notices can still show with reports off
    CHECK_FALSE(s.turnModalOpen());
    CHECK((clips > 0) == !refuse);
    CHECK((state.units[0].outcomeCode == kOutcomeExited) == yes);
    CHECK(state.vpAccrued[0] == vp + (yes ? award : 0));
}

TEST_CASE("[RE 00498990 498b21..498b53]: a withdrawing attacker (kRetreat) shows string 29; an "
          "attacker rout or destroy shows neither retreat notice") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    const std::string kDefenderNotice = kDefenderRetreatedText;
    const std::string kWithdrewNotice = kAttackersWithdrewText;
    const auto shows = [](const std::vector<std::string>& modals, const std::string& text) {
        return std::find(modals.begin(), modals.end(), text) != modals.end();
    };

    AttackResult attackerRetreat;
    attackerRetreat.ok = true;
    attackerRetreat.attackerCasualties = 4;
    attackerRetreat.attackerOutcomeKind = CombatOutcomeKind::kRetreat;
    attackerRetreat.attackerBreaks = {{-1, CombatOutcomeKind::kRetreat}};
    s.presentAttackResult(h.ctx, attackerRetreat);
    REQUIRE(s.turnModalOpen());
    const std::vector<std::string> retreatModals = drainAllModals(h, s);
    REQUIRE_FALSE(retreatModals.empty());
    CHECK(retreatModals[0] == kWithdrewNotice);
    CHECK_FALSE(shows(retreatModals, kDefenderNotice));

    // 498b21: outcome 2 skips the notice; the 00497760 it then calls raises its own (Stage 44,
    // AttackResult::routNotices), which this result does not carry.
    AttackResult attackerRout = attackerRetreat;
    attackerRout.attackerOutcomeKind = CombatOutcomeKind::kRout;
    attackerRout.attackerBreaks.front().kind = CombatOutcomeKind::kRout;
    s.presentAttackResult(h.ctx, attackerRout);
    const std::vector<std::string> routModals = drainAllModals(h, s);
    CHECK_FALSE(shows(routModals, kWithdrewNotice));
    CHECK_FALSE(shows(routModals, kDefenderNotice));

    AttackResult attackerDestroyed = attackerRetreat;
    attackerDestroyed.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    attackerDestroyed.attackerBreaks.clear();  // casualties alone: no 00498990 entry
    s.presentAttackResult(h.ctx, attackerDestroyed);
    const std::vector<std::string> destroyedModals = drainAllModals(h, s);
    CHECK_FALSE(shows(destroyedModals, kWithdrewNotice));
    CHECK_FALSE(shows(destroyedModals, kDefenderNotice));
}

TEST_CASE("Stage 8 [RE combat_DrlResolveRetreatOrDestroy/00498be0]: a trapped, no-legal-hex "
          "destroy shows a modal instead of silently vanishing off the board -- text picked by "
          "melee-vs-ranged hex adjacency (FUN_004748a0), matching the original's own "
          "destroyed-vs-surrendered branch split (owner report: a surrounded unit just vanished)") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    const std::string kSurrenderText = kTrappedSurrenderedText;
    const std::string kDesertedText = kTrappedDesertedText;

    // Non-adjacent (ranged/artillery) trapped destroy -> the "deserted"
    // flavor (string_3.txt id 33), the g_BattleDestroyedBySide branch.
    // trapped=true is the review-round narrowing signal --
    // resolveMoraleOutcome's own 00498be0 trapped arm actually fired
    // (not just the coarser kSurrenderDestroy outcome kind, which the
    // casualties-alone site below ALSO sets).
    AttackResult ranged;
    ranged.ok = true;
    ranged.defenderCasualties = 40;
    ranged.defenderOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    ranged.defenderBreaks = {{1, CombatOutcomeKind::kSurrenderDestroy, -1, true}};
    ranged.attackerHexIdAtStart = 1010;
    ranged.defenderHexIdAtStart = 2020;  // hexDistance == 15, not adjacent
    s.presentAttackResult(h.ctx, ranged);
    REQUIRE(s.turnModalOpen());
    CHECK(s.lastQueuedModalMessage() == kDesertedText);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss -> the result modal next
    REQUIRE(s.turnModalOpen());
    CHECK(s.lastQueuedModalMessage() == BattleScreen::formatAttackResultModal(ranged));

    // Adjacent (melee) trapped destroy -> the "surrender" flavor (string_2.txt
    // id 31), the g_BattleSurrenderedBySide branch.
    AttackResult melee = ranged;
    melee.attackerHexIdAtStart = 1010;
    melee.defenderHexIdAtStart = 1011;  // hexDistance == 1, adjacent
    s.presentAttackResult(h.ctx, melee);
    REQUIRE(s.turnModalOpen());
    CHECK(s.lastQueuedModalMessage() == kSurrenderText);
}

TEST_CASE("Trapped notices distinguish the viewer and acting side in standalone battles", "[notice181]") {
    Harness h;
    for (int ai : {0, 1}) {
        CAPTURE(ai);
        BattleModel model = makeTestModel();
        model.playerSide = 1 - ai;
        model.state.aiControlled[size_t(ai)] = true;
        BattleScreen s(std::move(model));
        s.enter(h.ctx);
        pressEnter(s, h.ctx);
        REQUIRE(s.model().state.currentSide == 0);
        const auto trapped = [&](int side, int hex) {
            AttackResult r;
            r.ok = true;
            const auto idx = s.model().state.stateIndexForRoster(side);
            REQUIRE(idx);
            r.defenderIdx = *idx;
            REQUIRE(s.model().state.units[size_t(r.defenderIdx)].side == side);
            r.defenderBreaks = {{*idx, CombatOutcomeKind::kSurrenderDestroy, -1, true}};
            r.attackerHexIdAtStart = 1010;
            r.defenderHexIdAtStart = hex;
            s.presentAttackResult(h.ctx, r);
            auto messages = drainAllModals(h, s);
            REQUIRE_FALSE(messages.empty());
            CHECK(messages.back() == BattleScreen::formatAttackResultModal(r));
            messages.pop_back();
            return messages;
        };
        const std::vector<std::string> deserted{kTrappedDesertedText};
        CHECK(trapped(1, 2020) == deserted);
        if (ai == 0) {
            CHECK(trapped(1, 1011).empty());  // adjacent surrender
            CHECK(trapped(0, 2020).empty());  // computer hit its own unit
        } else {
            CHECK(trapped(1, 1011) == std::vector<std::string>{kTrappedSurrenderedText});
            CHECK(trapped(0, 2020) == deserted);  // human hit their own unit
        }
    }
}

TEST_CASE("Stage 8 [INV]: the trapped-destroy notice does NOT fire on an ordinary retreat/rout, a "
          "plain survivable attack, or a casualties-alone destroy -- real queue-depth mutation "
          "tooth (review round: the FIRST-modal-only check let a bare `!=kNone`/`kSurrenderDestroy` "
          "gate slip a spurious SECOND modal past the suite)") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    const std::string kSurrenderText = kTrappedSurrenderedText;
    const std::string kDesertedText = kTrappedDesertedText;
    const std::string kRetreatNotice = kDefenderRetreatedText;

    // Ordinary retreat (a legal hex existed) -- the pre-existing retreat
    // notice fires as modal #1; drain the WHOLE queue (not just modal #1)
    // and confirm the destroy text never shows up as a second, spurious
    // modal either -- a bare `outcomeKind != kNone` (or `== kSurrenderDestroy`
    // without the trapped check) gate would queue it as modal #2, right
    // behind the retreat notice, and a first-modal-only assertion would
    // never catch that.
    AttackResult retreat;
    retreat.ok = true;
    retreat.defenderCasualties = 5;
    retreat.defenderRetreated = true;
    retreat.defenderBreaks = {{1, CombatOutcomeKind::kRetreat, 1012}};
    retreat.defenderOutcomeKind = CombatOutcomeKind::kRetreat;
    retreat.attackerHexIdAtStart = 1010;
    retreat.defenderHexIdAtStart = 1011;  // adjacent -- would pick kSurrenderText if the gate leaked
    s.presentAttackResult(h.ctx, retreat);
    REQUIRE(s.turnModalOpen());
    const std::vector<std::string> retreatModals = drainAllModals(h, s);
    REQUIRE(retreatModals.size() == 2);  // retreat notice, then the result table -- nothing else
    CHECK(retreatModals[0] == kRetreatNotice);
    CHECK(retreatModals[1] == BattleScreen::formatAttackResultModal(retreat));
    CHECK(std::find(retreatModals.begin(), retreatModals.end(), kSurrenderText) == retreatModals.end());
    CHECK(std::find(retreatModals.begin(), retreatModals.end(), kDesertedText) == retreatModals.end());

    // A plain survivable attack with no morale break at all -- the result
    // modal opens directly, no destroy text anywhere in the queue.
    AttackResult plain;
    plain.ok = true;
    plain.defenderCasualties = 3;
    plain.attackerHexIdAtStart = 1010;
    plain.defenderHexIdAtStart = 1011;
    s.presentAttackResult(h.ctx, plain);
    REQUIRE(s.turnModalOpen());
    const std::vector<std::string> plainModals = drainAllModals(h, s);
    REQUIRE(plainModals.size() == 1);
    CHECK(plainModals[0] == BattleScreen::formatAttackResultModal(plain));

    // Narrowing tooth (review round): a defender wiped to 0 men by
    // casualties ALONE (kSurrenderDestroy set, but trapped
    // left at its default false -- 00498be0 never ran, per
    // combat.cpp's own men<=0 short-circuit) stays SILENT -- no RE evidence
    // the original announces that case (combat_DrlApplyCasualtySeverity has
    // no modal/removal of its own). Only the morale-driven trapped path
    // announces.
    AttackResult casualtiesAlone;
    casualtiesAlone.ok = true;
    casualtiesAlone.defenderCasualties = 40;
    casualtiesAlone.defenderOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    casualtiesAlone.defenderBreaks = {{1, CombatOutcomeKind::kSurrenderDestroy}};
    casualtiesAlone.attackerHexIdAtStart = 1010;
    casualtiesAlone.defenderHexIdAtStart = 1011;
    s.presentAttackResult(h.ctx, casualtiesAlone);
    REQUIRE(s.turnModalOpen());
    const std::vector<std::string> silentModals = drainAllModals(h, s);
    REQUIRE(silentModals.size() == 1);  // the result table only -- no destroy notice at all
    CHECK(silentModals[0] == BattleScreen::formatAttackResultModal(casualtiesAlone));
    CHECK(std::find(silentModals.begin(), silentModals.end(), kSurrenderText) == silentModals.end());
    CHECK(std::find(silentModals.begin(), silentModals.end(), kDesertedText) == silentModals.end());
}

namespace {
RoutNotice routNotice(int body, int title, int audience, int side) { return {body, title, audience, side}; }

// Every modal the queue shows, with its title, dismissing each.
std::vector<std::pair<std::string, std::string>> drainTitledModals(Harness& h, BattleScreen& s) {
    std::vector<std::pair<std::string, std::string>> seen;
    finishWalks(s, h.ctx);
    int guard = 0;
    while (s.turnModalOpen() && guard++ < 12) {
        seen.emplace_back(BattleScreenTestApi::turnModalTitle(s), BattleScreenTestApi::turnModalText(s));
        cwg2::test::pressEnter(s, h.ctx);
        finishWalks(s, h.ctx);
    }
    return seen;
}
}  // namespace

TEST_CASE("#304: each retreat waits for its notice and all flight and surrender notices precede clips",
          "[battle_screen]") {
    Harness h;
    BattleScreen s(makeAdjacentAttackModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    using T = BattleScreenTestApi;
    const auto walks = [&] { return T::devUnitVoiceCount(s, SoundFxAction::kRout); };
    int clips = 0;
    h.ctx.playClip = [&](const std::string&) {
        CHECK_FALSE(s.turnModalOpen());
        CHECK(walks() == 2);
        ++clips;
    };
    AttackResult r;
    r.ok = true;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.attackerHexIdAtStart = 505;
    r.defenderHexIdAtStart = 506;
    r.defenderRetreated = true;
    r.retreatMoves = {{1, {507}}};
    r.routFlights = {{1, RoutExit::kFled, 507, 508, 508, {508}}};
    r.routNotices = {routNotice(kRoutFledId, kWarningTitleId, 2, 1)};
    r.defenderBreaks = {{1, CombatOutcomeKind::kRout, 507, false, true, 1, 1, 1},
                        {2, CombatOutcomeKind::kSurrenderDestroy, -1, true, false, 1, 1, 1}};
    s.presentAttackResult(h.ctx, r);
    REQUIRE(T::turnModalText(s) == kDefenderRetreatedText);
    CHECK(walks() == 0);
    CHECK(clips == 0);
    pressEnter(s, h.ctx);
    REQUIRE(s.moveAnimating());
    CHECK(walks() == 1);
    CHECK_FALSE(s.turnModalOpen());
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    CHECK_FALSE(s.resupplyModalOpen());
    s.update(h.ctx, kMoveStepSeconds);
    REQUIRE(s.moveAnimating());
    CHECK(T::devWalkVoiceStopCount(s) == 1);
    CHECK(walks() == 2);
    CHECK_FALSE(s.turnModalOpen());
    s.update(h.ctx, kMoveStepSeconds);
    REQUIRE_FALSE(s.moveAnimating());
    CHECK(T::devWalkVoiceStopCount(s) == 2);
    REQUIRE(T::turnModalText(s) == kRoutFledText);
    CHECK(walks() == 2);
    CHECK(clips == 0);
    pressEnter(s, h.ctx);
    REQUIRE(T::turnModalText(s) == kTrappedSurrenderedText);
    CHECK(clips == 0);
    pressEnter(s, h.ctx);
    CHECK(clips > 0);
    CHECK(T::turnModalText(s) == BattleScreen::formatAttackResultModal(r));
}

TEST_CASE("Combat notices respect the acting half and keep the report last", "[notice228]") {
    for (int ai : {0, 1}) {
        CAPTURE(ai);
        Harness h;
        BattleScreen s(makeTestModel(1 - ai));
        BattleScreenTestApi::setAiSide(s, ai, true);
        s.enter(h.ctx);
        REQUIRE(s.turnModalOpen() == (ai == 1));
        if (s.turnModalOpen()) pressEnter(s, h.ctx);
        AttackResult r;
        r.ok = true;
        r.defenderRetreated = true;
        r.defenderBreaks = {{1, CombatOutcomeKind::kRetreat, 1012}};
        r.attackerOutcomeKind = CombatOutcomeKind::kRetreat;
        r.attackerBreaks = {{-1, CombatOutcomeKind::kRetreat, -1, false, false, 0, 0, 2}};
        r.defenderLeadersKilled = 1;
        r.leaderCasualties = {LeaderCasualtyEvent{1, 1, 1, 0, false, false, true}};
        r.routNotices = {routNotice(kRoutFledId, kWarningTitleId, 2, 1),
                         routNotice(kRoutEarlyDeleteId, kNoticeTitleId, 3, 0)};
        s.presentAttackResult(h.ctx, r);
        const auto seen = drainTitledModals(h, s);
        REQUIRE(seen.size() == (ai == 0 ? 3 : 5));
        // Audience 1: the volley's leader notice on both halves, before the 00498be0 notices (#48).
        CHECK(seen[0].second == kLeaderKilledText);
        if (ai == 0) {
            CHECK(seen[1].second == kRoutFledText);
        } else {
            CHECK(seen[1].second == kDefenderRetreatedText);
            CHECK(seen[2].second == kRoutEarlyDeleteText);
            CHECK(seen[3].second == kAttackersWithdrewText);
        }
        CHECK(seen.back().second == BattleScreen::formatAttackResultModal(r));
    }
}

TEST_CASE("Arrival notices belong to the half that placed the unit and block AI planning", "[notice228]") {
    Harness h;
    BattleScreen s(makeTestModel(1));
    BattleScreenTestApi::setAiSide(s, 0, true);
    s.enter(h.ctx);
    REQUIRE_FALSE(s.turnModalOpen());
    EndHalfResult half;
    half.endingSideArrivals = {ArrivalInfo{1}};
    half.arrivals = {ArrivalInfo{0}};
    BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {routNotice(kRoutFledId, kWarningTitleId, 2, 1)}, half);
    for (int i = 0; i < 3; ++i) s.update(h.ctx, 1.0);
    const auto seen = drainTitledModals(h, s);
    REQUIRE(seen.size() == 2);
    CHECK(seen[0].second.find("has arrived.") != std::string::npos);
    CHECK(seen[1].second == kRoutFledText);
}

TEST_CASE("A hotseat retry precedes the handover even when the incoming player cannot spot it", "[notice228]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    auto& state = BattleScreenTestApi::modelForTest(s).state;
    state.fogOfWar = true;
    state.units[1].spotted = false;
    REQUIRE_FALSE(state.unitVisible(1));
    EndHalfResult half;
    half.endingSideArrivals = {ArrivalInfo{1}};
    BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {}, half);
    const auto seen = drainTitledModals(h, s);
    REQUIRE(seen.size() == 2);
    CHECK(seen[0].second.find("has arrived.") != std::string::npos);
    CHECK(seen[1].second == s.turnModalMessage());
}

TEST_CASE("Stage 44: an attack's 00497760 notices show with their titles, in call order, after 00498be0's "
          "notices and before the withdrawal [RE pins-rout-body.md §5, §7; 48b6cb..48f4bd]",
          "[stage44]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal
    REQUIRE(s.model().state.currentSide == 0);           // the attacker's side (attackerIdx unset)

    AttackResult r;
    r.ok = true;
    r.defenderCasualties = 30;
    r.defenderBreaks = {{1, CombatOutcomeKind::kSurrenderDestroy, -1, true}};  // 00498be0's 31/33 for one slot
    r.attackerHexIdAtStart = 1010;
    r.defenderHexIdAtStart = 1011;
    // Call order: two defender slots, then the routed attacker (498bc6 runs after the defender loop).
    r.routNotices = {routNotice(kRoutFledId, kWarningTitleId, 2, /*side=*/1),
                     routNotice(kRoutEarlyDeleteId, kNoticeTitleId, 3, /*side=*/1),
                     routNotice(kRoutEarlyDeleteId, kNoticeTitleId, 3, /*side=*/0)};
    s.presentAttackResult(h.ctx, r);
    const auto modals = drainTitledModals(h, s);
    REQUIRE(modals.size() == 5);
    CHECK(modals[0] == std::pair<std::string, std::string>{"", kTrappedSurrenderedText});
    CHECK(modals[1] == std::pair<std::string, std::string>{"WARNING", kRoutFledText});
    CHECK(modals[2] == std::pair<std::string, std::string>{"NOTICE", kRoutEarlyDeleteText});
    CHECK(modals[3] == std::pair<std::string, std::string>{"NOTICE", kRoutEarlyDeleteText});
    CHECK(modals[4].second == BattleScreen::formatAttackResultModal(r));
    CHECK(modals[4].first.empty());

    // A friendly-fire first defender (the attacker's own side) keeps its call-order place, ahead of the
    // withdrawal (29), which 00498990 shows after the whole defender loop.
    AttackResult w;
    w.ok = true;
    w.defenderCasualties = 3;
    w.attackerOutcomeKind = CombatOutcomeKind::kRetreat;
    w.attackerBreaks = {{-1, CombatOutcomeKind::kRetreat, -1, false, false, 0, 0, 2}};
    w.routNotices = {routNotice(kRoutFledId, kWarningTitleId, 3, /*side=*/0),
                     routNotice(kRoutFledId, kWarningTitleId, 2, /*side=*/1)};
    s.presentAttackResult(h.ctx, w);
    const auto withdrew = drainTitledModals(h, s);
    REQUIRE(withdrew.size() == 4);
    CHECK(withdrew[0] == std::pair<std::string, std::string>{"WARNING", kRoutFledText});
    CHECK(withdrew[1] == std::pair<std::string, std::string>{"WARNING", kRoutFledText});
    CHECK(withdrew[2].second == std::string(kAttackersWithdrewText));
    CHECK(withdrew[3].second == BattleScreen::formatAttackResultModal(w));
}

TEST_CASE("Stage 44: the withdrawal (29) follows the trapped notice (31/33): 00498990 runs after the "
          "wrappers' defender loop [RE 48b6cb..48f4bd, 498b21..498b53]",
          "[stage44]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    AttackResult r;
    r.ok = true;
    r.defenderCasualties = 30;
    r.defenderBreaks = {{1, CombatOutcomeKind::kSurrenderDestroy, -1, true}};
    r.attackerOutcomeKind = CombatOutcomeKind::kRetreat;
    r.attackerBreaks = {{-1, CombatOutcomeKind::kRetreat}};
    r.attackerHexIdAtStart = 1010;
    r.defenderHexIdAtStart = 2020;  // not adjacent: 33
    s.presentAttackResult(h.ctx, r);
    const auto modals = drainTitledModals(h, s);
    REQUIRE(modals.size() == 3);
    CHECK(modals[0].second == std::string(kTrappedDesertedText));
    CHECK(modals[1].second == std::string(kAttackersWithdrewText));
    CHECK(modals[2].second == BattleScreen::formatAttackResultModal(r));
}

// #11 ruling B: a counterfired battery (A0, state 0) and its stack mate A1 (state 2). Each routing slot's
// 00497760 is one flight from its own hex (101) to 104 and one notice, recorded as resolveAttack does: the
// entry's routFlightsEnd / routNoticesEnd are the list sizes after that slot's call.
AttackResult secondAttackerResult(std::vector<SlotBreak> breaks) {
    AttackResult r;
    r.ok = true;
    r.dispatch = CombatDispatch::kRangedMutual;
    r.attackerIdx = 0;
    r.secondAttackerIdx = 2;
    r.defenderIdx = 1;
    r.defenderCasualties = 5;
    r.attackerHexIdAtStart = 101;
    r.defenderHexIdAtStart = 102;
    for (auto& b : breaks) {
        if (b.kind == CombatOutcomeKind::kRout) {
            r.routFlights.push_back({b.unitIdx, RoutExit::kFled, 101, 104, 104, {102, 103, 104}});
            r.routNotices.push_back(routNotice(kRoutFledId, kWarningTitleId, 3, 0));
        }
        b.routFlightsEnd = r.routFlights.size();
        b.routNoticesEnd = r.routNotices.size();
        if (b.unitIdx == 0) r.attackerOutcomeKind = b.kind;
    }
    r.attackerBreaks = std::move(breaks);
    return r;
}

TEST_CASE("#11: each attacker slot's 00498990 presentation follows in slot order, A0 then A1: a flight's walk "
          "and notice, or a withdrawal's own string 29 [RE 48f42f..48f4cf, 498b21..498b53, 498bc6]",
          "[a1shell]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    auto& units = BattleScreenTestApi::modelForTest(s).state.units;
    REQUIRE(units.size() == 2);
    units.push_back(units.at(0));  // A1: the battery's stack mate
    using K = CombatOutcomeKind;
    const std::string withdrew = kAttackersWithdrewText, fled = kRoutFledText;
    // Everything the queue presents, in order: "walk <unit>" for each flight's walk, then each notice's text.
    const auto presented = [&](const AttackResult& r) {
        s.presentAttackResult(h.ctx, r);
        std::vector<std::string> out;
        const std::string last = BattleScreen::formatAttackResultModal(r);
        for (int guard = 0; guard < 4000 && (out.empty() || out.back() != last); ++guard) {
            if (const int unit = BattleScreenTestApi::walkingUnit(s); unit >= 0) {
                out.push_back("walk " + std::to_string(unit));
                finishWalks(s, h.ctx);
            } else if (s.turnModalOpen()) {
                out.push_back(BattleScreenTestApi::turnModalText(s));
                cwg2::test::pressEnter(s, h.ctx);
            } else {
                s.update(h.ctx, 0.01);  // the shot and the gun's answer (490a24, 49100a)
            }
        }
        REQUIRE(out.back() == last);
        out.pop_back();
        return out;
    };
    using V = std::vector<std::string>;
    // Battery leaves, mate leaves: one string 29 per slot.
    CHECK(presented(secondAttackerResult({{0, K::kRetreat, 101}, {2, K::kRetreat, 101}})) == V{withdrew, withdrew});
    // Battery withdraws, mate routs: A0's 29 precedes A1's flight.
    CHECK(presented(secondAttackerResult({{0, K::kRetreat, 101}, {2, K::kRout, 101, false, true}})) ==
          V{withdrew, "walk 2", fled});
    // Battery routs, mate withdraws: A0's flight precedes A1's 29.
    CHECK(presented(secondAttackerResult({{0, K::kRout, 101, false, true}, {2, K::kRetreat, 101}})) ==
          V{"walk 0", fled, withdrew});
    // Battery and mate rout: each slot's flight and notice in turn.
    CHECK(presented(secondAttackerResult({{0, K::kRout, 101, false, true}, {2, K::kRout, 101, false, true}})) ==
          V{"walk 0", fled, "walk 2", fled});
    // Battery holds: A1's entry alone.
    CHECK(presented(secondAttackerResult({{2, K::kRetreat, 101}})) == V{withdrew});
    CHECK(presented(secondAttackerResult({{2, K::kRout, 101, false, true}})) == V{"walk 2", fled});
}

TEST_CASE("#11: A1's clip uses its own unit type, its placement hex for a Retreat and e70 for a Rout taken "
          "by flight; the battery's own clip and leaderkilled type stay A0's [RE 498b38, 497cdc, 48f0d9]",
          "[a1shell]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    auto& model = BattleScreenTestApi::modelForTest(s);
    auto& units = model.state.units;
    using K = CombatOutcomeKind;
    const auto input = [&](const AttackResult& r) {
        return BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r);
    };
    AttackResult probe;
    probe.attackerIdx = 0;
    const int mateType = input(probe).attackerUnitType;
    units.push_back(units.at(0));  // A1: the battery's infantry stack mate
    units.at(0).unitTypeIdx = 2;   // A0: 9003, artillery
    MapHex* woods = hexAt(model.set.map, 103);
    REQUIRE(woods);
    woods->u2 |= 0x8000;  // 103 is Woods; 101 (A0's hex) and 102 (e70) stay Grass
    REQUIRE(videoTerrainBucket(hexAt(model.set.map, 102)->u2) == VideoTerrain::kGrass);

    // Battery holds, mate withdraws to the Woods hex.
    AttackResult r = secondAttackerResult({{2, K::kRetreat, 103}});
    CombatPresentationInput in = input(r);
    CHECK(in.attackerOutcome.kind == K::kNone);
    CHECK(in.attackerUnitType == int(VideoUnitType::kArtyHvyArty));  // every attacker leaderkilled clip's type
    REQUIRE(in.secondAttackerOutcome);
    CHECK(in.secondAttackerOutcome->side == in.attackerSide);
    CHECK(in.secondAttackerOutcome->unitType == mateType);
    CHECK(mateType != in.attackerUnitType);
    CHECK(in.secondAttackerOutcome->outcome.kind == K::kRetreat);
    CHECK(in.secondAttackerOutcome->outcome.retreatHexTerrain == VideoTerrain::kWoods);

    // Battery withdraws to the Woods hex, mate routs: its Rout clip only once its flight took the flight exit,
    // on e70.
    r = secondAttackerResult({{0, K::kRetreat, 103}, {2, K::kRout, 101}});
    in = input(r);
    CHECK(in.attackerOutcome.kind == K::kRetreat);
    CHECK(in.attackerOutcome.retreatHexTerrain == VideoTerrain::kWoods);
    REQUIRE(in.secondAttackerOutcome);
    CHECK(in.secondAttackerOutcome->outcome.kind == K::kNone);
    r.attackerBreaks.back().fled = true;
    woods->u2 &= ~0x8000;
    hexAt(model.set.map, 102)->u2 |= 0x8000;  // now e70 is Woods and 101 Grass
    in = input(r);
    CHECK(in.secondAttackerOutcome->outcome.kind == K::kRout);
    CHECK(in.secondAttackerOutcome->outcome.ownHexTerrain == VideoTerrain::kWoods);

    // Battery routs by flight, mate holds: no A1 clip.
    in = input(secondAttackerResult({{0, K::kRout, 101, false, true}}));
    CHECK(in.attackerOutcome.kind == K::kRout);
    CHECK(in.attackerOutcome.ownHexTerrain == VideoTerrain::kWoods);
    CHECK_FALSE(in.secondAttackerOutcome);

    // A1 destroyed by the duel: no 00498990 entry and no clip; no attacker destroy clip site exists (#474).
    r = secondAttackerResult({});
    r.secondAttackerOutcomeKind = K::kSurrenderDestroy;
    CHECK_FALSE(input(r).secondAttackerOutcome);

    // A1's own entry, not position: an entry for a unit that is neither slot is ignored.
    in = input(secondAttackerResult({{1, K::kRetreat, 103}}));
    CHECK_FALSE(in.secondAttackerOutcome);
    CHECK(in.attackerOutcome.kind == K::kNone);
}

TEST_CASE("#11: A0's clip follows its 00498990 entry: 0048dee0's seeded-2 attacker gets its Rout clip when it "
          "flees, and deletion queues no clip [RE 48e549, 497cdc]",
          "[a1shell]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    using K = CombatOutcomeKind;
    AttackResult r;
    r.ok = true;
    r.dispatch = CombatDispatch::kShortNoReturn;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.attackerBreaks = {{0, K::kRout, 101, false, true}};  // attackerOutcomeKind stays kNone (00498990(0) at 48e549)
    r.routFlights = {{0, RoutExit::kFled, 101, 104, 104}};
    const auto input = [&] { return BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r); };
    CHECK(input().attackerOutcome.kind == K::kRout);
    CHECK_FALSE(input().secondAttackerOutcome);
    r.attackerBreaks.front().fled = false;
    CHECK(input().attackerOutcome.kind == K::kNone);
    // A rear attack's 48cd74 tail delete leaves the earlier flight clip intact.
    r.dispatch = CombatDispatch::kRearAttack;
    r.attackerOutcomeKind = K::kSurrenderDestroy;
    r.attackerBreaks.front().fled = true;
    CHECK(input().attackerOutcome.kind == K::kRout);

    // Return fire wipes out A0 before it can break.
    r.dispatch = CombatDispatch::kRangedMutual;
    r.attackerBreaks.clear();
    r.routFlights.clear();
    CHECK(input().attackerOutcome.kind == K::kNone);
}

TEST_CASE("Stage 44: the rally sweep's 00497760 notices show after the handover and before the new side's "
          "arrivals, all audiences in hotseat [RE 004bf710 4bfede; pins-rout-body.md §5]",
          "[stage44]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    // Audience 2 (167's) and 3 (255's) both show: hotseat shows every notice. The new
    // side's arrival (004c02d0, after 00497f60) comes last.
    EndHalfResult half;
    half.arrivals = {ArrivalInfo{/*stateIndex=*/0}};
    BattleScreenTestApi::beginHalfAfterSweepForTest(
        s, h.ctx,
        {routNotice(kRoutNoPathId, kNoticeTitleId, 2, 0), routNotice(kRoutEarlyDeleteId, kNoticeTitleId, 3, 0),
         routNotice(kRoutFledId, kWarningTitleId, 2, 0)},
        half);
    const auto modals = drainTitledModals(h, s);
    REQUIRE(modals.size() == 5);
    CHECK(modals[0].second == s.turnModalMessage());  // the handover first
    CHECK(modals[0].first.empty());
    CHECK(modals[1] == std::pair<std::string, std::string>{"NOTICE", kRoutedMoveRefusal});
    CHECK(modals[2] == std::pair<std::string, std::string>{"NOTICE", kRoutEarlyDeleteText});
    CHECK(modals[3] == std::pair<std::string, std::string>{"WARNING", kRoutFledText});
    CHECK(modals[4].first.empty());
    CHECK(modals[4].second.find("has arrived.") != std::string::npos);

    // Shown once: the next half without a sweep notice has the handover alone.
    BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {});
    CHECK(drainTitledModals(h, s).size() == 1);
}

TEST_CASE("Stage 44: End Turn's rally sweep presents a failed rally's flight (camera, Rout voice) and queues its "
          "257 after the handover [RE 00497f60 497fb9; 00497760 497d68; 45c3f3; 004b7660]",
          "[stage44][stage53]") {
    // UNITTYPE's MP column (5): the executor's own flood budget (0045d5d0(-1), UNITTYPE full MP) reads it.
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);  // dismiss opening modal (turn 1, side 0)

    // The Union's unit: routed and failing the rally (stat9 1), on open ground at 2525 with its side's supply
    // hex at 2523. Uniform Grass Flee 3 and flight MP round(5 x 0.6667) = 3: one step, to 2524, next to the
    // target, so the flight raises 257. The Confederate unit stays at 505: the battle goes on.
    BattleModel& m = BattleScreenTestApi::modelForTest(s);
    const int u = *m.state.stateIndexForRoster(1);
    REQUIRE(m.state.units[size_t(u)].side == 1);
    m.state.moveUnit(u, /*toHexId=*/2525);
    MapHex& supply = rules_test::hexRef(m.set.map, 2523);
    supply.list18 = {0, 1};
    m.state.units[size_t(u)].outcomeCode = kOutcomeRouted;
    m.state.units[size_t(u)].stat9 = 1;
    // No HQ partner (0044acf0 returns none when the org one echelon up is the unit's own): the fixture's
    // org chart names no ancestor, and 00408b70's 0 would resolve to org 0, the Confederate one.
    OrgState& org = m.state.orgs[size_t(m.state.units[size_t(u)].orgIdx)];
    org.ancestorIds[0] = org.ancestorIds[1] = org.id;
    REQUIRE(commandingHqUnit(m.state, m.state.units[size_t(u)]) == nullptr);
    const auto scroll = [&] { return std::pair{s.camera()->scrollCol(), s.camera()->scrollRow()}; };
    const auto before = scroll();
    REQUIRE(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRout) == 0);

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));      // end turn -> bulk-resupply modal
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);  // confirm -> finishEndTurn -> the sweep
    REQUIRE_FALSE(s.overlayOpen());
    REQUIRE(m.state.currentSide == 1);
    CHECK(m.state.units[size_t(u)].hexId == 2524);  // the flight moved it (the stop was not its own hex)
    CHECK(m.state.units[size_t(u)].fleeMode == 2);
    CHECK(m.state.units[size_t(u)].fleeTargetHexId == 2523);

    // #261: the handover comes first (4bfea1); the flight's camera and Rout voice wait for its dismissal
    // (00497f60 at 4bfede).
    REQUIRE(s.turnModalOpen());
    CHECK(BattleScreenTestApi::turnModalText(s) == s.turnModalMessage());
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRout) == 0);
    CHECK(scroll() == before);
    pressEnter(s, h.ctx);  // dismiss the handover
    REQUIRE(s.moveAnimating());
    finishWalks(s, h.ctx);

    // Presented: the executor ran, so the Rout voice played once, and the camera sits centred on the
    // from-hex (2524 is in view of it), which presenting a centre on 2525 leaves unchanged.
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRout) == 1);
    const auto after = scroll();
    CHECK(after != before);
    BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{u, RoutExit::kFled, 2525, kNoFleeTarget, 2525}});
    CHECK(scroll() == after);

    // Then the flight's 257.
    const auto modals = drainTitledModals(h, s);
    REQUIRE(modals.size() == 1);
    CHECK(modals[0] == std::pair<std::string, std::string>{"WARNING", kRoutFledText});
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRout) == 1);  // played once
}

TEST_CASE("Stage 44/48: a sweep that empties the new side shows the handover on a human half, then its notice, "
          "then the endgame report (#83, #236) [RE 004bf710 4bfd64..4bfe9c, 4bfede]",
          "[stage44][stage48]") {
    BattleEndResult end;
    end.over = true;
    end.reason = BattleEndReason::kOwnEliminated;

    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal
    BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {routNotice(kRoutNoPathId, kNoticeTitleId, 2, 0)}, {}, end);
    REQUIRE(s.turnModalOpen());
    CHECK_FALSE(s.overlayOpen());
    const auto modals = drainTitledModals(h, s);
    REQUIRE(modals.size() == 2);
    CHECK(modals[0].second == s.turnModalMessage());  // the handover first (4bfe9c)
    CHECK(modals[1] == std::pair<std::string, std::string>{"NOTICE", kRoutedMoveRefusal});  // then 00497f60's
    CHECK_FALSE(s.turnModalOpen());
    CHECK(s.overlayOpen());  // the result screen, after the notice

    // An AI-controlled swept side: no handover (autoplay, 4bfd7a..4bfd8a), and the driver does not answer
    // the notice as a handover and plan a half.
    Harness ha;
    BattleScreen ai(makeTestModel());
    BattleScreenTestApi::setAiSide(ai, 0, true);
    ai.enter(ha.ctx);
    ai.handleEvent(ha.ctx, UiEvent::key(UiKey::Enter));
    const int turn = ai.model().state.turn;
    BattleScreenTestApi::beginHalfAfterSweepForTest(ai, ha.ctx,
        {routNotice(kRoutEarlyDeleteId, kNoticeTitleId, 3, 0), routNotice(kRoutFledId, kWarningTitleId, 2, 1)}, {}, end);
    for (int i = 0; i < 5; ++i) ai.update(ha.ctx, 1.0);
    REQUIRE(ai.turnModalOpen());
    CHECK(BattleScreenTestApi::turnModalTitle(ai) == "WARNING");
    CHECK_FALSE(ai.overlayOpen());
    CHECK(ai.model().state.turn == turn);
    CHECK(ai.model().state.currentSide == 0);
    ai.handleEvent(ha.ctx, UiEvent::key(UiKey::Enter));
    CHECK(ai.overlayOpen());

    // No notice: the handover alone on a human half, then the report.
    Harness h2;
    BattleScreen s2(makeTestModel());
    s2.enter(h2.ctx);
    s2.handleEvent(h2.ctx, UiEvent::key(UiKey::Enter));
    BattleScreenTestApi::beginHalfAfterSweepForTest(s2, h2.ctx, {}, {}, end);
    REQUIRE(s2.turnModalOpen());
    CHECK_FALSE(s2.overlayOpen());
    s2.handleEvent(h2.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s2.overlayOpen());

    // ... and on an AI half the report at once.
    Harness h3;
    BattleScreen s3(makeTestModel());
    BattleScreenTestApi::setAiSide(s3, 0, true);
    s3.enter(h3.ctx);
    s3.handleEvent(h3.ctx, UiEvent::key(UiKey::Enter));
    BattleScreenTestApi::beginHalfAfterSweepForTest(s3, h3.ctx, {}, {}, end);
    CHECK_FALSE(s3.turnModalOpen());
    CHECK(s3.overlayOpen());
}

TEST_CASE("Stage 44: a routed attacker's Rout clip takes the defender hex's terrain (e70) "
          "[RE 497cdc 00403650(unit, [0x519e70], 3); av.md coda]",
          "[stage44]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    ScenarioMap& map = BattleScreenTestApi::modelForTest(s).set.map;
    MapHex* woods = hexAt(map, 102);
    REQUIRE(woods);
    REQUIRE(hexAt(map, 101));
    woods->u2 |= 0x8000;  // the defender's hex is Woods, the attacker's stays Grass
    REQUIRE(videoTerrainBucket(hexAt(map, 101)->u2) == VideoTerrain::kGrass);

    AttackResult r;
    r.ok = true;
    r.attackerHexIdAtStart = 101;
    r.defenderHexIdAtStart = 102;
    r.attackerOutcomeKind = CombatOutcomeKind::kRout;
    r.attackerBreaks = {{-1, CombatOutcomeKind::kRout, -1, false, true}};
    r.defenderBreaks = {{1, CombatOutcomeKind::kRout}};
    const CombatPresentationInput rout = BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r);
    CHECK(rout.attackerOutcome.ownHexTerrain == VideoTerrain::kWoods);
    CHECK(rout.defenderOutcomes.at(0).outcome.ownHexTerrain == VideoTerrain::kWoods);
}

TEST_CASE("The counter-fire clip follows the counter-battery block (48ee06, #11)", "[duel11]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    AttackResult r;
    r.ok = true;
    r.dispatch = CombatDispatch::kRangedMutual;
    r.attackerHexIdAtStart = 101;
    r.defenderHexIdAtStart = 102;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    CHECK(BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r).counterFire.empty());
    // Each gun in firing order, with its own unit's video type and leader fact (#459). Unit 0's and unit 1's
    // types are the attacker's and defender's buckets the same input reports.
    // Give unit 1 a type whose video bucket differs from unit 0's, so each clip's type tells the guns apart.
    BattleUnit& second = BattleScreenTestApi::modelForTest(s).state.units[1];
    for (int type = 0; type < 64; ++type) {
        second.unitTypeIdx = type;
        const auto probe = BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r);
        if (probe.defenderUnitType >= 0 && probe.defenderUnitType != probe.attackerUnitType) break;
    }
    r.counterBatteryShots = {{.gunIdx = 1, .attackerLeaderKilled = false}, {.gunIdx = 0, .attackerLeaderKilled = true}};
    const auto in = BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r);
    REQUIRE(in.defenderUnitType != in.attackerUnitType);
    REQUIRE(in.counterFire.size() == 2);
    CHECK(in.counterFire[0].unitType == in.defenderUnitType);
    CHECK_FALSE(in.counterFire[0].attackerLeaderKilled);
    CHECK(in.counterFire[1].unitType == in.attackerUnitType);
    CHECK(in.counterFire[1].attackerLeaderKilled);
}

TEST_CASE("A counter-battery Yes shows the gun's fire and impact after the attacker's (490e57..4911c7, #308)",
          "[duel308]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    AttackResult r;
    r.ok = true;
    r.dispatch = CombatDispatch::kRangedMutual;
    r.attackerIdx = 0;
    r.attackerHexIdAtStart = 101;
    r.defenderHexIdAtStart = 102;
    for (const bool fired : {false, true}) {
        CAPTURE(fired);
        r.counterBatteryShots.clear();
        if (fired) r.counterBatteryShots.push_back({.gunIdx = 1});
        const int attacks = BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kAttack);
        const int impacts = BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact);
        s.presentAttackResult(h.ctx, r);
        auto shot = BattleScreenTestApi::rangedShot(s);
        REQUIRE(shot);
        CHECK(shot->from == 101);
        CHECK(shot->target == 102);
        CHECK_FALSE(shot->counterFire);
        s.update(h.ctx, .300);
        s.update(h.ctx, .300);
        shot = BattleScreenTestApi::rangedShot(s);
        if (fired) {
            // The gun's muzzle on the final hex, the burst on the attacker's hex [0x4f9ed4], both voices the
            // attacker's ([0x5e1730]) with their 300 ms waits (49100a, 4911c7).
            REQUIRE(shot);
            CHECK(shot->unitIdx == 0);
            CHECK(shot->from == 102);
            CHECK(shot->target == 101);
            CHECK(shot->counterFire);
            CHECK_FALSE(shot->impact);
            CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kAttack) == attacks + 2);
            CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == impacts + 1);
            s.update(h.ctx, .300);
            REQUIRE(BattleScreenTestApi::rangedShot(s));
            CHECK(BattleScreenTestApi::rangedShot(s)->impact);
            CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == impacts + 2);
            s.update(h.ctx, .300);
        }
        CHECK_FALSE(s.shellAnimating());
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kAttack) == attacks + (fired ? 2 : 1));
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == impacts + (fired ? 2 : 1));
        pressEnter(s, h.ctx);
    }
    // A scattered indirect shot: the answering gun stands on the final hex, not the aimed one.
    r.indirect = IndirectShot{.aimedHexId = 102, .hit = false, .finalHexId = 103};
    s.presentAttackResult(h.ctx, r);
    REQUIRE(BattleScreenTestApi::rangedShot(s));
    CHECK(BattleScreenTestApi::rangedShot(s)->target == 103);
    s.update(h.ctx, .300);
    s.update(h.ctx, .300);
    const auto counter = BattleScreenTestApi::rangedShot(s);
    REQUIRE(counter);
    CHECK(counter->counterFire);
    CHECK(counter->from == 103);
    CHECK(counter->target == 101);
}

TEST_CASE("Stage 52 #279: a defender's Retreat clip takes the terrain of the hex it broke on, an attacker's the "
          "hex 00498990 placed it on [RE 498f58..498f61 00403650(unit, [0x519e70], 2); 498b38 00403650(A, edi, 2)]",
          "[stage52]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    ScenarioMap& map = BattleScreenTestApi::modelForTest(s).set.map;
    MapHex* woods = hexAt(map, 102);
    REQUIRE(woods);
    REQUIRE(hexAt(map, 101));
    REQUIRE(hexAt(map, 103));
    woods->u2 |= 0x8000;  // the defender's start hex is Woods; 101 and 103 stay Grass
    REQUIRE(videoTerrainBucket(hexAt(map, 101)->u2) == VideoTerrain::kGrass);
    REQUIRE(videoTerrainBucket(hexAt(map, 103)->u2) == VideoTerrain::kGrass);

    AttackResult r;
    r.ok = true;
    r.attackerHexIdAtStart = 101;
    r.defenderHexIdAtStart = 102;
    r.defenderBreaks = {{1, CombatOutcomeKind::kRetreat}};
    r.defenderBreaks.front().retreatHexId = 103;  // the search found an open hex behind it
    CHECK(BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r).defenderOutcomes.at(0).outcome.retreatHexTerrain ==
          VideoTerrain::kWoods);

    // The attacker's clip is not symmetric: it reads the hex it was placed on, not its start hex.
    r.defenderBreaks.clear();
    r.attackerOutcomeKind = CombatOutcomeKind::kRetreat;
    r.attackerRetreatHexId = 102;
    r.attackerBreaks = {{-1, CombatOutcomeKind::kRetreat, 102}};
    CHECK(BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r).attackerOutcome.retreatHexTerrain ==
          VideoTerrain::kWoods);
}

TEST_CASE("A secondary defender uses its own video type and flight exit", "[stack328]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    auto& units = BattleScreenTestApi::modelForTest(s).state.units;
    auto second = units.at(1);
    second.unitTypeIdx = 2;  // 9003, artillery
    units.push_back(second);
    AttackResult r;
    r.ok = true;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.defenderBreaks = {{2, CombatOutcomeKind::kRout, 103, false, true}};
    r.routFlights = {{2, RoutExit::kFled, 103, 104, 104}};
    const auto input = [&] { return BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r); };
    const auto in = input();
    REQUIRE(in.defenderOutcomes.size() == 1);
    const auto& outcome = in.defenderOutcomes.front();
    CHECK(outcome.unitType == int(VideoUnitType::kArtyHvyArty));
    CHECK(outcome.side == VideoSide::kUnion);
    CHECK(outcome.retreatBeforeRout);
    CHECK(outcome.outcome.kind == CombatOutcomeKind::kRout);
    // The same slot can break again after an unflagged exchange-1 rout.
    r.defenderBreaks.push_back({2, CombatOutcomeKind::kRout, 105});
    r.routFlights.push_back({2, RoutExit::kEarlyDelete, 105});
    const auto twice = input();
    REQUIRE(twice.defenderOutcomes.size() == 2);
    CHECK(twice.defenderOutcomes[0].outcome.kind == CombatOutcomeKind::kRout);
    CHECK(twice.defenderOutcomes[1].outcome.kind == CombatOutcomeKind::kNone);
    CHECK(twice.defenderOutcomes[1].retreatBeforeRout);

    r.defenderBreaks = {{2, CombatOutcomeKind::kSurrenderDestroy, -1, true}};
    r.routFlights.clear();
    r.attackerHexIdAtStart = 101;
    r.defenderHexIdAtStart = 102;
    s.presentAttackResult(h.ctx, r);
    const auto seen = drainTitledModals(h, s);
    REQUIRE(seen.size() == 2);
    CHECK(seen.front().second == kTrappedSurrenderedText);
}

TEST_CASE("Stage 44: the Rout clip is queued only for a role whose rout took the flight exit inside the attack "
          "[RE 497cdc; pins-rout-body.md §4 step 2, §5]",
          "[stage44]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    REQUIRE(s.model().state.units.size() >= 2);
    AttackResult r;
    r.ok = true;
    r.attackerIdx = 0;
    r.defenderIdx = 1;
    r.attackerOutcomeKind = CombatOutcomeKind::kRout;
    r.attackerBreaks = {{0, CombatOutcomeKind::kRout}};
    r.defenderBreaks = {{1, CombatOutcomeKind::kRout}};
    const auto kinds = [&](const AttackResult& a) {
        const CombatPresentationInput in = BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, a);
        return std::pair{in.attackerOutcome.kind, in.defenderOutcomes.at(0).outcome.kind};
    };
    // No flight recorded: neither role queues the clip.
    CHECK(kinds(r) == std::pair{CombatOutcomeKind::kNone, CombatOutcomeKind::kNone});
    const auto retreatFirst = [&] {
        return BattleScreenTestApi::combatPresentationInputForTest(s, h.ctx, r).defenderOutcomes.at(0).retreatBeforeRout;
    };
    CHECK_FALSE(retreatFirst());
    r.defenderBreaks.front().retreatHexId = 103;
    // The defender fled, the attacker was deleted early: only the defender's clip.
    r.defenderBreaks.front().fled = true;
    r.routFlights = {RoutFlight{1, RoutExit::kFled, 102, 104, 104}, RoutFlight{0, RoutExit::kEarlyDelete, 101}};
    CHECK(kinds(r) == std::pair{CombatOutcomeKind::kNone, CombatOutcomeKind::kRout});
    CHECK(retreatFirst());
    r.defenderBreaks.front().fled = false;
    r.routFlights = {RoutFlight{1, RoutExit::kEarlyDelete, 103}};
    CHECK(retreatFirst());
    CHECK(kinds(r).second == CombatOutcomeKind::kNone);
    // A flight whose stop hex is its own still queued the clip (497cdc precedes 00498000). Each slot reads its
    // own entry's exit (SlotBreak::fled), not any flight of the unit's.
    r.routFlights = {RoutFlight{0, RoutExit::kFled, 101, 101, 101}};
    CHECK(kinds(r).first == CombatOutcomeKind::kNone);
    r.attackerBreaks.front().fled = true;
    CHECK(kinds(r) == std::pair{CombatOutcomeKind::kRout, CombatOutcomeKind::kNone});
    // Other outcome kinds are left alone.
    r.routFlights.clear();
    r.defenderBreaks = {{1, CombatOutcomeKind::kRetreat}};
    CHECK(kinds(r).second == CombatOutcomeKind::kRetreat);
    CHECK_FALSE(retreatFirst());
}

TEST_CASE("Stage 44: a flight centres the camera on the unit, and plays the rout voice and follows the unit "
          "only when the executor ran; removals present nothing [RE 497d45..497d68, 45c3f3, 004b7660]",
          "[stage44]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const auto scroll = [&] { return std::pair{s.camera()->scrollCol(), s.camera()->scrollRow()}; };
    const auto voices = [&] { return BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRout); };
    const int far = 2828, start = 505;

    // The reference scrolls: centring on `start`, and on `far`.
    BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{0, RoutExit::kFled, far, kNoFleeTarget, far}});
    const auto onFar = scroll();
    BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{0, RoutExit::kFled, start, kNoFleeTarget, start}});
    const auto onStart = scroll();
    REQUIRE(onStart != onFar);
    CHECK(voices() == 0);  // no stop hex: 0045c1e0 never ran

    // Removals: no camera, no voice.
    BattleScreenTestApi::presentRoutFlightsForTest(
        s, h.ctx, {RoutFlight{0, RoutExit::kEarlyDelete, far}, RoutFlight{0, RoutExit::kNoPathRemoval, far}});
    CHECK(scroll() == onStart);
    CHECK(voices() == 0);

    // A stop hex equal to the unit's own: the camera moves, the executor does not run.
    BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{0, RoutExit::kFled, far, far, far}});
    CHECK(scroll() == onFar);
    CHECK(voices() == 0);

    // The executor ran: the voice once, and the camera follows a walk that leaves the view.
    BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{0, RoutExit::kFled, start, far, far, {far}}});
    CHECK(voices() == 1);
    REQUIRE(s.moveAnimating());
    finishWalks(s, h.ctx);
    CHECK(scroll() == onFar);
    // ... and stays put for a walk that ends inside it.
    BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{0, RoutExit::kFled, start, 506, 506, {506}}});
    CHECK(voices() == 2);
    finishWalks(s, h.ctx);
    CHECK(scroll() == onStart);

    // The attack path presents its flights too.
    AttackResult r;
    r.ok = true;
    r.defenderCasualties = 1;
    r.routFlights = {RoutFlight{1, RoutExit::kFled, start, 506, 507, {507}}};
    s.presentAttackResult(h.ctx, r);
    CHECK(voices() == 3);
    drainAllModals(h, s);

    // #235: 00498be0's retreat move is 0045c1e0 with fleeing_unit 1 (44d785): the Rout voice (45c3e0..45c3f3)
    // for each defender it moved, a routed one again for its flight.
    AttackResult moved;
    moved.ok = true;
    moved.defenderCasualties = 1;
    moved.retreatMoves = {RetreatMove{1, {506}}};
    s.presentAttackResult(h.ctx, moved);
    CHECK(voices() == 4);
    drainAllModals(h, s);
    moved.routFlights = {RoutFlight{1, RoutExit::kFled, start, 506, 507, {507}}};
    s.presentAttackResult(h.ctx, moved);
    CHECK(voices() == 5);
    finishWalks(s, h.ctx);
    CHECK(voices() == 6);
}

TEST_CASE("#262: an M order's walk voice loops for the walk and stops when the walk ends, or at Undo "
          "[RE 45c3e8..45c3f3, 004af080 at 45cb64]",
          "[stage53]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    const auto stops = [&] { return BattleScreenTestApi::devWalkVoiceStopCount(s); };
    const int before = stops();

    REQUIRE(s.devIssueMove(5, 7).ok);  // 505 -> 507: two steps
    REQUIRE(s.moveAnimating());
    // Movement (action 0), looped (loop count 0) and bounded at the walk's two steps.
    const auto voice = BattleScreenTestApi::devLastWalkVoice(s);
    REQUIRE(voice);
    CHECK(voice->first == "Inf_Mv_N.wav");
    CHECK(voice->second == 2 * kMoveStepSeconds);
    s.update(h.ctx, kMoveStepSeconds * 1.01);  // the first step: still walking
    CHECK(s.moveAnimating());
    CHECK(stops() == before);
    s.update(h.ctx, kMoveStepSeconds * 1.01);  // the last step: the walk and its voice end together
    CHECK_FALSE(s.moveAnimating());
    CHECK(stops() == before + 1);
    s.update(h.ctx, kMoveStepSeconds);
    CHECK(stops() == before + 1);  // once


    // Undo mid-walk ends the walk, and its voice with it.
    REQUIRE(s.devIssueMove(5, 8).ok);
    REQUIRE(s.moveAnimating());
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
    CHECK_FALSE(s.moveAnimating());
    CHECK(stops() == before + 2);

    // A move issued while a walk is still in flight ends that walk's voice before starting its own.
    REQUIRE(s.devIssueMove(5, 8).ok);
    REQUIRE(s.moveAnimating());
    REQUIRE(s.devIssueMove(5, 9).ok);
    CHECK(stops() == before + 3);
    s.update(h.ctx, 10 * kMoveStepSeconds);
    CHECK(stops() == before + 4);
}

TEST_CASE("#262: a retreat move's and a flight's Rout voice is bounded at their stepped hexes "
          "[RE 45c3e8..45c3f3, 004af080 at 45cb64]",
          "[stage53]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    AttackResult r;
    r.ok = true;
    r.defenderCasualties = 1;
    r.retreatMoves = {RetreatMove{1, {1009, 1008, 1007}}};
    s.presentAttackResult(h.ctx, r);
    auto voice = BattleScreenTestApi::devLastWalkVoice(s);
    REQUIRE(voice);
    CHECK(voice->first == "Inf_Rt.wav");
    CHECK(voice->second == 3 * kMoveStepSeconds);
    drainAllModals(h, s);

    BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{0, RoutExit::kFled, 505, 507, 507, {506, 507}}});
    voice = BattleScreenTestApi::devLastWalkVoice(s);
    REQUIRE(voice);
    CHECK(voice->second == 2 * kMoveStepSeconds);
    finishWalks(s, h.ctx);

    // A flight that ran the executor but stepped into no hex: 45cb64's stop only, no voice.
    const int plays = BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRout);
    const int stops = BattleScreenTestApi::devWalkVoiceStopCount(s);
    BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{0, RoutExit::kFled, 505, 507, 505}});
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRout) == plays);
    CHECK(BattleScreenTestApi::devWalkVoiceStopCount(s) == stops + 1);
}

TEST_CASE("#260: a retreat move re-centres on each stepped hex that leaves the view, with no centre before "
          "the walk [RE 45c68b..45c6c7, 45c829..45c865, 0044d710]",
          "[stage53]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const auto scroll = [&] { return std::pair{s.camera()->scrollCol(), s.camera()->scrollRow()}; };
    const int far = 1818, nearFar = 1717, start = 505;
    const auto centreOn = [&](int hex) {  // a flight with no stop hex only centres (497d3d)
        BattleScreenTestApi::presentRoutFlightsForTest(s, h.ctx, {RoutFlight{0, RoutExit::kFled, hex, kNoFleeTarget, hex}});
        return scroll();
    };
    const auto onFar = centreOn(far);
    const auto onNearFar = centreOn(nearFar);
    REQUIRE(onNearFar != onFar);
    const auto onStart = centreOn(start);
    REQUIRE(onStart != onFar);

    const auto retreat = [&](std::vector<int> hexes) {
        AttackResult r;
        r.ok = true;
        r.defenderCasualties = 1;
        r.retreatMoves = {RetreatMove{1, std::move(hexes)}};
        s.presentAttackResult(h.ctx, r);
        drainAllModals(h, s);
        return scroll();
    };
    // A walk that stays inside the view: no centre (0044d710 has none of its own before the walk).
    CHECK(retreat({506}) == onStart);
    // Each step is tested in turn: `far` leaves the view and is centred on; `nearFar` is then inside it.
    // An end-hex-only follow would have centred on `nearFar`.
    centreOn(start);
    CHECK(retreat({506, far, nearFar}) == onFar);
    // A flight follows its stepped hexes the same way (the step arms have no fleeing gate).
    centreOn(start);
    BattleScreenTestApi::presentRoutFlightsForTest(
        s, h.ctx, {RoutFlight{0, RoutExit::kFled, start, nearFar, nearFar, {506, far, nearFar}}});
    finishWalks(s, h.ctx);
    CHECK(scroll() == onFar);
}

TEST_CASE("Stage 8 W1-D [RE MUSIC.TXT + av.md]: battleMusicList queues the FULL tune list for "
         "each arm audio_PlayMusicId's (004aff50) sentinel-0x13 remap would choose") {
    // Night overrides both sides for every OTHER music-mode pref
    // (state_ChangePhase dispatches id 14 for a night turn, bypassing the
    // scroll-tune remap entirely) -- but NOT MusicMode::None, checked below.
    CHECK(BattleScreen::battleMusicList(/*night=*/true, /*side=*/0, MusicMode::Historical) ==
          std::vector<std::string>{"NIGHT.WAV"});
    CHECK(BattleScreen::battleMusicList(/*night=*/true, /*side=*/1, MusicMode::Random) ==
          std::vector<std::string>{"NIGHT.WAV"});

    // Historical (id 15/16): the Union/Rebel scroll by side (the caller passes
    // campaignSideFlag(), #159), ALL 6 tunes each.
    CHECK(BattleScreen::battleMusicList(false, /*side=*/1, MusicMode::Historical) ==
          std::vector<std::string>{"BATLHYMN.WAV", "SILENCE.WAV", "BATLCRY.WAV", "SILENCE.WAV",
                                    "JOHNY.WAV", "SILENCE.WAV"});
    CHECK(BattleScreen::battleMusicList(false, /*side=*/0, MusicMode::Historical) ==
          std::vector<std::string>{"DIXIE.WAV", "SILENCE.WAV", "BONN.WAV", "SILENCE.WAV",
                                    "TRAMP.WAV", "SILENCE.WAV"});

    // Alternate (id 17) and Random (id 18) key on the Options "Music" pref
    // alone (MusicMode, already ported from DAT_005f3e02) -- NOT on side or
    // game type, so both arms are reachable regardless of side.
    CHECK(BattleScreen::battleMusicList(false, 0, MusicMode::Alternate) ==
          std::vector<std::string>{"JOHNYALT.WAV", "SILENCE.WAV", "BATCYALT.WAV", "SILENCE.WAV",
                                    "TRAMPALT.WAV", "SILENCE.WAV", "BONIEALT.WAV", "SILENCE.WAV",
                                    "DIXIEALT.WAV", "SILENCE.WAV"});
    CHECK(BattleScreen::battleMusicList(false, 1, MusicMode::Random) ==
          std::vector<std::string>{"BATLCRY.WAV", "SILENCE.WAV", "BONN.WAV", "SILENCE.WAV",
                                    "TRAMP.WAV", "SILENCE.WAV", "JOHNYALT.WAV", "SILENCE.WAV",
                                    "BATCYALT.WAV", "SILENCE.WAV", "BATLHYMN.WAV", "SILENCE.WAV",
                                    "JOHNY.WAV", "SILENCE.WAV", "DIXIE.WAV", "SILENCE.WAV",
                                    "TRAMPALT.WAV", "SILENCE.WAV", "BONIEALT.WAV", "SILENCE.WAV",
                                    "DIXIEALT.WAV", "SILENCE.WAV"});

    // [RE 004b0060] MusicMode::None means TOTAL SILENCE -- an empty list --
    // night included, per audio_PlayMusicFile's own DAT_005f3e02=='\0' gate
    // (returns before streaming anything, unconditionally, for every call
    // through the id-14/sentinel-0x13 family alike). NOT a fallback to
    // Historical (this test's own fix-round mutation target: a regression
    // back to that WRONG first-pass behavior must fail here).
    CHECK(BattleScreen::battleMusicList(false, 1, MusicMode::None).empty());
    CHECK(BattleScreen::battleMusicList(false, 0, MusicMode::None).empty());
    CHECK(BattleScreen::battleMusicList(/*night=*/true, 1, MusicMode::None).empty());
}

// #159: the Historical day remap keys on g_CurrentPlayer in hotseat and g_CampaignSideFlag otherwise (004aff50),
// and the music pump re-asks the id at every tune's end (004afef0), so a half start in the same period hands the
// next tune to the new current player's family without cutting the one playing (pins-s48-shell.md §3).
TEST_CASE("#159: the day tunes follow the current player in hotseat, the human's side vs the AI", "[stage48]") {
    const auto rebel = BattleScreen::battleMusicList(false, 0, MusicMode::Historical);
    const auto unionList = BattleScreen::battleMusicList(false, 1, MusicMode::Historical);
    TempDir dir("s48_music");
    for (const bool vsAi : {false, true}) {
        INFO((vsAi ? "vs the AI" : "hotseat"));
        Harness h;
        BattleModel m = makeTestModel(/*side=*/0);
        if (vsAi) m.state.aiControlled[1] = true;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        pressEnter(s, h.ctx);  // the opening handover
        MusicPlayer music(dir / "no-such-music-subdir");     // a playList() here would disable it
        music.seedPlaybackStateForTest("BONN.WAV", rebel, /*playlistIndex=*/2, /*cursorBytes=*/99);
        h.ctx.music = &music;
        REQUIRE_FALSE(BattleScreenTestApi::modelForTest(s).night);
        s.handleEvent(h.ctx, UiEvent::ctrl('T'));          // end turn -> bulk resupply
        pressEnter(s, h.ctx);  // -> finishEndTurn: the Union's half, still day
        REQUIRE(s.model().state.currentSide == 1);
        REQUIRE_FALSE(s.model().night);
        CHECK(music.enabled());
        CHECK(music.playlist() == (vsAi ? rebel : unionList));
        CHECK(music.playing() == "BONN.WAV");
        CHECK(music.playlistIndexForTest() == 2u);
    }

    // Entering on the Union's half in hotseat starts the Union family (the list already playing stays).
    Harness h;
    BattleModel m = makeTestModel(/*side=*/0);
    m.state.currentSide = 1;
    MusicPlayer music(dir / "no-such-music-subdir");
    music.seedPlaybackStateForTest("JOHNY.WAV", unionList, 4, 0);
    h.ctx.music = &music;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    CHECK(music.enabled());
    CHECK(music.playlist() == unionList);
}

TEST_CASE("Stage 8 W1-D: enter() actually calls ctx.music->playList(), not just play()") {
    // Most enter() tests leave ctx.music null (battle_screen.cpp only calls
    // it once every risky load succeeds, and this screen's own missing-PICS
    // test above notes that a real MusicPlayer can't distinguish "never
    // called" from "called but no SDL device" via playing() alone once a
    // file EXISTS and only the device open fails). This test sidesteps that:
    // it points MusicPlayer at a directory with NO music files at all, so
    // every playList() entry fails at file load -- guaranteed, deterministic,
    // and reached before any audio device (no SDL_INIT_AUDIO dependency).
    // That failure IS distinguishing here: if enter() never touched
    // ctx.music, it stays enabled(); if enter() called playList() (even with
    // a list that's entirely unplayable in this fixture), every entry
    // exhausts and it self-disables -- proof the call site fired.
    Harness h;
    Prefs prefs;
    prefs.music = MusicMode::Historical;
    h.ctx.prefs = &prefs;
    MusicPlayer music(h.dir.path() / "no-such-music-subdir");
    h.ctx.music = &music;

    BattleScreen s(makeTestModel(/*side=*/1));
    REQUIRE(music.enabled());
    s.enter(h.ctx);
    CHECK_FALSE(music.enabled());
    CHECK(music.playlist().empty());  // self-disable clears it, same as play()'s own contract
}

TEST_CASE("Stage 8 W1-D fix round: enter() calls stop(), not playList(), for MusicMode::None") {
    // Distinguishes "battleMusicList returned empty and enter() called
    // stop()" from "enter() called playList() anyway" WITHOUT needing an
    // SDL device: this fixture's MusicPlayer points at a directory with no
    // music files at all, so if the call site mistakenly called playList()
    // with a non-empty list, every entry would fail at file load and
    // self-disable it (exactly like the Historical-mode wiring test right
    // above). stop() does neither -- the player stays enabled(), just
    // silent -- so this is a real, observable pass/fail on the fix.
    Harness h;
    Prefs prefs;
    prefs.music = MusicMode::None;
    h.ctx.prefs = &prefs;
    MusicPlayer music(h.dir.path() / "no-such-music-subdir");
    h.ctx.music = &music;

    BattleScreen s(makeTestModel(/*side=*/1));
    REQUIRE(music.enabled());
    s.enter(h.ctx);
    CHECK(music.enabled());  // stop(), not a failed playList() -- nothing to disable it
    CHECK(music.playing().empty());
    CHECK(music.playlist().empty());
}

TEST_CASE("Stage 39 B2: a battle end plays no movie before the result screen (pins-flow headline 2: "
         "00458ec0 is reached only from the dead 00458d30)") {
    Harness h;
    BattleModel m = makeTestModel();
    m.state.vpAccrued = {5, 1};  // Confederate 5/1 = 5.0 > the tier-1 threshold (4.0) -> kVictory
    BattleScreen s(std::move(m));

    std::vector<std::string> played;
    h.ctx.playClip = [&](const std::string& name) { played.push_back(name); };
    s.enter(h.ctx);
    s.devOpenEndgameReport(h.ctx);

    CHECK(played.empty());
    CHECK(s.overlayOpen());  // the result screen opens directly
}

TEST_CASE("corpus: Stage 50 #183: over the battle, the result screen's cursor survives mouse moves (the overlay "
          "takes every event before the battle's hover cursor)",
          "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    Harness h;
    h.ctx.cursor = SpriteCursor::load(GameDataPaths{root}.picsDir());
    BattleModel m = makeTestModel();
    m.state.vpAccrued = {5, 1};  // a Confederate victory for the side-0 human -> rebwin, cursor 0x19
    m.state.aiControlled[1] = true;  // vs the computer: the flag is the picked side (#259)
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.devOpenEndgameReport(h.ctx);
    REQUIRE(s.overlayOpen());
    const int sabre = SpriteCursor::frameForCursorId(0x19);
    CHECK(h.ctx.cursor->shape() == sabre);
    s.handleEvent(h.ctx, UiEvent::mouseMove(50, 200));   // the open map: the battle's sword
    s.handleEvent(h.ctx, UiEvent::mouseMove(10, 400));   // the bottom bar: the battle's hand
    CHECK(h.ctx.cursor->shape() == sabre);
    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));  // stage 2
    s.handleEvent(h.ctx, UiEvent::mouseMove(50, 200));
    CHECK(h.ctx.cursor->shape() == sabre);
}

TEST_CASE("Stage 6 Task 8: left-click on a reachable empty hex moves the selected unit, "
         "spends MP, enables undo, and shrinks the shading",
         "[battle_screen]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].hexId == 505);  // col5,row5
    REQUIRE(s.model().state.units[0].mp == 5);
    REQUIRE(s.undoEmpty());

    // (5,5) -> (5,6): one hex south, uniform move cost 1 (kTerrFxText).
    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    CHECK(s.model().state.units[0].hexId == 506);
    CHECK(s.model().state.units[0].mp == 4);
    CHECK_FALSE(s.undoEmpty());
    CHECK(s.moveAnimating());  // the camera-pan animation started
}

TEST_CASE("Stage 6 Task 8: the undo button reverts the most recent move and greys itself out",
         "[battle_screen]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);

    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));
    REQUIRE(s.model().state.units[0].hexId == 506);
    REQUIRE_FALSE(s.undoEmpty());
    REQUIRE(s.hud().messageText() == "");  // sanity: no stale hint before the click below

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));

    CHECK(s.model().state.units[0].hexId == 505);
    CHECK(s.model().state.units[0].mp == 5);
    CHECK(s.undoEmpty());
}

TEST_CASE("Stage 6 Task 8: left-click on an unreachable hex sets a message-strip rejection, "
         "does not move the unit",
         "[battle_screen]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);

    // (5,5) with mp=5, uniform cost 1/hex: (5,11) is 6 hex-steps south --
    // out of MP budget on this uniform map (each south step is (col,row+1)
    // regardless of column parity).
    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 11);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));

    CHECK(s.model().state.units[0].hexId == 505);  // never moved
    CHECK(s.model().state.units[0].mp == 5);        // MP unspent
    CHECK(s.undoEmpty());
    CHECK_FALSE(s.hud().messageText().empty());  // a rejection hint was set
}

TEST_CASE("Task 12: message strip shows battlefield.md's verbatim map-hover hints") {
    Harness h;
    BattleScreen s(makeStackedTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // auto-selects unit 0 (Confederate)
    REQUIRE(*s.model().selectedUnit == 0);

    // Friendly unit selected, hovering open ground.
    s.handleEvent(h.ctx, hoverHex(*s.camera(), 6, 5));
    CHECK(s.hud().messageText() == "LC - Move selected unit to this location");

    // Hovering an enemy unit.
    s.handleEvent(h.ctx, hoverHex(*s.camera(), 10, 10));
    CHECK(s.hud().messageText() == "LC Attack unit, RC Select unit");

    // Hovering the friendly stacked hex.
    s.handleEvent(h.ctx, hoverHex(*s.camera(), 5, 5));
    CHECK(s.hud().messageText() == "LC for Data, RC Select stacked unit");
}

TEST_CASE("Task 12: right-click over HUD chrome does not hit-test the map underneath it") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);

    // Inside BattleHud::bottomBarRect() — whatever hex geometrically sits
    // "under" this pixel must be ignored; the HUD owns this point.
    s.handleEvent(h.ctx, UiEvent::mouseDown(10, 400, /*right=*/true));
    CHECK(*s.model().selectedUnit == 0);

    // Inside the floating minimap rect (also drawn over the map). The window
    // now defaults to the lower-right corner, so this point sits inside it for
    // the 30x30 test map (minimap {548,253,92,102}).
    s.handleEvent(h.ctx, UiEvent::mouseDown(600, 300, /*right=*/true));
    CHECK(*s.model().selectedUnit == 0);
}

TEST_CASE("Stage 6 Task 7: picking Union at select no longer changes which side opens -- "
         "Confederate always goes first, per orders.md's currentSide==0 pin") {
    // Pre-Task-7, this test asserted the OPPOSITE (a real bug the plan's own
    // "Stage 5 leftovers" list flagged: "turn modal always shows playerSide
    // (must become current side)"): the opening modal/auto-select used to
    // read model.playerSide directly, so picking Union would wrongly show
    // "Union Commander..." and select the Union unit on turn 1, even though
    // Confederate is always the first side to act
    // (buildBattleState's own currentSide==0 default; orders.md §5a).
    Harness h;
    BattleScreen s(makeTestModel(/*side=*/1));  // human picked Union
    s.enter(h.ctx);

    CHECK(s.turnModalMessage() == "Confederate Commander: Prepare to issue orders.\nTurn 1 out of 2");
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(*s.model().selectedUnit == 0);  // the Confederate unit, index 0 -- not playerSide's pick
}

// --- Stage 6 Task 7: turn machinery wiring --------------------------------

TEST_CASE("Task 7: Cmd/Ctrl-T ends the half -- modal, auto-select, and HUD strip all follow currentSide") {
    Harness h;
    BattleScreen s(makeTestModel(/*side=*/0));
    s.enter(h.ctx);
    pressEnter(s, h.ctx);  // dismiss turn-1's Confederate modal
    REQUIRE(*s.model().selectedUnit == 0);
    CHECK(s.hud().currentSide() == 0);

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // the accelerator itself
    // Stage 6 Task 8.5: end-turn opens the bulk-resupply modal FIRST
    // (gameplay.md §6) -- confirm it (Full, the default) the same way a
    // real player's Enter/OK would, before endHalf() itself runs.
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);
    REQUIRE(s.turnModalOpen());
    CHECK(s.turnModalMessage() == "Union Commander: Prepare to issue orders.\nTurn 1 out of 2");
    CHECK(s.hud().currentSide() == 1);  // strip re-mirrors immediately, before dismiss

    pressEnter(s, h.ctx);  // dismiss the Union modal
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(*s.model().selectedUnit == 1);  // auto-selects the Union unit
}

TEST_CASE("Task 7: the End This Turn button click ends the half the same way the accelerator does") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kEndTurnButtonIndex));
    REQUIRE(s.resupplyModalOpen());  // Stage 6 Task 8.5: bulk-resupply modal first
    pressEnter(s, h.ctx);
    REQUIRE(s.turnModalOpen());
    CHECK(s.turnModalMessage() == "Union Commander: Prepare to issue orders.\nTurn 1 out of 2");
}

TEST_CASE("Task 7: a right-click on the end-turn button does nothing (only left-click fires it)") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));

    const Rect btn = BattleHud::buttonRect(BattleHud::kEndTurnButtonIndex, /*side=*/0);
    s.handleEvent(h.ctx, UiEvent::mouseDown(btn.x + btn.w / 2, btn.y + btn.h / 2, /*right=*/true));
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("Task 7: the turn counter advances once per FULL turn (both halves), not per half") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    CHECK(s.turnModalMessage() == "Confederate Commander: Prepare to issue orders.\nTurn 1 out of 2");

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // Confederate ends -> Union begins
    pressEnter(s, h.ctx);  // confirm the bulk-resupply modal (Full, default)
    CHECK(s.turnModalMessage() == "Union Commander: Prepare to issue orders.\nTurn 1 out of 2");
    pressEnter(s, h.ctx);

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // Union ends -> Confederate begins, turn++
    pressEnter(s, h.ctx);  // confirm the bulk-resupply modal
    CHECK(s.turnModalMessage() == "Confederate Commander: Prepare to issue orders.\nTurn 2 out of 2");
}

TEST_CASE("Task 7: a due reinforcement arrives with a combined modal chained after the turn-start one") {
    Harness h;
    ScenarioSet set = makeBareMap();

    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.name = "Union Reserve Corps";
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confed;
    confed.id = 1;
    confed.side = 0;
    confed.hexId = 505;  // col 5, row 5
    confed.arrivalTurn = 0;
    confed.movePoints = 5;
    confed.unitTypeId = 9001;  // "Infantry"
    confed.orgNodeId = confedOrg.id;
    confed.men = 100;  // living -- else checkBattleEnd ends the battle first (Task 13)

    UnitRecord reinforcement;
    reinforcement.id = 2;
    reinforcement.name = "Bee's Brigade";
    reinforcement.side = 1;
    reinforcement.hexId = 1010;  // col 10, row 10
    reinforcement.arrivalTurn = 1;
    reinforcement.movePoints = 5;
    reinforcement.unitTypeId = 9002;  // "Cavalry"
    reinforcement.orgNodeId = unionOrg.id;
    reinforcement.men = 100;  // living: a pending reinforcement keeps side 1 in the battle (Task 13)

    set.roster = resolveTestRoster({confed, reinforcement}, {confedOrg, unionOrg});
    BattleModel m = buildFixtureModel(std::move(set));
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    REQUIRE(s.model().state.pendingReinforcements.size() == 1);

    pressEnter(s, h.ctx);  // dismiss turn-1's Confederate modal
    REQUIRE_FALSE(s.turnModalOpen());  // no arrivals due on Confederate's own opening half

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // Confederate ends -> Union begins, turn stays 1
    REQUIRE(s.resupplyModalOpen());  // Stage 6 Task 8.5: bulk-resupply modal first
    pressEnter(s, h.ctx);
    REQUIRE(s.turnModalOpen());
    CHECK(s.turnModalMessage() == "Union Commander: Prepare to issue orders.\nTurn 1 out of 2");

    pressEnter(s, h.ctx);  // dismiss the turn-start modal
    REQUIRE(s.turnModalOpen());                        // the combined arrival modal chains in
    CHECK(s.lastQueuedModalMessage() == "Bee's Brigade (Union Reserve Corps), Cavalry has arrived.");
    CHECK(*s.model().selectedUnit == 0);  // unchanged (still turn-1's Confederate pick) -- auto-select
                                          // for the NEW (Union) side hasn't run yet, still mid-sequence

    pressEnter(s, h.ctx);  // dismiss the arrival modal too
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(s.model().state.pendingReinforcements.empty());
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(*s.model().selectedUnit == 1);  // auto-selects the newly-arrived Union unit
}

TEST_CASE("Task 7 round 3: a reinforcement due at the ENDING side's own half-end shows its "
         "arrival modal BEFORE the handover modal") {
    // orders.md §5c's round-3 REFUTED note: the ending side's own same-half
    // retry pass (004c0070/ui.tsv:404) is genuinely modal-worthy, not
    // silent. A Confederate reinforcement due turn 1 becomes eligible
    // during CONFEDERATE'S OWN ending-side pass -- the very first 'T'
    // press -- so its arrival modal must appear before Union's handover
    // modal, not after.
    Harness h;
    ScenarioSet set = makeBareMap();

    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.name = "Test Confederate Corps";
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confed;
    confed.id = 1;
    confed.side = 0;
    confed.hexId = 505;  // col 5, row 5
    confed.arrivalTurn = 0;
    confed.movePoints = 5;
    confed.unitTypeId = 9001;  // "Infantry"
    confed.orgNodeId = confedOrg.id;
    confed.men = 100;  // living -- else checkBattleEnd ends the battle first (Task 13)

    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 1010;  // col 10, row 10
    unionUnit.arrivalTurn = 0;
    unionUnit.movePoints = 5;
    unionUnit.unitTypeId = 9001;
    unionUnit.orgNodeId = unionOrg.id;
    unionUnit.men = 100;  // living (Task 13)

    UnitRecord reinforcement;
    reinforcement.id = 3;
    reinforcement.name = "Bee's Brigade";
    reinforcement.side = 0;  // Confederate -- the ENDING side on the first 'T' press
    reinforcement.hexId = 606;  // col 6, row 0 -- empty, distinct from the at-start units
    reinforcement.arrivalTurn = 1;
    reinforcement.movePoints = 5;
    reinforcement.unitTypeId = 9002;  // "Cavalry"
    reinforcement.orgNodeId = confedOrg.id;
    reinforcement.men = 100;  // living (Task 13)

    set.roster = resolveTestRoster({confed, unionUnit, reinforcement}, {confedOrg, unionOrg});
    BattleModel m = buildFixtureModel(std::move(set));
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    REQUIRE(s.model().state.pendingReinforcements.size() == 1);

    pressEnter(s, h.ctx);  // dismiss turn-1's Confederate modal
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(*s.model().selectedUnit == 0);  // the at-start Confederate unit

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // Confederate's half ends
    REQUIRE(s.resupplyModalOpen());  // Stage 6 Task 8.5: bulk-resupply modal first
    pressEnter(s, h.ctx);
    // The ARRIVAL modal opens FIRST -- before the "Union Commander..."
    // handover modal -- since it belongs to the side that just finished.
    REQUIRE(s.turnModalOpen());
    CHECK(s.lastQueuedModalMessage() == "Bee's Brigade (Test Confederate Corps), Cavalry has arrived.");
    // The handover text is already cached even though it isn't the
    // CURRENTLY showing modal yet (turnModalMessage()'s own "before AND
    // after dismiss" contract).
    CHECK(s.turnModalMessage() == "Union Commander: Prepare to issue orders.\nTurn 1 out of 2");
    REQUIRE(s.model().state.pendingReinforcements.empty());  // placed already, engine-side

    pressEnter(s, h.ctx);  // dismiss the arrival modal
    REQUIRE(s.turnModalOpen());                        // now the handover modal itself
    CHECK(s.turnModalMessage() == "Union Commander: Prepare to issue orders.\nTurn 1 out of 2");
    CHECK(*s.model().selectedUnit == 0);  // unchanged -- auto-select still hasn't run

    pressEnter(s, h.ctx);  // dismiss the handover modal
    REQUIRE_FALSE(s.turnModalOpen());                  // no Union-side arrivals this half
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(*s.model().selectedUnit == 1);  // auto-selects the Union unit
}

// --- Stage 6 Task 8.5: formation/dig-in/rest button + hotkey wiring ------

TEST_CASE("Task 8.5: the Change Formations button toggles the selected unit's formation") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].formation == 0);

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kFormationButtonIndex));
    CHECK(s.model().state.units[0].formation == 1);
    CHECK_FALSE(s.undoEmpty());  // formation toggle IS undoable (gameplay.md §5)
}

TEST_CASE("Task 8.5: the 'F' hotkey does the same thing as the formation button, case-insensitively") {
    // Two fresh screens (not one screen pressed twice): the fixture's test
    // unit only carries 5 MP and each toggle costs 3 (kTerrFxText's own
    // Form=3), so a real SECOND toggle on the SAME unit legitimately gets
    // rejected for insufficient MP (movement.h's own affordability gate,
    // applyFormationToggle's citation) -- this test is about hotkey
    // dispatch + case-insensitivity, not MP economy, so each case gets its
    // own unit at full MP.
    for (char c : {'F', 'f'}) {
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.model().state.units[0].formation == 0);

        REQUIRE(typeOrderKey(s, h.ctx, c));
        CHECK(s.model().state.units[0].formation == 1);
    }
}

TEST_CASE("Stage 16 T2b: the human formation toggle pays 0045dc00's kind-2 fatigue (health then org, at the "
          "Prefs difficulty), and undo restores the stats") {
    // 0045dc00 is the one formation writer ('F', 44cee0: the human toggle and the attack-time
    // reform alike); 45de0a/45de15 run the kind-2 terrain pair after the MP debit, unconditionally.
    // kTerrFxText: O-Form 3, H-Form 1 -> N 3 and 1, f(3, 65) = 3, f(1, 65) = 1; at Advanced
    // (difficulty 2) the impossible-P leader trick of the rest wiring tests gives no loss.
    for (const bool advanced : {false, true}) {
        CAPTURE(advanced);
        Harness h;
        Prefs prefs;
        prefs.difficulty = Difficulty::Advanced;
        if (advanced) h.ctx.prefs = &prefs;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        if (advanced) {
            BattleState& st = BattleScreenTestApi::modelForTest(s).state;
            st.units[0].stat10 = -1000;
            st.units[0].stat11 = -1000;
        }
        const BattleUnit before = s.model().state.units[0];
        REQUIRE(before.formation == 0);
        REQUIRE(typeOrderKey(s, h.ctx, 'F'));
        REQUIRE(s.model().state.units[0].formation == 1);
        CHECK(s.model().state.units[0].stat7 == (advanced ? before.stat7 : before.stat7 - 3));
        CHECK(s.model().state.units[0].stat8 == (advanced ? before.stat8 : before.stat8 - 1));

        REQUIRE(pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
        CHECK(s.model().state.units[0].formation == 0);
        CHECK(s.model().state.units[0].stat7 == before.stat7);
        CHECK(s.model().state.units[0].stat8 == before.stat8);
    }
}

TEST_CASE("#326: the Dig In button pauses after the voice and before closing a successful order") {
    for (const int supply : {1, 20}) {
        CAPTURE(supply);
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
        BattleScreenTestApi::modelForTest(s).state.units[0].supply = supply;
        const auto& entries = BattleScreenTestApi::unitCycleForTest(s).entries();
        REQUIRE_FALSE(entries.empty());
        REQUIRE(entries[0].unitIdx == 0);
        std::vector<double> holds;
        h.ctx.holdAudio = [&](double seconds) {
            CHECK(s.model().state.units[0].dugIn);
            CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kDigin) == 1);
            CHECK_FALSE(entries[0].done);
            holds.push_back(seconds);
        };
        REQUIRE(pressHudButton(s, h.ctx, BattleHud::kDigInButtonIndex));
        REQUIRE(s.resupplyModalOpen() == (supply == 1));
        if (s.resupplyModalOpen()) {
            CHECK(holds.empty());
            BattleScreenTestApi::devConfirmResupply(s, h.ctx, SupplyTier::kFull);
        }
        CHECK(entries[0].done);
        CHECK_FALSE(s.devIssueDigIn(h.ctx.holdAudio).ok);
        CHECK(holds == std::vector<double>{0.300});
    }
}

TEST_CASE("Task 8.5: the Dig-in button sets dugIn, zeroes MP, and clears undo") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);

    REQUIRE(pressDigIn(s, h.ctx, SupplyTier::kFull));
    CHECK(s.model().state.units[0].dugIn);
    CHECK(s.model().state.units[0].mp == 0);
    CHECK(s.undoEmpty());  // applyDigIn CLEARS undo, never pushes
}

// --- #255: the strip buttons' press feedback (00485090) ---------------------
//
// Butpress at the click, the pressed cut for 60 ms, the normal cut for 60 ms, then the action. Past the
// handler's own gates only: a refused click is silent and unflashed.
namespace {
int butpresses(const BattleScreen& s) { return BattleScreenTestApi::devRowPlayCount(s, kSoundFxButpressRow); }
void mouseDownOn(BattleScreen& s, AppContext& ctx, int button) {
    const Rect r = BattleHud::buttonRect(button, s.model().state.currentSide);
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
}
}  // namespace

TEST_CASE("The combat table holds input for both OK frames and plays Butpress once", "[ok313]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    AttackResult result;
    result.ok = true;
    s.presentAttackResult(h.ctx, result);
    REQUIRE(s.turnModalOpen());
    const int sounds = butpresses(s);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Space));
    CHECK(butpresses(s) == sounds + 1);
    REQUIRE(s.modalOkFlashing());
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    s.update(h.ctx, 0.07);
    CHECK(s.turnModalOpen());
    CHECK_FALSE(s.resupplyModalOpen());
    s.update(h.ctx, 0.06);
    CHECK_FALSE(s.turnModalOpen());
    CHECK(s.resupplyModalOpen());  // held Ctrl-T ran after the report closed
}

TEST_CASE("#255 [RE 00485090, 4c3e02..4c3e23]: End Turn sounds and shows its pressed cut at once, the normal "
          "cut after 60 ms, and ends the half after 120 ms; input in between waits for it", "[hud-255][drain305]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    const int before = butpresses(s);

    mouseDownOn(s, h.ctx, BattleHud::kEndTurnButtonIndex);
    CHECK(butpresses(s) == before + 1);  // 485108..48511b: the sound comes first
    CHECK(s.hud().pressedButton() == BattleHud::kEndTurnButtonIndex);
    CHECK_FALSE(s.resupplyModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // queued: the original's message loop is not pumped
    CHECK_FALSE(s.resupplyModalOpen());

    s.update(h.ctx, 0.07);
    CHECK_FALSE(s.hud().pressedButton());  // the normal cut's 60 ms
    CHECK(BattleScreenTestApi::buttonPressActive(s));
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK_FALSE(s.turnModalOpen());
    s.update(h.ctx, 0.06);
    CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
    // The action ran (the bulk-resupply modal), then the queued Enter pressed its OK (#280), whose own
    // flash confirms it.
    REQUIRE(s.resupplyModalOpen());
    CHECK(s.resupplyOkFlashing());
    // A second Enter during confirmation must leave the handover open.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.update(h.ctx, 0.13);
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(s.turnModalOpen());
}

TEST_CASE("#280 [RE 004bc930 OK 0x367, 00485090]: the Rest ladder's Enter sounds Butpress and rests the unit "
          "after the OK's 120 ms flash; a key pressed meanwhile reaches the screen after", "[stage56]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    REQUIRE(typeOrderKey(s, h.ctx, 'R'));
    REQUIRE(s.resupplyModalOpen());
    const int before = butpresses(s);
    const int mpBefore = s.model().state.units[0].mp;
    REQUIRE(mpBefore > 0);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(butpresses(s) == before + 1);
    CHECK(s.resupplyModal()->okPressedShowing());
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // held behind the flash
    s.update(h.ctx, 0.07);
    REQUIRE(s.resupplyModalOpen());
    CHECK_FALSE(s.resupplyModal()->okPressedShowing());  // the normal OK's 60 ms
    CHECK(s.model().state.units[0].mp == mpBefore);       // nothing applied yet
    s.update(h.ctx, 0.06);
    CHECK(s.model().state.units[0].mp == 0);  // the rest applied
    // Then the held Ctrl-T ended the half: the bulk ladder, with no flash of its own yet.
    REQUIRE(s.resupplyModalOpen());
    CHECK_FALSE(s.resupplyOkFlashing());
    CHECK(butpresses(s) == before + 1);
}

TEST_CASE("#280 [RE 00485090]: during the ladder OK's flash a menu-bar click waits too", "[stage56]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));
    REQUIRE(s.menuBar().barVisible());
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);  // lays the bar out
    REQUIRE(typeOrderKey(s, h.ctx, 'R'));
    REQUIRE(s.resupplyModalOpen());
    const Rect header = s.menuBar().headerRect(0);
    REQUIRE(header.w > 0);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, UiEvent::mouseDown(header.x + header.w / 2, header.y + header.h / 2));
    CHECK_FALSE(s.menuBar().menuOpen());  // held behind the flash
    s.update(h.ctx, 0.13);
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(s.menuBar().menuOpen());  // then handled
}

TEST_CASE("#255 [RE 00485090]: a click held during one press starts its own press after the first action, "
          "and the tent phase drains a key held behind that click", "[hud-255][drain305]") {
    Harness h;
    RecordingScreenManager mgr;
    h.ctx.screens = &mgr;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const int before = butpresses(s);

    mouseDownOn(s, h.ctx, BattleHud::kMenuButtonIndex);
    mouseDownOn(s, h.ctx, BattleHud::kTentButtonIndex);  // held
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // held
    REQUIRE_FALSE(s.menuBar().barVisible());

    s.update(h.ctx, 0.13);  // the menu toggles; the held click starts the tent's press, the key waits again
    CHECK(s.menuBar().barVisible());
    CHECK(BattleScreenTestApi::buttonPressActive(s));
    CHECK(s.hud().pressedButton() == BattleHud::kTentButtonIndex);
    CHECK(butpresses(s) == before + 2);
    CHECK_FALSE(s.overlayOpen());

    s.update(h.ctx, 0.13);
    CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
    REQUIRE(s.overlayOpen());  // the queued Escape was drained at 0x3d2
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(s.overlayOpen());
    CHECK(s.menuBar().barVisible());
}

TEST_CASE("#255 [RE 004bad20 0x357, 4bb251..4bb271]: Formation flashes without the sound; the F key is the "
          "same press", "[hud-255]") {
    for (const bool key : {false, true}) {
        CAPTURE(key);
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        const int before = butpresses(s);
        if (key) s.handleEvent(h.ctx, UiEvent::text('f'));  // 0x9c99 posts zone 0x357 (004d03b0:431-438)
        else mouseDownOn(s, h.ctx, BattleHud::kFormationButtonIndex);
        CHECK(s.hud().pressedButton() == BattleHud::kFormationButtonIndex);
        CHECK(butpresses(s) == before);  // 485108: zone 0x357 skips Butpress
        CHECK(s.model().state.units[0].formation == 0);
        REQUIRE(BattleScreenTestApi::finishButtonPress(s, h.ctx));
        CHECK(s.model().state.units[0].formation == 1);
    }
}

static const std::string kEngineerTypes =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\r\n"
    "9001\t1\t2\t1\t0\tEngineer\t1\t5\r\n"
    "9002\t1\t1\t1\t0\tCavalry\t1\t5\r\n";

static void addEngineerTiles(Harness& h) {
    writeTextFile(h.dir / "SPREAD" / "TILEINFO.TXT",
                  kTileInfoText + "1096\t524288\tAbatis\t0\t0\t0\t9999999\t0\t1\t9999999\t0\t0\t0\t0\t0\t0\r\n");
    writeTextFile(h.dir / "SPREAD" / "TRANSFX.TXT",
                  kTransFxText + "524289\t0\t21\t0\tGrass/Abatis\t\t\r\n");
    writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT",
                  kTerrFxText + "1\tGrass\t2\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
                                "1\tGrass\t2\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n");
}

TEST_CASE("#255 [RE 004bad20 0x355, 4baed2 / 4baf37]: Dig In shows the class-2 cut for a class-2 unit and "
          "the ordinary cut otherwise", "[hud-255]") {
    for (const int unitClass : {4, 2}) {
        CAPTURE(unitClass);
        Harness h(kWeaponText, "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\r\n"
                               "9001\t1\t" + std::to_string(unitClass) + "\t1\t0\tInfantry\t1\r\n"
                               "9002\t1\t1\t1\t0\tCavalry\t1\r\n");
        // Grass rows for class 2 as well (the fixture's class-4 rows, reclassed), so Dig In is legal.
        addEngineerTiles(h);
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.model().selectedUnit == 0);
        mouseDownOn(s, h.ctx, BattleHud::kDigInButtonIndex);
        REQUIRE(s.hud().pressedButton() == BattleHud::kDigInButtonIndex);
        CHECK(s.hud().pressedClassTwoDigIn() == (unitClass == 2));
    }
}

TEST_CASE("#255 [RE 004bad20, 004c3ca0 4c3f72, 0048a110 004869b0(1)]: a click the handler refuses before "
          "00485090 neither sounds nor flashes", "[hud-255]") {
    SECTION("Formation the unit cannot afford (0045d9c0)") {
        Harness h;
        BattleModel m = makeTestModel();
        m.state.units[0].mp = 0;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        const int before = butpresses(s);
        mouseDownOn(s, h.ctx, BattleHud::kFormationButtonIndex);
        typeOrderKey(s, h.ctx, 'F');
        CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
        CHECK_FALSE(s.hud().pressedButton());
        CHECK(butpresses(s) == before);
        CHECK(s.model().state.units[0].formation == 0);
    }
    SECTION("Dig In where the terrain refuses it (004bb9d0)") {
        Harness h;
        std::string terrFx = kTerrFxText;  // Grass's class-4 rows with Dig In? 0
        for (const char* form : {"0", "1"}) {
            const std::string row = std::string("1\tGrass\t4\t") + form + "\tTest\t0\t1\t3\t0\t3\t1\t";
            const size_t at = terrFx.find(row);
            REQUIRE(at != std::string::npos);
            terrFx[at + row.size() - 2] = '0';
        }
        writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT", terrFx);
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.model().selectedUnit == 0);
        const int before = butpresses(s);
        mouseDownOn(s, h.ctx, BattleHud::kDigInButtonIndex);
        CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
        CHECK(butpresses(s) == before);
        CHECK_FALSE(s.model().state.units[0].dugIn);
    }
    SECTION("Dig In and Rest with nothing selected") {
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        BattleScreenTestApi::modelForTest(s).selectedUnit.reset();
        const int before = butpresses(s);
        mouseDownOn(s, h.ctx, BattleHud::kDigInButtonIndex);
        mouseDownOn(s, h.ctx, BattleHud::kRestButtonIndex);
        CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
        CHECK(butpresses(s) == before);
    }
    SECTION("Undo with nothing to undo (g_UndoSnapshotPending clear)") {
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.undoEmpty());
        const int before = butpresses(s);
        mouseDownOn(s, h.ctx, BattleHud::kUndoButtonIndex);
        CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
        CHECK(butpresses(s) == before);
    }
    SECTION("the tent on the computer's half") {
        Harness h;
        BattleModel m = makeTestModel(/*playerSide=*/1);
        m.state.aiControlled = {true, false};
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.model().state.currentSide == 0);
        const int before = butpresses(s);
        mouseDownOn(s, h.ctx, BattleHud::kTentButtonIndex);
        mouseDownOn(s, h.ctx, BattleHud::kEndTurnButtonIndex);
        CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
        CHECK(butpresses(s) == before);
    }
}

TEST_CASE("#272 [RE 004bad20; 004bb9d0 -> 004bb8b0, 004bb500 -> 004bb690, 0045d9c0 -> 0045db30]: a brigade "
          "that has moved is refused Dig In and Rest silently -- no flash, no hint, no No Sir, no ladder",
          "[stage54]") {
    // kUnitTypeText with an MP column (unitFullMp reads the current MP when the column is missing).
    Harness h(kWeaponText, "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\r\n"
                           "9001\t1\t4\t1\t0\tInfantry\t1\t5\r\n"
                           "9002\t1\t1\t1\t0\tCavalry\t1\t5\r\n");
    BattleModel m = makeTestModel();
    const int fullMp = 5;
    REQUIRE(m.state.units[0].mp == fullMp);
    m.state.units[0].mp = fullMp - 2;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().selectedUnit == 0);
    const int before = butpresses(s);
    const int noSir = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const std::string message = s.hud().messageText();

    mouseDownOn(s, h.ctx, BattleHud::kDigInButtonIndex);
    mouseDownOn(s, h.ctx, BattleHud::kRestButtonIndex);
    typeOrderKey(s, h.ctx, 'R');
    CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
    CHECK(butpresses(s) == before);
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK_FALSE(s.model().state.units[0].dugIn);
    CHECK(s.model().state.units[0].mp == fullMp - 2);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSir);
    CHECK(s.hud().messageText() == message);

    // Formation the unit cannot afford: refused the same way, with no "Not enough movement points".
    BattleScreenTestApi::modelForTest(s).state.units[0].mp = 0;
    mouseDownOn(s, h.ctx, BattleHud::kFormationButtonIndex);
    typeOrderKey(s, h.ctx, 'F');
    CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSir);
    CHECK(s.hud().messageText() == message);
}

TEST_CASE("#274 [RE 004bad20 0x503: 004bb8b0, 004bb690, 0045db30]: each paint picks ButtonBar1's icons from the "
          "pre-checks for the selected unit, and none with no unit of the side playing selected",
          "[stage56]") {
    Harness h(kWeaponText, "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\r\n"
                           "9001\t1\t4\t1\t0\tInfantry\t1\t5\r\n"
                           "9002\t1\t1\t1\t0\tCavalry\t1\t5\r\n");
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().selectedUnit == 0);
    IndexedFramebuffer fb;
    const auto paintedArt = [&] {
        s.render(h.ctx, fb);
        return s.hud().buttonBar1Art();
    };
    const auto checksArt = [&] {
        BattleScreenInput& in = BattleScreenTestApi::input(s);
        return BattleHud::ButtonBar1Art{false, in.checkDigIn().ok, in.checkRest().ok, in.checkFormationToggle().ok};
    };
    // Full MP: Rest and Formation pass (Dig In follows the fixture's terrain, whatever it is).
    std::optional<BattleHud::ButtonBar1Art> art = paintedArt();
    REQUIRE(art);
    CHECK(*art == checksArt());
    CHECK(art->rest);
    CHECK(art->formation);
    CHECK_FALSE(art->classTwoDigIn);  // class 4
    // Moved: Dig In and Rest grey (MP short of full); the same paint, no event in between.
    BattleScreenTestApi::modelForTest(s).state.units[0].mp -= 2;
    art = paintedArt();
    REQUIRE(art);
    CHECK_FALSE(art->digIn);
    CHECK_FALSE(art->rest);
    CHECK(*art == checksArt());
    // Routed: Formation greys too (0045db30, #306).
    BattleScreenTestApi::modelForTest(s).state.units[0].mp += 2;
    BattleScreenTestApi::modelForTest(s).state.units[0].outcomeCode = kOutcomeRouted;
    art = paintedArt();
    REQUIRE(art);
    CHECK_FALSE(art->formation);
    CHECK_FALSE(art->rest);
    // An enemy inspected: the icons stay the playing side's selection's (0044a790 keeps DAT_005e1730 and puts
    // the enemy in g_DefendingUnitNum; the port's is the side's panel unit).
    BattleScreenTestApi::modelForTest(s).state.units[0].outcomeCode = 0;
    const std::optional<BattleHud::ButtonBar1Art> ownArt = paintedArt();
    REQUIRE(ownArt);
    const BattleState& st = s.model().state;
    const auto enemy = std::find_if(st.units.begin(), st.units.end(), [](const BattleUnit& u) { return u.side == 1; });
    REQUIRE(enemy != st.units.end());
    const int enemyIdx = int(enemy - st.units.begin());
    BattleScreenTestApi::modelForTest(s).selectedUnit = enemyIdx;
    BattleScreenTestApi::input(s).noteSelection(1, enemyIdx);
    art = paintedArt();
    REQUIRE(art);
    CHECK(*art == *ownArt);
    // No selection on the side playing: bare wood.
    BattleScreenTestApi::clearPanelSelection(s, 0);
    CHECK_FALSE(paintedArt());
}

TEST_CASE("#274 [RE 004bad20 4bb3c3]: an Engineer (class 2) gets the Engineer's Dig In icon", "[stage56]") {
    Harness h(kWeaponText, "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\r\n"
                           "9001\t1\t2\t1\t0\tEngineer\t1\t5\r\n"
                           "9002\t1\t1\t1\t0\tCavalry\t1\t5\r\n");
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().selectedUnit == 0);
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    REQUIRE(s.hud().buttonBar1Art());
    CHECK(s.hud().buttonBar1Art()->classTwoDigIn);
}

TEST_CASE("#272 [RE 004bad20 0x356, 004bb500]: Rest at full MP passes the pre-check and flashes", "[stage54]") {
    Harness h(kWeaponText, "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\r\n"
                           "9001\t1\t4\t1\t0\tInfantry\t1\t5\r\n"
                           "9002\t1\t1\t1\t0\tCavalry\t1\t5\r\n");
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const int before = butpresses(s);
    mouseDownOn(s, h.ctx, BattleHud::kRestButtonIndex);
    CHECK(BattleScreenTestApi::buttonPressActive(s));
    CHECK(butpresses(s) == before + 1);
}

TEST_CASE("#281 [RE 004bad20 4baf75..4bafa8 / 4bb11c..4bb145, 004bc7c0]: Dig In and Rest open the ladder after "
          "their flash below Full Supply + 2, and take tier No without asking at or above it", "[stage54]") {
    for (const bool digIn : {true, false}) {
        for (const int supply : {3, 10}) {  // Full Supply 8 (kWeaponText)
            CAPTURE(digIn, supply);
            Harness h;
            BattleModel m = makeTestModel();
            m.state.units[0].supply = supply;
            BattleScreen s(std::move(m));
            s.enter(h.ctx);
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
            mouseDownOn(s, h.ctx, digIn ? BattleHud::kDigInButtonIndex : BattleHud::kRestButtonIndex);
            CHECK_FALSE(s.resupplyModalOpen());  // the ladder follows the feedback
            REQUIRE(BattleScreenTestApi::finishButtonPress(s, h.ctx));
            if (supply == 3) {
                REQUIRE(s.resupplyModalOpen());
                CHECK(s.model().state.units[0].mp == 5);
                BattleScreenTestApi::devConfirmResupply(s, h.ctx, SupplyTier::kFull);
                CHECK(s.model().state.units[0].supply == 8);
                CHECK(s.model().state.supplyPool[0] < 10000);
            } else {
                CHECK_FALSE(s.resupplyModalOpen());
                CHECK(s.model().state.units[0].supply == 10);
                CHECK(s.model().state.supplyPool[0] == 10000);
            }
            CHECK(s.model().state.units[0].mp == 0);
            CHECK(s.model().state.units[0].dugIn == digIn);
        }
    }
}

TEST_CASE("#281 [RE 004bad20 4baed2..4baf22]: a class-2 Dig In asks no ladder (its command carries tier 0)",
          "[stage54]") {
    Harness h(kWeaponText, "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\r\n"
                           "9001\t1\t2\t1\t0\tEngineer\t1\r\n"
                           "9002\t1\t1\t1\t0\tCavalry\t1\r\n");
    addEngineerTiles(h);
    BattleModel m = makeTestModel();
    m.state.units[0].supply = 0;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kDigInButtonIndex));
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK_FALSE(s.model().state.units[0].dugIn);
    CHECK(s.model().state.units[0].mp == 0);
    CHECK(s.model().state.abatisBuiltHexes == std::vector<int>{s.model().state.units[0].hexId});
    CHECK(s.model().state.units[0].supply == 0);
}

TEST_CASE("#468: abatis redraws and pauses before Dig In's visible-unit wait, even with Auto-Select off",
          "[engineer87]") {
    Harness h(kWeaponText, kEngineerTypes);
    addEngineerTiles(h);
    Prefs prefs;
    prefs.autoSelectNextUnit = false;
    h.ctx.prefs = &prefs;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    std::vector<double> holds;
    int redraws = 0;
    h.ctx.redraw = [&] {
        ++redraws;
        CHECK(holds.empty());
        CHECK_FALSE(s.model().state.abatisBuiltHexes.empty());
        CHECK(s.model().state.units[0].mp == 0);
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kDigin) == 1);
    };
    h.ctx.holdAudio = [&](double seconds) {
        CHECK(redraws == 1);
        CHECK_FALSE(BattleScreenTestApi::unitCycleForTest(s).isDone(0));
        holds.push_back(seconds);
    };
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kDigInButtonIndex));
    CHECK(holds == std::vector<double>{0.300, 0.300});
    CHECK(BattleScreenTestApi::unitCycleForTest(s).isDone(0));
}

TEST_CASE("#87: an Engineer button can flash even when the command will refuse", "[engineer87]") {
    Harness h(kWeaponText, kEngineerTypes);
    addEngineerTiles(h);
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    auto& model = BattleScreenTestApi::modelForTest(s);
    BattleUnit& unit = model.state.units[0];
    SECTION("routed") { unit.outcomeCode = kOutcomeRouted; }
    SECTION("dug in") { unit.dugIn = true; }
    SECTION("pending undo") {
        REQUIRE(s.devIssueFormationToggle().ok);
        REQUIRE_FALSE(s.undoEmpty());
        unit.mp = 5;  // simulate picking a fresh Engineer with a pending order
        unit.dugIn = true;
    }
    SECTION("spent") {
        --unit.mp;
        CHECK_FALSE(BattleScreenTestApi::input(s).checkDigIn().ok);
        mouseDownOn(s, h.ctx, BattleHud::kDigInButtonIndex);
        CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
        return;
    }
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    REQUIRE(s.hud().buttonBar1Art());
    REQUIRE(s.hud().buttonBar1Art()->digIn);
    const auto before = unit;
    h.ctx.redraw = [] { FAIL("no works redraw on refusal"); };
    h.ctx.holdAudio = [](double) { FAIL("no hold on refusal"); };
    mouseDownOn(s, h.ctx, BattleHud::kDigInButtonIndex);
    REQUIRE(BattleScreenTestApi::finishButtonPress(s, h.ctx));
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(model.state.abatisBuiltHexes.empty());
    CHECK(s.undoEmpty());
    CHECK(unit == before);  // Form costs 3, so 0044a670 keeps the remaining MP.
}

TEST_CASE("#87: a refused Engineer command closes the order when no action is affordable", "[engineer87]") {
    Harness h(kWeaponText, "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\r\n"
                           "9001\t1\t2\t1\t0\tEngineer\t1\t2\r\n"
                           "9002\t1\t1\t1\t0\tCavalry\t1\t5\r\n");
    addEngineerTiles(h);
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    auto& model = BattleScreenTestApi::modelForTest(s);
    BattleUnit& unit = model.state.units[0];
    unit.mp = 2;  // full MP, but Form costs 3
    unit.dugIn = true;
    for (auto& hex : model.set.map.hexes) hex.u2 = 0;
    rules_test::hexRef(model.set.map, unit.hexId).u2 = 1;
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kDigInButtonIndex));
    CHECK(model.state.abatisBuiltHexes.empty());
    CHECK(unit.mp == 0);
}

TEST_CASE("#87: the computer checks the works site but digs in normally", "[engineer87]") {
    Harness h(kWeaponText, kEngineerTypes);
    addEngineerTiles(h);
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    BattleScreenTestApi::setAiSide(s, 0, true);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    auto& model = BattleScreenTestApi::modelForTest(s);
    BattleUnit& unit = model.state.units[0];
    auto& hex = rules_test::hexRef(model.set.map, unit.hexId);
    unit.supply = 3;
    SECTION("the works probe succeeds") {
        std::vector<double> holds;
        h.ctx.redraw = [] { FAIL("ordinary computer Dig In does no terrain work"); };
        h.ctx.holdAudio = [&](double seconds) { holds.push_back(seconds); };
        REQUIRE(s.devIssueDigIn(h.ctx).ok);
        CHECK(holds == std::vector<double>{0.300});
        CHECK(unit.dugIn);
        CHECK(unit.mp == 0);
        CHECK(unit.supply == 8);
        CHECK(model.state.supplyPool[0] < 10000);
        CHECK(model.state.abatisBuiltHexes.empty());
        CHECK(hex.u2 == 1);
    }
    SECTION("there is no overlay slot for the works") {
        hex.list3 = {1, 2, 3, 4};
        CHECK_FALSE(s.devIssueDigIn().ok);
        CHECK_FALSE(unit.dugIn);
        CHECK(unit.mp == 5);
        CHECK(unit.supply == 3);
    }
}

TEST_CASE("The direct Rest and Dig In selections refresh morale after the order credit", "[history42]") {
    for (bool digIn : {false, true}) {
        CAPTURE(digIn);
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        auto& state = BattleScreenTestApi::modelForTest(s).state;
        state.supplyPool[0] = 10000;
        auto& unit = state.units[0];
        unit.historyStat = 12;  // 12 rounds to 2, 13 and 16 both round to 3
        REQUIRE((digIn ? s.devIssueDigIn() : s.devIssueRest(h.ctx, SupplyTier::kFull)).ok);
        CHECK(unit.historyStat == (digIn ? 13 : 16));
        CHECK(unit.stat9 == BattleScreenTestApi::refreshedStat9ForTest(s, 0));
    }
}

TEST_CASE("#281 [RE 00476e60 476f22]: the computer's Dig In takes tier Full with no ladder", "[stage54]") {
    Harness h;
    BattleModel m = makeTestModel();
    m.state.units[0].supply = 3;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    REQUIRE(s.devIssueDigIn().ok);
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(s.model().state.units[0].supply == 8);
}

TEST_CASE("#273 [RE 004d03b0:413-438]: Game Controls > Dig In / Rest / Change Formation are enabled and each is "
          "its ButtonBar1 button: the same flash and the same order", "[stage54]") {
    for (const int cmd : {menu_cmd::kDigIn, menu_cmd::kRestAndResupply, menu_cmd::kChangeFormation}) {
        CAPTURE(cmd);
        Harness h;
        installMenuFont(h.ctx);
        BattleModel m = makeTestModel();
        m.state.units[0].supply = 10;  // at Full Supply + 2: Dig In and Rest take tier No without the ladder
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK(s.menuBar().enabled(cmd));
        REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));  // the bar, and its own Butpress
        const int before = butpresses(s);
        REQUIRE(clickMenuItem(s, h.ctx, cmd));
        const int button = cmd == menu_cmd::kDigIn             ? BattleHud::kDigInButtonIndex
                           : cmd == menu_cmd::kRestAndResupply ? BattleHud::kRestButtonIndex
                                                               : BattleHud::kFormationButtonIndex;
        CHECK(s.hud().pressedButton() == button);
        CHECK(butpresses(s) == before + (cmd == menu_cmd::kChangeFormation ? 0 : 1));
        REQUIRE(BattleScreenTestApi::finishButtonPress(s, h.ctx));
        const BattleUnit& u = s.model().state.units[0];
        CHECK(u.dugIn == (cmd == menu_cmd::kDigIn));
        CHECK(u.formation == (cmd == menu_cmd::kChangeFormation ? 1 : 0));
        CHECK(u.mp == (cmd == menu_cmd::kChangeFormation ? 2 : 0));  // Form costs 3 of 5
    }
}

TEST_CASE("#273 [RE accelerator table 107, 004d03b0:413-420]: D digs in the selected unit; the items and keys "
          "do nothing on the computer's half", "[stage54]") {
    {
        Harness h;
        BattleModel m = makeTestModel();
        m.state.units[0].supply = 10;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(typeOrderKey(s, h.ctx, 'd'));
        CHECK(s.model().state.units[0].dugIn);
    }
    {
        Harness h;
        BattleModel m = makeTestModel();
        m.state.aiControlled = {true, false};
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        BattleScreenTestApi::modelForTest(s).selectedUnit = 0;
        for (const char key : {'d', 'D', 'r', 'f'}) s.handleEvent(h.ctx, UiEvent::text(key));
        CHECK_FALSE(BattleScreenTestApi::buttonPressActive(s));
        CHECK_FALSE(s.model().state.units[0].dugIn);
        CHECK(s.model().state.units[0].formation == 0);
    }
}

// --- Stage 9 Task 11: difficulty/day-phase shell wiring -------------------
//
// The rules-layer consumers (statDamageSuccessProbability's difficulty arms,
// combat_DrlTurnScheduleDamageBoost's 0/4/2 day-phase boost) are already
// exhaustively formula-tested in attrition_test.cpp with hand-picked ints;
// what THOSE tests can't see is whether the shell actually supplies the
// real Prefs::difficulty/turn-schedule values instead of the literal-0
// defaults every call site used to hand the rest/dig-in stat inputs and resolveAttack
// (now StatRollInputs, stat_roller.h; combat.h's own resolveAttack
// citation). rng_ is a concrete StdRng (not FixedRng-injectable through
// BattleScreen, this class's own constructor citation), so a value-boundary
// test through a real RNG roll would be non-deterministic; these tests
// instead check the RESOLVED values (devStatRollInputsForRules and the
// input seam's own pair) actually fed to the rules layer -- the same
// "testable decision, not side-effect" seam class as devVoiceForUnit.
TEST_CASE("Stage 9 Task 11 [RE]: BattleScreenInput's own difficulty/day-phase seam "
          "(issueDigIn/finalizeAttack) reads the real Prefs::difficulty, not the literal-0 "
          "default -- proven by flipping ctx.prefs between Beginner and Advanced") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);  // ctx.prefs unset -- BattleScreenInput's own nullptr-safe degrade
    CHECK(BattleScreenTestApi::devDifficultyForRulesForTest(s) == 0);

    Prefs prefs;
    prefs.difficulty = Difficulty::Advanced;
    h.ctx.prefs = &prefs;
    s.enter(h.ctx);  // re-enter: setPrefs is late-bound, refreshed every enter() (this file's own citation)
    CHECK(BattleScreenTestApi::devDifficultyForRulesForTest(s) == 2);  // Difficulty::Advanced's int value, not 0
}

TEST_CASE("Stage 9 Task 11 [RE]: BattleScreenInput's own difficulty/day-phase seam "
          "(issueDigIn/finalizeAttack) reads the real turn-schedule day-phase boost, not the "
          "literal-0 default -- proven by advancing state.turn across kTurnTimeText's own "
          "day/day/night rows") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    // kTurnTimeText: 3 rows, index 0/1 day (col1=0), index 2 night (col1=1);
    // makeBareMap's own info.firstTurn.hour=0 -- turn 1 -> index 0 (day),
    // turn 3 -> index (0+2)%3=2 (night), matching the isNight test's own
    // rotation math (turn_test.cpp).
    CHECK(s.model().state.turn == 1);
    CHECK(BattleScreenTestApi::devDayPhaseBonusForRulesForTest(s) == 0);  // day
    BattleScreenTestApi::modelForTest(s).state.turn = 3;
    CHECK(BattleScreenTestApi::devDayPhaseBonusForRulesForTest(s) == 4);  // night
}

TEST_CASE("Stage 9 Task 11 [RE]: BattleScreen's own four independent call sites "
          "(devIssueRest/restIdleUnits/finishEndTurn/the rest-modal confirm handler) "
          "read the SAME real Prefs::difficulty and turn-schedule day-phase boost through "
          "statRollInputsForRules, not a literal-0 default") {
    Harness h;
    Prefs prefs;
    prefs.difficulty = Difficulty::Intermediate;
    h.ctx.prefs = &prefs;

    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    CHECK(BattleScreenTestApi::devStatRollInputsForRules(s).difficulty == 1);  // Difficulty::Intermediate's int value
    CHECK(BattleScreenTestApi::devStatRollInputsForRules(s).timeOfDayBonus == 0);  // turn 1 -> index 0 -> day
    CHECK(BattleScreenTestApi::devStatRollInputsForRules(s).log == nullptr);

    BattleScreenTestApi::modelForTest(s).state.turn = 3;  // -> index 2 -> night (this file's own rotation citation above)
    CHECK(BattleScreenTestApi::devStatRollInputsForRules(s).timeOfDayBonus == 4);
}

// The seam tests above prove difficultyForRules()/dayPhaseBonusForRules()
// (the HELPERS) resolve correctly; they can't catch a call site that stops
// USING the helper (e.g. a revert back to literal difficulty-0/day-phase-0 inputs).
// This test drives the real devIssueRest() call site end to end through a
// real StdRng (rng_ is a concrete StdRng, not FixedRng-injectable, this
// class's own constructor citation) to an OBSERVABLE stat outcome. Both runs
// add the SAME high-u7 leader (u7=99, rules_test::makeCapNeverBindsLeader's
// own u7 value, added by hand here the same way the Stage 8 W3 fix-round
// test above does -- combat_test_util.h isn't included in this file) so
// FUN_00466640's rest/dig-in cap (Stage 9 Task 10) never crushes either
// run's observation, isolating the comparison to P alone. The Advanced run
// ALSO sets stat10/stat11 to a deliberately extreme negative pair (-1000
// each, a contrived probe value, not a realistic in-game stat -- the SAME
// class of hand-picked value attrition_test.cpp's own difficulty-2 formula
// tests already use) so difficulty 2's own formula (combat.h's own
// statDamageSuccessProbability citation) computes P = 0 - 20 +
// round((99*2.0-1000-1000)*0.25) = deeply negative, mathematically BELOW
// every rand() % 100 in [0,99] -- the rest buff can NEVER succeed a
// single roll, so stat7/stat8 stay EXACTLY at their starting value.
// Difficulty 0 (Beginner, ctx.prefs unset) uses the SAME leader but default
// stat10/stat11 (irrelevant to a flat P=65) -- kTerrFxText's own nonzero
// O-Rest/H-Rest columns raise stat7/stat8 by exactly f(8, 65) = 5 (Stage 16
// T2b: 00466b80's fixed roller). If devIssueRest silently reverted to the
// literal difficulty-0 default, the Advanced run would ALSO show P=65's rise
// instead of staying flat -- exactly the mutation this test exists to catch.
TEST_CASE("Stage 9 Task 11 [RE]: devIssueRest threads the real Prefs::difficulty end to end into "
          "the rest stat buff's actual roll -- Advanced's formula arm computes a mathematically-"
          "impossible P, leaving stat7/stat8 EXACTLY unchanged, while Beginner's P=65 raises them "
          "with the SAME real StdRng, terrain fixture, and cap-never-binds leader") {
    Harness h;
    // A fixed rngSeed for symmetry with the other wiring tests; since Stage 16
    // T2b the rest buff draws nothing from it (00466b80 reseeds srand(0)).
    BattleScreen sBeginner(makeTestModel(), /*rngSeed=*/1);
    sBeginner.enter(h.ctx);  // ctx.prefs unset -> difficulty degrades to 0 (Beginner)
    sBeginner.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening handover modal
    BattleScreenTestApi::setSupplyPoolForTest(sBeginner, 0, 10000);
    {
        BattleState& st = BattleScreenTestApi::modelForTest(sBeginner).state;
        LeaderState commander;
        commander.u7 = 99;
        st.leaders.push_back(commander);
        st.units[0].leaderIdx = int(st.leaders.size()) - 1;
    }
    const int stat7Before = sBeginner.model().state.units[0].stat7;
    const int stat8Before = sBeginner.model().state.units[0].stat8;
    REQUIRE(sBeginner.devIssueRest(h.ctx, SupplyTier::kFull).ok);
    // Stage 16 T2b: O-Rest/H-Rest -8 -> N 8, and the fixed roller gives exactly f(8, 65) = 5.
    CHECK(sBeginner.model().state.units[0].stat7 == stat7Before + 5);
    CHECK(sBeginner.model().state.units[0].stat8 == stat8Before + 5);

    Prefs prefs;
    prefs.difficulty = Difficulty::Advanced;
    h.ctx.prefs = &prefs;
    BattleScreen sAdvanced(makeTestModel(), /*rngSeed=*/1);
    sAdvanced.enter(h.ctx);
    sAdvanced.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    BattleScreenTestApi::setSupplyPoolForTest(sAdvanced, 0, 10000);
    {
        BattleState& st = BattleScreenTestApi::modelForTest(sAdvanced).state;
        LeaderState commander;
        commander.u7 = 99;
        st.leaders.push_back(commander);
        st.units[0].leaderIdx = int(st.leaders.size()) - 1;
        st.units[0].stat10 = -1000;
        st.units[0].stat11 = -1000;
    }
    const int stat7Before2 = sAdvanced.model().state.units[0].stat7;
    const int stat8Before2 = sAdvanced.model().state.units[0].stat8;
    REQUIRE(sAdvanced.devIssueRest(h.ctx, SupplyTier::kFull).ok);
    CHECK(sAdvanced.model().state.units[0].stat7 == stat7Before2);
    CHECK(sAdvanced.model().state.units[0].stat8 == stat8Before2);
}

// Spec-review fix round (MEDIUM): the seam tests above only prove
// BattleScreenInput's difficultyForRules()/dayPhaseBonusForRules() (the
// HELPERS) resolve correctly -- reverting issueDigIn's own
// `statRollInputsForRules()` back
// to literal difficulty-0/day-phase-0 inputs left the full 1118-test suite GREEN,
// because nothing exercised the CALL SITE end to end. This is devIssueRest's
// own test, retargeted at devIssueDigIn: SAME cap-never-binds leader (u7=99)
// + extreme-negative stat10/stat11 trick for the impossible-P Advanced leg
// (applyRestDigInCap, Stage 9 Task 10, is a real caller of the SAME
// leaderU7-keyed cap for dig-in too -- orders.cpp's own applyRestDigInStatBuff
// citation: digIn=true shares the identical stat-buff/cap function rest
// uses). The ONE new ingredient: kTerrFxText's own O-digin/H-digin are BOTH
// 0 (this file's own kDigInRecoveryTerrFxText citation above), so this test
// overwrites the Harness's own TERRFX.TXT file with that 8/6-digin variant
// BEFORE enter() (enter() reads the file fresh each call) to get an N>0
// signal on dig-in specifically, matching devIssueRest's own reliance on
// kTerrFxText's nonzero O-Rest/H-Rest.
TEST_CASE("Stage 9 Task 11 [RE]: devIssueDigIn threads the real Prefs::difficulty end to end into "
          "the dig-in stat buff's actual roll -- Advanced's formula arm computes a mathematically-"
          "impossible P, leaving stat7/stat8 EXACTLY unchanged, while Beginner's P=65 raises them "
          "with the SAME real StdRng and cap-never-binds leader") {
    Harness h;
    writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT", kDigInRecoveryTerrFxText);
    BattleScreen sBeginner(makeTestModel(), /*rngSeed=*/1);  // seed choice: this test's own citation above
    sBeginner.enter(h.ctx);  // ctx.prefs unset -> Beginner; reads the overwritten TERRFX.TXT fresh
    sBeginner.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening handover modal
    BattleScreenTestApi::setSupplyPoolForTest(sBeginner, 0, 10000);
    {
        BattleState& st = BattleScreenTestApi::modelForTest(sBeginner).state;
        LeaderState commander;
        commander.u7 = 99;
        st.leaders.push_back(commander);
        st.units[0].leaderIdx = int(st.leaders.size()) - 1;
    }
    const int stat7Before = sBeginner.model().state.units[0].stat7;
    const int stat8Before = sBeginner.model().state.units[0].stat8;
    REQUIRE(sBeginner.devIssueDigIn().ok);
    // Stage 16 T2b: O-digin 8 / H-digin 6 -> f(8, 65) = 5 and f(6, 65) = 5, exactly.
    CHECK(sBeginner.model().state.units[0].stat7 == stat7Before + 5);
    CHECK(sBeginner.model().state.units[0].stat8 == stat8Before + 5);

    Prefs prefs;
    prefs.difficulty = Difficulty::Advanced;
    h.ctx.prefs = &prefs;
    BattleScreen sAdvanced(makeTestModel(), /*rngSeed=*/1);
    sAdvanced.enter(h.ctx);
    sAdvanced.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    BattleScreenTestApi::setSupplyPoolForTest(sAdvanced, 0, 10000);
    {
        BattleState& st = BattleScreenTestApi::modelForTest(sAdvanced).state;
        LeaderState commander;
        commander.u7 = 99;
        st.leaders.push_back(commander);
        st.units[0].leaderIdx = int(st.leaders.size()) - 1;
        st.units[0].stat10 = -1000;
        st.units[0].stat11 = -1000;
    }
    const int stat7Before2 = sAdvanced.model().state.units[0].stat7;
    const int stat8Before2 = sAdvanced.model().state.units[0].stat8;
    REQUIRE(sAdvanced.devIssueDigIn().ok);
    CHECK(sAdvanced.model().state.units[0].stat7 == stat7Before2);
    CHECK(sAdvanced.model().state.units[0].stat8 == stat8Before2);
}

// Spec-review fix round (MEDIUM): the reviewer's second uncaught mutation --
// reverting finalizeAttack's own resolveAttack call back to its pre-T11
// (defaulted difficulty=0/timeOfDayBonus=0) form -- also left the full
// suite green. This drives finalizeAttack (via devIssueAttack, the SAME
// entry point a real attack click AND every AI attack reach, this file's
// own devIssueAttack citation) end to end to an observable stat outcome on
// the DEFENDER: resolveAttack's own per-defender decrement package
// (combat.cpp's own applyDecrement citation) fires an UNCONDITIONAL
// TerrainDamageClass::kDefend terrain decrement AND a hot-lead decrement on
// every real defender, both keyed off THAT unit's own stat10/stat11/
// leaderU7For -- the SAME statDamageSuccessProbability difficulty arm
// devIssueRest's own test exercises. No leader/cap trick needed here
// (applyRestDigInCap is a rest/dig-in-only post-step, never called from the
// attack path) -- the defender's own stat10/stat11 alone, set extreme
// negative, drive P deeply negative with NO leader at all (leaderU7For's
// clamped no-leader reading is 1, which barely moves P). makeAdjacentAttackModel() (this file's own
// Stage 7 Task 9 fixture) puts a live, single (unstacked) defender exactly
// one hex away, so a single devIssueAttack click resolves immediately, no
// stack-choice modal.
TEST_CASE("Stage 9 Task 11 [RE]: devIssueAttack (via finalizeAttack/resolveAttack) threads the "
          "real Prefs::difficulty end to end into the defender's per-attack org/health decrement "
          "-- Advanced's formula arm computes a mathematically-impossible P, leaving the "
          "defender's stat7/stat8 EXACTLY unchanged, while Beginner's P=65 lowers them with the "
          "SAME real StdRng and attack fixture") {
    Harness h;
    // Seed choice: verified (this fix round) to roll at least one Beginner-
    // leg success on the defender's kDefend terrain component (O-Defend=8/
    // H-Defend=14 -> N=4/N=7, kTerrFxText's own citation) across this
    // fixture's single attack.
    BattleScreen sBeginner(makeAdjacentAttackModel(), /*rngSeed=*/1);
    sBeginner.enter(h.ctx);  // ctx.prefs unset -> Beginner
    selectKeepingStat9(sBeginner, [&] { sBeginner.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(*sBeginner.model().selectedUnit == 0);
    const int stat7Before = sBeginner.model().state.units[1].stat7;  // the DEFENDER (Union, unit 1)
    const int stat8Before = sBeginner.model().state.units[1].stat8;
    const AttackResult rBeginner = sBeginner.devIssueAttack(h.ctx, /*toCol=*/5, /*toRow=*/6);  // hex 506
    REQUIRE(rBeginner.ok);
    CHECK(sBeginner.model().state.units[1].stat7 < stat7Before);
    CHECK(sBeginner.model().state.units[1].stat8 < stat8Before);

    Prefs prefs;
    prefs.difficulty = Difficulty::Advanced;
    h.ctx.prefs = &prefs;
    BattleScreen sAdvanced(makeAdjacentAttackModel(), /*rngSeed=*/1);
    sAdvanced.enter(h.ctx);
    selectKeepingStat9(sAdvanced, [&] { sAdvanced.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(*sAdvanced.model().selectedUnit == 0);
    // The DEFENDER's own stat10/stat11 (not the attacker's) -- kDefend/hot-
    // lead both key off the unit ROLE they're decrementing, resolveAttack's
    // own applyDecrement(defenderIdx, ...) citation.
    BattleScreenTestApi::modelForTest(sAdvanced).state.units[1].stat10 = -1000;
    BattleScreenTestApi::modelForTest(sAdvanced).state.units[1].stat11 = -1000;
    const int stat7Before2 = sAdvanced.model().state.units[1].stat7;
    const int stat8Before2 = sAdvanced.model().state.units[1].stat8;
    const AttackResult rAdvanced = sAdvanced.devIssueAttack(h.ctx, /*toCol=*/5, /*toRow=*/6);
    REQUIRE(rAdvanced.ok);
    CHECK(sAdvanced.model().state.units[1].stat7 == stat7Before2);
    CHECK(sAdvanced.model().state.units[1].stat8 == stat8Before2);
}

TEST_CASE("#131: ButtonBar1 still orders the playing unit during enemy inspection", "[orders131]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    REQUIRE(s.devSelectHex(1010));
    REQUIRE(s.model().selectedUnit == 1);
    REQUIRE(s.hud().lastSelected(0) == 0);
    const BattleUnit enemy = s.model().state.units[1];
    SECTION("Rest") {
        REQUIRE(typeOrderKey(s, h.ctx, 'R'));
        REQUIRE(s.resupplyModalOpen());
        pressEnter(s, h.ctx);
        CHECK(s.model().state.units[0].mp == 0);
    }
    SECTION("Dig In") {
        REQUIRE(pressHudButton(s, h.ctx, BattleHud::kDigInButtonIndex));
        if (s.resupplyModalOpen()) pressEnter(s, h.ctx);
        CHECK(s.model().state.units[0].mp == 0);
    }
    SECTION("Formation") {
        const auto before = s.model().state.units[0].formation;
        REQUIRE(typeOrderKey(s, h.ctx, 'F'));
        CHECK(s.model().state.units[0].formation != before);
    }
    CHECK(s.model().selectedUnit == 0);
    CHECK(s.hud().lastSelected(1) == 1);
    CHECK(s.model().state.units[1] == enemy);
}

TEST_CASE("Task 8.5: the 'R' hotkey opens the rest-and-resupply ladder modal") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    CHECK_FALSE(s.resupplyModalOpen());

    REQUIRE(typeOrderKey(s, h.ctx, 'R'));
    REQUIRE(s.resupplyModalOpen());

    pressEnter(s, h.ctx);  // confirm Full (the default)
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(s.model().state.units[0].mp == 0);  // rest zeroes MP
    CHECK(s.undoEmpty());                     // applyRest CLEARS undo
}

TEST_CASE("Task 8.5: the Rest button opens the SAME modal the hotkey does, via a mouse click") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kRestButtonIndex));
    REQUIRE(s.resupplyModalOpen());
    CHECK(s.resupplyModal()->selectedTier() == SupplyTier::kFull);  // default
}

TEST_CASE("#303: a supply notice cannot hide the turn expiry warning", "[timer263][ladder303]") {
    Harness h;
    ScreenManager manager([](GamePhase) { return std::unique_ptr<Screen>{}; });
    h.ctx.screens = &manager;
    Prefs prefs;
    prefs.timeLimit = TimeLimit::Min5;
    h.ctx.prefs = &prefs;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 0);
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kRestButtonIndex));
    REQUIRE(manager.noticeOpen());
    s.update(h.ctx, 301);
    CHECK_FALSE(s.turnModalOpen());
    s.update(h.ctx, 31);
    CHECK_FALSE(s.resupplyModalOpen());
    manager.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE_FALSE(manager.noticeOpen());
    s.update(h.ctx, 0.01);
    REQUIRE(s.turnModalOpen());
    CHECK(BattleScreenTestApi::turnModalText(s) == "Time just ran out.");
}

TEST_CASE("#303 Rest and Dig In require a choice, or proceed at No without a ladder", "[ladder303]") {
    for (bool digIn : {false, true}) {
        // 3/8 supply, strength 77, supply cost 5. Half costs 48, Full costs 240.
        for (int pool : {-1, 0, 47, 48, 239, 240}) {
            CAPTURE(digIn, pool);
            Harness h;
            BattleModel m = makeTestModel();
            m.state.units[0].supply = 3;
            BattleScreen s(std::move(m));
            s.enter(h.ctx);
            pressEnter(s, h.ctx);
            BattleScreenTestApi::setSupplyPoolForTest(s, 0, pool);
            REQUIRE(pressHudButton(s, h.ctx, digIn ? BattleHud::kDigInButtonIndex : BattleHud::kRestButtonIndex));
            REQUIRE(s.resupplyModalOpen() == (pool >= 48));
            if (s.resupplyModalOpen()) {
                CHECK(s.resupplyModal()->selectedTier() == (pool < 240 ? SupplyTier::kHalf : SupplyTier::kFull));
                s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
                REQUIRE(s.resupplyModalOpen());
                CHECK(s.model().state.units[0].mp == 5);
                pressEnter(s, h.ctx);
            }
            CHECK_FALSE(s.resupplyModalOpen());
            CHECK(s.model().state.units[0].mp == 0);
            CHECK(s.model().state.units[0].dugIn == digIn);
            CHECK(s.model().state.units[0].supply == (pool < 48 ? 3 : pool < 240 ? 4 : 8));
            CHECK(s.model().state.supplyPool[0] == pool - (pool < 48 ? 0 : pool < 240 ? 48 : 240));
        }
    }
}

TEST_CASE("Task 8.5: end-turn's bulk-resupply modal actually debits the pool and resupplies "
         "the unmoved unit before the handover") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    REQUIRE(s.model().state.units[0].supply == 0);  // BattleUnit's default in this fixture

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    REQUIRE(s.resupplyModalOpen());
    CHECK(s.resupplyModal()->selectedTier() == SupplyTier::kFull);
    pressEnter(s, h.ctx);  // confirm Full

    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(s.model().state.units[0].supply == 8);   // Full == weapon 501's own capacity
    CHECK(s.model().state.supplyPool[0] < 10000);  // pool debited
    REQUIRE(s.turnModalOpen());                    // finishEndTurn() still ran afterward
}

TEST_CASE("Stage 8 W3 fix round (quality review CRITICAL catch): the HUMAN end-turn path -- "
         "pressing 'T', confirming the bulk-resupply modal -- ALSO runs the idle-unit "
         "auto-rest sweep, not just the AI path. This drives the real handleEvent()/modal "
         "flow, NOT restIdleUnits directly, so it would have caught the pre-fix bug "
         "where battle_screen.cpp's own confirm handler called endTurnBulkResupply "
         "straight, bypassing the sweep entirely for a human player") {
    Harness h;
    // Fixed seed for the other draws; the rest gains below are the fixed roller's f(8, 65) = 5.
    BattleScreen s(makeTestModel(), /*rngSeed=*/1);
    s.enter(h.ctx);
    pressEnter(s, h.ctx);  // dismiss the opening handover modal
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);

    // A high-u7 leader wired directly onto unit 0's state so the FUN_00466640
    // rest/dig-in cap (Stage 9 Task 10) doesn't crush the stat7/8 rise this
    // test's own point is to observe -- makeTestModel()'s own roster carries
    // no leaders (shared by many other tests, left untouched here), so this
    // one test adds a LeaderState directly rather than widening that fixture.
    {
        BattleState& st = BattleScreenTestApi::modelForTest(s).state;
        LeaderState commander;
        commander.u7 = 99;
        st.leaders.push_back(commander);
        st.units[0].leaderIdx = int(st.leaders.size()) - 1;
    }

    const int mpBefore = s.model().state.units[0].mp;
    REQUIRE(mpBefore > 0);  // idle -- never moved, still at its full allotment (the sweep's own gate)
    const int stat7Before = s.model().state.units[0].stat7;
    const int stat8Before = s.model().state.units[0].stat8;

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // the SAME menu/hotkey path a human player uses
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);  // confirm Full -- the human's own modal confirm
    CHECK_FALSE(s.resupplyModalOpen());

    // The idle-unit auto-rest sweep's own direct evidence: stat7/stat8 rose
    // (kTerrFxText's own O-Rest/H-Rest=-8/-8 for every row: N 8, f(8, 65) = 5).
    // Before the fix, this unit's stat7/8 stayed FLAT -- the sweep never ran on
    // this path at all.
    CHECK(s.model().state.units[0].stat7 == stat7Before + 5);
    CHECK(s.model().state.units[0].stat8 == stat8Before + 5);
}

TEST_CASE("Task 8.5: cancelling the end-turn bulk modal (Escape) does NOT advance the turn") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s.hud().currentSide() == 0);

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    REQUIRE(s.resupplyModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK_FALSE(s.turnModalOpen());
    CHECK(s.hud().currentSide() == 0);  // the half never advanced
}

// --- Task 13: auto-select by org/class priority, and camera centring -----

TEST_CASE("Task 13: auto-select honors class priority over roster order", "[battle_screen]") {
    Harness h;
    ScenarioSet set = makeBareMap();

    OrgRecord org;
    org.id = 100;
    org.side = 0;
    org.orgLevel = 0;
    org.corpsOrgId = 100;

    // Roster index 0: class 1 (LOWEST priority group). Roster index 1: class
    // 4 (HIGHEST). Both otherwise equally eligible (same side/org, on board,
    // move points remaining) -- the disassembly-pinned rule scans by class
    // priority FIRST, roster order only breaks ties WITHIN a class, so index
    // 1 must win despite coming second in the roster.
    UnitRecord loPriority;
    loPriority.id = 1;
    loPriority.side = 0;
    loPriority.hexId = 300;  // col 3, row 0
    loPriority.arrivalTurn = 0;
    loPriority.movePoints = 3;
    loPriority.unitTypeId = 9002;  // class 1
    loPriority.orgNodeId = org.id;
    UnitRecord hiPriority;
    hiPriority.id = 2;
    hiPriority.side = 0;
    hiPriority.hexId = 600;  // col 6, row 0
    hiPriority.arrivalTurn = 0;
    hiPriority.movePoints = 3;
    hiPriority.unitTypeId = 9001;  // class 4
    hiPriority.orgNodeId = org.id;

    set.roster = resolveTestRoster({loPriority, hiPriority}, {org});
    BattleModel m = buildFixtureModel(std::move(set));

    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().selectedUnit.has_value());
    // Both units are placed (arrivalTurn 0), so state.units order matches
    // roster order 1:1 here -- state index 1 == roster index 1.
    CHECK(*s.model().selectedUnit == 1);  // hiPriority: class 4 outranks roster order
}

TEST_CASE("Task 13: auto-select skips reinforcements, spent units, and units outside the org",
         "[battle_screen]") {
    Harness h;
    ScenarioSet set = makeBareMap();

    OrgRecord org;
    org.id = 100;
    org.side = 0;
    org.orgLevel = 0;
    org.corpsOrgId = 100;

    // All four candidates are class 4 (top priority group) and side 0; only
    // one (index 3) clears every other 00449cb0.c gate.
    UnitRecord reinforcement;  // arrivalTurn >= 1 -> not on the map yet
    reinforcement.id = 1;
    reinforcement.side = 0;
    reinforcement.hexId = 100;
    reinforcement.arrivalTurn = 3;
    reinforcement.movePoints = 3;
    reinforcement.unitTypeId = 9001;
    reinforcement.orgNodeId = org.id;

    UnitRecord spent;  // movePoints <= 0 -> excluded
    spent.id = 2;
    spent.side = 0;
    spent.hexId = 200;
    spent.arrivalTurn = 0;
    spent.movePoints = 0;
    spent.unitTypeId = 9001;
    spent.orgNodeId = org.id;

    UnitRecord outsideOrg;  // orgNodeId doesn't resolve to any org record
    outsideOrg.id = 3;
    outsideOrg.side = 0;
    outsideOrg.hexId = 300;
    outsideOrg.arrivalTurn = 0;
    outsideOrg.movePoints = 3;
    outsideOrg.unitTypeId = 9001;
    outsideOrg.orgNodeId = 99999;  // no matching OrgRecord

    UnitRecord eligible;
    eligible.id = 4;
    eligible.side = 0;
    eligible.hexId = 400;
    eligible.arrivalTurn = 0;
    eligible.movePoints = 3;
    eligible.unitTypeId = 9001;
    eligible.orgNodeId = org.id;

    set.roster = resolveTestRoster({reinforcement, spent, outsideOrg, eligible}, {org});
    BattleModel m = buildFixtureModel(std::move(set));

    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().selectedUnit.has_value());
    // eligible is roster index 3, the only candidate clearing every gate --
    // but `reinforcement` (roster index 0, arrivalTurn 3) never enters
    // state.units, so state index space is [spent=0, outsideOrg=1,
    // eligible=2]; selectedUnit is a state.units index (Task 6).
    CHECK(*s.model().selectedUnit == 2);
}

TEST_CASE("Task 13: enter() centres the camera on the auto-selected unit per FUN_004b7660",
         "[battle_screen]") {
    Harness h;
    BattleScreen s(makeTestModel(/*side=*/0));
    s.enter(h.ctx);
    REQUIRE(s.camera() != nullptr);
    // scrollTo(col - 13/2, row - 7/2) = scrollTo(col-6, row-3): the
    // Confederate unit sits at hex 505 (col 5, row 5) -> (-1, 2), clamped to
    // (0, 2) by Camera's own [0,maxScrollCol] clamp (30x30 map, plenty of
    // room on the row axis).
    CHECK(s.camera()->scrollCol() == 0);
    CHECK(s.camera()->scrollRow() == 2);
}

TEST_CASE("arrow keys scroll one hex step; camera clamps") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the modal first
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(s.camera() != nullptr);

    const int col0 = s.camera()->scrollCol();
    const int row0 = s.camera()->scrollRow();

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Right));  // col+1 (input_ScrollMapView case 3)
    CHECK(s.camera()->scrollCol() == col0 + 1);
    CHECK(s.camera()->scrollRow() == row0);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Left));  // col-1 (case 4) — back to start
    CHECK(s.camera()->scrollCol() == col0);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Down));  // row+1 (case 2)
    CHECK(s.camera()->scrollRow() == row0 + 1);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Up));  // row-1 (case 1) — back to start
    CHECK(s.camera()->scrollRow() == row0);

    // Clamp: Home (NW: col-1,row-1) driven far past the map edge holds at 0.
    for (int i = 0; i < 40; ++i) s.handleEvent(h.ctx, UiEvent::key(UiKey::Home));
    CHECK(s.camera()->scrollCol() == 0);
    CHECK(s.camera()->scrollRow() == 0);
}

TEST_CASE("Stage 6 BUG 3a: map-level Escape opens the abort-confirm (NOT "
          "previousPhase); Yes routes to the main menu") {
    Harness h;
    RecordingScreenManager rec;
    rec.cannedPrevious = GamePhase::Briefing;  // the real previousPhase from Battle
    h.ctx.screens = &rec;

    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss modal (it swallows Escape too)
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));

    // Escape must NOT drop into requestPhase(previousPhase()) -- from Battle that
    // is Briefing, whose consumed one-shot handoff sends the factory to the grey
    // BlankScreen fallback that then quits the app (BUG 3a; reproduced in
    // screen_manager_test). It opens the SAME abort-confirm File->New uses.
    REQUIRE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK(BattleScreenTestApi::confirmModal(s)->message() == "Do you wish to abort the game in progress?");
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change until confirmed
    CHECK_FALSE(h.ctx.quitRequested);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK(rec.lastRequested == GamePhase::MainMenu);  // main menu, NOT Briefing/previousPhase
    CHECK_FALSE(h.ctx.quitRequested);
}

TEST_CASE("Stage 6 BUG 3a: cancelling the map-Escape abort (No/Escape) resumes "
          "the battle unchanged") {
    Harness h;
    RecordingScreenManager rec;
    rec.cannedPrevious = GamePhase::Briefing;
    h.ctx.screens = &rec;

    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss opening modal
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // open abort-confirm
    REQUIRE(BattleScreenTestApi::confirmModalOpen(s));

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK_FALSE(rec.lastRequested.has_value());  // battle continues; no phase change
    CHECK_FALSE(h.ctx.quitRequested);
}

TEST_CASE("Escape while the turn modal is open dismisses the modal, not the screen") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;

    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    REQUIRE(s.turnModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(s.turnModalOpen());          // modal consumed the Escape
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change yet
}

TEST_CASE("a missing PICS/SPREAD tree shows a notice instead of crashing") {
    TempDir dir{"battle_screen_missing"};
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ctx.paths = GameDataPaths{dir.path()};  // empty: no PICS/, no SPREAD/
    // ctx.music is left null, so this doesn't cover "a failed enter() never
    // starts a track" (battle_screen.cpp only calls ctx.music->play() once
    // every risky load above has succeeded). MusicPlayer is concrete and
    // SDL-audio-backed, not an interface with a recording double the way
    // ScreenManager has RecordingScreenManager — even a real instance can't
    // distinguish "play() never called" from "play() called but failed for
    // lack of SDL_INIT_AUDIO" via playing() alone (both leave it empty), so
    // asserting on it here would be a placebo, not real coverage.

    BattleScreen s(makeTestModel());
    REQUIRE_NOTHROW(s.enter(ctx));
    CHECK(rec.noticeShown);
    CHECK_FALSE(s.turnModalOpen());  // never built — assetsLoaded_ stayed false

    IndexedFramebuffer fb;
    REQUIRE_NOTHROW(s.render(ctx, fb));  // camera_/renderer_ unset; must not crash
}

// --- turnScheduleIsNight / battleTurnCount --------------------------------

TEST_CASE("turnScheduleIsNight reads the TURNTIME.TXT second column") {
    Harness h;
    CHECK_FALSE(turnScheduleIsNight(h.ctx.paths, 0));  // "7:00\t0"
    CHECK_FALSE(turnScheduleIsNight(h.ctx.paths, 1));  // "10:00\t0"
    CHECK(turnScheduleIsNight(h.ctx.paths, 2));        // "20:00\t1"
    CHECK_FALSE(turnScheduleIsNight(h.ctx.paths, -1));  // out of range -> false, no throw
    CHECK_FALSE(turnScheduleIsNight(h.ctx.paths, 99));
}

TEST_CASE("turnScheduleCueRow maps TURNTIME.TXT's column-2 value to the SOUNDFX.TXT ambience row "
         "[RE av.md Stage 7 Task 10 -- state_AdvanceTurnCampaign's 004bf710 own audio_StartSample "
         "cue, raw-disasm-recovered args at 004bfd0e-004bfd23]") {
    TempDir dir{"turn_schedule_cue"};
    fs::create_directories(dir / "SPREAD");
    writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", "7:00\t0\r\n3:00\t1\r\n6:00\t2\r\n19:00\t3\r\n");
    const GameDataPaths paths{dir.path()};

    CHECK_FALSE(turnScheduleCueRow(paths, 0).has_value());     // column 0 -- no cue, the common case
    REQUIRE(turnScheduleCueRow(paths, 1).has_value());
    CHECK(*turnScheduleCueRow(paths, 1) == kSoundFxNightRow);  // column 1 -> Night.wav
    REQUIRE(turnScheduleCueRow(paths, 2).has_value());
    CHECK(*turnScheduleCueRow(paths, 2) == kSoundFxDawnRow);   // column 2 -> Dawn.wav
    REQUIRE(turnScheduleCueRow(paths, 3).has_value());
    CHECK(*turnScheduleCueRow(paths, 3) == kSoundFxDuskRow);   // column 3 -> Dusk.wav
    CHECK_FALSE(turnScheduleCueRow(paths, -1).has_value());    // out of range -> nullopt, no throw
    CHECK_FALSE(turnScheduleCueRow(paths, 99).has_value());
}

TEST_CASE("battleTurnCount applies the scf.md formula") {
    Harness h;
    ScenarioInfo info;
    info.firstTurn = GameDate{6, 1, 1862, 4};
    info.lastTurn = GameDate{6, 3, 1862, 10};  // 2 calendar days later
    // (10-4) + 2*3 + 1 = 13 (kTurnTimeText has 3 rows -> g_NumTurns = 3).
    CHECK(battleTurnCount(h.ctx.paths, info) == 13);
}

// --- Corpus: real BULL1 ground truth (battlefield.md "Turn 1 out of 48") --

namespace {
fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }
}  // namespace

TEST_CASE("corpus: BULL1's real ftime/ltime/dates produce battlefield.md's captured turn count",
         "[corpus]") {
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());

    const GameDataPaths paths{root};
    const ScenarioInfo info = loadScenarioInfo(paths.scenarioDir() / "BULL1.SCF");
    // Hand-computed from the shipped BULL1.SCF (ftime=8, ltime=26, fday=20,
    // lday=21, same month/year -> daySpan=1) and the shipped 29-row
    // TURNTIME.TXT: (26-8) + 1*29 + 1 = 48 — battlefield.md's captured
    // "Turn 1 out of 48". Hardcoded, not re-derived through battleTurnCount's
    // own machinery.
    CHECK(battleTurnCount(paths, info) == 48);
    // BULL1's ftime=8 row ("10:00") is daytime — matches battlefield.md's
    // "This session was daytime" (unitgfx.md Q2).
    CHECK_FALSE(turnScheduleIsNight(paths, info.firstTurn.hour));
}

TEST_CASE("corpus: the real TURNTIME.TXT/SOUNDFX.TXT rows produce the pinned Dawn/Dusk/Night cue, "
         "and all three WAVs actually ship [RE av.md Stage 7 Task 10]", "[corpus]") {
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};

    // Row 0 ("3:00", col2=1) -> Night; row 1 ("6:00", col2=2) -> Dawn; row 26
    // ("19:00", col2=3) -> Dusk -- the shipped TURNTIME.TXT's own real data
    // (re/notes/av.md's Task 10 corpus citation), independent of the
    // synthetic fixture the pure-mapping test above uses.
    REQUIRE(turnScheduleCueRow(paths, 0).has_value());
    CHECK(*turnScheduleCueRow(paths, 0) == kSoundFxNightRow);
    REQUIRE(turnScheduleCueRow(paths, 1).has_value());
    CHECK(*turnScheduleCueRow(paths, 1) == kSoundFxDawnRow);
    REQUIRE(turnScheduleCueRow(paths, 26).has_value());
    CHECK(*turnScheduleCueRow(paths, 26) == kSoundFxDuskRow);

    // The row INDEX -> FILENAME join, straight off the shipped SOUNDFX.TXT
    // (its own first three data rows, in file order): confirms
    // kSoundFxDawnRow/DuskRow/NightRow actually resolve to Dawn.wav/Dusk.wav/
    // Night.wav, not just some other row.
    const SoundFxTable soundFx = loadSoundFx(paths.spreadDir() / "SOUNDFX.TXT");
    REQUIRE(soundFx.rowFilename(kSoundFxDawnRow) != nullptr);
    CHECK(*soundFx.rowFilename(kSoundFxDawnRow) == "Dawn.wav");
    REQUIRE(soundFx.rowFilename(kSoundFxDuskRow) != nullptr);
    CHECK(*soundFx.rowFilename(kSoundFxDuskRow) == "Dusk.wav");
    REQUIRE(soundFx.rowFilename(kSoundFxNightRow) != nullptr);
    CHECK(*soundFx.rowFilename(kSoundFxNightRow) == "Night.wav");

    // And the files themselves ship (unlike the streamed-speech event WAVs /
    // endgame SMKs av.md's Task 10 micro-pins document as ABSENT from this
    // corpus -- checked against a fresh mount of the actual retail ISO too,
    // not just this extraction -- this trio is the real, live, asset-backed
    // mechanism, deliberately the only one this test asserts existence for).
    // Case-insensitive resolve (gamedata/resolve_sibling.h), same tolerance
    // ctx.sfx->play()'s own SfxPlayer::play() uses -- the shipped corpus is
    // uppercase (DAWN.WAV) while SOUNDFX.TXT's own filename token is mixed
    // case (Dawn.wav); a plain fs::exists() would be case-sensitive-filesystem-
    // dependent (CI-fragile) where this helper is not.
    CHECK_NOTHROW(resolveSiblingCaseInsensitive(paths.soundDir(), "Dawn.wav"));
    CHECK_NOTHROW(resolveSiblingCaseInsensitive(paths.soundDir(), "Dusk.wav"));
    CHECK_NOTHROW(resolveSiblingCaseInsensitive(paths.soundDir(), "Night.wav"));
}

TEST_CASE("corpus: the four endgame movies video_PlayEndgameSmk (00458ec0) names are absent from the "
         "shipped product (av.md's Task 10 corpus note). The port no longer plays them: the original's only "
         "caller is the dead 00458d30 (pins-flow.md headline 2)", "[corpus]") {
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};

    for (const char* name : {"winc.smk", "losec.smk", "winu.smk", "loseu.smk"}) {
        INFO("clip " << name);
        CHECK_THROWS(resolveSiblingCaseInsensitive(paths.videoDir(), name));
    }
}

TEST_CASE("corpus: BattleScreen hands the HUD its terrain tables: BULL1 unit 1003's row 2 draws the Cvr "
          "and Morale lines",
          "[corpus]") {
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    AppContext ctx;
    const GameDataPaths paths{root};
    ctx.paths = paths;
    const IndexedImage fontSheet = loadLbm(paths.picsDir() / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kMenuFontSpec));
    ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kSmallFontSpec));
    ctx.terrainDataFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kTerrainDataFontSpec));
    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    m.playerSide = 0;
    BattleScreen s(std::move(m));
    s.enter(ctx);
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.hud().lastSelected(0).has_value());

    IndexedFramebuffer compact;
    s.render(ctx, compact);
    s.handleEvent(ctx, UiEvent::mouseDown(263, 386));  // the left terrain rect (226,369,75,34)
    REQUIRE(s.hud().rowExpanded(0, BattleHud::PanelRow::kTerrain));
    IndexedFramebuffer expanded;
    s.render(ctx, expanded);
    // Below the Height line (+4..+0xc) only the Cvr and Morale lines draw, and
    // only with the terrain tables attached.
    int changed = 0;
    for (int y = 369 + 0xd; y < 369 + 0x1d; ++y)
        for (int x = 226 + 7; x < 226 + 75; ++x) changed += compact.pixel(x, y) != expanded.pixel(x, y);
    CHECK(changed > 0);
}

TEST_CASE("corpus: the Confederate opening auto-selects Potomac Army and centres per FUN_004b7660 "
         "(battlefield.md SELECTION LOGIC / CAMERA CENTRING)",
         "[corpus]") {
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());

    // scrollTo(col - 6, row - 3): the port's formula, not the oracle. BULL2H is the scenario of
    // oracle shots 13-23 (#147): unit 1015 at (69,46) scrolls to (63,43). battlefield.md measured
    // those shots' minimap viewport at cols 63-76 (63.5-76.3) and a top row of ~44 (shot 23) or
    // 44.7 (shot 13), so the rows differ by 1 to 1.7, unexplained.
    struct Case {
        const char* scenario;
        int unitId, scrollCol, scrollRow;
    };
    for (const Case& c : {Case{"BULL1.NSC", 1003, 55, 31}, Case{"BULL2H.NSC", 1015, 63, 43}}) {
        CAPTURE(c.scenario);
        AppContext ctx;
        const GameDataPaths paths{root};
        ctx.paths = paths;
        BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / c.scenario));
        m.playerSide = 0;  // Confederate (scf.md "first_player" convention)

        BattleScreen s(std::move(m));
        s.enter(ctx);
        s.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // dismiss the turn modal

        REQUIRE(s.model().selectedUnit.has_value());
        // selectedUnit is a state.units index (Task 6); join back to the roster
        // via BattleUnit::rosterIndex for the display fields this test checks.
        const BattleUnit& selectedUnit = s.model().state.units[size_t(*s.model().selectedUnit)];
        const UnitRecord& selected = s.model().set.roster.units[size_t(selectedUnit.rosterIndex)];
        CHECK(selected.id == c.unitId);  // Beauregard's HQ
        CHECK(selected.name == "Potomac Army");

        REQUIRE(s.camera() != nullptr);
        CHECK(s.camera()->scrollCol() == c.scrollCol);
        CHECK(s.camera()->scrollRow() == c.scrollRow);
    }
}

// #103: the half-start auto-select draws the picked unit (004bf710 4bff4f -> 004b7660 -> 0049de60), and the
// panel draw stores a refreshed stat9 (0049d120 49d31b). The original's own dumps after the opening, before any
// order (gitignored, under the root checkout's re/extracted/): BULL1 `dyntrace-2026-07-11/roster.bin` holds 43
// records, every stat9 90 but 1003's 77; HARDEE1 `dyntrace-oracle-w3/..._baseline.roster.bin` every stat9 90
// but 1017's 76. Shot 13 (BULL2H 1015, #147) shows a 39-row morale meter: (stat9 + 1) / 2 = 39.
TEST_CASE("corpus: the opening auto-select stores the selected unit's refreshed stat9 and no other (#103)",
          "[corpus][stage37]") {
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    struct Case {
        const char* scenario;
        int unitId, stat9;
    };
    for (const Case& c : {Case{"BULL1.NSC", 1003, 77}, Case{"HARDEE1.NSC", 1017, 76}, Case{"BULL2H.NSC", 1015, 77}}) {
        CAPTURE(c.scenario);
        AppContext ctx;
        const GameDataPaths paths{root};
        ctx.paths = paths;
        BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / c.scenario));
        m.playerSide = 0;
        const std::vector<BattleUnit> atLoad = m.state.units;
        BattleScreen s(std::move(m));
        s.enter(ctx);
        s.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // dismiss the turn modal

        REQUIRE(s.model().selectedUnit.has_value());
        const int sel = *s.model().selectedUnit;
        const auto& units = s.model().state.units;
        CHECK(s.model().set.roster.units[size_t(units[size_t(sel)].rosterIndex)].id == c.unitId);
        CHECK(units[size_t(sel)].stat9 == c.stat9);
        for (size_t i = 0; i < units.size(); ++i)
            if (int(i) != sel) CHECK(units[i].stat9 == atLoad[i].stat9);
    }
}

// #103 on restore: the save carries the stored stat9 values, and a restored battle reaches noteSelection
// through the same opening auto-select, so no save field is needed. The original's load (0040bfa0) then
// re-selects the saved selection at 40c5c6, a second store. The fixture (bull1-v1-main-51635ef.sav,
// corpus_battle_test.cpp) is a fresh BULL1 state saved with no selection; the second case sets one as a
// save holding 1006 would (restoreBattle copies SaveGame::selectedUnit into the model).
TEST_CASE("corpus: a restored battle stores at the opening auto-select and at the saved selection (#103)",
          "[corpus][stage37][save]") {
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    std::string err;
    const std::optional<SaveGame> save = loadSaveFile(
        fs::path(CWG2_REPO_ROOT) / "engine" / "tests" / "fixtures" / "bull1-v1-main-51635ef.sav", &err);
    INFO(err);
    REQUIRE(save);
    REQUIRE_FALSE(save->selectedUnit.has_value());
    for (const bool savedSelection : {false, true}) {
        CAPTURE(savedSelection);
        RestoredBattle restored = restoreBattle(*save, loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"),
                                                loadTileInfo(paths.spreadDir() / "TILEINFO.TXT"));
        restored.model.playerSide = 0;
        const BattleModel& rm = restored.model;
        const std::optional<int> autoIdx = unitIndexByRosterId(rm.state, rm.set.roster, 1003);
        const std::optional<int> savedIdx = unitIndexByRosterId(rm.state, rm.set.roster, 1006);
        REQUIRE(autoIdx.has_value());
        REQUIRE(savedIdx.has_value());
        if (savedSelection) restored.model.selectedUnit = savedIdx;
        const std::vector<BattleUnit> atLoad = rm.state.units;
        REQUIRE(atLoad[size_t(*autoIdx)].stat9 == 90);
        REQUIRE(atLoad[size_t(*savedIdx)].stat9 == 90);
        AppContext ctx;
        ctx.paths = paths;
        BattleScreen s(std::move(restored.model), 1, 2, &restored.screen);
        s.enter(ctx);
        s.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // dismiss the turn modal
        const auto& units = s.model().state.units;
        CHECK(s.model().selectedUnit == (savedSelection ? savedIdx : autoIdx));
        CHECK(units[size_t(*autoIdx)].stat9 == 77);
        CHECK(units[size_t(*savedIdx)].stat9 == (savedSelection ? 71 : 90));
        for (size_t i = 0; i < units.size(); ++i)
            if (int(i) != *autoIdx && int(i) != *savedIdx) CHECK(units[i].stat9 == atLoad[i].stat9);
    }
}

// #103: a selection with no order stores. Between the session's after-attack-1 and after-attack-2 dumps
// (re/dumps/dyntrace-oracle-w3) HARDEE1 1019 changes only stat9, 90 -> 77, at 7061 with stat7 / stat8 /
// stat10 / stat11 84 / 79 / 70 / 63 (the loaded values): the player selected it. The session's 1019 is at
// 7061 in every dump (melee_oracle_fixture.h kOracleBoard); the shipped .UDT starts it at 7159.
TEST_CASE("corpus: a selection with no order stores the unit's refreshed stat9 (HARDEE1 1019, #103)",
          "[corpus][stage37]") {
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    AppContext ctx;
    const GameDataPaths paths{root};
    ctx.paths = paths;
    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "HARDEE1.NSC"));
    m.playerSide = 0;
    const std::optional<int> idx = unitIndexByRosterId(m.state, m.set.roster, 1019);
    REQUIRE(idx.has_value());
    const BattleUnit& atLoad = m.state.units[size_t(*idx)];
    REQUIRE(atLoad.stat7 == 84);
    REQUIRE(atLoad.stat8 == 79);
    REQUIRE(atLoad.stat9 == 90);
    REQUIRE(atLoad.stat10 == 70);
    REQUIRE(atLoad.stat11 == 63);
    REQUIRE(m.state.unitsAt(7061).empty());
    m.state.moveUnit(*idx, 7061);
    BattleScreen s(std::move(m));
    s.enter(ctx);
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // the opening auto-select picks 1017
    REQUIRE(s.devSelectHex(7061));
    CHECK(s.model().state.units[size_t(*idx)].stat9 == 77);
}

TEST_CASE("corpus: cursor is the sword over the map, the hand over the bottom "
         "bar and the minimap", "[corpus]") {
    // The real cursor sheet (MOUSE02.LBM) only exists in the shipped corpus —
    // Harness's synthetic PICS tree doesn't carry it, so ctx.cursor is loaded
    // straight from the corpus path here, independent of the Harness's own
    // (synthetic) ctx.paths that BattleScreen::enter() reads everything else
    // from.
    const fs::path root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());

    Harness h;
    h.ctx.cursor = SpriteCursor::load(GameDataPaths{root}.picsDir());

    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss modal
    REQUIRE(s.camera() != nullptr);

    s.handleEvent(h.ctx, UiEvent::mouseMove(50, 200));  // open map, away from any chrome
    CHECK(h.ctx.cursor->shape() == 1);  // kPlaceholderSwordCursorFrame

    s.handleEvent(h.ctx, UiEvent::mouseMove(10, 400));  // inside BattleHud::bottomBarRect()
    CHECK(h.ctx.cursor->shape() == 0);  // kPlaceholderHandCursorFrame

    s.handleEvent(h.ctx, UiEvent::mouseMove(600, 300));  // inside the floating minimap rect
    CHECK(h.ctx.cursor->shape() == 0);                   // now defaults lower-right ({548,253,92,102})
}

TEST_CASE("#277 leaving the Command Tent restores the battle cursor", "[corpus]") {
    const auto root = corpusRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    Harness h;
    h.ctx.cursor = SpriteCursor::load(GameDataPaths{root}.picsDir());
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kTentButtonIndex));
    REQUIRE(h.ctx.cursor->shape() == 0x14);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK(h.ctx.cursor->shape() == 1);
}

// --- Stage 6 Task 13: Command Tent + report overlay wiring -----------------

TEST_CASE("Task 13: the Command Tent button opens the tent overlay") {
    Harness h;
    RecordingScreenManager mgr;
    h.ctx.screens = &mgr;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss opening modal
    CHECK_FALSE(s.overlayOpen());

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kTentButtonIndex));
    CHECK(s.overlayOpen());
    // The battle underneath is paused (its own events are swallowed) but not
    // torn down -- no phase change was requested.
    CHECK_FALSE(mgr.lastRequested.has_value());
}

TEST_CASE("Task 13: Escape out of the Command Tent returns to the battle") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kTentButtonIndex));
    REQUIRE(s.overlayOpen());

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // tent "return to game"
    CHECK_FALSE(s.overlayOpen());
}

TEST_CASE("Task 13: the tent's casualty and objectives hotspots swap the overlay in place") {
    Harness h;
    RecordingScreenManager mgr;
    h.ctx.screens = &mgr;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kTentButtonIndex));
    REQUIRE(s.overlayOpen());

    // Click the tent's casualty-report hotspot -> the overlay stays open
    // (swapped to the mid-battle report), no phase change, battle intact.
    const Rect cas = CommandTentScreen::hotspotRect(TentHotspot::kCasualty);
    s.handleEvent(h.ctx, UiEvent::mouseDown(cas.x + cas.w / 2, cas.y + cas.h / 2));
    s.handleEvent(h.ctx, UiEvent::mouseUp(cas.x + cas.w / 2, cas.y + cas.h / 2));
    CHECK(s.overlayOpen());
    CHECK_FALSE(mgr.lastRequested.has_value());

    // Dismiss the report -> back to the tent (still an overlay).
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s.overlayOpen());

    // The objectives hotspot swaps to the reused briefing screen (a COPY of the
    // model; no Battle handoff mid-battle) -- overlay stays open, battle intact.
    const Rect obj = CommandTentScreen::hotspotRect(TentHotspot::kObjectives);
    s.handleEvent(h.ctx, UiEvent::mouseDown(obj.x + obj.w / 2, obj.y + obj.h / 2));
    s.handleEvent(h.ctx, UiEvent::mouseUp(obj.x + obj.w / 2, obj.y + obj.h / 2));
    CHECK(s.overlayOpen());
    CHECK_FALSE(mgr.lastRequested.has_value());
}

TEST_CASE("Battle phase changes drain before and after each transition", "[drain305]") {
    Harness h;
    RecordingScreenManager mgr;
    h.ctx.screens = &mgr;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    std::vector<int> sides;
    mgr.setInputDrain([&] { sides.push_back(s.model().state.currentSide); });
    const int side = s.model().state.currentSide;
    SECTION("half handover brackets the side flip") {
        s.devFinishEndTurn(h.ctx);
        CHECK(sides == std::vector<int>{side, 1 - side});
        return;
    }
    SECTION("tent") { s.devOpenCommandTent(h.ctx); }
    SECTION("casualty report") { s.devOpenCasualtyReport(h.ctx); }
    SECTION("objectives") { s.devOpenObjectivesReport(h.ctx); }
    SECTION("result") {
        s.devOpenEndgameReport(h.ctx);
        CHECK(sides == std::vector<int>{side, side});
        return;
    }
    REQUIRE(s.overlayOpen());
    CHECK(sides == std::vector<int>{side, side});
    sides.clear();
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    REQUIRE_FALSE(s.overlayOpen());
    CHECK(sides == std::vector<int>{side, side});
}

TEST_CASE("Stage 46: the tent plays its side's tune and Taps plays over the casualty report; closing "
          "back to the battle re-picks the battle music; the objectives overlay plays id 2 (0043cce0 cases "
          "0x3d2/0x3dc/0x3e0, 004ddd40; #182, #185)") {
    CHECK(std::string(CommandTentScreen::musicTrack(0)) == "DIXIE_C.WAV");  // id 4, Rebel Command Tent
    CHECK(std::string(CommandTentScreen::musicTrack(1)) == "BATCRY_C.WAV");  // id 3, Union Command Tent

    // As the W1-D music cases above: a player over an empty directory self-disables on any play, and
    // stays enabled when nothing is asked of it. Each step swaps in a fresh player.
    Harness h;
    Prefs prefs;
    prefs.music = MusicMode::Historical;
    h.ctx.prefs = &prefs;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    TempDir dir("stage46_overlay_music");
    auto fresh = [&] { return std::make_unique<MusicPlayer>(dir / "no-such-music-subdir"); };

    auto tentMusic = fresh();
    h.ctx.music = tentMusic.get();
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kTentButtonIndex));
    REQUIRE(s.overlayOpen());
    CHECK_FALSE(tentMusic->enabled());  // the tent started its tune

    auto taps = fresh();
    h.ctx.music = taps.get();
    const Rect cas = CommandTentScreen::hotspotRect(TentHotspot::kCasualty);
    s.handleEvent(h.ctx, UiEvent::mouseDown(cas.x + cas.w / 2, cas.y + cas.h / 2));
    s.handleEvent(h.ctx, UiEvent::mouseUp(cas.x + cas.w / 2, cas.y + cas.h / 2));
    CHECK_FALSE(taps->enabled());  // the casualty report started Taps

    auto backToTent = fresh();
    h.ctx.music = backToTent.get();
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the report: back to the tent
    REQUIRE(s.overlayOpen());
    CHECK_FALSE(backToTent->enabled());  // the tent's tune again

    auto objectives = fresh();
    h.ctx.music = objectives.get();
    const Rect obj = CommandTentScreen::hotspotRect(TentHotspot::kObjectives);
    s.handleEvent(h.ctx, UiEvent::mouseDown(obj.x + obj.w / 2, obj.y + obj.h / 2));
    s.handleEvent(h.ctx, UiEvent::mouseUp(obj.x + obj.w / 2, obj.y + obj.h / 2));
    REQUIRE(s.overlayOpen());
    CHECK_FALSE(objectives->enabled());  // 0x3e0's id 2 (#185)

    auto battle = fresh();
    h.ctx.music = battle.get();
    CHECK_FALSE(s.model().intelligenceNoticePending);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // objectives -> the tent
    REQUIRE(s.overlayOpen());
    battle = fresh();
    h.ctx.music = battle.get();
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // the tent's "return to game"
    REQUIRE_FALSE(s.overlayOpen());
    CHECK_FALSE(battle->enabled());  // the battle's scroll tunes again

    // Under No Music none of them plays: each stops instead. The player is seeded as if a tune were
    // playing, so a stop shows as an emptied playing() on a still-enabled player.
    prefs.music = MusicMode::None;
    auto silent = fresh();
    h.ctx.music = silent.get();
    silent->seedPlaybackStateForTest("BATLHYMN.WAV", {}, 0, 0);
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kTentButtonIndex));
    CHECK(silent->playing().empty());
    silent->seedPlaybackStateForTest("BATLHYMN.WAV", {}, 0, 0);
    s.handleEvent(h.ctx, UiEvent::mouseDown(cas.x + cas.w / 2, cas.y + cas.h / 2));
    s.handleEvent(h.ctx, UiEvent::mouseUp(cas.x + cas.w / 2, cas.y + cas.h / 2));
    CHECK(silent->playing().empty());
    silent->seedPlaybackStateForTest("BATLHYMN.WAV", {}, 0, 0);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // the report -> the tent
    CHECK(silent->playing().empty());
    silent->seedPlaybackStateForTest("BATLHYMN.WAV", {}, 0, 0);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // the tent -> the battle
    CHECK_FALSE(s.overlayOpen());
    CHECK(silent->playing().empty());
    CHECK(silent->enabled());
    h.ctx.music = nullptr;
}

TEST_CASE("Task 13: reaching the turn limit routes to the endgame report, then the main menu") {
    Harness h;
    RecordingScreenManager mgr;
    h.ctx.screens = &mgr;
    BattleScreen s(makeTestModel());  // living units; Harness TURNTIME.TXT => 2 total turns
    s.enter(h.ctx);
    pressEnter(s, h.ctx);  // dismiss opening modal (turn 1, side 0)

    // Drive full halves until the battle ends. Each end-turn shows the
    // bulk-resupply modal first (confirm with Enter); a non-terminal half then
    // shows the handover modal (dismiss with Enter). The terminal half (Union
    // ending at turn 2 of 2) opens the endgame report overlay instead.
    auto endNonTerminalHalf = [&] {
        s.handleEvent(h.ctx, UiEvent::ctrl('T'));       // end turn -> bulk-resupply modal
        REQUIRE(s.resupplyModalOpen());
        pressEnter(s, h.ctx);   // confirm resupply -> finishEndTurn
        REQUIRE_FALSE(s.overlayOpen());
        pressEnter(s, h.ctx);   // dismiss the handover modal
    };
    endNonTerminalHalf();  // Conf turn1 -> Union turn1
    endNonTerminalHalf();  // Union turn1 -> Conf turn2
    endNonTerminalHalf();  // Conf turn2 -> Union turn2
    REQUIRE(s.turnModalMessage() == "Union Commander: Prepare to issue orders.\nTurn 2 out of 2");

    // Union ends at turn 2 of 2 -> the battle is over.
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);  // confirm resupply -> checkBattleEnd -> over
    REQUIRE(s.overlayOpen());          // endgame report is up
    CHECK_FALSE(mgr.lastRequested.has_value());  // not routed yet -- two-stage dismissal

    // Two clicks dismiss the endgame report (gameplay.md §11) -> main menu.
    pressEnter(s, h.ctx);
    CHECK_FALSE(mgr.lastRequested.has_value());
    pressEnter(s, h.ctx);
    CHECK(mgr.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("#83: a rally-sweep delete that empties the new side routes finishEndTurn to the endgame report") {
    Harness h;
    RecordingScreenManager mgr;
    h.ctx.screens = &mgr;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);  // dismiss opening modal (turn 1, side 0)

    // The Union's only unit: routed, failing the rally (stat9 1), trapped in the corner hex with
    // every on-map neighbour impassable, so the sweep's forced retreat deletes it.
    BattleModel& m = BattleScreenTestApi::modelForTest(s);
    const size_t u = size_t(*m.state.stateIndexForRoster(1));
    REQUIRE(m.state.units[u].side == 1);
    m.state.moveUnit(int(u), /*toHexId=*/0);
    for (int hex : {1, 100, 101}) cwg2::test::setHarnessHexTerrain(rules_test::hexRef(m.set.map, hex), -1);
    m.state.units[u].outcomeCode = kOutcomeRouted;
    m.state.units[u].stat9 = 1;

    // The half start runs before the handover (4bfc9c's music among it): in hotseat the next tune is the
    // Union's (#159, #236).
    TempDir dir("s48_sweep_music");
    MusicPlayer music(dir / "no-such-music-subdir");
    music.seedPlaybackStateForTest("BONN.WAV", BattleScreen::battleMusicList(false, 0, MusicMode::Historical), 2, 0);
    h.ctx.music = &music;

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));      // end turn -> bulk-resupply modal
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);  // confirm -> finishEndTurn -> endHalf -> sweep
    CHECK(m.state.units[u].outcomeCode == kOutcomeRemoved);
    CHECK(music.playlist() == BattleScreen::battleMusicList(false, 1, MusicMode::Historical));
    h.ctx.music = nullptr;
    // The Union's handover (4bfe9c, #236), then 00497760's no-path removal notice 167 (the swept side is
    // [0x4ed15c]'s), then the endgame report.
    REQUIRE(s.turnModalOpen());
    CHECK_FALSE(s.overlayOpen());
    CHECK(s.model().state.currentSide == 1);
    CHECK(BattleScreenTestApi::turnModalTitle(s) != "NOTICE");
    CHECK(s.turnModalMessage().rfind("Union Commander", 0) == 0);
    pressEnter(s, h.ctx);
    REQUIRE(s.turnModalOpen());
    CHECK(BattleScreenTestApi::turnModalTitle(s) == "NOTICE");
    pressEnter(s, h.ctx);
    REQUIRE(s.overlayOpen());  // the endgame report, with no arrivals or second handover
    CHECK_FALSE(s.turnModalOpen());

    pressEnter(s, h.ctx);
    pressEnter(s, h.ctx);
    CHECK(mgr.lastRequested == GamePhase::MainMenu);
}

// --- #108: the held-hex accrual at the half end ------------------------------

namespace {

// makeTestModel with the Union unit moved to (25,25), far from everything, and a VP pair on each
// side's own hex (owners stamped by the occupants). The fixture's TURNTIME rows 0 and 1 are day.
BattleModel vpAccrualModel() {
    BattleModel m = makeTestModel();
    m.state.moveUnit(*m.state.stateIndexForRoster(1), 2525);  // roster index 1: the Union unit
    m.state.vpOwner[2525] = 1;
    rules_test::hexRef(m.set.map, 505).list8 = {12, 0};
    rules_test::hexRef(m.set.map, 2525).list8 = {0, 20};
    m.state.vpAccrued = m.state.vpHexValue = {200, 100};  // a .SCF seed
    return m;
}
void enterPastOpeningModal(BattleScreen& s, Harness& h) {
    s.enter(h.ctx);
    pressEnter(s, h.ctx);  // dismiss the opening modal (turn 1, side 0)
}

}  // namespace

TEST_CASE("#242: an empty opening queue advances once after notice 401, silently on the AI half", "[empty242]") {
    for (bool computer : {false, true}) {
        CAPTURE(computer);
        Harness h;
        BattleModel m = vpAccrualModel();
        m.state.units[0].mp = 0;
        m.state.aiControlled[0] = computer;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        if (computer) {
            REQUIRE_FALSE(s.turnModalOpen());
            s.update(h.ctx, 0.01);
        } else {
            REQUIRE(s.turnModalOpen());
            CHECK(BattleScreenTestApi::turnModalText(s) == s.turnModalMessage());
            pressEnter(s, h.ctx);
            REQUIRE(s.turnModalOpen());
            CHECK(BattleScreenTestApi::turnModalTitle(s) == "ILLEGAL ACTION");
            CHECK(BattleScreenTestApi::turnModalText(s) ==
                  "Sir, there are no more troops to\nissue orders to! We must sit\n tight until our reinforcements arrive.");
            CHECK(s.model().state.currentSide == 0);
            CHECK_FALSE(s.model().selectedUnit);
            pressEnter(s, h.ctx);
        }
        REQUIRE_FALSE(s.resupplyModalOpen());
        REQUIRE(s.model().state.currentSide == 1);
        CHECK(s.model().state.turn == 1);
        CHECK(s.model().state.vpFromHexes == std::array<int, 2>{0, 0});  // setup flag still set
        REQUIRE(s.turnModalOpen());
        CHECK(BattleScreenTestApi::turnModalText(s) == s.turnModalMessage());
        pressEnter(s, h.ctx);
        CHECK_FALSE(s.turnModalOpen());
        CHECK(s.model().selectedUnit == 1);
    }
}

TEST_CASE("#385: a spent save waits for End Turn, then scores and refreshes movement", "[empty242][save385]") {
    for (const int otherMp : {3, 0}) {
        CAPTURE(otherMp);
        Harness h(kWeaponText, kUnitTypeTextWithMp);
        BattleModel m = vpAccrualModel();
        m.state.units[0].mp = 0;
        m.state.units[1].mp = otherMp;
        const SaveGame saved = BattleScreen(m, 111, 222).buildSaveGame();
        const BattleScreenRestore restore{saved.rngState, saved.aiRngState, {}, "SPENT"};
        BattleScreen s(std::move(m), 111, 222, &restore);
        enterPastOpeningModal(s, h);
        s.update(h.ctx, 0.01);
        const BattleState& state = s.model().state;
        REQUIRE_FALSE(s.turnModalOpen());
        REQUIRE(state.currentSide == 0);
        CHECK(state.turn == 1);
        CHECK(state.units[0].mp == 0);
        CHECK(state.units[1].mp == otherMp);
        CHECK(state.vpFromHexes == std::array<int, 2>{0, 0});

        s.handleEvent(h.ctx, UiEvent::ctrl('T'));
        REQUIRE(s.resupplyModalOpen());
        pressEnter(s, h.ctx);
        REQUIRE(state.currentSide == 1);
        CHECK(state.turn == 1);
        CHECK(state.vpFromHexes == std::array<int, 2>{11, 0});
        CHECK(state.units[1].mp == 5);
        REQUIRE(s.turnModalOpen());
        pressEnter(s, h.ctx);
        CHECK_FALSE(s.turnModalOpen());
        CHECK(s.model().selectedUnit == 1);
    }
}

TEST_CASE("#242: an empty half after setup scores its held hex exactly once", "[empty242]") {
    Harness h;
    BattleModel m = vpAccrualModel();
    // Side 1 holds its hex but has no corps in the opening queue scan.
    m.state.orgs[size_t(m.state.units[1].orgIdx)].level = 1;
    BattleScreen s(std::move(m));
    enterPastOpeningModal(s, h);
    s.devFinishEndTurn(h.ctx);
    REQUIRE(s.model().state.currentSide == 1);
    pressEnter(s, h.ctx);
    REQUIRE(BattleScreenTestApi::turnModalTitle(s) == "ILLEGAL ACTION");
    CHECK(s.model().state.vpFromHexes == std::array<int, 2>{11, 0});
    pressEnter(s, h.ctx);
    CHECK(s.model().state.vpFromHexes == std::array<int, 2>{11, 19});
    CHECK(s.model().state.turn == 2);
    CHECK(s.model().state.currentSide == 0);
}

TEST_CASE("#108: ending a half accrues the ending side's held VP hexes once, after the day drift") {
    Harness h;
    BattleScreen s(vpAccrualModel());
    enterPastOpeningModal(s, h);
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));      // end turn -> bulk-resupply modal
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);  // confirm -> finishEndTurn
    const BattleState& st = s.model().state;
    REQUIRE(st.currentSide == 1);
    // No enemy within 5 of 505 on a day half: 12 drifts to 11 before it is added. Side 1 is untouched.
    CHECK(st.vpPairAt(s.model().set.map, 505) == std::array<int, 2>{11, 0});
    CHECK(st.vpFromHexes == std::array<int, 2>{11, 0});
    CHECK(st.vpAccrued == std::array<int, 2>{211, 100});
    CHECK(st.vpHexValue == std::array<int, 2>{211, 100});
}

TEST_CASE("#108: the last half's accrual lands before the battle-end check, on the human and AI paths") {
    for (bool aiPath : {false, true}) {
        Harness h;
        RecordingScreenManager mgr;
        h.ctx.screens = &mgr;
        BattleScreen s(vpAccrualModel());
        enterPastOpeningModal(s, h);
        BattleModel& m = BattleScreenTestApi::modelForTest(s);
        m.state.turn = battleTurnCount(h.ctx.paths, m.set.info);  // 2: the final turn
        m.state.currentSide = 1;                                   // its second half
        if (aiPath) {
            s.devFinishEndTurn(h.ctx);  // AiTurnDriver::endHalf's path
        } else {
            s.handleEvent(h.ctx, UiEvent::ctrl('T'));
            REQUIRE(s.resupplyModalOpen());
            pressEnter(s, h.ctx);
        }
        REQUIRE(s.overlayOpen());  // the endgame report: the turn limit ended it
        CHECK(m.state.currentSide == 1);  // no flip
        CHECK(m.state.vpFromHexes == std::array<int, 2>{0, 19});
        CHECK(m.state.vpAccrued == std::array<int, 2>{200, 119});
    }
}

TEST_CASE("#108: an elimination end skips the accrual (either side emptied); a turn-limit end keeps it") {
    enum class End { kOwnEliminated, kEnemyEliminated, kTurnLimit };
    for (End end : {End::kOwnEliminated, End::kEnemyEliminated, End::kTurnLimit}) {
        Harness h;
        RecordingScreenManager mgr;
        h.ctx.screens = &mgr;
        BattleScreen s(vpAccrualModel());
        enterPastOpeningModal(s, h);
        BattleModel& m = BattleScreenTestApi::modelForTest(s);
        REQUIRE(m.state.currentSide == 0);
        if (end == End::kOwnEliminated) {
            m.state.units[*m.state.stateIndexForRoster(0)].men = 0;  // the Confederacy's only unit
        } else if (end == End::kEnemyEliminated) {
            m.state.units[*m.state.stateIndexForRoster(1)].men = 0;  // the Union's only unit
        } else {
            m.state.turn = battleTurnCount(h.ctx.paths, m.set.info);
            m.state.currentSide = 1;
        }
        s.devFinishEndTurn(h.ctx);
        REQUIRE(s.overlayOpen());
        if (end == End::kTurnLimit) {
            CHECK(m.state.vpFromHexes == std::array<int, 2>{0, 19});
            CHECK(m.state.vpAccrued == std::array<int, 2>{200, 119});
        } else {
            // 46c810's nested 004bf710 runs with [0x4ed160] = 1: no 0045a8a0 for the ending half (505's 12).
            CHECK(m.state.vpFromHexes == std::array<int, 2>{0, 0});
            CHECK(m.state.vpAccrued == std::array<int, 2>{200, 100});
        }
    }
}

TEST_CASE("End Turn clears undo: the 'T' command's input_SubmitCommand flushes the pending snapshot") {
    Harness h;
    BattleScreen s(makeTestModel());
    enterPastOpeningModal(s, h);
    REQUIRE(*s.model().selectedUnit == 0);
    const ScreenXY sxy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(sxy.x + 35, sxy.y + 30));  // move the Confederate unit
    REQUIRE(s.model().state.units[0].hexId == 506);
    REQUIRE_FALSE(s.undoEmpty());
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);  // confirm -> finishEndTurn
    REQUIRE(s.model().state.currentSide == 1);
    CHECK(s.undoEmpty());  // 44bbd5..44bc04: [0x4f2788] = 0 before the half advances
}

TEST_CASE("#108 report rows: mid-battle = the live 00430c70 scan, endgame = pts_from_VPs") {
    Harness h;
    BattleScreen s(vpAccrualModel());
    enterPastOpeningModal(s, h);
    BattleModel& m = BattleScreenTestApi::modelForTest(s);
    m.state.vpFromHexes = {7, 3};
    const ReportInputs mid = BattleScreenTestApi::reportInputsForTest(s, ReportMode::kMidBattle);
    CHECK(mid.controlledVpHexValue == std::array<int, 2>{12, 20});
    CHECK(mid.vpAccrued == std::array<int, 2>{200, 100});
    m.state.setVpPair(505, {30, 0});
    CHECK(BattleScreenTestApi::reportInputsForTest(s, ReportMode::kMidBattle).controlledVpHexValue ==
          std::array<int, 2>{30, 20});
    const ReportInputs end = BattleScreenTestApi::reportInputsForTest(s, ReportMode::kEndgame);
    CHECK(end.vpFromHexes == std::array<int, 2>{7, 3});
}

// --- Stage 6 Task 14: the battle menu bar ------------------------------------

namespace {
UiEvent clickHeaderOf(const MenuBar& bar, int col) {
    const Rect r = bar.headerRect(col);
    return UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2);
}
UiEvent clickEntryOf(const MenuBar& bar, int col, int entry) {
    const Rect r = bar.entryRect(col, entry);
    return UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2);
}
// The dropdown-entry index whose command matches `cmd` (the tree order is the
// verbatim menu-102 layout, so New/Exit indices aren't fixed constants).
int entryIndexOf(const MenuBar& bar, int col, int cmd) {
    const auto& entries = bar.columns()[col].entries;
    for (int i = 0; i < static_cast<int>(entries.size()); ++i)
        if (entries[i].command == cmd) return i;
    return -1;
}
}  // namespace

TEST_CASE("Task 14: the HUD menu button toggles the bar and shifts map content") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss opening modal

    REQUIRE(s.camera() != nullptr);
    REQUIRE_FALSE(s.menuBar().barVisible());
    const int yBefore = hexToScreen(*s.camera(), 0, 0).y;
    CHECK(s.camera()->contentTopY() == 0);

    // Click the "Toggle the Menu Bar" button -> bar visible, content shifted
    // down by exactly the bar height (the first map row y moves down kHeight).
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));
    CHECK(s.menuBar().barVisible());
    CHECK(s.camera()->contentTopY() == MenuBar::kHeight);
    CHECK(hexToScreen(*s.camera(), 0, 0).y - yBefore == MenuBar::kHeight);

    // Toggle off -> content shifts back.
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));
    CHECK_FALSE(s.menuBar().barVisible());
    CHECK(s.camera()->contentTopY() == 0);
    CHECK(hexToScreen(*s.camera(), 0, 0).y == yBefore);
}

TEST_CASE("#249: ButtonBar2 refuses the menu toggle before feedback on a blocked half", "[menu249]") {
    const auto check = [](std::array<bool, 2> ai, int current, bool allowed) {
        CAPTURE(ai, current, allowed);
        Harness h;
        installMenuFont(h.ctx);
        BattleModel m = makeTestModel(ai[0] ? 1 : 0);
        m.state.aiControlled = ai;
        m.state.currentSide = current;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE_FALSE(s.turnModalOpen());
        REQUIRE(s.model().state.currentSide == current);
        REQUIRE_FALSE(s.menuBar().barVisible());
        for (bool visible : {false, true}) {
            if (visible) s.devShowMenuBar();
            const int sounds = butpresses(s);
            CHECK(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex) == allowed);
            CHECK(butpresses(s) == sounds + int(allowed));
            CHECK(s.menuBar().barVisible() == (visible != allowed));
        }
    };
    // Every computer half disables the frame, so the click never reaches 004869b0 (#405).
    for (int side : {0, 1}) {
        check({false, false}, side, true);
        check({false, true}, side, side == 0);
        check({true, false}, side, side == 1);
        check({true, true}, side, false);
    }
}

TEST_CASE("Task 14: the menu bar opens the Command Tent directly") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));  // show the bar

    // Officer's Reports (column 3) > Command Tent (entry 0).
    s.handleEvent(h.ctx, clickHeaderOf(s.menuBar(), 3));
    REQUIRE(s.menuBar().openColumn() == 3);
    s.handleEvent(h.ctx, clickEntryOf(s.menuBar(), 3, 0));
    CHECK(s.overlayOpen());
    CHECK_FALSE(s.menuBar().menuOpen());  // dispatch closed the dropdown
}

// #246: menu command 0x9c74 opens the tent when g_CampaignSideFlag == g_CurrentPlayer and
// 004869b0(1) passes (004d03b0, 4d0a7e..4d0a9b); the HUD button (0048a110, zone 0x35a) tests
// 004869b0(1) alone, which the port reads as panelClicksRefused(). The tent shows the current
// player's side (004caeb0:62). The button on the Confederate AI's half while the human plays the
// Union is refused because the frame is disabled on every computer half (#405), as in the original.
namespace {
struct TentOpen {
    bool menu = false, button = false, ctrlC = false;
    int menuSide = -1;
};
enum class TentRoute { kMenu, kButton, kCtrlC };
TentOpen tentOpens(std::array<bool, 2> ai, int playerSide, int currentSide) {
    TentOpen out;
    for (const TentRoute route : {TentRoute::kMenu, TentRoute::kButton, TentRoute::kCtrlC}) {
        Harness h;
        RecordingScreenManager mgr;
        h.ctx.screens = &mgr;
        BattleModel m = makeTestModel(playerSide);
        m.state.aiControlled = ai;
        m.state.currentSide = currentSide;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening handover modal
        REQUIRE_FALSE(s.turnModalOpen());
        REQUIRE(s.model().state.currentSide == currentSide);
        if (route == TentRoute::kCtrlC) {
            s.handleEvent(h.ctx, UiEvent::ctrl('C'));  // accelerator table 107: Ctrl-C -> 0x9c74
            out.ctrlC = s.overlayOpen();
        } else if (route == TentRoute::kMenu) {
            BattleScreenTestApi::dispatchMenuCommandForTest(s, h.ctx, menu_cmd::kCommandTent);
            out.menu = s.overlayOpen();
            if (const auto* tent = dynamic_cast<const CommandTentScreen*>(BattleScreenTestApi::overlayForTest(s)))
                out.menuSide = tent->side();
        } else {
            const bool pressed = pressHudButton(s, h.ctx, BattleHud::kTentButtonIndex);
            out.button = s.overlayOpen();
            CHECK(pressed == out.button);  // a refused click starts no press (004869b0(1) heads 0048a110)
        }
    }
    CHECK(out.ctrlC == out.menu);  // Ctrl-C is the menu command, its gates included
    return out;
}
}  // namespace

// #253 audit: 00486980(1), the tent's menu gate, also refuses Casualty Report 0x9c95 (4d0e41),
// Objectives Report 0x9ca1 (4d13b4) and New 0x9c47 (4d072a), silently. Exit is ungated.
TEST_CASE("#253: vs the AI, the report and New menu items are refused on the AI's half", "[battle_screen]") {
    for (const int current : {0, 1}) {
        const bool ownHalf = current == 1;  // the human plays side 1
        for (const int cmd : {menu_cmd::kCasualtyReport, menu_cmd::kObjectivesReport, menu_cmd::kNew,
                              menu_cmd::kExit}) {
            Harness h;
            installMenuFont(h.ctx);
            RecordingScreenManager mgr;
            h.ctx.screens = &mgr;
            BattleModel m = makeTestModel(/*playerSide=*/1);
            m.state.aiControlled = {true, false};
            m.state.currentSide = current;
            BattleScreen s(std::move(m));
            s.enter(h.ctx);
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening handover modal
            REQUIRE_FALSE(s.turnModalOpen());
            BattleScreenTestApi::dispatchMenuCommandForTest(s, h.ctx, cmd);
            const bool opened = s.overlayOpen() || BattleScreenTestApi::confirmModalOpen(s);
            CAPTURE(current, cmd);
            CHECK(opened == (ownHalf || cmd == menu_cmd::kExit));
        }
    }
}

TEST_CASE("#257: the casualty report carries the last turn's Ending Time", "[battle_screen][stage52]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleModel m = makeTestModel();
    // A date the original's tables hold: July 3, 1863, slot 0 to slot 1.
    m.set.info.firstTurn = GameDate{/*month=*/7, /*day=*/3, /*year=*/1863, /*hour=*/0};
    m.set.info.lastTurn = GameDate{/*month=*/7, /*day=*/3, /*year=*/1863, /*hour=*/1};
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening handover modal
    BattleScreenTestApi::dispatchMenuCommandForTest(s, h.ctx, menu_cmd::kCasualtyReport);
    const auto* report = dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(s));
    REQUIRE(report != nullptr);
    // Two turns over kTurnTimeText's three rows, the last at row 1 ("10:00").
    CHECK(report->turnLine() == "Turn 1 of 2");
    CHECK(report->endingTimeLine() == "Ending Time : 10:00 on July 3, 1863");
}

TEST_CASE("#246: Ctrl-C does not open the tent under the opening handover modal", "[battle_screen]") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    REQUIRE(s.turnModalOpen());
    s.handleEvent(h.ctx, UiEvent::ctrl('C'));
    CHECK_FALSE(s.overlayOpen());
}

TEST_CASE("#246: vs the AI, neither the menu nor the HUD button opens the tent on the AI's half",
          "[battle_screen]") {
    const TentOpen aiHalf = tentOpens({true, false}, /*playerSide=*/1, /*currentSide=*/0);
    CHECK_FALSE(aiHalf.menu);
    CHECK_FALSE(aiHalf.button);
    const TentOpen ownHalf = tentOpens({true, false}, /*playerSide=*/1, /*currentSide=*/1);
    CHECK(ownHalf.menu);
    CHECK(ownHalf.button);
    CHECK(ownHalf.menuSide == 1);
}

TEST_CASE("#246: in hotseat the tent opens on either half, showing the current player's side",
          "[battle_screen]") {
    for (const int current : {0, 1}) {
        CAPTURE(current);
        const TentOpen t = tentOpens({false, false}, /*playerSide=*/0, current);
        CHECK(t.menu);
        CHECK(t.button);
        CHECK(t.menuSide == current);
    }
}

TEST_CASE("#246: with both sides AI the menu opens on the picked side 0's half; the button never does",
          "[battle_screen]") {
    CHECK(tentOpens({true, true}, 0, 0).menu);
    CHECK_FALSE(tentOpens({true, true}, 0, 0).button);  // the frame is disabled on every computer half (#405)
    CHECK_FALSE(tentOpens({true, true}, 1, 0).menu);  // g_CampaignSideFlag 1 != g_CurrentPlayer 0
    CHECK_FALSE(tentOpens({true, true}, 1, 0).button);
    CHECK_FALSE(tentOpens({true, true}, 1, 1).menu);  // 004869b0(1): g_LocalPlayerSide stays 0
    CHECK_FALSE(tentOpens({true, true}, 1, 1).button);
}

// Opens the File menu and clicks the entry whose command is `cmd` (New or Exit),
// leaving its confirm modal up. Shared by the three T15 abort-routing cases.
namespace {
void openAbortConfirm(BattleScreen& s, AppContext& ctx, int cmd) {
    s.enter(ctx);
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // dismiss opening modal
    REQUIRE(pressHudButton(s, ctx, BattleHud::kMenuButtonIndex));           // show the bar
    s.handleEvent(ctx, clickHeaderOf(s.menuBar(), 0));  // File (column 0)
    const int entry = entryIndexOf(s.menuBar(), 0, cmd);
    REQUIRE(entry >= 0);
    s.handleEvent(ctx, clickEntryOf(s.menuBar(), 0, entry));
    REQUIRE(BattleScreenTestApi::confirmModalOpen(s));
}
}  // namespace

TEST_CASE("Task 15: File>Exit confirm shows the verbatim abort string; Yes quits the app") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    rec.cannedPrevious = GamePhase::ScenarioSelect;  // NOT where Exit should go
    h.ctx.screens = &rec;
    BattleScreen s(makeTestModel());
    openAbortConfirm(s, h.ctx, menu_cmd::kExit);

    // Oracle-pinned verbatim prompt (string id 214), same for New and Exit.
    CHECK(BattleScreenTestApi::confirmModal(s)->message() == "Do you wish to abort the game in progress?");
    CHECK_FALSE(h.ctx.quitRequested);            // nothing happens until confirmed
    CHECK_FALSE(rec.lastRequested.has_value());

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK(h.ctx.quitRequested);                  // Exit quits the whole application
    // Mutation check: Exit no longer routes to previousPhase (the old bug).
    CHECK_FALSE(rec.lastRequested.has_value());
}

TEST_CASE("Task 15: File>New confirm; Yes returns to the main menu (not previousPhase)") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    rec.cannedPrevious = GamePhase::ScenarioSelect;  // previousPhase is NOT the target
    h.ctx.screens = &rec;
    BattleScreen s(makeTestModel());
    openAbortConfirm(s, h.ctx, menu_cmd::kNew);

    CHECK(BattleScreenTestApi::confirmModal(s)->message() == "Do you wish to abort the game in progress?");
    CHECK_FALSE(rec.lastRequested.has_value());

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK(rec.lastRequested == GamePhase::MainMenu);  // main menu, NOT ScenarioSelect
    CHECK_FALSE(h.ctx.quitRequested);                 // New never quits the app
}

TEST_CASE("Task 15: No/Escape cancels the abort for both New and Exit") {
    for (int cmd : {menu_cmd::kNew, menu_cmd::kExit}) {
        Harness h;
        installMenuFont(h.ctx);
        RecordingScreenManager rec;
        h.ctx.screens = &rec;
        BattleScreen s(makeTestModel());
        openAbortConfirm(s, h.ctx, cmd);

        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
        CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
        CHECK_FALSE(h.ctx.quitRequested);        // no quit
        CHECK_FALSE(rec.lastRequested.has_value());  // no phase change
    }
}

TEST_CASE("Task 14: the VP-locations menu item toggles the display flag and its tick") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));

    REQUIRE_FALSE(s.menuBar().checked(menu_cmd::kShowVpLocations));

    // Display (column 2): find the "Show Victory Point Locations" row.
    const std::vector<MenuEntry>& disp = s.menuBar().columns()[2].entries;
    int vpRow = -1;
    for (int i = 0; i < static_cast<int>(disp.size()); ++i)
        if (disp[size_t(i)].command == menu_cmd::kShowVpLocations) vpRow = i;
    REQUIRE(vpRow >= 0);

    s.handleEvent(h.ctx, clickHeaderOf(s.menuBar(), 2));
    s.handleEvent(h.ctx, clickEntryOf(s.menuBar(), 2, vpRow));
    CHECK(s.menuBar().checked(menu_cmd::kShowVpLocations));  // highlight VP locations on the Overview
}

TEST_CASE("#283: HUD End Turn and Undo cannot interfere with a computer opening or handover", "[hud283]") {
    for (int computerSide : {0, 1}) {
        CAPTURE(computerSide);
        Harness h;
        BattleModel m = makeTestModel(1 - computerSide);
        m.state.aiControlled[computerSide] = true;
        BattleScreen s(std::move(m));
        enterPastOpeningModal(s, h);
        if (computerSide == 1) {
            s.devFinishEndTurn(h.ctx);
            drainAllModals(h, s);
        }
        REQUIRE(s.model().state.currentSide == computerSide);
        // The fixture has one unit per side, indexed by side. Give Undo a real order.
        REQUIRE(s.aiSelectUnit(computerSide));
        REQUIRE(s.devIssueFormationToggle().ok);
        REQUIRE_FALSE(s.undoEmpty());
        const BattleState before = s.model().state;
        CHECK_FALSE(pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
        CHECK_FALSE(s.undoEmpty());
        CHECK_FALSE(pressHudButton(s, h.ctx, BattleHud::kEndTurnButtonIndex));
        CHECK_FALSE(s.resupplyModalOpen());
        CHECK(s.model().state == before);
    }
}

TEST_CASE("#458: the computer half hides the sprite until control returns", "[cursor458]") {
    for (int computerSide : {0, 1}) DYNAMIC_SECTION("computer side " << computerSide) {
        Harness h;
        writeMinimalLbm(h.dir / "PICS" / "MOUSE02.LBM", 640, 480, /*fillIndex=*/37);
        h.ctx.cursor = SpriteCursor::load(h.ctx.paths.picsDir());
        ScreenManager screens([&](GamePhase phase) -> std::unique_ptr<Screen> {
            if (phase != GamePhase::Battle) return nullptr;
            BattleModel m = makeTestModel(1 - computerSide);
            m.state.aiControlled[computerSide] = true;
            return std::make_unique<BattleScreen>(std::move(m));
        });
        h.ctx.screens = &screens;
        screens.requestPhase(GamePhase::Battle);
        screens.applyPending(h.ctx);
        auto& s = static_cast<BattleScreen&>(*screens.current());
        IndexedFramebuffer fb;
        auto checkSprite = [&](bool visible) {
            CHECK(h.ctx.cursor->visible() == visible);
            fb.clear(0);
            h.ctx.cursor->draw(fb, 50, 200);
            CHECK(fb.pixel(50, 200) == (visible ? 37 : 0));
        };
        if (computerSide == 1) {
            screens.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            screens.handleEvent(h.ctx, UiEvent::mouseMove(50, 200));
            checkSprite(true);
            s.devFinishEndTurn(h.ctx);
        }
        REQUIRE(s.model().state.currentSide == computerSide);
        checkSprite(false);
        drainAllModals(h, s);
        screens.handleEvent(h.ctx, UiEvent::mouseMove(600, 300));  // the live Overview
        checkSprite(false);
        SECTION("human handover") {
            s.devFinishEndTurn(h.ctx);
            REQUIRE(s.model().state.currentSide == 1 - computerSide);
            checkSprite(true);
        }
        SECTION("battle result") {
            s.devOpenEndgameReport(h.ctx);
            REQUIRE(s.overlayOpen());
            checkSprite(true);
        }
        SECTION("leaving battle") {
            screens.requestPhase(GamePhase::MainMenu);
            screens.applyPending(h.ctx);
            checkSprite(true);
        }
    }
}

// #405: 004bf710 disables the frame [005f417c] on every computer half, the opening one included
// (00405080 -> 004bf710(0)), so neither the frame (its menu bar) nor any child window (the strip, the
// map) takes a click. The human's half is a positive control.
TEST_CASE("#405: no strip control, map right-click or menu bar click works on a computer opening or handover",
          "[hud405]") {
    using Row = BattleHud::PanelRow;
    constexpr int leftStatX = 149, rightStatX = 320 + 160, statY = 398;  // the stat rows (Stage 34 #137)
    for (int computerSide : {0, 1}) {
        CAPTURE(computerSide);
        Harness h;
        installMenuFont(h.ctx);
        BattleModel m = makeTestModel(1 - computerSide);
        m.state.aiControlled[computerSide] = true;
        BattleScreen s(std::move(m));
        enterPastOpeningModal(s, h);
        if (computerSide == 1) {
            // The human's half first: the strip is live.
            REQUIRE(s.model().state.currentSide == 0);
            const int sounds = butpresses(s);
            CHECK(pressHudButton(s, h.ctx, BattleHud::kZoomButtonIndex));
            CHECK(butpresses(s) == sounds + 1);
            s.handleEvent(h.ctx, UiEvent::mouseDown(leftStatX, statY));
            CHECK(s.hud().rowExpanded(0, Row::kStat));
            s.handleEvent(h.ctx, UiEvent::mouseDown(leftStatX, statY));
            REQUIRE_FALSE(s.hud().rowExpanded(0, Row::kStat));
            s.handleEvent(h.ctx, rightClickHex(*s.camera(), 10, 10));  // the Union unit
            CHECK(s.hud().lastSelected(1) == 1);
            s.devShowMenuBar();
            s.handleEvent(h.ctx, clickHeaderOf(s.menuBar(), 1));
            CHECK(s.menuBar().menuOpen());
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
            REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));  // hide it again
            REQUIRE_FALSE(s.menuBar().barVisible());
            s.devFinishEndTurn(h.ctx);
            drainAllModals(h, s);
        }
        REQUIRE(s.model().state.currentSide == computerSide);
        REQUIRE(s.aiSelectUnit(computerSide));
        REQUIRE(s.devIssueFormationToggle().ok);  // a pending order, so Undo has something to take
        const BattleState before = s.model().state;
        const int sounds = butpresses(s);
        for (int index : {BattleHud::kDigInButtonIndex, BattleHud::kRestButtonIndex,
                          BattleHud::kFormationButtonIndex, BattleHud::kTentButtonIndex,
                          BattleHud::kMenuButtonIndex, BattleHud::kUndoButtonIndex, BattleHud::kZoomButtonIndex,
                          BattleHud::kEndTurnButtonIndex}) {
            CAPTURE(index);
            CHECK_FALSE(pressHudButton(s, h.ctx, index));
        }
        for (int side : {0, 1}) {
            const Rect icon = BattleHud::modeIconRect(side);
            s.handleEvent(h.ctx, UiEvent::mouseDown(icon.x + icon.w / 2, icon.y + icon.h / 2));
        }
        for (const auto& [x, y] : {std::pair{leftStatX, statY}, std::pair{rightStatX, statY},
                                   std::pair{40, statY}, std::pair{20, 428}}) {
            s.handleEvent(h.ctx, UiEvent::mouseDown(x, y));
            s.handleEvent(h.ctx, UiEvent::mouseUp(x, y));
        }
        CHECK(butpresses(s) == sounds);
        CHECK_FALSE(s.menuBar().barVisible());

        // The map: a right-click on the other side's unit inspects nothing.
        const std::optional<int> selected = s.model().selectedUnit;
        const int otherUnit = 1 - computerSide;  // unit 0 (Confederate) at 5,5; unit 1 (Union) at 10,10
        const std::optional<int> otherLast = s.hud().lastSelected(otherUnit);  // its side's panel
        s.handleEvent(h.ctx, computerSide == 0 ? rightClickHex(*s.camera(), 10, 10) : rightClickHex(*s.camera(), 5, 5));
        CHECK(s.model().selectedUnit == selected);
        CHECK(s.hud().lastSelected(otherUnit) == otherLast);

        // The menu bar, already shown: its headers do not open.
        s.devShowMenuBar();
        s.handleEvent(h.ctx, clickHeaderOf(s.menuBar(), 1));
        CHECK_FALSE(s.menuBar().menuOpen());

        CHECK_FALSE(s.overlayOpen());
        CHECK_FALSE(s.resupplyModalOpen());
        CHECK(BattleScreenTestApi::nameChangeModal(s) == nullptr);
        CHECK_FALSE(s.undoEmpty());
        for (int side : {0, 1}) {
            CHECK_FALSE(s.hud().rowExpanded(side, Row::kStat));
            CHECK_FALSE(s.hud().rowExpanded(side, Row::kLeader));
        }
        CHECK(s.model().state == before);
    }
}

// #405: edge scroll keeps running while the computer plays. 004d2eb0 reads GetCursorPos, not a window
// message, from main_IdleTick on every half, and 00434a80 SendMessageA's the direction to the map, which
// the disabled frame does not stop.
TEST_CASE("#405: edge scroll works on a computer half", "[hud405]") {
    for (const bool computerHalf : {false, true}) {
        CAPTURE(computerHalf);
        Harness h;
        BattleModel m = makeTestModel(computerHalf ? 1 : 0);
        m.state.aiControlled[computerHalf ? 0 : 1] = true;
        BattleScreen s(std::move(m));
        enterPastOpeningModal(s, h);
        REQUIRE(s.model().state.currentSide == 0);
        REQUIRE(s.aiControlled(0) == computerHalf);
        const int col = s.camera()->scrollCol(), row = s.camera()->scrollRow();
        s.handleEvent(h.ctx, UiEvent::mouseMove(639, 400));  // the right edge, over the strip
        s.update(h.ctx, .001);
        CHECK(s.camera()->scrollCol() == col + 1);
        CHECK(s.camera()->scrollRow() == row);
    }
}

// #405: the Overview is a popup above the frame and its children. Dragged over End Turn, a press on it
// recentres (00432230) and never reaches the button beneath, on the human's half or the computer's.
TEST_CASE("#405: a press on the Overview over End Turn recentres and does not end the half", "[hud405]") {
    for (const bool computerHalf : {false, true}) {
        CAPTURE(computerHalf);
        Harness h;
        BattleModel m = makeTestModel(computerHalf ? 1 : 0);
        m.state.aiControlled[computerHalf ? 0 : 1] = true;
        BattleScreen s(std::move(m));
        enterPastOpeningModal(s, h);
        REQUIRE(s.model().state.currentSide == 0);
        const Rect endTurn = BattleHud::buttonRect(BattleHud::kEndTurnButtonIndex, 0);
        // Drag the Overview by its caption so its content covers End Turn's centre.
        const Rect mm = s.hud().minimapRect();
        const int cx = endTurn.x + endTurn.w / 2, cy = endTurn.y + endTurn.h / 2;
        s.handleEvent(h.ctx, UiEvent::mouseDown(mm.x + 5, mm.y + 2));
        s.handleEvent(h.ctx, UiEvent::mouseMove(cx - 20 + 5, cy - 20 + 2));
        s.handleEvent(h.ctx, UiEvent::mouseUp(cx - 20 + 5, cy - 20 + 2));
        REQUIRE(s.hud().minimapContentRect().contains(cx, cy));
        // Hovering there shows no button hint either.
        s.handleEvent(h.ctx, UiEvent::mouseMove(cx, cy));
        CHECK(s.hud().messageText() != BattleHud::buttonHint(BattleHud::kEndTurnButtonIndex));
        const int col = s.camera()->scrollCol(), row = s.camera()->scrollRow();
        const int sounds = butpresses(s);
        s.handleEvent(h.ctx, UiEvent::mouseDown(cx, cy));
        CHECK_FALSE(BattleScreenTestApi::finishButtonPress(s, h.ctx));
        drainAllModals(h, s);
        CHECK(butpresses(s) == sounds);
        CHECK(s.model().state.currentSide == 0);
        CHECK((s.camera()->scrollCol() != col || s.camera()->scrollRow() != row));
    }
}

// #405: the Overview, an owned popup, sits above the frame's menu bar. Dragged over a menu header, a
// press on it stays the Overview's on either half; no dropdown opens.
TEST_CASE("#405: a press on the Overview over a menu header opens no dropdown", "[hud405]") {
    for (const bool computerHalf : {false, true}) {
        CAPTURE(computerHalf);
        Harness h;
        installMenuFont(h.ctx);
        BattleModel m = makeTestModel(computerHalf ? 1 : 0);
        m.state.aiControlled[computerHalf ? 0 : 1] = true;
        BattleScreen s(std::move(m));
        enterPastOpeningModal(s, h);
        REQUIRE(s.model().state.currentSide == 0);
        s.devShowMenuBar();
        const Rect head = s.menuBar().headerRect(1);
        const int hx = head.x + head.w / 2, hy = head.y + head.h / 2;
        const Rect mm = s.hud().minimapRect();
        s.handleEvent(h.ctx, UiEvent::mouseDown(mm.x + 5, mm.y + 2));  // its caption
        s.handleEvent(h.ctx, UiEvent::mouseMove(hx + 5, 2));
        s.handleEvent(h.ctx, UiEvent::mouseUp(hx + 5, 2));
        REQUIRE(s.hud().minimapRect().contains(hx, hy));
        s.handleEvent(h.ctx, UiEvent::mouseDown(hx, hy));
        CHECK_FALSE(s.menuBar().menuOpen());
        s.handleEvent(h.ctx, UiEvent::mouseUp(hx, hy));
    }
}

// #405: EnableWindow(FALSE) at a computer handover sends WM_CANCELMODE, which closes an open dropdown.
TEST_CASE("#405: a dropdown open when the human's half ends closes for the computer half", "[hud405]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleModel m = makeTestModel(0);
    m.state.aiControlled[1] = true;
    BattleScreen s(std::move(m));
    enterPastOpeningModal(s, h);
    s.devShowMenuBar(1);
    REQUIRE(s.menuBar().menuOpen());
    s.devFinishEndTurn(h.ctx);
    REQUIRE(s.model().state.currentSide == 1);
    CHECK_FALSE(s.menuBar().menuOpen());
}

// #405: the strip gets no WM_MOUSEMOVE on a computer half, so a button hint left from the human's half
// gives way to the computer's status text.
TEST_CASE("#405: a button hint from the human's half does not outlast the handover", "[hud405]") {
    Harness h;
    BattleModel m = makeTestModel(0);
    m.state.aiControlled[1] = true;
    BattleScreen s(std::move(m));
    enterPastOpeningModal(s, h);
    const Rect endTurn = BattleHud::buttonRect(BattleHud::kEndTurnButtonIndex, 0);
    s.handleEvent(h.ctx, UiEvent::mouseMove(endTurn.x + 2, endTurn.y + 2));
    REQUIRE(s.hud().messageText() == BattleHud::buttonHint(BattleHud::kEndTurnButtonIndex));
    s.devFinishEndTurn(h.ctx);
    drainAllModals(h, s);
    REQUIRE(s.model().state.currentSide == 1);
    s.update(h.ctx, .001);
    CHECK(s.hud().messageText().rfind("Opponent", 0) == 0);
}

// --- Stage 7 Task 15 fix round wave 2: review-caught census gap -------------
// The menu bar's own "Game Controls > End Turn" command reaches endTurn()
// through dispatchMenuCommand(), a code path entirely separate from the HUD
// End Turn button/Ctrl-T accelerator this file's own aiControlsCurrentSide()
// guard was fitted to (battle_screen.h's own citation) -- it was the one
// order-issuing input left ungated, AND the one item still unconditionally
// setEnabled(true) at enter() regardless of who the opening side is.
TEST_CASE("Task 15 fix round wave 2: the menu bar's End Turn command is greyed "
         "and inert during an AI-controlled half, live again on the human's "
         "own") {
    Harness h;
    installMenuFont(h.ctx);
    BattleModel m = makeTestModel(/*side=*/1);  // human plays Union (side 1)
    m.state.aiControlled[0] = true;                   // AI plays Confederate (side 0) -- opens first
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening handover modal
    REQUIRE(s.model().state.currentSide == 0);
    REQUIRE(s.aiControlled(0));

    s.devShowMenuBar();  // Already open at handover. The HUD toggle is refused here (#249).
    CHECK_FALSE(s.menuBar().enabled(menu_cmd::kEndTurn));  // greyed for the AI's own half

    s.handleEvent(h.ctx, clickHeaderOf(s.menuBar(), 1));  // "Game Controls"
    const int entry = entryIndexOf(s.menuBar(), 1, menu_cmd::kEndTurn);
    REQUIRE(entry >= 0);
    s.handleEvent(h.ctx, clickEntryOf(s.menuBar(), 1, entry));  // the exploit click

    // Inert: the frame, menu bar included, takes no mouse input on a computer half (#405), so the
    // header does not even open. The greyed entry and dispatchMenuCommand's own kEndTurn gate stand
    // behind that for the accelerator. Either way: no resupply modal, no half advance.
    CHECK_FALSE(s.menuBar().menuOpen());
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(s.model().state.currentSide == 0);  // still the AI's half

    // --- Positive control: end the AI's half through its own real tail
    // (devFinishEndTurn -- the driver's own half-end path; no order needs to
    // succeed for this), reach the human's own half, and confirm the
    // IDENTICAL menu click now genuinely opens the resupply modal -- proving
    // the guard is specific to the AI's own half, not a general regression
    // in the menu End Turn command.
    s.devFinishEndTurn(h.ctx);
    int guard = 0;
    while (s.turnModalOpen() && guard++ < 8) cwg2::test::pressEnter(s, h.ctx);
    REQUIRE(s.model().state.currentSide == 1);
    REQUIRE_FALSE(s.aiControlled(1));
    CHECK(s.menuBar().enabled(menu_cmd::kEndTurn));  // live again

    s.handleEvent(h.ctx, clickHeaderOf(s.menuBar(), 1));
    const int entry2 = entryIndexOf(s.menuBar(), 1, menu_cmd::kEndTurn);
    REQUIRE(entry2 >= 0);
    s.handleEvent(h.ctx, clickEntryOf(s.menuBar(), 1, entry2));
    CHECK(s.resupplyModalOpen());  // the SAME click genuinely worked this time
}

// --- Wave 5 Task M: the combat-choice modal -------------------------------

TEST_CASE("Wave 5 Task M: a HUMAN Range>=2 attacker on a live 2-occupant hex opens the \"fish in "
          "a barrel\" modal with the pinned text/buttons -- the RIGHT (\"Just Artillery\") button "
          "dispatches StackTargetChoice::kJustArtillery through to the attack, concentrating "
          "casualties on the artillery occupant [RE string_2 entry 23, string_16 247/248]") {
    Harness h(kArtilleryStackWeaponText);
    BattleScreen s(makeArtilleryStackTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    REQUIRE(s.devSelectHex(505));  // the attacker
    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));

    const AttackResult pending = s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/7);
    CHECK_FALSE(pending.ok);  // synthetic placeholder -- the real attack hasn't resolved yet
    CHECK(s.model().state.units[0].men == 2000);  // nothing committed yet -- state untouched
    cwg2::test::finishShell(s, h.ctx);
    REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(s));
    CHECK(BattleScreenTestApi::stackChoiceModal(s)->message() ==
          "General, should we target the enemy battery?\nOr blast 'em all, like fish in a barrel?");
    CHECK(BattleScreenTestApi::stackChoiceModal(s)->leftLabel() == "Both Units");
    CHECK(BattleScreenTestApi::stackChoiceModal(s)->rightLabel() == "Just Artillery");

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // RIGHT button -- "Just Artillery"
    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
    REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s));
    CHECK_FALSE(s.model().state.units[0].fired);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // defender holds
    CHECK_FALSE(s.shellAnimating());
    CHECK(s.model().state.units[0].fired);              // the attack actually ran

    // kJustArtillery: the Range>=2 defender (state idx 1) is scaled x1.25,
    // the Range<2 defender (state idx 2) x0.25 -- a 5x systematic gap that
    // dwarfs the formula's own +-20% RNG jitter (rngTerm's own range), so
    // the artillery occupant's own casualties should read CLEARLY higher
    // than the non-artillery occupant's, proving the RIGHT button's answer
    // reached resolveAttack (a kBothUnits/kJustCombat fallback would give
    // both an EQUAL 0.75x split instead).
    const int artyLoss = 100 - s.model().state.units[1].men;
    const int infLoss = 100 - s.model().state.units[2].men;
    CAPTURE(artyLoss, infLoss);
    CHECK(artyLoss > infLoss);
}

TEST_CASE("Wave 5 Task M: an AI-controlled Range>=2 attacker's artillery-on-2-stack attack "
          "completes with NO combat-choice modal, and \"Both Units\" weighting (a UNIFORM x0.75, "
          "not the ~5x-apart Just-Artillery split) applies [RE FUN_00477660 case 0x69 -> "
          "kBothUnits] -- fix round: PINNED rng seeds + a hand-derived discriminating bound "
          "(the prior std::random_device-seeded loose bound let an inverted-AI-default mutation "
          "squeak through ~2/30 runs, reviewer-caught)") {
    // kBothUnits scales BOTH defenders' fp x0.75 UNIFORMLY at the FIREPOWER
    // stage (firePowerCore's own gate) -- but attackSeverity has its OWN,
    // INDEPENDENT (and correctly-pinned, pre-existing) "both long-range"
    // bonus (`attackerRange>1 && defenderRange>1 -> severity*=1.5`, plus a
    // different `scale` branch) that this fixture's own artillery defender
    // (Range=5, same column Arm A reads) ALSO triggers regardless of which
    // choice resolves. That bonus pushes the artillery defender's OWN
    // severity straight into attackSeverity's cap (`severity = min(severity,
    // 0.5)`) either way -- artyLoss reads a constant 39 (== round
    // (organizationStrength(...) * 0.5) for this fixture's stats) regardless
    // of choice, carrying NO discriminating signal on its own. The signal is
    // entirely in infLoss (the Range<2 defender, whose severity stays well
    // under the cap).
    //
    // RE-DERIVED (Wave 6 Task B fix round [RE FUN_00466350], reviewer-caught
    // regression -- kArtilleryStackWeaponText's own citation has the root
    // cause: this test's OWN prior bound/populations were measured against
    // the retired flat term3, and silently stopped discriminating once
    // firePowerCore switched to the real per-distance column, because the
    // fixture had no "2" column and saturated on the raw-Power fallback
    // instead). 10 fixed seeds probed while re-deriving this bound against
    // the NEW fixture (1,2,3,7,42,100,999,12345,777,555): the CORRECT
    // (kBothUnits) implementation gives infLoss in [17,19] at every one of
    // those 10 seeds; the INVERTED-default mutation (AI's own Arm A branch
    // swapped to kJustArtillery, i.e. behaving as though the "stays 1"
    // default were "Just Artillery" instead of "Both Units") gives infLoss
    // in [9,12] at every one of the SAME 10 seeds -- a clean, non-overlapping
    // gap (min 17 vs max 12). `infLoss * 3 > artyLoss` (infLoss > 13) sits
    // squarely in that gap: true for every correct-implementation seed
    // sampled (17*3=51 > 39), false for every mutated one (12*3=36 < 39).
    //
    // Three FIXED seeds (not std::random_device) -- the loose prior bound's
    // own failure mode was relying on ~5x-apart-vs-uniform being "obviously"
    // distinguishable under RANDOM per-run noise; a mutation whose average
    // effect is still large can still occasionally land close enough to
    // slip past a loose bound on an unlucky roll. Asserting the SAME tight
    // bound at 3 different fixed seeds (not just 1) demonstrates the gap
    // holds generally, not as a coincidence of one lucky draw -- and being
    // fully deterministic, if it holds at these 3 seeds it holds on EVERY
    // run, not just "most" runs.
    for (const uint32_t seed : {1u, 7u, 12345u}) {
        CAPTURE(seed);
        Harness h(kArtilleryStackWeaponText);
        BattleModel m = makeArtilleryStackTestModel();
        m.state.aiControlled = {true, true};  // both sides answer their own questions
        BattleScreen s(std::move(m), /*rngSeed=*/seed);
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal
        REQUIRE(s.aiControlled(0));

        REQUIRE(s.devSelectHex(505));
        const AttackResult r = s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/7);

        CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));  // never opened for an AI-controlled attacker
        REQUIRE(r.ok);                          // the attack resolved synchronously, no defer
        CHECK(s.model().state.units[0].fired);

        const int artyLoss = 100 - s.model().state.units[1].men;
        const int infLoss = 100 - s.model().state.units[2].men;
        CAPTURE(artyLoss, infLoss);
        CHECK(artyLoss > 0);
        CHECK(infLoss > 0);
        CHECK(infLoss * 3 > artyLoss);  // the re-derived discriminating bound -- see this test's own citation
    }
}

// --- Wave 6 Task A: the choice modal must not fire ahead of eligibility ---

TEST_CASE("Wave 6 Task A: a LIMBERED (formation 0) Range>=2 attacker on a live 2-stack does NOT "
          "open the \"fish in a barrel\" choice modal -- the unlimber gate rejects the attack "
          "directly, same beep-only presentation as any other illegal target [RE "
          "FUN_00490430:47-63 eligibility gates BEFORE its own :139-144 modal trigger] -- "
          "pre-fix-fail (resolveOrDeferStackChoice used to run before any eligibility probe, so "
          "the modal opened first and only THEN got rejected once the human answered)") {
    Harness h(kArtilleryStackWeaponText);
    BattleScreen s(makeArtilleryStackTestModel(/*attackerFormation=*/0));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    REQUIRE(s.devSelectHex(505));
    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));

    const std::string hintBefore = s.hud().messageText();
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult result = s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/7);
    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));  // never offered -- the attack was already doomed
    CHECK_FALSE(result.ok);
    CHECK(result.reason.empty());
    CHECK(result.refusal == AttackRefusal::kLimbered);
    // Code 10 (00490330 bare ret): no modal, no hint, no sound.
    CHECK_FALSE(s.turnModalOpen());
    CHECK(s.hud().messageText() == hintBefore);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
    CHECK_FALSE(s.model().state.units[0].fired);  // nothing committed
}

TEST_CASE("Wave 6 Task A guard: a DEPLOYED (formation 1) Range>=2 attacker on a live 2-stack "
          "still opens the \"fish in a barrel\" modal -- the new eligibility probe must not "
          "over-suppress a genuinely legal attack") {
    Harness h(kArtilleryStackWeaponText);
    BattleScreen s(makeArtilleryStackTestModel());  // default attackerFormation=1 (deployed)
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    REQUIRE(s.devSelectHex(505));
    const AttackResult pending = s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/7);
    CHECK_FALSE(pending.ok);  // synthetic placeholder -- deferred to the modal, not a real rejection
    cwg2::test::finishShell(s, h.ctx);
    CHECK(BattleScreenTestApi::stackChoiceModalOpen(s));
}

TEST_CASE("Wave 6 Task A: a DEPLOYED Range>=2 attacker that cannot afford the attack's own "
          "terrain MP cost does NOT open the choice modal either -- the Attack-MP rung runs in "
          "the SAME pre-modal probe as the unlimber gate [RE FUN_00490430:55-57 MP gate, part of "
          "the same :47-63-before-:139-144 ordering] -- pre-fix-fail") {
    Harness h(kArtilleryStackWeaponText);
    BattleModel m = makeArtilleryStackTestModel();  // formation=1 (deployed) -- no unlimber rejection
    // kTerrFxText's own "Attack" column is 0 on every row (this shared
    // fixture's own citation), so the Attack-MP preview's cost is always
    // 0 here -- forcing it over budget needs a negative mp directly, the
    // SAME boundary-poke technique combat_dispatch_test.cpp's Attack-MP
    // preview tests use (e.g. `st.units[0].mp = 7` there).
    m.state.units[0].mp = -1;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    REQUIRE(s.devSelectHex(505));
    const AttackResult result = s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/7);

    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
    CHECK_FALSE(result.ok);
    CHECK(result.reason == kNoPathText);
    CHECK(s.turnModalOpen());  // code 1 is a message arm: string 40 as the modal
    CHECK_FALSE(s.model().state.units[0].fired);
}

TEST_CASE("Wave 6 Task A fix round: a class-3 (Specialist) attacker on a live 2-stack whose "
          "attack fails on MP (not busy/no-path) does NOT open the Specialist picker either -- "
          "a DELIBERATE port divergence from combat_DrlCanWeAttack's own unconditional trigger "
          "[RE 00491260:78-98 -- the picker fires regardless of the function's own MP/reachability "
          "result, rejecting only AFTER the human answers; re/notes/combat.md's own 'Wave 6 Task "
          "A' section has the full writeup] -- pre-fix-fail (mutation: dropping "
          "attackWouldExecute's gate from resolveOrDeferStackChoice reopens the modal here)") {
    Harness h;
    BattleModel m = makeSpecialistStackTestModel();  // formation=1 (deployed) -- no reform, isolates MP
    // Same boundary-poke technique the Arm A MP-failure test above uses
    // (kTerrFxText's own class-3 rows, just added, still carry Attack=0).
    m.state.units[0].mp = -1;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    REQUIRE(s.devSelectHex(505));
    const AttackResult result = s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/6);  // hex 506 -- adjacent

    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));  // suppressed -- the owner's no-modal-for-doomed principle
    CHECK_FALSE(result.ok);
    CHECK(result.reason == kNoPathText);
    CHECK(s.turnModalOpen());  // code 1 is a message arm: string 40 as the modal
    CHECK_FALSE(s.model().state.units[0].fired);
}

// ---- Stage 8 W1-C: --combat-log session diagnostics -----------------------
// A dev/diagnostic feature (shell/combat_log.h), not a gameplay change --
// the owner asked for it after a playtest he couldn't capture evidence from.
// Reuses this file's own attack/move fixtures (makeAdjacentAttackModel/
// makeTestModel) rather than inventing new ones; readLines()/linesWithPrefix()
// (battle_screen_test_util.h, moved there once charge_screen_test.cpp became
// a second consumer) are the two small helpers the four tests below share.

// The SAME "+"-prefix formatting shell/combat_log.h's own signedFieldDiagnostic
// (the LOG/GRIND-facing formatter, distinct from signedField's bare-positive
// MODAL form as of the Wave 3 sign-display fix) uses -- duplicated here
// rather than reused so the test derives its expectation from the log's
// ACTUAL format contract, not a hardcoded recorded string (matching the
// file's existing "derive expected values from the same fixture, not
// recorded strings" convention).
std::string signedFieldForTest(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }

TEST_CASE("Stage 8 W1-C [INV]: a resolved attack with --combat-log enabled writes exactly one "
          "ATK line naming the real attacker/defender ids, casualty, firepower, and morale "
          "fields") {
    TempDir dir("combat_log_atk");
    const fs::path logPath = dir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));

    // kArtilleryStackWeaponText (not the file-default kWeaponText, which has
    // NO Power column at all -- every weaponPowerTerm read floors to 0,
    // flooring attackerFirePowerDelta/defenderFirePowerDelta to 0 on every
    // attack regardless of casualties): row 501 (both units' weaponId here)
    // carries Power=50, so the row's men-scaled term (unitFireEstimate)
    // actually MOVES once the defender takes casualties -- see this
    // constant's own citation, above, for the fuller Wave 5 Task M
    // derivation (same fixture, reused here for the same "need a real
    // nonzero magnitude" reason).
    Harness h(kArtilleryStackWeaponText);
    h.ctx.combatLog = &log;
    BattleModel m = makeAdjacentAttackModel();
    // makeSet()'s own UnitRecords never set `.name` -- stamped here so the
    // label assertions below have real text to match, not just "0()".
    m.set.roster.units[0].name = "Radford's Cavalry";
    m.set.roster.units[1].name = "Hall's Brigade";
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });  // auto-selects unit 0
    REQUIRE(*s.model().selectedUnit == 0);

    const AttackResult result = s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/6);  // hex 506 -- adjacent
    REQUIRE(result.ok);
    // Sanity: the assertions below would be vacuous (signedFieldForTest's "+"
    // branch never exercised) if every one of these four fields floored to
    // 0 -- this fixture is specifically tuned so that doesn't happen.
    REQUIRE((result.attackerFirePowerDelta != 0 || result.defenderFirePowerDelta != 0 ||
             result.attackerMoraleChange != 0 || result.defenderMoraleChange != 0));

    const std::vector<std::string> lines = readLines(logPath);
    const std::vector<std::string> atk = linesWithPrefix(lines, "ATK|");
    REQUIRE(atk.size() == 1);
    // Field-content, not a recorded string: derived from the SAME result the
    // attack just returned, positional enough that swapping the attacker/
    // defender argument order at the call site changes what these find.
    CHECK(atk[0].find("att=0(Radford's Cavalry)") != std::string::npos);
    CHECK(atk[0].find("def=1(Hall's Brigade)") != std::string::npos);
    CHECK(atk[0].find("cas=att:" + std::to_string(result.attackerCasualties) +
                      "/def:" + std::to_string(result.defenderCasualties)) != std::string::npos);
    CHECK(atk[0].find("fp=att:" + signedFieldForTest(result.attackerFirePowerDelta) +
                      "/def:" + signedFieldForTest(result.defenderFirePowerDelta)) != std::string::npos);
    CHECK(atk[0].find("morale=att:" + signedFieldForTest(result.attackerMoraleChange) +
                      "/def:" + signedFieldForTest(result.defenderMoraleChange)) != std::string::npos);
    CHECK(result.defenderCasualties > 0);  // sanity: this fixture's attack really did resolve

    // Stage 8 W2-C [INV]: the owner's playtest showed `morale=att:0/def:0`
    // on most lines (morale is a per-attack DELTA, often zero) with no
    // visibility into the underlying stat9 trajectory -- the ATK line now
    // also carries each side's POST-attack stat9 (combat_log.h's own
    // combatLogStat9For citation), read straight from the SAME
    // s.model().state.units this attack just resolved into -- exact value,
    // not a recorded string, derived the same "same fixture" way this
    // file's other field assertions above are (this fixture's units.raw
    // never populates the .UDT stat9 column, so the field's own [1,99]
    // "normal play" domain -- ai_planner.cpp's own citation -- doesn't hold
    // here; the exact-match below is the meaningful assertion). Mutation
    // target: dropping the field entirely fails this `find`.
    REQUIRE(atk[0].find("|stat9=att:" + std::to_string(s.model().state.units[0].stat9) +
                       "/def:" + std::to_string(s.model().state.units[1].stat9)) != std::string::npos);
}

TEST_CASE("Stage 8 W1-C [INV]: an executed move order writes exactly one MOV line naming the "
          "real unit id, from/to hexes, and mp") {
    TempDir dir("combat_log_mov");
    const fs::path logPath = dir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));

    Harness h;
    h.ctx.combatLog = &log;
    BattleModel m = makeTestModel();
    m.set.roster.units[0].name = "Boone's Sharpshooters";
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].hexId == 505);
    // Stage 8 W1-C wave-1 polish, UPDATED (Stage 10 Task 9): battle_state.h's
    // own outcomeCode citation -- 0 active, 2 routed. A routed (2) unit
    // can no longer move at all (movement.cpp's own [RE 0045bd70:30] gate
    // -- Stage 10 Task 9 deleted the port's prior "a completed move clears
    // outcomeCode" compensating deviation), so this fixture uses 1
    // (retreated -- a real, nonzero value that still permits an ordinary
    // move) to exercise the log's outcomeCode field with something other
    // than the vacuous 0->0 every OTHER fixture in this file would
    // produce, while correctly showing NO transition (1->1): nothing
    // writes outcomeCode during a move any more.
    BattleScreenTestApi::modelForTest(s).state.units[0].outcomeCode = 1;

    const OrderResult r = s.devIssueMove(5, 6);  // (5,5) -> (5,6), cost 1
    REQUIRE(r.ok);
    REQUIRE(s.model().state.units[0].hexId == 506);
    REQUIRE(s.model().state.units[0].outcomeCode == 1);  // unchanged -- no writer touches this on a move

    const std::vector<std::string> lines = readLines(logPath);
    const std::vector<std::string> mov = linesWithPrefix(lines, "MOV|");
    REQUIRE(mov.size() == 1);
    CHECK(mov[0].find("unit=0(Boone's Sharpshooters)") != std::string::npos);
    CHECK(mov[0].find("from=505 to=506") != std::string::npos);
    CHECK(mov[0].find("mp=" + std::to_string(s.model().state.units[0].mp)) != std::string::npos);
    CHECK(mov[0].find("outcomeCode=1->1") != std::string::npos);
}

TEST_CASE("Stage 8 W1-C [INV]: with --combat-log absent (ctx.combatLog left nullptr, the "
          "default), a real attack+move session never creates any log file") {
    TempDir dir("combat_log_absent");
    const fs::path logPath = dir / "would_be.log";  // never opened -- this path is never touched

    Harness h;  // h.ctx.combatLog defaults to nullptr
    BattleModel m = makeAdjacentAttackModel();
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/6);
    s.devIssueMove(0, 0);  // rejected (occupied/no MP left), exercised anyway for belt-and-suspenders

    CHECK_FALSE(fs::exists(logPath));
}

TEST_CASE("Stage 8 W1-C [INV]: an unopenable --combat-log path (e.g. a directory) disables "
          "logging without crashing -- the game proceeds normally") {
    TempDir dir("combat_log_badpath");
    CombatLog log;
    CHECK_FALSE(log.open(dir.path(), "# header"));  // dir.path() IS a directory, not a file
    CHECK_FALSE(log.isOpen());

    Harness h;
    h.ctx.combatLog = &log;  // wired anyway -- BattleScreen must tolerate a never-opened log
    BattleModel m = makeAdjacentAttackModel();
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(*s.model().selectedUnit == 0);

    const AttackResult result = s.devIssueAttack(h.ctx, /*col=*/5, /*row=*/6);
    CHECK(result.ok);  // the attack itself is entirely unaffected by the dead log
}

TEST_CASE("Stage 8 W1-C [INV]: an end-turn transition writes one TURN line stamped with the "
          "half that just ended, before the handover modal opens") {
    TempDir dir("combat_log_turn");
    const fs::path logPath = dir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));

    Harness h;
    h.ctx.combatLog = &log;
    BattleScreen s(makeTestModel(/*side=*/0));
    s.enter(h.ctx);
    pressEnter(s, h.ctx);  // dismiss turn-1's Confederate modal
    REQUIRE(*s.model().selectedUnit == 0);

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);  // confirms bulk resupply -> finishEndTurn()
    REQUIRE(s.turnModalOpen());  // the handover modal -- TURN must already be written by now

    const std::vector<std::string> lines = readLines(logPath);
    const std::vector<std::string> turn = linesWithPrefix(lines, "TURN|");
    REQUIRE(turn.size() == 1);
    CHECK(turn[0].find("t1h0") != std::string::npos);  // turn 1, the side-0 half that just ended
    CHECK(turn[0].find("turnAdvanced=0") != std::string::npos);  // still turn 1 -- only side 0's half ended
}

TEST_CASE("Stage 8 W1-C [INV]: a morale-break outcome writes a BRK line per side that broke, "
          "in addition to the ATK line -- reuses the synthetic-AttackResult presentAttackResult "
          "seam the Stage 7 Task 10 attacker-rout test above already establishes") {
    TempDir dir("combat_log_brk");
    const fs::path logPath = dir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));

    Harness h;
    h.ctx.combatLog = &log;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    AttackResult result;
    result.ok = true;
    result.attackerIdx = 0;
    result.defenderIdx = 1;
    result.defenderCasualties = 30;
    result.defenderOutcomeKind = CombatOutcomeKind::kRetreat;
    result.defenderRetreatHexId = 606;
    s.presentAttackResult(h.ctx, result);

    const std::vector<std::string> lines = readLines(logPath);
    REQUIRE(linesWithPrefix(lines, "ATK|").size() == 1);
    const std::vector<std::string> brk = linesWithPrefix(lines, "BRK|");
    REQUIRE(brk.size() == 1);  // ONLY the defender broke -- attackerOutcomeKind stayed kNone
    CHECK(brk[0].find("side=def") != std::string::npos);
    CHECK(brk[0].find("unit=1(") != std::string::npos);
    CHECK(brk[0].find("outcome=retreat") != std::string::npos);
    CHECK(brk[0].find("toHex=606") != std::string::npos);
}

// --- Stage 9 Task 4: battle-menu save/save-as/load wiring -------------------

namespace {
// makeTestModel()'s own makeSet() fixture, but with ScenarioSet::manifestPath
// set -- the save lanes' own requireScenarioStem() gate (battle_screen.cpp)
// refuses a fixture with no scenario identity, which is exactly what plain
// makeTestModel() has (game_set.h's own citation: a hand-built ScenarioSet
// never routed through loadScenarioSet is empty by construction). Tests that
// specifically exercise THAT refusal use makeTestModel() directly instead.
BattleModel makeSaveableTestModel(int side = 0) {
    ScenarioSet set = makeSet();
    set.manifestPath = "SCENARIO/TESTBTL.NSC";
    return buildFixtureModel(std::move(set), side);
}

void clickLoadSaveButton(BattleScreen& s, AppContext& ctx, int id) {
    const Rect r = LoadSaveShellScreen::buttonRect(id);
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
    s.handleEvent(ctx, UiEvent::mouseUp(r.x + r.w / 2, r.y + r.h / 2));
}

// Opens the File menu and clicks the entry whose command is `cmd` -- the
// generic sibling of openAbortConfirm() above (that one also asserts a
// confirm modal opened; kSaveGame/kSaveAs don't always open one, so this
// stops right after the click and leaves assertions to the caller).
// `showBar`: false when the caller already showed the bar itself (the
// modal-open gate tests below need the bar SHOWN BEFORE the blocking modal
// opens -- the "Toggle the Menu Bar" HUD button click is itself an ordinary
// event that a later-opened resupplyModal_ would swallow the same as any
// other, so toggling it on AFTER can never reach the bar at all).
void clickFileMenuEntry(BattleScreen& s, AppContext& ctx, int cmd, bool showBar = true) {
    if (showBar) REQUIRE(pressHudButton(s, ctx, BattleHud::kMenuButtonIndex));  // show the bar
    s.handleEvent(ctx, clickHeaderOf(s.menuBar(), 0));   // File (column 0)
    const int entry = entryIndexOf(s.menuBar(), 0, cmd);
    REQUIRE(entry >= 0);
    s.handleEvent(ctx, clickEntryOf(s.menuBar(), 0, entry));
}
}  // namespace

TEST_CASE("buildSaveGame() populates moralePool from the screen's own live state via its whole-copy "
          "`save.state = model_.state` (Stage 10 Task 8, battle_state.h's own moralePool citation) "
          "-- no separate field-by-field wiring needed, but a regression that DID special-case the "
          "copy would break this") {
    BattleScreen s(makeTestModel());
    BattleScreenTestApi::modelForTest(s).state.moralePool = {11, -22};
    const SaveGame sg = s.buildSaveGame();
    CHECK(sg.state.moralePool == std::array<int, 2>{11, -22});
    // Mutation guard: buildSaveGame() building `save.state` field-by-field
    // instead of whole-copying `model_.state` (battle_screen.cpp's own
    // buildSaveGame citation) would silently leave this at the default 0/0.
    CHECK(sg.state.moralePool != std::array<int, 2>{0, 0});
}

TEST_CASE("#243: the File menu silently refuses saves during a computer half", "[save243]") {
    for (const bool both : {false, true}) {
        CAPTURE(both);
        Harness h;
        installMenuFont(h.ctx);
        RecordingScreenManager rec;
        h.ctx.screens = &rec;
        h.ctx.userSaveDir = h.dir / "SAVEGAME";
        BattleModel m = makeSaveableTestModel();
        m.state.aiControlled = {true, both};
        BattleScreen s(std::move(m));
        enterPastOpeningModal(s, h);
        s.devShowMenuBar();
        for (const int command : {menu_cmd::kSaveGame, menu_cmd::kSaveAs}) {
            clickFileMenuEntry(s, h.ctx, command, false);
            REQUIRE_FALSE(s.overlayOpen());
            CHECK_FALSE(rec.noticeShown);
        }
        CHECK_FALSE(fs::exists(h.ctx.userSaveDir));
        s.devFinishEndTurn(h.ctx);
        drainAllModals(h, s);
        REQUIRE(s.model().state.currentSide == 1);
        clickFileMenuEntry(s, h.ctx, menu_cmd::kSaveAs, false);
        CHECK(s.overlayOpen() == !both);
    }
}

TEST_CASE("#243: a named quick save cannot overwrite a file from the computer half", "[save243]") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    BattleModel m = makeSaveableTestModel();
    m.state.aiControlled[1] = true;
    BattleScreen s(std::move(m));
    enterPastOpeningModal(s, h);
    clickFileMenuEntry(s, h.ctx, menu_cmd::kSaveAs);
    REQUIRE(s.overlayOpen());
    for (char c : std::string("MYBTL")) s.handleEvent(h.ctx, UiEvent::text(c));
    clickLoadSaveButton(s, h.ctx, kLoadButton);
    REQUIRE(BattleScreenTestApi::currentSaveNameForTest(s) == "MYBTL");
    s.devFinishEndTurn(h.ctx);
    drainAllModals(h, s);
    REQUIRE(s.model().state.currentSide == 1);
    clickFileMenuEntry(s, h.ctx, menu_cmd::kSaveGame, false);
    CHECK_FALSE(s.overlayOpen());
    std::string error;
    const auto saved = loadSaveFile(h.ctx.userSaveDir / "MYBTL.sav", &error);
    REQUIRE(saved);
    CHECK(saved->state.currentSide == 0);
}

TEST_CASE("Task 4: Save Game with no scenario identity refuses with a notice, never writes") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    BattleScreen s(makeTestModel());  // manifestPath empty -- the dev-fixture case
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening modal

    clickFileMenuEntry(s, h.ctx, menu_cmd::kSaveGame);
    CHECK(rec.noticeShown);
    CHECK_FALSE(s.overlayOpen());       // never even opens Save As
    CHECK(BattleScreenTestApi::currentSaveNameForTest(s).empty());
    REQUIRE_FALSE(fs::exists(h.ctx.userSaveDir));  // nothing written, dir never created
}

TEST_CASE("Task 4: quick-save with no name yet opens Save As instead of writing directly") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    BattleScreen s(makeSaveableTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));

    REQUIRE(BattleScreenTestApi::currentSaveNameForTest(s).empty());  // never named yet
    clickFileMenuEntry(s, h.ctx, menu_cmd::kSaveGame);

    CHECK(s.overlayOpen());  // fell into Save As, not a direct write
    CHECK(h.ctx.pendingLoadSaveMode == LoadSaveShellMode::kSave);
    CHECK(h.ctx.pendingSaveName.empty());
}

TEST_CASE("Task 4: Save As writes a real file, closes the overlay, and remembers the name") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    BattleScreen s(makeSaveableTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));

    clickFileMenuEntry(s, h.ctx, menu_cmd::kSaveAs);
    REQUIRE(s.overlayOpen());
    CHECK(h.ctx.pendingLoadSaveMode == LoadSaveShellMode::kSave);

    // Type a name then click the (now-labeled) Save button -- events forward
    // straight into the overlay (battle_screen.cpp's own "overlay_ swallows
    // every event" citation), using the shell screen's OWN public geometry,
    // exactly like load_save_screen_test.cpp drives it standalone.
    for (char c : std::string("TESTSAV")) s.handleEvent(h.ctx, UiEvent::text(c));
    clickLoadSaveButton(s, h.ctx, kLoadButton);

    CHECK_FALSE(s.overlayOpen());  // closed itself on a successful save
    CHECK(BattleScreenTestApi::currentSaveNameForTest(s) == "TESTSAV");
    REQUIRE(fs::exists(h.ctx.userSaveDir / "TESTSAV.sav"));

    std::string err;
    const std::optional<SaveGame> loaded = loadSaveFile(h.ctx.userSaveDir / "TESTSAV.sav", &err);
    REQUIRE(loaded.has_value());
    CHECK(loaded->scenarioStem == "TESTBTL");
    CHECK(loaded->displayName == "TESTSAV");
}

TEST_CASE("Task 4: a named quick-save writes straight to the current name, no overlay") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    BattleScreen s(makeSaveableTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);

    // Name it via Save As first (the flow the previous test already proves).
    clickFileMenuEntry(s, h.ctx, menu_cmd::kSaveAs);
    for (char c : std::string("MYBTL")) s.handleEvent(h.ctx, UiEvent::text(c));
    clickLoadSaveButton(s, h.ctx, kLoadButton);
    REQUIRE(BattleScreenTestApi::currentSaveNameForTest(s) == "MYBTL");

    std::string err;
    const std::optional<SaveGame> firstWrite = loadSaveFile(h.ctx.userSaveDir / "MYBTL.sav", &err);
    REQUIRE(firstWrite.has_value());
    CHECK(firstWrite->state.currentSide == 0);  // side 0 opens turn 1 (makeSaveableTestModel's default)

    // Advance the half (currentSide flips 0->1 -- turn ITSELF doesn't advance
    // until BOTH sides have gone, but currentSide is enough to prove the
    // SECOND write below is a genuinely fresh snapshot, not a no-op reread of
    // the first file) so the two writes are provably distinguishable, then
    // quick-save. The bar is ALREADY visible from the clickFileMenuEntry()
    // call above and nothing hid it -- showBar=false here for the same
    // reason the modal-open gate tests need it (clickFileMenuEntry's own
    // citation): a second unconditional toggle would turn the bar back OFF,
    // silently making the click below a no-op that this test's own weaker
    // first draft (T4 quality pass) failed to catch.
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    REQUIRE(s.resupplyModalOpen());
    pressEnter(s, h.ctx);  // confirm bulk resupply -> endHalf
    pressEnter(s, h.ctx);  // dismiss the handover modal
    REQUIRE(s.model().state.currentSide == 1);

    clickFileMenuEntry(s, h.ctx, menu_cmd::kSaveGame, /*showBar=*/false);
    CHECK_FALSE(s.overlayOpen());  // direct write -- no shell screen involved
    CHECK(BattleScreenTestApi::currentSaveNameForTest(s) == "MYBTL");
    REQUIRE(fs::exists(h.ctx.userSaveDir / "MYBTL.sav"));

    const std::optional<SaveGame> secondWrite = loadSaveFile(h.ctx.userSaveDir / "MYBTL.sav", &err);
    REQUIRE(secondWrite.has_value());
    CHECK(secondWrite->state.currentSide == 1);  // the SECOND write's own state -- a real re-save happened
}

TEST_CASE("#264: the resupply ladder owns input even over a visible battle menu", "[resupply]") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    BattleScreen s(makeSaveableTestModel());
    s.enter(h.ctx);
    pressEnter(s, h.ctx);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));
    REQUIRE(s.menuBar().barVisible());

    SECTION("end of turn") { s.handleEvent(h.ctx, UiEvent::ctrl('T')); }
    SECTION("individual unit") { REQUIRE(typeOrderKey(s, h.ctx, 'R')); }
    REQUIRE(s.resupplyModalOpen());

    s.handleEvent(h.ctx, clickHeaderOf(s.menuBar(), 0));
    CHECK_FALSE(s.menuBar().menuOpen());
    for (int cmd : {menu_cmd::kCommandTent, menu_cmd::kWeaponPurchase, menu_cmd::kSaveGame,
                    menu_cmd::kSaveAs, menu_cmd::kLoadGame}) {
        CAPTURE(cmd);
        REQUIRE(clickMenuItem(s, h.ctx, cmd));
        REQUIRE(s.resupplyModalOpen());
        CHECK_FALSE(s.overlayOpen());
        CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
        CHECK_FALSE(rec.noticeShown);
    }
    CHECK_FALSE(fs::exists(h.ctx.userSaveDir));
}

TEST_CASE("Task 4: Load Saved Game routes through the abort confirm; Yes opens Load mode, No cancels") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    rec.cannedPrevious = GamePhase::ScenarioSelect;  // never consulted -- overlay path, not a phase change
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    BattleScreen s(makeSaveableTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));

    clickFileMenuEntry(s, h.ctx, menu_cmd::kLoadGame);
    REQUIRE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK(BattleScreenTestApi::confirmModal(s)->message() == "Do you wish to abort the game in progress?");
    CHECK_FALSE(s.overlayOpen());
    CHECK_FALSE(rec.lastRequested.has_value());  // never a real phase transition

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No -- battle unaffected
    CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK_FALSE(s.overlayOpen());
    CHECK_FALSE(rec.lastRequested.has_value());

    // The bar is already visible from the first clickFileMenuEntry() above and
    // nothing hid it in between -- a second unconditional toggle would turn it
    // back OFF (clickFileMenuEntry's own showBar citation).
    clickFileMenuEntry(s, h.ctx, menu_cmd::kLoadGame, /*showBar=*/false);
    REQUIRE(BattleScreenTestApi::confirmModalOpen(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK(s.overlayOpen());
    CHECK(h.ctx.pendingLoadSaveMode == LoadSaveShellMode::kLoad);
    CHECK_FALSE(rec.lastRequested.has_value());  // STILL no real phase change (T5's own seam)

    // Backing out of the Load overlay is harmless -- the battle is still
    // alive underneath (openLoadShell's own citation on why this differs
    // from kNew/kExit's irreversible abandon).
    clickLoadSaveButton(s, h.ctx, kBackButton);
    CHECK_FALSE(s.overlayOpen());
    CHECK(s.model().state.units.size() == 2);  // the battle is still right here
}

// ---------------------------------------------------------------------------
// Stage 10 Task 12: the unit-panel click -> manual Rally flow (orders.md "1a.
// Manual Rally", battle_hud.h's own modeIconClicked citation, battle_screen_
// input.h's own prepareManualRally citation). Every fixture below reuses
// makeTestModel()'s own unit 0 (Confederate, hex 505, unitTypeId 9001, men
// 100, movePoints 5) via a Harness built with kUnitTypeTextWithMp (this
// file's own citation: plain kUnitTypeText has no "MP" column, making
// ManualRallyRefusal::kNotEnoughMp unreachable) -- unitType 9001's own MP
// column there is 5, so mp==5 reads "full" and mp==4 reads "one short".
// men=100 (makeSet()'s own default) keeps rallyCost's strength*rollsUsed/10
// formula non-degenerate: cost 10 at roll 1, cost 50 at the roll-5
// exhaustion clamp. stat9=99/1 are the SAME "always clears at roll 1"/
// "never clears" extremes attrition_test.cpp's own planManualRally fixtures
// use -- kTerrFxText's own Morale column is 0 for unitType 9001's class/
// formation row, so calcAttackNumber's arithmetic here is exactly
// ((stat9*4+0)*0.2)*0.02 at roll 1: 1.6 for stat9=99 (comfortably past
// class 4's own 0.95 threshold), 0.016 for stat9=1 (comfortably short even
// with the full roll-5 bonus added to friendlyCount).

// confedModeIcon()/clickConfedModeIcon() moved to battle_screen_test_util.h (Stage
// 11 T5a DRY fold) once charge_screen_test.cpp became a second consumer.

// A fresh model for the fixtures below -- BattleScreen itself is neither
// copyable nor movable (its own out-of-line destructor, needed for aiDriver_'s
// forward-declared AiTurnDriver, suppresses the implicit move ctor -- battle_
// screen.h's own hasAiDriverForTest citation), so this returns the MODEL, not
// the screen; every call site still constructs `BattleScreen s(...)` in
// place, matching every other fixture in this file.
BattleModel makeRoutedRallyModel() {
    BattleModel m = makeTestModel();
    m.set.roster.units[0].name = "Radford's Cavalry";
    return m;
}

// Selects unit 0 and marks it routed with the given stat9/mp/moralePool[0] --
// the shared setup every refusal/confirm fixture below applies to an
// already-entered, already-selected BattleScreen.
void markRoutedForRally(BattleScreen& s, int stat9, int mp, int moralePool) {
    BattleScreenTestApi::modelForTest(s).state.units[0].outcomeCode = 2;  // routed
    BattleScreenTestApi::modelForTest(s).state.units[0].stat9 = stat9;
    BattleScreenTestApi::modelForTest(s).state.units[0].mp = mp;
    BattleScreenTestApi::modelForTest(s).state.moralePool[0] = moralePool;
}

// Quality fix round: 9 of the fixtures below repeated the SAME 4-line
// preamble (construct via makeRoutedRallyModel(), enter(), dismiss the
// opening turn modal with Enter, REQUIRE the auto-select) before calling
// markRoutedForRally -- folded into one helper. BattleScreen is neither
// copyable nor movable (makeRoutedRallyModel's own citation), so this still
// takes `s` by reference rather than returning a ready screen; every call
// site still constructs `BattleScreen s(makeRoutedRallyModel())` itself,
// matching every other fixture in this file.
void enterAndSelectRoutedUnit(BattleScreen& s, AppContext& ctx, int stat9, int mp, int moralePool) {
    s.enter(ctx);
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal, auto-selects unit 0
    REQUIRE(*s.model().selectedUnit == 0);
    markRoutedForRally(s, stat9, mp, moralePool);
}

TEST_CASE("Stage 10 Task 12 [RE 0047b6f0 -> 00417d20]: a panel click on a routed, affordable "
          "own-side unit opens the confirm modal with format 202's cost when the ladder will "
          "succeed") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/5, /*moralePool=*/1000);

    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));  // sanity: nothing open before the click
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::rallyModalOpen(s));

    char expected[512];
    std::snprintf(expected, sizeof(expected), kRallyConfirmSuccessFormat, /*cost=*/10);  // 100*1/10
    CHECK(BattleScreenTestApi::rallyModal(s)->message() == expected);
}

TEST_CASE("Stage 33 [RE 0043d060 zone 0x35d]: a portrait click on a routed unit toggles the leader "
          "box and opens no Rally modal") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/5, /*moralePool=*/1000);
    s.handleEvent(h.ctx, UiEvent::mouseDown(40, 398));  // the left portrait rect (6,369,69,58)
    CHECK(s.hud().rowExpanded(0, BattleHud::PanelRow::kLeader));
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
    clickConfedModeIcon(s, h.ctx);
    CHECK(BattleScreenTestApi::rallyModalOpen(s));
}

TEST_CASE("Stage 10 Task 12 [RE 00463b40 param_2==0]: a panel click on a routed, affordable "
          "own-side unit opens the confirm modal with format 204's unit name and cost when the "
          "ladder will exhaust to failure") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/1, /*mp=*/5, /*moralePool=*/1000);

    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::rallyModalOpen(s));

    char expected[512];
    std::snprintf(expected, sizeof(expected), kRallyConfirmFailureFormat, "Radford's Cavalry", /*cost=*/50);
    CHECK(BattleScreenTestApi::rallyModal(s)->message() == expected);
}

TEST_CASE("#302 [RE 463c7b / 463d58]: the Rally question shows the rounded cost it stores at [0x4fd4cc], not "
          "the truncated 00463aa0 estimate", "[stage57]") {
    // 105 men succeeding on roll 1 ask round(10.5) = 11 (estimate 10); 15 men failing ask round(7.5) = 8
    // (estimate 7).
    for (const bool succeeds : {true, false}) {
        CAPTURE(succeeds);
        Harness h(kWeaponText, kUnitTypeTextWithMp);
        BattleScreen s(makeRoutedRallyModel());
        enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/succeeds ? 99 : 1, /*mp=*/5, /*moralePool=*/1000);
        BattleScreenTestApi::modelForTest(s).state.units[0].men = succeeds ? 105 : 15;

        clickConfedModeIcon(s, h.ctx);
        REQUIRE(BattleScreenTestApi::rallyModalOpen(s));
        char expected[512];
        if (succeeds)
            std::snprintf(expected, sizeof(expected), kRallyConfirmSuccessFormat, 11);
        else
            std::snprintf(expected, sizeof(expected), kRallyConfirmFailureFormat, "Radford's Cavalry", 8);
        CHECK(BattleScreenTestApi::rallyModal(s)->message() == expected);
    }
}

TEST_CASE("Stage 10 Task 12 [INV]: Yes on a SUCCEEDING confirm commits 'Y' -- outcomeCode "
          "cleared, mp zeroed, undo cleared, a Rally combat-log line, and the format-203 result "
          "notice naming the unit") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    TempDir logDir("rally_combat_log_success");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    RecordingScreenManager rec;
    h.ctx.combatLog = &log;
    h.ctx.screens = &rec;

    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/5, /*moralePool=*/1000);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::rallyModalOpen(s));

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes (ConfirmModal's own Enter==choose(true))
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));

    CHECK(s.model().state.units[0].outcomeCode == 0);  // 'Y' clears it (the SECOND such writer)
    CHECK(s.model().state.units[0].mp == 0);
    CHECK(s.model().state.moralePool[0] == 1000 - 10);  // 100*1/-10
    CHECK(s.undoEmpty());

    const std::vector<std::string> lines = readLines(logPath);
    const std::vector<std::string> rally = linesWithPrefix(lines, "RALLY|");
    REQUIRE(rally.size() == 1);
    CHECK(rally.back().find("unit=0(Radford's Cavalry)") != std::string::npos);
    CHECK(rally.back().find("result=success") != std::string::npos);

    char expected[512];
    std::snprintf(expected, sizeof(expected), kRallySuccessFormat, "Radford's Cavalry");
    CHECK(rec.noticeShown);
    CHECK(rec.noticeText == expected);
}

TEST_CASE("Stage 10 Task 12 [INV]: Yes on a FAILING confirm commits 'B' -- outcomeCode stays "
          "routed, mp zeroed, undo cleared, a Rally combat-log line, and NO result notice") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    TempDir logDir("rally_combat_log_fail");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    RecordingScreenManager rec;
    h.ctx.combatLog = &log;
    h.ctx.screens = &rec;

    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/1, /*mp=*/5, /*moralePool=*/1000);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::rallyModalOpen(s));

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));

    CHECK(s.model().state.units[0].outcomeCode == 2);  // 'B' leaves it routed
    CHECK(s.model().state.units[0].mp == 0);
    CHECK(s.model().state.moralePool[0] == 1000 - 50);  // 100*5/-10

    const std::vector<std::string> lines = readLines(logPath);
    const std::vector<std::string> rally = linesWithPrefix(lines, "RALLY|");
    REQUIRE(rally.size() == 1);
    CHECK(rally.back().find("result=fail") != std::string::npos);
    CHECK_FALSE(rec.noticeShown);  // 'B' has no result modal (orders.md's own effects table)
}

TEST_CASE("#318: both Rally results center the map, only success plays the Rally sound", "[rally]") {
    for (const int stat9 : {99, 1}) {
        CAPTURE(stat9);
        Harness h(kWeaponText, kUnitTypeTextWithMp);
        BattleScreen s(makeRoutedRallyModel());
        enterAndSelectRoutedUnit(s, h.ctx, stat9, 5, 1000);
        const int centered = s.camera()->scrollRow();
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Down));
        REQUIRE(s.camera()->scrollRow() != centered);
        clickConfedModeIcon(s, h.ctx);
        REQUIRE(BattleScreenTestApi::rallyModalOpen(s));
        CHECK(BattleScreenTestApi::devRowPlayCount(s, 6) == 0);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK(s.camera()->scrollRow() == centered);
        CHECK(BattleScreenTestApi::devRowPlayCount(s, 6) == int(stat9 == 99));
        CHECK(BattleScreenTestApi::devRowPlayCount(s, 5) == 0);
        CHECK(BattleScreenTestApi::devRowPlayCount(s, 7) == 0);
    }
}

TEST_CASE("Stage 45: the Rally tail flags the unit done in the unit queue, rallied or not", "[stage45][tail]") {
    for (const int stat9 : {99, 1}) {  // the ladder succeeds ('Y', 0044c850) or fails ('B', 0044ca90)
        CAPTURE(stat9);
        Harness h(kWeaponText, kUnitTypeTextWithMp);
        RecordingScreenManager rec;
        h.ctx.screens = &rec;
        BattleScreen s(makeRoutedRallyModel());
        enterAndSelectRoutedUnit(s, h.ctx, stat9, /*mp=*/5, /*moralePool=*/1000);
        const auto& entries = BattleScreenTestApi::unitCycleForTest(s).entries();
        REQUIRE(entries.size() == 1);
        REQUIRE(entries[0].unitIdx == 0);
        clickConfedModeIcon(s, h.ctx);
        REQUIRE(BattleScreenTestApi::rallyModalOpen(s));
        CHECK_FALSE(entries[0].done);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
        REQUIRE(s.model().state.units[0].mp == 0);
        CHECK(entries[0].done);
    }
}

TEST_CASE("Stage 10 Task 12 [INV]: No on the confirm modal leaves state byte-unchanged and logs "
          "nothing") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    TempDir logDir("rally_combat_log_no");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/5, /*moralePool=*/1000);
    const BattleState before = s.model().state;
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::rallyModalOpen(s));

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
    CHECK(s.model().state == before);

    const std::vector<std::string> lines = readLines(logPath);
    CHECK(linesWithPrefix(lines, "RALLY|").empty());
}

TEST_CASE("Stage 10 Task 12 [RE]: a panel click on a NON-routed selected unit is no gesture at "
          "all -- no modal, no notice (the HTHCF toggle, issue #25, is not ported)") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].outcomeCode == 0);  // active, not routed

    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
    CHECK_FALSE(rec.noticeShown);
}

TEST_CASE("Stage 10 Task 12 [RE 00417d20 precondition A]: MP below the unit type's own MP "
          "column refuses kNotEnoughMp -- notice text is string 199 verbatim, no modal") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/4, /*moralePool=*/1000);

    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
    REQUIRE(rec.noticeShown);
    CHECK(rec.noticeText == kRallyNotEnoughMpText);
}

TEST_CASE("Stage 10 Task 12 [RE 00417d20 precondition B]: pool below rallyCost refuses "
          "kInsufficientMorale -- notice text is format 201 with cost then pool, no modal") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/5, /*moralePool=*/0);

    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
    REQUIRE(rec.noticeShown);
    char expected[512];
    std::snprintf(expected, sizeof(expected), kRallyInsufficientMoraleFormat, /*cost=*/10, /*pool=*/0);
    CHECK(rec.noticeText == expected);
}

TEST_CASE("Stage 10 Task 12 [INV]: an AI-controlled current side's own routed-unit panel click "
          "is inert -- order-issuing, gated the same as End Turn/Undo/Dig-In/Rest/Formation") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BattleModel m = makeTestModel();
    m.state.aiControlled[0] = true;  // AI plays Confederate (side 0) -- opens first
    BattleScreen s(std::move(m));
    s.enter(h.ctx);

    BattleScreenTestApi::modelForTest(s).state.units[0].outcomeCode = 2;
    BattleScreenTestApi::modelForTest(s).state.units[0].stat9 = 99;
    BattleScreenTestApi::modelForTest(s).state.units[0].mp = 5;
    BattleScreenTestApi::modelForTest(s).state.moralePool[0] = 1000;
    // No opening-modal dismiss/auto-select needed -- aiControlsCurrentSide()
    // gates the click before prepareManualRally's own selection read matters.

    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
    CHECK_FALSE(rec.noticeShown);
}

TEST_CASE("Stage 10 Task 12 [INV]: a panel click while another modal is already open is "
          "refused by the existing modal guard -- no rallyModal_ opens") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    installMenuFont(h.ctx);
    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/5, /*moralePool=*/1000);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // opens resupplyModal_
    REQUIRE(s.resupplyModalOpen());

    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
    REQUIRE(s.resupplyModalOpen());  // the earlier modal is still the one owning input
}

TEST_CASE("Stage 10 Task 12 [RE 0047b6f0 -- PC_UNIT1, the panel's own unit] (fix round, spec "
          "review MAJOR): a panel click targets the unit THAT PANEL SHOWS, not the global "
          "cross-side selection cursor a right-click on an enemy hex moved") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/5, /*moralePool=*/1000);  // unit 0 (Confederate): routed

    // Inspect the enemy (Task 12's own right-click test above uses the SAME
    // hex): the global cursor moves to unit 1 (Union), but the Confederate
    // panel (side 0) still shows unit 0 -- battlefield.md's own "each panel
    // persists independently" pin.
    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 10, 10));
    REQUIRE(*s.model().selectedUnit == 1);
    REQUIRE(s.hud().lastSelected(0) == 0);

    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::rallyModalOpen(s));  // still targets unit 0, NOT the now-selected unit 1
    char expected[512];
    std::snprintf(expected, sizeof(expected), kRallyConfirmSuccessFormat, /*cost=*/10);  // 100*1/10
    CHECK(BattleScreenTestApi::rallyModal(s)->message() == expected);
}

TEST_CASE("Stage 10 Task 12 [RE] (fix round, inverse guard): the panel's own displayed unit "
          "being NOT routed refuses the gesture even while the global selection cursor points "
          "at a routed unit elsewhere") {
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    BattleScreen s(makeRoutedRallyModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(*s.model().selectedUnit == 0);
    REQUIRE(s.model().state.units[0].outcomeCode == 0);  // the Confederate panel's own unit: active

    // The Union unit is routed -- irrelevant to the CONFEDERATE panel's own
    // gesture: selecting it only moves the global cursor and fills the
    // UNION panel (Task 12's own independent-panel pin), never touching
    // hud().lastSelected(0).
    BattleScreenTestApi::modelForTest(s).state.units[1].outcomeCode = 2;
    s.handleEvent(h.ctx, rightClickHex(*s.camera(), 10, 10));
    REQUIRE(*s.model().selectedUnit == 1);
    REQUIRE(s.model().state.units[*s.model().selectedUnit].outcomeCode == 2);  // global cursor IS routed

    clickConfedModeIcon(s, h.ctx);  // side 0's own panel still shows unit 0, active
    CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
}

TEST_CASE("Stage 10 Task 12c [INV]: render() draws the open Rally confirm modal -- a modal that "
          "handles input but is never painted froze the screen on the owner's own playtest") {
    // Same WoodStyle-frame derivation as Task 13's "renders through WoodStyle"
    // test far above: rallyModal_ is styled via the SAME turnModalStyle_
    // instance (prepareManualRally's own "rallyModal_->setStyle(&turnModalStyle_,
    // ...)" citation) -- resolved against this Harness's synthetic grayscale
    // MAINSCRN.LBM (writeMinimalLbm's palette[i] = (i,i,i)), WoodStyle::
    // resolve()'s nearestIndex minimum for its frame_ oracle target
    // (123,51,15) lands on index 63 (round(mean(123,51,15)) = round(189/3) =
    // 63). Nothing else in this synthetic corpus draws that index (Task 13's
    // own citation: terrain fillIndex=5, HUD fallback fill 200, minimap 80,
    // unit dots 135/149, viewport ink 255, text ink 126) -- so its count is a
    // precise, non-visual proxy for "the modal panel was actually painted",
    // not just that some pixel somewhere changed.
    Harness h(kWeaponText, kUnitTypeTextWithMp);
    installMenuFont(h.ctx);
    BattleScreen s(makeRoutedRallyModel());
    enterAndSelectRoutedUnit(s, h.ctx, /*stat9=*/99, /*mp=*/5, /*moralePool=*/1000);

    auto countIndex = [](const IndexedFramebuffer& f, uint8_t idx) {
        int n = 0;
        for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
            for (int x = 0; x < IndexedFramebuffer::kWidth; ++x)
                if (f.pixel(x, y) == idx) ++n;
        return n;
    };

    IndexedFramebuffer fbBefore;
    s.render(h.ctx, fbBefore);
    REQUIRE(countIndex(fbBefore, 63) == 0);  // nothing open yet -- no wood frame anywhere

    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::rallyModalOpen(s));

    IndexedFramebuffer fbOpen;
    s.render(h.ctx, fbOpen);
    // The bug: rallyModal_ was never in render()'s sibling list, so this was
    // 0 -- an open, input-eating modal the player could never see or answer.
    CHECK(countIndex(fbOpen, 63) > 100);  // the modal panel's own wood frame, actually painted

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    REQUIRE_FALSE(BattleScreenTestApi::rallyModalOpen(s));

    IndexedFramebuffer fbClosed;
    s.render(h.ctx, fbClosed);
    CHECK(countIndex(fbClosed, 63) == 0);  // dismissed -- the wood frame is gone again, back to pre-click
}



namespace {
std::string specialistApproachWeapons(int range) {
    std::string text = kWeaponText;
    text.replace(text.find("501\t8\t5\t0"), 9, "501\t8\t5\t" + std::to_string(range));
    return text;
}
std::string specialistApproachTypes() {
    std::string text = kUnitTypeTextWithMp;
    size_t pos = 0;
    bool header = true;
    while ((pos = text.find("\r\n", pos)) != std::string::npos) {
        const std::string col = header ? "\tZOC" : "\t0";
        text.insert(pos, col); pos += col.size() + 2; header = false;
    }
    return text;
}
BattleModel specialistApproachModel() {
    BattleModel m = makeSpecialistStackTestModel();
    m.state.moveUnit(0, 504);
    m.set.roster.units[0].hexId = 504;
    for (auto& u : m.state.units) {
        u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 90;
        u.men = u.origMen = 100; u.arrivalTurn = 0;
        u.attackedFromDir.fill(false);
    }
    for (auto& hex : m.set.map.hexes) test::setHarnessHexTerrain(hex, 999);
    for (int idx : {154, 155, 156}) test::setHarnessHexTerrain(m.set.map.hexes[size_t(idx)], 1);
    return m;
}
}
// Stage 13 uses the existing Specialist fixture and the exact local tables
// loaded by its screen. The forced corridor leaves only one attack endpoint.
TEST_CASE("Specialist approach offers choice before exact movement", "[stage13][charge-integration]") {
    for (int range : {0, 1}) {
        for (bool artillery : {false, true}) {
            DYNAMIC_SECTION("Range " << range << " answer " << artillery) {
                Harness h(specialistApproachWeapons(range), specialistApproachTypes());
                BattleModel m = specialistApproachModel();
                CombatLog log;
                const auto logPath = h.dir / "combat.log";
                REQUIRE(log.open(logPath, "# stage13"));
                h.ctx.combatLog = &log;
                BattleScreen screen(std::move(m), 42, 43);
                screen.enter(h.ctx);
                screen.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
                REQUIRE(screen.devSelectHex(504));
                const auto& state = screen.model().state;
                REQUIRE(state.unitsAt(506) == std::vector<int>{1, 2});
                const auto planned = planAttack(state, 0, 506,
                    loadSpreadTable(h.dir / "SPREAD/UNITTYPE.TXT"),
                    loadSpreadTable(h.dir / "SPREAD/WEAPON.TXT"), screen.model().set.map,
                    loadTileInfo(h.dir / "SPREAD/TILEINFO.TXT"),
                    loadTerrFx(h.dir / "SPREAD/TERRFX.TXT"), loadTransFx(h.dir / "SPREAD/TRANSFX.TXT"),
                    AttackEligibilityOptions{});
                REQUIRE(planned.result.ok);
                const auto& p = *planned.plan;
                CHECK(p.fromHexId == 505);
                CHECK(p.movement.path == std::vector<int>{505});
                CHECK(p.movement.originHexId == 504);
                CHECK(p.movement.destinationHexId == 505);
                CHECK(p.movement.terrainCost == 1);
                CHECK(p.movement.executionDebit == 1);
                CHECK(p.movement.resultMp == 4);
                CHECK_FALSE(p.needsReform);
                CHECK(p.formationCost == 0);
                CHECK(p.resultFormation == 1);
                CHECK(p.mpAfterFormation == 4);
                CHECK(p.attackCostResolved);
                CHECK(p.attackCost == 0);
                CHECK(p.mpAfterAttackBudget == 4);
                CHECK(p.finalAttackMp == 0);
                const BattleState before = state;
                const auto saved = screen.buildSaveGame();
                screen.devIssueAttack(h.ctx, 5, 6);
                REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(screen));
                CHECK(BattleScreenTestApi::stackChoiceModal(screen)->leftLabel() == "Just Combat");
                CHECK(BattleScreenTestApi::stackChoiceModal(screen)->rightLabel() == "Just Artillery");
                CHECK(state == before);
                CHECK(screen.buildSaveGame().rngState == saved.rngState);
                CHECK(screen.buildSaveGame().aiRngState == saved.aiRngState);
                CHECK_FALSE(screen.moveAnimating());
                for (const auto* prefix : {"MOV|", "ATK|", "CHARGE|"})
                    CHECK(linesWithPrefix(readLines(logPath), prefix).empty());
                screen.handleEvent(h.ctx, UiEvent::key(artillery ? UiKey::Enter : UiKey::Escape));
                CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(screen));
                const auto lines = readLines(logPath);
                const auto moves = linesWithPrefix(lines, "MOV|");
                const auto attacks = linesWithPrefix(lines, "ATK|");
                REQUIRE(moves.size() == 1);
                REQUIRE(attacks.size() == 1);
                CHECK(moves[0].find("from=504 to=505|mp=4") != std::string::npos);
                CHECK(attacks[0].find("att=0(") != std::string::npos);
                CHECK(attacks[0].find(artillery ? "def=2(" : "def=1(") != std::string::npos);
                CHECK(std::find(lines.begin(), lines.end(), moves[0]) < std::find(lines.begin(), lines.end(), attacks[0]));
                CHECK(linesWithPrefix(lines, "CHARGE|").empty());
                CHECK(state.units[0].fired);
                CHECK(state.units[0].mp == 0);
                CHECK(state.units[0].supply == 7);
                CHECK(screen.undoEmpty());
            }
        }
    }
}


TEST_CASE("Infeasible Specialist approach suppresses choice", "[stage13][charge-integration]") {
    for (int range : {0, 1}) {
        for (bool blockAfterPicker : {false, true}) {
            for (bool artillery : {false, true}) {
                DYNAMIC_SECTION("Range " << range << " blocked replay " << blockAfterPicker << " answer " << artillery) {
                    Harness h(specialistApproachWeapons(range), specialistApproachTypes());
                    if (!blockAfterPicker) {
                        std::string terrain = cwg2::test::kTerrFxText;
                        const std::string row = "1\tGrass\t3\t1\tTest\t0\t1\t3\t0";
                        terrain.replace(terrain.find(row), row.size(), "1\tGrass\t3\t1\tTest\t0\t1\t3\t5");
                        cwg2::test::writeTextFile(h.dir / "SPREAD/TERRFX.TXT", terrain);
                    }
                    CombatLog log;
                    const auto logPath = h.dir / "combat.log";
                    REQUIRE(log.open(logPath, "# stage13"));
                    h.ctx.combatLog = &log;
                    BattleScreen s(specialistApproachModel(), 42, 43);
                    s.enter(h.ctx);
                    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
                    REQUIRE(s.devSelectHex(504));
                    if (blockAfterPicker) {
                        s.devIssueAttack(h.ctx, 5, 6);
                        REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(s));
                        test::setHarnessHexTerrain(const_cast<BattleModel&>(s.model()).set.map.hexes[155], 999);
                    } else {
                        const auto& m = s.model();
                        const auto types = loadSpreadTable(h.dir / "SPREAD/UNITTYPE.TXT");
                        const auto tiles = loadTileInfo(h.dir / "SPREAD/TILEINFO.TXT");
                        const auto terrain = loadTerrFx(h.dir / "SPREAD/TERRFX.TXT");
                        const auto trans = loadTransFx(h.dir / "SPREAD/TRANSFX.TXT");
                        const auto move = previewMovePath(m.state, 0, std::vector<int>{505}, types, m.set.map, tiles, terrain, trans);
                        REQUIRE(move.result.ok);
                        CHECK(move.terrainCost == 1);
                        CHECK(move.resultMp == 4);
                        const auto planned = planAttack(m.state, 0, 506, types,
                            loadSpreadTable(h.dir / "SPREAD/WEAPON.TXT"), m.set.map, tiles, terrain, trans,
                            AttackEligibilityOptions{});
                        REQUIRE_FALSE(planned.result.ok);
                        CHECK_FALSE(planned.plan);
                    }
                    // External mutation precedes the response snapshot.
                    const BattleState before = s.model().state;
                    const auto saved = s.buildSaveGame();
                    const bool undoBefore = s.undoEmpty();
                    if (blockAfterPicker) s.handleEvent(h.ctx, UiEvent::key(artillery ? UiKey::Enter : UiKey::Escape));
                    else s.devIssueAttack(h.ctx, 5, 6);
                    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
                    CHECK(s.model().state == before);
                    CHECK(s.buildSaveGame().rngState == saved.rngState);
                    CHECK(s.buildSaveGame().aiRngState == saved.aiRngState);
                    CHECK(s.model().state.unitsAt(504) == std::vector<int>{0});
                    CHECK(s.model().state.unitsAt(505).empty());
                    CHECK(s.model().state.unitsAt(506) == std::vector<int>{1, 2});
                    CHECK(s.model().state.units[0].mp == 5);
                    CHECK(s.model().state.units[0].formation == 1);
                    CHECK(s.model().state.units[0].supply == 8);
                    CHECK(s.model().state.units[0].dugIn == before.units[0].dugIn);
                    CHECK(s.model().state.units[0].historyStat == before.units[0].historyStat);
                    CHECK(s.model().state.vpOwner == before.vpOwner);
                    CHECK(s.model().state.vpAccrued == before.vpAccrued);
                    CHECK(s.model().state.vpHexValue == before.vpHexValue);
                    CHECK(s.model().state.moralePool == before.moralePool);
                    CHECK(s.undoEmpty() == undoBefore);
                    CHECK_FALSE(s.moveAnimating());
                    for (const auto* prefix : {"MOV|", "ATK|", "CHARGE|"})
                        CHECK(linesWithPrefix(readLines(logPath), prefix).empty());
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Stage 34 #137 [RE 004869b0(1) at the head of WM_LBUTTONDOWN, 00478560:68 /
// 0044e000:67]: every left click inside a panel window is refused during an AI
// half (unit-panel-strip.md "AI-half gate").
// ---------------------------------------------------------------------------

namespace {
// The left stat rect (77,368,145,60) and the right one (320+90,368,145,60).
constexpr int kLeftStatX = 149, kRightStatX = 320 + 160, kStatY = 398;
// A panel spot no zone covers: below the left stat rect, above the name strip.
constexpr int kLeftBlankX = 150, kLeftBlankY = 365 + 70;
}  // namespace

TEST_CASE("Stage 34 #137: during an AI half a left click on either panel is refused -- no row toggle "
          "anywhere in either panel (the charge icon: charge_screen_test.cpp)", "[battle_screen]") {
    using Row = BattleHud::PanelRow;
    Harness h;
    BattleModel m = makeTestModel(/*side=*/1);
    m.state.aiControlled[0] = true;  // AI plays side 0, which opens
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening handover modal
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(s.aiControlled(0));
    REQUIRE(s.model().state.currentSide == 0);

    for (const auto& [x, y] : {std::pair{kLeftStatX, kStatY}, std::pair{kRightStatX, kStatY},
                               std::pair{40, kStatY}, std::pair{kLeftBlankX, kLeftBlankY}}) {
        s.handleEvent(h.ctx, UiEvent::mouseDown(x, y));
    }
    for (int side = 0; side < 2; ++side) {
        CHECK_FALSE(s.hud().rowExpanded(side, Row::kStat));
        CHECK_FALSE(s.hud().rowExpanded(side, Row::kLeader));
    }
}

TEST_CASE("Stage 34 #137: hotseat and the human's own half of a vs-AI battle are not refused",
          "[battle_screen]") {
    using Row = BattleHud::PanelRow;
    SECTION("hotseat: no AI seat at all") {
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        s.handleEvent(h.ctx, UiEvent::mouseDown(kLeftStatX, kStatY));
        s.handleEvent(h.ctx, UiEvent::mouseDown(kRightStatX, kStatY));
        CHECK(s.hud().rowExpanded(0, Row::kStat));
        CHECK(s.hud().rowExpanded(1, Row::kStat));
    }
    SECTION("vs AI, the human's own half: both panels still toggle") {
        Harness h;
        BattleModel m = makeTestModel();
        m.state.aiControlled[1] = true;  // AI plays side 1; side 0 (the human) opens
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE_FALSE(s.aiControlled(0));
        s.handleEvent(h.ctx, UiEvent::mouseDown(kLeftStatX, kStatY));
        s.handleEvent(h.ctx, UiEvent::mouseDown(kRightStatX, kStatY));
        CHECK(s.hud().rowExpanded(0, Row::kStat));
        CHECK(s.hud().rowExpanded(1, Row::kStat));
    }
}

TEST_CASE("#405: with both sides AI neither half takes a panel click: the frame is disabled on both",
          "[battle_screen]") {
    using Row = BattleHud::PanelRow;
    for (const int side : {0, 1}) {
        CAPTURE(side);
        Harness h;
        BattleModel m = makeTestModel();
        m.state.aiControlled = {true, true};
        m.state.currentSide = side;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE_FALSE(s.turnModalOpen());
        REQUIRE(s.model().state.currentSide == side);
        s.handleEvent(h.ctx, UiEvent::mouseDown(kLeftStatX, kStatY));
        CHECK_FALSE(s.hud().rowExpanded(0, Row::kStat));
    }
}

TEST_CASE("#405: during an AI half the minimap still recenters and drags, but the strip gets no hover",
          "[battle_screen]") {
    Harness h;
    BattleModel m = makeTestModel(/*side=*/1);
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(s.aiControlled(0));

    const Rect content = s.hud().minimapContentRect();
    const int col0 = s.camera()->scrollCol();
    const int row0 = s.camera()->scrollRow();
    s.handleEvent(h.ctx, UiEvent::mouseDown(content.x + content.w - 2, content.y + content.h - 2));
    CHECK((s.camera()->scrollCol() != col0 || s.camera()->scrollRow() != row0));

    // The strip's windows are children of the disabled frame: no hover hint from a button or a panel.
    const std::string bar = s.hud().messageText();
    const Rect undo = BattleHud::buttonRect(BattleHud::kUndoButtonIndex, 0);
    s.handleEvent(h.ctx, UiEvent::mouseMove(undo.x + 2, undo.y + 2));
    CHECK(s.hud().messageText() == bar);
    s.handleEvent(h.ctx, UiEvent::mouseMove(40, 398));
    CHECK(s.hud().messageText() == bar);
    CHECK(bar != "Undo");

    // The minimap floats above the panels: dragged down over the left panel, a
    // click on its content there still reaches it.
    const Rect mm = s.hud().minimapRect();
    s.handleEvent(h.ctx, UiEvent::mouseDown(mm.x + 5, mm.y + 2));
    s.handleEvent(h.ctx, UiEvent::mouseMove(5, BattleHud::panelRect(0).y + 2));
    s.handleEvent(h.ctx, UiEvent::mouseUp(5, BattleHud::panelRect(0).y + 2));
    const Rect moved = s.hud().minimapContentRect();
    const int px = moved.x + 1, py = moved.y + 5;
    REQUIRE(moved.contains(px, py));
    REQUIRE(BattleHud::panelRect(0).contains(px, py));
    const int col1 = s.camera()->scrollCol();
    const int row1 = s.camera()->scrollRow();
    s.handleEvent(h.ctx, UiEvent::mouseDown(px, py));
    CHECK((s.camera()->scrollCol() != col1 || s.camera()->scrollRow() != row1));
}

// ---- Stage 39 B1: the battle end in a campaign (pins-screens.md §2.11, pins-flow.md §3.1) ----------

namespace {

struct CampaignCallLog {
    std::vector<BattleScreen::CampaignBattleResult> records;
    std::vector<int> advances;
    bool resumeAtResult = false;  // what the restored run's flag reads; taking it clears it
};

// A battle screen on the saveable fixture with its campaign calls observed, entered and past the opening
// modal. Confederate 5/1 VP -> tier 1 (Major Victory) for side 0.
void enterObservedBattle(Harness& h, BattleScreen& s, CampaignCallLog& log, bool dismissOpening = true,
                         std::array<int, 2> vp = {5, 1}) {
    BattleScreenTestApi::modelForTest(s).state.vpAccrued = vp;
    BattleScreenTestApi::modelForTest(s).state.losses.killed = {11, 22};
    BattleScreenTestApi::modelForTest(s).state.losses.wounded = {33, 44};
    BattleScreenTestApi::modelForTest(s).set.info.fullName = "Test Battle";
    BattleScreenTestApi::setCampaignCallsForTest(
        s, {[&log](CampaignRun&, const BattleScreen::CampaignBattleResult& r) { log.records.push_back(r); },
            [&log](AppContext&, int column) { log.advances.push_back(column); },
            [&log](CampaignRun&) { return std::exchange(log.resumeAtResult, false); }});
    s.enter(h.ctx);
    if (dismissOpening) s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // the opening modal
}

bool resultScreenOpen(const BattleScreen& s) {
    return dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(s)) != nullptr;
}

}  // namespace

TEST_CASE("#242: losing the last Confederate unit in the sweep asks to save only once", "[empty242]") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleModel m = makeSaveableTestModel();
    m.state.currentSide = 1;
    m.state.aiControlled[1] = true;
    BattleScreen s(std::move(m));
    CampaignCallLog log;
    enterObservedBattle(h, s, log, false);
    // As in #83, trap the routed unit so the real rally sweep removes it on handover.
    auto& model = BattleScreenTestApi::modelForTest(s);
    model.state.moveUnit(0, 0);
    for (int hex : {1, 100, 101}) cwg2::test::setHarnessHexTerrain(rules_test::hexRef(model.set.map, hex), -1);
    model.state.units[0].outcomeCode = kOutcomeRouted;
    model.state.units[0].stat9 = 1;
    s.devFinishEndTurn(h.ctx);
    REQUIRE(model.state.units[0].outcomeCode == kOutcomeRemoved);
    REQUIRE(s.turnModalOpen());
    CHECK(BattleScreenTestApi::turnModalText(s) == s.turnModalMessage());
    pressEnter(s, h.ctx);  // handover. The removal notice is audience 2, silent on this human half.
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(BattleScreenTestApi::campaignSaveModal(s) != nullptr);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    s.update(h.ctx, 0.1);
    CHECK_FALSE(s.turnModalOpen());
    CHECK_FALSE(BattleScreenTestApi::campaignSaveModal(s));
    REQUIRE(resultScreenOpen(s));
    CHECK(log.records.size() == 1);
    pressEnter(s, h.ctx);
    pressEnter(s, h.ctx);
    CHECK(log.advances.size() == 1);
}

TEST_CASE("Stage 39 B1: a standalone battle end opens the result screen at once and records nothing") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BattleScreen s(makeSaveableTestModel());
    BattleScreenTestApi::setAiSide(s, 1, true);  // vs the computer: the grade is the picked side's (#259)
    CampaignCallLog log;
    enterObservedBattle(h, s, log);

    CHECK_FALSE(s.endGrade().has_value());
    s.devOpenEndgameReport(h.ctx);
    REQUIRE(s.endGrade().has_value());
    CHECK(s.endGrade()->tier == 1);  // Confederate 5/1 for the Confederate player
    CHECK(BattleScreenTestApi::campaignSaveModal(s) == nullptr);  // 004c0800 gates 651 on g_IsCampaignGame
    REQUIRE(resultScreenOpen(s));
    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));
    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));
    CHECK(rec.lastRequested == GamePhase::MainMenu);
    CHECK(log.records.empty());
    CHECK(log.advances.empty());
}

TEST_CASE("Stage 39 B1: a campaign battle end asks 651; No records the battle once and the second result "
          "click continues the campaign with its column") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(makeSaveableTestModel(/*side=*/1));
    BattleScreenTestApi::setAiSide(s, 0, true);  // a campaign battle is against the computer
    CampaignCallLog log;
    enterObservedBattle(h, s, log);

    s.devOpenEndgameReport(h.ctx);
    const ConfirmModal* prompt = BattleScreenTestApi::campaignSaveModal(s);
    REQUIRE(prompt != nullptr);
    CHECK(prompt->message() ==
          "The smoke has cleared, General.\nDo you wish to save the game\nbefore proceeding to the campaign "
          "screens\nand re-equipping your army?");
    CHECK_FALSE(s.overlayOpen());
    CHECK(log.records.empty());  // nothing is recorded before the prompt is answered

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    REQUIRE(resultScreenOpen(s));
    REQUIRE(log.records.size() == 1);
    const BattleScreen::CampaignBattleResult& r = log.records[0];
    CHECK(r.fullName == "Test Battle");
    // The Union player's grade of a 5/1 Confederate lead is its tier 5; the column is side-absolute.
    CHECK(r.column == outcomeColumn(5, 1));
    CHECK(r.killed == std::array<int, 2>{11, 22});
    CHECK(r.wounded == std::array<int, 2>{33, 44});
    CHECK(r.vp == std::array<int, 2>{5, 1});

    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));  // stage 2
    CHECK(log.advances.empty());
    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));  // the advance
    REQUIRE(log.advances.size() == 1);
    CHECK(log.advances[0] == r.column);
    CHECK_FALSE(rec.lastRequested.has_value());  // the campaign routes, not the main menu
}

TEST_CASE("Stage 39 B1: 651 Yes opens Save As; the panel's close opens the result screen and only then "
          "records (00430da0 runs at 0x3d7's WM_CREATE, after the save)") {
    Harness h;
    installMenuFont(h.ctx);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(makeSaveableTestModel());
    CampaignCallLog log;
    enterObservedBattle(h, s, log);

    SECTION("a cancelled save still advances") {
        s.devOpenEndgameReport(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
        REQUIRE(dynamic_cast<LoadSaveShellScreen*>(BattleScreenTestApi::overlayForTest(s)) != nullptr);
        CHECK(h.ctx.pendingLoadSaveMode == LoadSaveShellMode::kSave);
        CHECK(log.records.empty());
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // cancel the panel
        CHECK(resultScreenOpen(s));
        CHECK(log.records.size() == 1);
    }
    SECTION("a written save advances, and the file holds the battle") {
        s.devOpenEndgameReport(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
        for (char c : std::string("CAMP")) s.handleEvent(h.ctx, UiEvent::text(c));
        clickLoadSaveButton(s, h.ctx, kLoadButton);
        CHECK(fs::exists(h.ctx.userSaveDir / "CAMP.sav"));
        CHECK(resultScreenOpen(s));
        CHECK(log.records.size() == 1);
    }
    SECTION("a battle with no scenario identity advances at once") {
        BattleScreenTestApi::modelForTest(s).set.manifestPath.clear();
        s.devOpenEndgameReport(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
        CHECK(resultScreenOpen(s));
        CHECK(log.records.size() == 1);
    }
}

TEST_CASE("Stage 39 B1: the campaign record is made once per battle; a re-entry to the result screen does "
          "not record again (pins-flow.md §2's re-accumulation risk, not ported)") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(makeSaveableTestModel());
    CampaignCallLog log;
    enterObservedBattle(h, s, log);

    s.devOpenEndgameReport(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    REQUIRE(log.records.size() == 1);
    BattleScreenTestApi::reopenResultScreenForTest(s, h.ctx);
    CHECK(log.records.size() == 1);
}

TEST_CASE("Stage 39 B1: the AI does not play on under the 651 prompt") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleModel m = makeSaveableTestModel();
    m.state.aiControlled[0] = true;  // the side to move is the computer's
    BattleScreen s(std::move(m));
    CampaignCallLog log;
    enterObservedBattle(h, s, log);

    s.devOpenEndgameReport(h.ctx);
    REQUIRE(BattleScreenTestApi::campaignSaveModal(s) != nullptr);
    const BattleState before = s.model().state;
    for (int i = 0; i < 50; ++i) s.update(h.ctx, 1.0);
    CHECK(BattleScreenTestApi::campaignSaveModal(s) != nullptr);  // still asking; the human answers
    CHECK(s.model().state.units == before.units);
    CHECK(s.model().state.currentSide == before.currentSide);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK(resultScreenOpen(s));
}

TEST_CASE("Stage 39: a campaign battle restored from a 651 save resumes into the result screen, without the "
          "prompt, and records once") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(makeSaveableTestModel());
    BattleScreenTestApi::setAiSide(s, 1, true);  // a campaign battle is against the computer
    CampaignCallLog log;
    log.resumeAtResult = true;
    // The saved state is the ended battle's: an empty Union side ends it (checkBattleEnd reproduces it).
    // VP 3/1 is tier 2; the early elimination nudges it to 1 toward the survivor, so the grade shows the
    // end reason was kept.
    BattleScreenTestApi::modelForTest(s).state.units[1].men = 0;
    BattleScreenTestApi::modelForTest(s).set.info.lastTurn.hour += 8;  // 10 turns: turn 1 finishes early
    enterObservedBattle(h, s, log, /*dismissOpening=*/false, /*vp=*/{3, 1});

    CHECK_FALSE(log.resumeAtResult);  // the flag is taken
    CHECK(BattleScreenTestApi::campaignSaveModal(s) == nullptr);
    CHECK_FALSE(s.turnModalOpen());
    REQUIRE(resultScreenOpen(s));
    CHECK_FALSE(dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(s))->showsReport());  // stage 1
    REQUIRE(s.endGrade().has_value());
    CHECK(s.endGrade()->tier == 1);  // tier 2 nudged by the Union's elimination
    CHECK(log.records.size() == 1);
    BattleScreenTestApi::reopenResultScreenForTest(s, h.ctx);
    CHECK(log.records.size() == 1);
    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));
    CHECK(log.advances.empty());
    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));
    CHECK(log.advances.size() == 1);
}

TEST_CASE("Stage 43 (#211): an early end with both rosters empty gives no nudge and no scaling") {
    // 00430da0's direction is 00475680(0), then 00475680(1): with neither side holding a record, neither is
    // favoured (pins-early-finish.md §3). checkBattleEnd names the non-acting side as the winner; the grade
    // and the money do not follow it.
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(makeSaveableTestModel());
    BattleScreenTestApi::setAiSide(s, 1, true);  // a campaign battle is against the computer
    CampaignCallLog log;
    log.resumeAtResult = true;
    BattleState& state = BattleScreenTestApi::modelForTest(s).state;
    state.units[0].men = 0;
    state.units[1].men = 0;
    state.losses.weaponCostCaptured = {100, 100};
    state.supplyPool = {0, 0};
    BattleScreenTestApi::modelForTest(s).set.info.lastTurn.hour += 8;  // 10 turns: turn 1 finishes early
    enterObservedBattle(h, s, log, /*dismissOpening=*/false, /*vp=*/{3, 1});

    REQUIRE(resultScreenOpen(s));
    REQUIRE(s.endGrade().has_value());
    CHECK(s.endGrade()->tier == 2);  // VP 3/1, nudged toward neither side
    CHECK(s.model().state.losses.weaponCostCaptured == std::array<int, 2>{100, 100});  // not x1.25/x0.75
}

TEST_CASE("Stage 39: without the resume flag a restored campaign battle plays on") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(makeSaveableTestModel());
    CampaignCallLog log;
    enterObservedBattle(h, s, log);
    CHECK_FALSE(s.overlayOpen());
    CHECK_FALSE(s.endGrade().has_value());
    CHECK(log.records.empty());
}

TEST_CASE("Stage 39: a resume whose saved state checkBattleEnd does not call over grades as a turn-limit end "
          "(no nudge)") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(makeSaveableTestModel());
    BattleScreenTestApi::setAiSide(s, 1, true);  // a campaign battle is against the computer
    CampaignCallLog log;
    log.resumeAtResult = true;
    BattleScreenTestApi::modelForTest(s).set.info.lastTurn.hour += 8;  // 10 turns: a nudge could apply
    enterObservedBattle(h, s, log, /*dismissOpening=*/false, /*vp=*/{3, 1});  // turn 1, both sides alive
    REQUIRE(resultScreenOpen(s));
    REQUIRE(s.endGrade().has_value());
    CHECK(s.endGrade()->tier == 2);  // VP-graded, no early-finish nudge
    CHECK(log.records.size() == 1);
}

TEST_CASE("Stage 39: a campaign battle ending at the turn limit through finishEndTurn asks 651, then records "
          "and continues") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(makeSaveableTestModel());  // Harness TURNTIME.TXT => 2 total turns
    CampaignCallLog log;
    enterObservedBattle(h, s, log);

    auto endHalf = [&] {
        s.handleEvent(h.ctx, UiEvent::ctrl('T'));      // end turn -> bulk-resupply modal
        REQUIRE(s.resupplyModalOpen());
        pressEnter(s, h.ctx);  // confirm -> finishEndTurn
    };
    for (int i = 0; i < 3; ++i) {
        endHalf();
        REQUIRE(BattleScreenTestApi::campaignSaveModal(s) == nullptr);
        pressEnter(s, h.ctx);  // the handover modal
    }
    endHalf();  // the Union ends turn 2 of 2
    REQUIRE(BattleScreenTestApi::campaignSaveModal(s) != nullptr);
    CHECK_FALSE(s.overlayOpen());
    CHECK(log.records.empty());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    REQUIRE(resultScreenOpen(s));
    REQUIRE(log.records.size() == 1);
    // Both seats human here: the grade is the second-half player's (#259), the Union's tier 5 of VP 5/1;
    // the column is side-absolute, the Confederates' Major Victory.
    CHECK(s.endSide() == 1);
    CHECK(log.records[0].vp == std::array<int, 2>{5, 1});
    CHECK(s.endGrade()->tier == 5);
    CHECK(log.records[0].column == 1);
    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));
    s.handleEvent(h.ctx, UiEvent::mouseDown(320, 240));
    REQUIRE(log.advances.size() == 1);
    CHECK(log.advances[0] == log.records[0].column);
    CHECK_FALSE(rec.lastRequested.has_value());
}

// ---- Stage 53: the result screen's side in hotseat (#259) and the sweep's flights behind the handover (#261) --

namespace {

const ReportInputs* resultInputs(const BattleScreen& s) {
    const auto* rep = dynamic_cast<const ReportScreen*>(BattleScreenTestApi::overlayForTest(s));
    return rep ? &rep->inputs() : nullptr;
}

// A flight of `unit` one hex on from where it stands, the executor run (so it plays the Rout voice).
RoutFlight oneHexFlight(const BattleScreen& s, int unit) {
    const int from = s.model().state.units[size_t(unit)].hexId;
    return RoutFlight{unit, RoutExit::kFled, from, from + 1, from + 1, {from + 1}};  // one stepped hex
}

}  // namespace

TEST_CASE("#177: the decisive attack finishes before any queued board exit can score", "[combat177]") {
    using T = BattleScreenTestApi;
    Harness h;
    ScenarioSet set = makeMoveAndAttackSet(5);
    hexAt(set.map, 506)->list18 = {1, 0};
    hexAt(set.map, 506)->list8 = {40, 0};
    hexAt(set.map, 507)->list8 = {70, 0};
    // Only the attacker's approach is open. The defender breaks with no retreat hex.
    for (const auto& [col, row] : hexNeighbors(5, 7))
        if (hexIdOf(col, row) != 506) cwg2::test::setHarnessHexTerrain(*hexAt(set.map, hexIdOf(col, row)), -1);
    BattleModel m = buildFixtureModel(std::move(set), 0, 8);
    rules_test::passMeleeLadder(m.state.units[0]);
    BattleScreen s(std::move(m), 11, 23);
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { pressEnter(s, h.ctx); });
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
    const auto attack = s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(attack.ok);
    const auto& state = s.model().state;
    REQUIRE(state.units[1].men == 0);
    const auto vp = state.vpAccrued;
    REQUIRE(s.moveAnimating());
    s.update(h.ctx, 10);
    REQUIRE(T::boardExitModalOpen(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes queues E behind A.
    CHECK_FALSE(s.endGrade());
    const auto notices = drainAllModals(h, s);
    REQUIRE_FALSE(notices.empty());
    CHECK(notices.back() == BattleScreen::formatAttackResultModal(attack));
    REQUIRE(resultScreenOpen(s));
    CHECK(state.units[0].men > 0);
    CHECK(state.vpAccrued == vp);
    CHECK(state.vpFromHexes == std::array<int, 2>{0, 0});
    CHECK(state.currentSide == 0);
}

TEST_CASE("#177: a computer losing its last attacker opens the campaign save prompt once", "[combat177]") {
    Harness h;
    Prefs prefs;
    prefs.combatReport = CombatReport::Never;
    h.ctx.prefs = &prefs;
    h.ctx.campaign = CampaignRun{};
    BattleModel m = makeSaveableTestModel();
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    CampaignCallLog log;
    enterObservedBattle(h, s, log);
    auto& state = BattleScreenTestApi::modelForTest(s).state;
    state.evictUnit(0);
    state.units[0].men = 0;
    AttackResult attack;
    attack.ok = true;
    attack.attackerIdx = 0;
    attack.defenderIdx = 1;
    s.presentAttackResult(h.ctx, attack);
    REQUIRE(BattleScreenTestApi::campaignSaveModal(s));
    REQUIRE(s.endGrade());
    s.update(h.ctx, 10);
    CHECK(state.currentSide == 0);
    CHECK(log.records.empty());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    REQUIRE(resultScreenOpen(s));
    CHECK(log.records.size() == 1);
}

TEST_CASE("#177: a pending reinforcement keeps the battle live even on the last half", "[combat177]") {
    Harness h;
    BattleScreen s(makeTestModel());
    enterPastOpeningModal(s, h);
    auto& m = BattleScreenTestApi::modelForTest(s);
    auto& state = m.state;
    state.turn = battleTurnCount(h.ctx.paths, m.set.info);
    state.currentSide = 1;
    state.pendingReinforcements.push_back(BattleUnit{.side = 0, .men = 100, .arrivalTurn = state.turn});
    state.evictUnit(0);
    state.units[0].men = 0;
    AttackResult attack;
    attack.ok = true;
    attack.attackerIdx = 1;
    attack.defenderIdx = 0;
    s.presentAttackResult(h.ctx, attack);
    drainAllModals(h, s);
    CHECK_FALSE(s.endGrade());
    CHECK_FALSE(s.overlayOpen());
}

TEST_CASE("#259: in hotseat the result screen is the second-half player's, whoever ended the battle; vs the "
          "computer the picked side's [RE 004bf710 4bf7f0, 4bf80f, 4bf864, 4bf88a; 0042d020; 004306e0 430ba3]",
          "[stage53]") {
    // The Union starts empty on turn 1 of 10. The Confederate End Turn catches it before any flip.
    // The original flips to the Union first (4bf7f0),
    // writes the flag (4bf864) and then finds the Union empty (4bf869 -> 4bf88a): the Union's defeat screen.
    // VP 3/1 is the Confederates' tier 2 (the Union's 4); the early finish favours the survivor, the
    // Confederates, so it is their tier 1 (the Union's 5), and their weapon money takes the x1.25.
    std::optional<std::array<int, 2>> money;
    for (const bool vsAi : {false, true}) {
        INFO((vsAi ? "vs the computer" : "hotseat"));
        Harness h;
        BattleModel m = makeTestModel(/*side=*/0);
        m.state.vpAccrued = {3, 1};
        m.state.units[1].men = 0;
        m.state.losses.weaponCostCaptured = {100, 100};
        m.set.info.lastTurn.hour += 8;  // 10 turns: turn 1 finishes early
        if (vsAi) m.state.aiControlled[1] = true;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        pressEnter(s, h.ctx);  // the opening handover
        REQUIRE(s.model().state.currentSide == 0);
        s.handleEvent(h.ctx, UiEvent::ctrl('T'));
        REQUIRE(s.resupplyModalOpen());
        pressEnter(s, h.ctx);  // finishEndTurn: the Union is gone
        const ReportInputs* in = resultInputs(s);
        REQUIRE(in != nullptr);
        REQUIRE(s.endGrade().has_value());
        const int side = vsAi ? 0 : 1;
        CHECK(s.endSide() == side);
        CHECK(in->side == side);
        CHECK(in->grade->tier == s.endGrade()->tier);
        if (vsAi) {
            CHECK(s.endGrade()->tier == 1);
            CHECK(s.endGrade()->headline == "A Major Victory for the Confederate player");
            CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, in->grade, in->side) == "REBWIN.LBM");
            CHECK(ReportScreen::cursorFrame(ReportMode::kEndgame, in->grade, in->side) ==
                  SpriteCursor::frameForCursorId(0x19));
        } else {
            CHECK(s.endGrade()->tier == 5);
            CHECK(s.endGrade()->headline == "The Union has suffered a Major Defeat");
            CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, in->grade, in->side) == "UNONDEF.LBM");
            CHECK(ReportScreen::cursorFrame(ReportMode::kEndgame, in->grade, in->side) ==
                  SpriteCursor::frameForCursorId(0x1f));
        }
        // The same battle in either seat lands in the same .BTL column, and settles the same money: both
        // are side-absolute.
        CHECK(outcomeColumn(s.endGrade()->tier, s.endSide()) == outcomeColumn(1, 0));
        const std::array<int, 2> settled = s.model().state.losses.weaponCostCaptured;
        CHECK(settled[0] - s.model().state.supplyPool[0] == 125);
        if (money) CHECK(settled == *money);
        money = settled;
    }
}

TEST_CASE("#259: the result side at any end: hotseat 1 - firstPlayer, vs the computer the picked side "
          "[RE 004bf710 4bf803..4bf864; 004c0750 4c07f0]",
          "[stage53]") {
    for (const int firstPlayer : {0, 1}) {
        for (const int picked : {0, 1}) {
            for (const bool vsAi : {false, true}) {
                INFO("firstPlayer " << firstPlayer << " picked " << picked << (vsAi ? " vs the computer" : " hotseat"));
                Harness h;
                BattleModel m = makeTestModel(picked);
                m.state.firstPlayer = firstPlayer;
                m.state.currentSide = firstPlayer;  // campaignSideFlag() here would name the first player
                m.state.aiControlled = {false, false};
                if (vsAi) m.state.aiControlled[size_t(1 - picked)] = true;
                BattleScreen s(std::move(m));
                s.enter(h.ctx);
                s.devOpenEndgameReport(h.ctx);
                REQUIRE(resultInputs(s) != nullptr);
                const int side = vsAi ? picked : 1 - firstPlayer;
                CHECK(s.endSide() == side);
                CHECK(resultInputs(s)->side == side);
            }
        }
    }

    // A sweep end in hotseat whose swept side is the first player (the 0x3a0 arm, deviation 2): the
    // nested advance flips to the survivor and writes the flag before the end, so the report is the
    // survivor's.
    BattleEndResult end;
    end.over = true;
    end.reason = BattleEndReason::kOwnEliminated;
    end.winningSide = 1;
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().state.currentSide == 0);
    BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {}, {}, end);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // the handover
    REQUIRE(resultInputs(s) != nullptr);
    CHECK(s.endSide() == 1);
}

TEST_CASE("#261: the half-start sweep's flight voice and camera wait behind the handover, and play before its "
          "notices [RE 004bf710 4bfea1 before 00497f60 at 4bfede; 00497760 497d45..497d68]",
          "[stage53]") {
    BattleEndResult end;
    end.over = true;
    end.reason = BattleEndReason::kOwnEliminated;
    const auto rouVoices = [](const BattleScreen& s) {
        return BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRout);
    };

    SECTION("a human half: the handover, then the voice, then the notice") {
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {routNotice(kRoutFledId, kWarningTitleId, 2, 0)},
                                                        {}, std::nullopt, {oneHexFlight(s, 0)});
        REQUIRE(s.turnModalOpen());
        CHECK(BattleScreenTestApi::turnModalText(s) == s.turnModalMessage());
        CHECK(rouVoices(s) == 0);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // the handover
        CHECK(rouVoices(s) == 1);
        REQUIRE(s.moveAnimating());
        CHECK_FALSE(s.turnModalOpen());
        finishWalks(s, h.ctx);
        CHECK(BattleScreenTestApi::turnModalTitle(s) == "WARNING");
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK_FALSE(s.turnModalOpen());
        CHECK(rouVoices(s) == 1);
    }
    SECTION("#296 the first flight's notice precedes the second walk at the selected speed") {
        Harness h;
        Prefs prefs;
        prefs.moveSpeed = 20;
        h.ctx.prefs = &prefs;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        pressEnter(s, h.ctx);
        auto first = oneHexFlight(s, 0);
        first.sweepNoticeCount = 1;
        auto second = oneHexFlight(s, 1);
        BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {routNotice(kRoutFledId, kWarningTitleId, 2, 0)},
                                                        {}, std::nullopt, {first, second});
        pressEnter(s, h.ctx);
        REQUIRE(s.moveAnimating());
        CHECK(rouVoices(s) == 1);
        s.update(h.ctx, .25);
        REQUIRE(s.moveAnimating());
        CHECK_FALSE(s.turnModalOpen());
        s.update(h.ctx, .2);
        REQUIRE_FALSE(s.moveAnimating());
        CHECK(rouVoices(s) == 1);
        REQUIRE(BattleScreenTestApi::turnModalText(s) == kRoutFledText);
        pressEnter(s, h.ctx);
        REQUIRE(s.moveAnimating());
        CHECK(rouVoices(s) == 2);
        s.update(h.ctx, .45);
        CHECK_FALSE(s.moveAnimating());
        CHECK(BattleScreenTestApi::devWalkVoiceStopCount(s) == 2);
    }
    SECTION("an AI half without a handover plays the flight immediately") {
        Harness h;
        BattleScreen s(makeTestModel());
        BattleScreenTestApi::setAiSide(s, 1, true);
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        BattleScreenTestApi::modelForTest(s).state.currentSide = 1;  // the computer's half starts
        BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {}, {}, std::nullopt, {oneHexFlight(s, 1)});
        CHECK_FALSE(s.turnModalOpen());
        CHECK(rouVoices(s) == 1);
        s.update(h.ctx, 0.001);
        CHECK(rouVoices(s) == 1);
    }
    SECTION("a sweep end with the handover: its dismissal plays the flight, then the report opens") {
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {}, {}, end, {oneHexFlight(s, 0)});
        REQUIRE(s.turnModalOpen());
        CHECK_FALSE(s.overlayOpen());
        CHECK(rouVoices(s) == 0);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK(rouVoices(s) == 1);
        REQUIRE(s.moveAnimating());
        CHECK_FALSE(s.overlayOpen());
        finishWalks(s, h.ctx);
        CHECK(s.overlayOpen());
    }
    SECTION("a sweep end on an AI half, no handover: the flight plays at once, then the report") {
        Harness h;
        BattleScreen s(makeTestModel());
        BattleScreenTestApi::setAiSide(s, 0, true);
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {}, {}, end, {oneHexFlight(s, 0)});
        CHECK_FALSE(s.turnModalOpen());
        CHECK(rouVoices(s) == 1);
        REQUIRE(s.moveAnimating());
        CHECK_FALSE(s.overlayOpen());
        finishWalks(s, h.ctx);
        CHECK(s.overlayOpen());
    }
    SECTION("ending-side arrivals before a sweep end on an AI half: the flight follows their box") {
        Harness h;
        BattleScreen s(makeTestModel());
        BattleScreenTestApi::setAiSide(s, 0, true);
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        EndHalfResult half;
        half.endingSideArrivals = {ArrivalInfo{/*stateIndex=*/1}};
        BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {}, half, end, {oneHexFlight(s, 0)});
        REQUIRE(s.turnModalOpen());
        CHECK(rouVoices(s) == 0);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK(rouVoices(s) == 1);
        REQUIRE(s.moveAnimating());
        CHECK_FALSE(s.overlayOpen());
        finishWalks(s, h.ctx);
        CHECK(s.overlayOpen());
    }
    SECTION("no flight: the handover alone, nothing presented") {
        Harness h;
        BattleScreen s(makeTestModel());
        s.enter(h.ctx);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        BattleScreenTestApi::beginHalfAfterSweepForTest(s, h.ctx, {});
        CHECK(drainTitledModals(h, s).size() == 1);
        CHECK(rouVoices(s) == 0);
    }
}
