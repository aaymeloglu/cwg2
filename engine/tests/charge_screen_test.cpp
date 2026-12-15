// Tests for the Charge order at the shell layer (Stage 11 Task 5, orders.md
// "1b. Charge"): the unit-panel arm gesture + voice, the mode/orders icon,
// refusals, the confirm modal, and the committed replay. Term-level planCharge/
// resolveAttack coverage already lives in charge_test.cpp (Task 3/4); this file
// is the INTEGRATION layer -- BattleScreenInput's toggleCharge()/chargeArmed()/
// issueAttackOrderWithChoice, BattleHud's selectedUnitMode()/mode-icon blit, and
// BattleScreen's charge confirm modal (the S10-5 fold's own ModalKind::kCharge).
//
// Fixtures: this file is the SECOND consumer of battle_screen_test.cpp's base
// PICS/SPREAD Harness/makeTestModel/clickConfedModeIcon -- battle_screen_test_util.h
// (Stage 11 T5a DRY fold) is the shared home; see that header's own citation.
#include <catch2/catch_test_macros.hpp>
#include "rules/attack_plan.h"

#include <array>
#include <fstream>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "battle/battle_model.h"
#include "battle/hex_geometry.h"
#include "battle_screen_test_util.h"
#include "combat_test_util.h"  // rules_test::passDifficultyGate
#include "gamedata/game_set.h"
#include "platform/framebuffer.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/orders.h"
#include "rules/presentation.h"
#include "shell/combat_log.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;
using cwg2::test::Harness;
using cwg2::test::selectKeepingStat9;
using cwg2::test::makeBareMap;
using cwg2::test::clickConfedModeIcon;
using cwg2::test::pressHudButton;
using cwg2::test::typeOrderKey;
using cwg2::test::installMenuFont;
using cwg2::test::countIndex;
using cwg2::test::leftClickHex;
using cwg2::test::readLines;
using cwg2::test::linesWithPrefix;
using cwg2::test::kWeaponText;

namespace {

// kUnitTypeTextWithMp (battle_screen_test_util.h's own Harness default is
// kUnitTypeText, no MP/Charge columns) plus a "Charge?" column
// (toggleCharge()'s own 00417d20 gate + selectedUnitMode's 00417bc0 ladder, both
// reading UNITTYPE.TXT's own "Charge?" header) -- an ADDITIVE variant, same
// "not a shared-fixture edit" precedent kUnitTypeTextWithMp's own citation in
// battle_screen_test.cpp established. 9001 (Infantry, class 4 -- the HQ type
// every OTHER shared-Harness test uses) gets Charge?=0 (it's an HQ, not
// eligible, and no pre-existing test needs it to be); this file's own
// charge-eligible fixture units use 9002 (Cavalry, class 1, Charge?=1)
// instead, so this table's mere existence never disturbs a shared test.
const std::string kUnitTypeTextWithCharge =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\tCharge?\tZOC\tSpot Range\r\n"
    "9001\t1\t4\t1\t0\tInfantry\t1\t5\t0\t0\t1\r\n"
    "9002\t1\t1\t1\t0\tCavalry\t1\t5\t1\t0\t1\r\n"
    "9003\t1\t7\t2\t0\tArtillery\t1\t5\t0\t0\t1\r\n"
    "9004\t1\t3\t1\t0\tSpecialist\t1\t5\t0\t0\t1\r\n";

Roster resolveChargeRoster(std::vector<UnitRecord> units, std::vector<OrgRecord> orgs) {
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    const SpreadTable weapons =
        parseSpreadTable(reinterpret_cast<const uint8_t*>(kWeaponText.data()), kWeaponText.size(), "WEAPON.TXT");
    return resolveRoster(std::move(units), {}, std::move(orgs), unitTypes, weapons);
}

// index 0: a Confederate Cavalry charger (class 1, Charge?=1) at hex 505;
// index 1: a Union Infantry defender (class 4, Charge?=0 -- irrelevant, it
// never arms) ADJACENT at hex 506 (hexNeighbors(5,5)'s own entry, the SAME
// pairing battle_screen_test.cpp's own makeAdjacentAttackModel uses),
// weaponId 501 (melee, Range=0 in kWeaponText). kTerrFxText's own class-1
// rows carry Morale=0 (battle_screen_test_util.h's own citation) -- the SAME
// simplification charge_test.cpp's own makeChargeTerrFx() deliberately
// engineers, so calcAttackNumber here reduces to `(stat9+roll)*0.016` and
// chargeReadiness to `(stat7*4+u7)*0.004` on this flat (uniform elevGrid=0)
// map, no leader -- charge_test.cpp's own hand-derived formulas apply
// verbatim. `attackerMp` defaults to 10 (comfortably clears every class-1
// threshold this file's tests need, kMp>9/kMp>6 both); `attackerStat7`
// defaults to 100 (readiness 1.6, comfortably past every threshold-0.3 gate);
// `attackerStat9`/`attackerSupply`/`moralePool` are the per-test knobs.
BattleModel makeChargeableAttackModel(int attackerMp = 10, int attackerStat9 = 99, int attackerSupply = 8,
                                      int moralePool = 1000, int attackerStat7 = 100) {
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

    UnitRecord confed;
    confed.id = 1;
    confed.name = "Test Cavalry";
    confed.side = 0;
    confed.hexId = 505;
    confed.arrivalTurn = 0;
    confed.movePoints = attackerMp;
    confed.unitTypeId = 9002;  // Cavalry -- class 1, Charge?=1
    confed.orgNodeId = confedOrg.id;
    confed.weaponId = 501;
    confed.origMen = 100;
    confed.men = 100;
    confed.u7 = 0;
    confed.u8 = 85;

    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 506;
    unionUnit.arrivalTurn = 0;
    unionUnit.movePoints = 5;
    unionUnit.unitTypeId = 9001;
    unionUnit.orgNodeId = unionOrg.id;
    unionUnit.weaponId = 501;
    unionUnit.origMen = 100;
    unionUnit.men = 100;
    unionUnit.u7 = 82;
    unionUnit.u8 = 85;

    set.roster = resolveChargeRoster({confed, unionUnit}, {confedOrg, unionOrg});
    set.placement = buildPlacement(set.roster.units);
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/attackerSupply);
    m.state.units[0].mp = attackerMp;
    m.state.units[0].stat7 = attackerStat7;
    m.state.units[1].stat7 = 50;
    m.state.units[1].stat8 = 50;  // troopsInHex(506) = organizationStrength(50,50,100) -- a real, nonzero divisor
    m.state.units[0].stat9 = attackerStat9;
    m.state.moralePool[0] = moralePool;
    return m;
}

// Enters, dismisses the opening turn modal (auto-selects the Confederate
// charger, state index 0), and hands back the harness/screen ready for a
// panel click or a map click.
void enterAndDismissTurnModal(BattleScreen& s, AppContext& ctx) {
    s.enter(ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(ctx, UiEvent::key(UiKey::Enter)); });  // attackerStat9 is the knob
    REQUIRE(*s.model().selectedUnit == 0);
}

// Stage 11 Task 5: the mode/orders icon's own SCRNPART.LBM cells (pinned
// coordinates, all 74x25 -- battle_hud.cpp's own modeIconSrcRect citation),
// each painted with a distinct sentinel fill (all outside every OTHER pixel
// value this synthetic corpus already uses -- battle_screen_test.cpp's own
// Task 12c render-test citation names 5/63/80/126/135/149/200/255) so a test
// can tell WHICH cell a given (mode, armed, side) combination actually blitted.
constexpr int kIconCellW = 0x4a, kIconCellH = 0x19;
constexpr int kIconRowConfed = 0x133, kIconRowUnion = 0x14d;
constexpr uint8_t kFillNone = 70;
constexpr uint8_t kFillConfedOff = 71;
constexpr uint8_t kFillConfedOn = 72;
constexpr uint8_t kFillBugle = 73;
constexpr uint8_t kFillUnionOff = 74;
constexpr uint8_t kFillUnionOn = 75;

void writeChargeIconSheet(const fs::path& path) {
    namespace d = cwg2::test::detail;
    constexpr int w = 640, h = 480;
    std::vector<uint8_t> bmhd;
    d::pushBe16(bmhd, uint16_t(w));
    d::pushBe16(bmhd, uint16_t(h));
    d::pushBe16(bmhd, 0);
    d::pushBe16(bmhd, 0);
    bmhd.push_back(8);
    bmhd.push_back(0);
    bmhd.push_back(0);
    bmhd.push_back(0);
    d::pushBe16(bmhd, 0);
    bmhd.push_back(10);
    bmhd.push_back(11);
    d::pushBe16(bmhd, uint16_t(w));
    d::pushBe16(bmhd, uint16_t(h));

    std::vector<uint8_t> cmap(256 * 3, 0);
    for (int i = 0; i < 256; ++i) {
        cmap[size_t(i) * 3 + 0] = uint8_t(i);
        cmap[size_t(i) * 3 + 1] = uint8_t(i);
        cmap[size_t(i) * 3 + 2] = uint8_t(i);
    }

    std::vector<uint8_t> body(size_t(w) * h, uint8_t(200));  // background, matching this corpus's usual fill
    auto fillCell = [&](int x0, int y0, uint8_t v) {
        for (int y = y0; y < y0 + kIconCellH; ++y)
            for (int x = x0; x < x0 + kIconCellW; ++x) body[size_t(y) * w + x] = v;
    };
    fillCell(0, kIconRowConfed, kFillNone);
    fillCell(0x4a, kIconRowConfed, kFillConfedOff);
    fillCell(0x94, kIconRowConfed, kFillConfedOn);
    fillCell(0xde, kIconRowConfed, kFillBugle);
    fillCell(0x4a, kIconRowUnion, kFillUnionOff);
    fillCell(0x94, kIconRowUnion, kFillUnionOn);

    std::vector<uint8_t> inner;
    d::pushTag(inner, "PBM ");
    d::pushChunk(inner, "BMHD", bmhd);
    d::pushChunk(inner, "CMAP", cmap);
    d::pushChunk(inner, "BODY", body);
    std::vector<uint8_t> bytes;
    d::pushTag(bytes, "FORM");
    d::pushBe32(bytes, uint32_t(inner.size()));
    bytes.insert(bytes.end(), inner.begin(), inner.end());

    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

// panelRect(0) = {0, kBarY(365), 320, 74}; kLeftLayout.modeIcon =
// {228,38,74,25} (battle_hud.cpp's own PanelLayout table) -> the Confederate
// panel's own mode-icon rect is {228, 403, 74, 25}. Sampling a pixel a few
// px inside that rect (not the very corner, in case a future frame border
// is added around the cell) tells us which SCRNPART.LBM cell got blitted.
uint8_t sampleConfedModeIcon(const IndexedFramebuffer& fb) { return fb.pixel(228 + 10, 403 + 10); }
// panelRect(1).x == kPanelW (320, battle_hud.cpp's own panelRect citation) --
// kRightLayout.modeIcon's own x (241) is PANEL-RELATIVE, so the Union
// panel's mode icon sits at the ABSOLUTE screen x 320+241=561, not 241 (an
// earlier draft of this helper sampled x=251, which falls INSIDE the
// Confederate panel's own 0..320 span and silently read that panel's cell
// instead -- caught when this test's own first failing run reported the
// Confederate row's fill at what was meant to be a Union-panel sample).
uint8_t sampleUnionModeIcon(const IndexedFramebuffer& fb) { return fb.pixel(320 + 241 + 10, 403 + 10); }

void installSmallFont(AppContext& ctx) {
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 32;
    sheet.pixels.assign(size_t(sheet.width) * sheet.height, 1);
    for (auto& c : sheet.palette) c = Color{200, 200, 200};
    ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kMenuFontSpec));
}

}  // namespace

// ---------------------------------------------------------------------------
// selectedUnitMode [RE 00417bc0]
// ---------------------------------------------------------------------------

TEST_CASE("selectedUnitMode [RE 00417bc0]: routed && mp>=fullMp -> kRally; routed && mp<fullMp -> kNone") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel();
    m.state.units[0].outcomeCode = 2;  // routed
    m.state.units[0].mp = 5;           // 9002's own MP column (kUnitTypeTextWithCharge) is 5 -- full
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    CHECK(selectedUnitMode(m.state, 0, unitTypes) == UnitPanelMode::kRally);

    m.state.units[0].mp = 4;  // short of the fullMp column
    CHECK(selectedUnitMode(m.state, 0, unitTypes) == UnitPanelMode::kNone);
}

TEST_CASE("selectedUnitMode [RE 00417bc0]: not routed, mp<2 -> kNone even when otherwise eligible") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel(/*attackerMp=*/1);
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    CHECK(selectedUnitMode(m.state, 0, unitTypes) == UnitPanelMode::kNone);
}

TEST_CASE("selectedUnitMode [RE 00417bc0]: Charge?==0 (an HQ, 9001) -> kNone regardless of everything else") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel();
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    // Deploy the HQ so the independent class/formation gate is open.
    // At MP5/supply8, Charge?0 must be the only reason it cannot charge.
    m.state.units[1].formation = 1;
    CHECK(selectedUnitMode(m.state, 1, unitTypes) == UnitPanelMode::kNone);
    auto enabledTypes = unitTypes;
    enabledTypes.rows[size_t(m.state.units[1].unitTypeIdx)]
        [size_t(findColumn(enabledTypes, "Charge?"))] = "1";
    CHECK(selectedUnitMode(m.state, 1, enabledTypes) == UnitPanelMode::kCharge);
}

TEST_CASE("selectedUnitMode [RE 00417bc0]: class 1 needs an enemy within radius 2 -- kNone with none in "
          "range, kCharge once one is") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel(/*attackerMp=*/10);
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    // Move the only enemy far away (hexDistance(505, 2020) is well past 2).
    m.state.units[1].hexId = 2020;
    CHECK(selectedUnitMode(m.state, 0, unitTypes) == UnitPanelMode::kNone);

    m.state.units[1].hexId = 506;  // adjacent again -- within radius 2
    CHECK(selectedUnitMode(m.state, 0, unitTypes) == UnitPanelMode::kCharge);
}

TEST_CASE("selectedUnitMode [RE 00417bc0]: supply<2 -> kNone on an otherwise-eligible unit") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel();
    m.state.units[0].supply = 1;
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    CHECK(selectedUnitMode(m.state, 0, unitTypes) == UnitPanelMode::kNone);
}

TEST_CASE("selectedUnitMode [RE 00417bc0]: class 1 formation 0 needs mp>9 (mp==9 refuses, mp==10 clears)") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    BattleModel m9 = makeChargeableAttackModel(/*attackerMp=*/9);
    CHECK(selectedUnitMode(m9.state, 0, unitTypes) == UnitPanelMode::kNone);
    BattleModel m10 = makeChargeableAttackModel(/*attackerMp=*/10);
    CHECK(selectedUnitMode(m10.state, 0, unitTypes) == UnitPanelMode::kCharge);
}

TEST_CASE("selectedUnitMode [RE 00417bc0]: class 1 formation 1 needs mp>6 (mp==6 refuses, mp==7 clears)") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    BattleModel m6 = makeChargeableAttackModel(/*attackerMp=*/6);
    m6.state.units[0].formation = 1;
    CHECK(selectedUnitMode(m6.state, 0, unitTypes) == UnitPanelMode::kNone);
    BattleModel m7 = makeChargeableAttackModel(/*attackerMp=*/7);
    m7.state.units[0].formation = 1;
    CHECK(selectedUnitMode(m7.state, 0, unitTypes) == UnitPanelMode::kCharge);
}

// ---------------------------------------------------------------------------
// Arm gesture [RE 00417d20:29-41]
// ---------------------------------------------------------------------------

TEST_CASE("#142 [RE 00417d20:29-41, ui_FlipPanelRowState 00478b00]: the mode-icon click toggles -- arm "
          "with the Charge voice, disarm silently, arm again") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    auto voices = [&] { return BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kCharge); };

    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    clickConfedModeIcon(s, h.ctx);  // row 1: arm
    CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    CHECK(s.hud().chargeArmed(0));
    CHECK(voices() == 1);
    clickConfedModeIcon(s, h.ctx);  // row 2: disarm, no voice
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    CHECK_FALSE(s.hud().chargeArmed(0));
    CHECK(voices() == 1);
    clickConfedModeIcon(s, h.ctx);  // row 1 again: arm
    CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK(voices() == 2);
}

TEST_CASE("#142 [RE input_ResetSelectionUiState 0042af20 via input_SelectUnitAndSync 00417010:141]: a "
          "friendly right-click, the same unit included, resets the row, so the next click arms") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));

    const ScreenXY own = hexToScreen(*s.camera(), 5, 5);
    s.handleEvent(h.ctx, UiEvent::mouseDown(own.x + 35, own.y + 30, /*right=*/true));
    REQUIRE(*s.model().selectedUnit == 0);
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    clickConfedModeIcon(s, h.ctx);
    CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));  // armed, not a stale disarm
}

TEST_CASE("#142 [RE 0045dc00:85 -> 0042af20]: a formation change resets the row and the flag") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    const int formationBefore = s.model().state.units[0].formation;
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kFormationButtonIndex));
    REQUIRE(s.model().state.units[0].formation != formationBefore);
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
}

TEST_CASE("#280 #281 [RE 004bad20 0x356, 004bc930 OK 0x367 -> 00485090, 0044cbf0 44cc51 44ccaf]: the human "
          "Rest through the ladder: the press, the ladder, Enter's flash, then the rest, its voice and the row "
          "reset", "[stage56]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/5, /*attackerStat9=*/99, /*attackerSupply=*/3),
                   /*rngSeed=*/42);
    enterAndDismissTurnModal(s, h.ctx);
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    const auto butpresses = [&] { return BattleScreenTestApi::devRowPlayCount(s, kSoundFxButpressRow); };
    const auto restVoices = [&] { return BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRest); };
    const int mpBefore = s.model().state.units[0].mp;
    REQUIRE(mpBefore > 0);

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kRestButtonIndex));  // the press, its flash run out
    REQUIRE(s.resupplyModalOpen());  // supply 3, below Full Supply + 2 (#281)
    const int pressesBefore = butpresses();
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(butpresses() == pressesBefore + 1);

    s.update(h.ctx, 0.05);  // inside the flash
    CHECK(s.resupplyOkFlashing());
    CHECK(s.model().state.units[0].mp == mpBefore);
    CHECK(restVoices() == 0);
    CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));

    s.update(h.ctx, 0.2);
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(s.model().state.units[0].mp == 0);
    CHECK(s.model().state.units[0].supply > 3);
    CHECK(restVoices() == 1);
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    s.update(h.ctx, 0.2);
    CHECK(restVoices() == 1);
    CHECK(butpresses() == pressesBefore + 1);

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    REQUIRE(s.hud().buttonBar1Art());
    CHECK_FALSE(s.hud().buttonBar1Art()->rest);
    CHECK_FALSE(s.hud().buttonBar1Art()->formation);
}

TEST_CASE("#142 [RE Undo 0x9cc3, 004d03b0:801-812 -> 004175e0 -> 0042af20]: a move keeps the row; Undo "
          "resets the row and the flag") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(s.devIssueMove(5, 4).ok);
    CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
    REQUIRE(s.model().state.units[0].hexId == 505);
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
}

TEST_CASE("#142 [RE 00417010:122, 00417d20]: an enemy right-click and a failed toggle gate leave the row and "
          "the flag") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));

    const ScreenXY enemy = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(enemy.x + 35, enemy.y + 30, /*right=*/true));
    REQUIRE(s.hud().lastSelected(1) == std::optional<int>{1});
    CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    BattleScreenTestApi::modelForTest(s).state.units[0].mp = 1;  // the gate now fails
    clickConfedModeIcon(s, h.ctx);
    CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));
}

TEST_CASE("#137: the minimap dragged over the mode icon takes the click -- no Charge, no Rally") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    for (const bool aiHalf : {true, false}) {
        CAPTURE(aiHalf);
        BattleModel m = makeChargeableAttackModel();
        m.state.aiControlled[0] = aiHalf;
        BattleScreen s(std::move(m));
        enterAndDismissTurnModal(s, h.ctx);
        const Rect mm = s.hud().minimapRect();
        s.handleEvent(h.ctx, UiEvent::mouseDown(mm.x + 5, mm.y + 2));
        s.handleEvent(h.ctx, UiEvent::mouseMove(225, 382));
        s.handleEvent(h.ctx, UiEvent::mouseUp(225, 382));
        const Rect icon = BattleHud::modeIconRect(0);
        const int x = icon.x + icon.w / 2, y = icon.y + icon.h / 2;
        REQUIRE(s.hud().minimapRect().contains(x, y));
        s.handleEvent(h.ctx, UiEvent::mouseDown(x, y));
        CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
        CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        CHECK_FALSE(BattleScreenTestApi::rallyModalOpen(s));
    }
}

TEST_CASE("#142 [RE 0044cbf0:29 / 0044cda0:25 -> 0042af20]: the Rest and Dig In applies reset the row and "
          "the flag") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    SECTION("Rest, through the modal") {
        BattleScreen s(makeChargeableAttackModel());
        enterAndDismissTurnModal(s, h.ctx);
        BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
        clickConfedModeIcon(s, h.ctx);
        REQUIRE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        BattleScreenTestApi::modelForTest(s).state.units[0].mp = 5;  // the type's full MP (004bb500, #272)
        REQUIRE(typeOrderKey(s, h.ctx, 'R'));
        REQUIRE(s.resupplyModalOpen());
        BattleScreenTestApi::devConfirmResupply(s, h.ctx, SupplyTier::kFull);
        REQUIRE(s.model().state.units[0].mp == 0);
        CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    }
    SECTION("Dig In") {
        BattleScreen s(makeChargeableAttackModel());
        enterAndDismissTurnModal(s, h.ctx);
        clickConfedModeIcon(s, h.ctx);
        REQUIRE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        BattleScreenTestApi::modelForTest(s).state.units[0].mp = 5;  // the type's full MP (004bb9d0, #272)
        REQUIRE(s.devIssueDigIn().ok);
        CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    }
}

TEST_CASE("#307 [RE 0044cbf0 44cc41 / 44cc9e, 0044cda0]: a computer half's Rest plays no Rest voice and "
          "leaves the Charge row; a human half's plays it and resets the row; the computer's Dig In keeps "
          "its voice",
          "[stage56]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    for (const bool computerHalf : {false, true}) {
        CAPTURE(computerHalf);
        BattleScreen s(makeChargeableAttackModel());
        enterAndDismissTurnModal(s, h.ctx);
        BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);
        clickConfedModeIcon(s, h.ctx);  // selects unit 0 and sets the row (the human's gesture)
        REQUIRE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        // In play the computer's Rest order selects first (00476e60 case 5 -> 004175e0), which resets Charge
        // before the handler runs; this case tests the handler (0044cbf0) alone.
        BattleScreenTestApi::setAiSide(s, 0, computerHalf);
        BattleScreenTestApi::modelForTest(s).state.units[0].mp = 5;  // the type's full MP (004bb500, #272)
        std::vector<double> holds;
        h.ctx.holdAudio = [&](double seconds) {
            CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRest) == 1);
            holds.push_back(seconds);
        };
        REQUIRE(s.devIssueRest(h.ctx, SupplyTier::kFull).ok);
        CHECK_FALSE(s.devIssueRest(h.ctx, SupplyTier::kFull).ok);
        CHECK(holds == (computerHalf ? std::vector<double>{} : std::vector<double>{0.300}));
        h.ctx.holdAudio = {};
        CHECK(s.model().state.units[0].mp == 0);  // the rest applies on every seat (004bb760)
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kRest) == (computerHalf ? 0 : 1));
        CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0) == computerHalf);
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kDigin) == 0);
    }
    SECTION("the computer's Dig In voice (0044cda0 has no autoplay test)") {
        BattleScreen s(makeChargeableAttackModel());
        enterAndDismissTurnModal(s, h.ctx);
        clickConfedModeIcon(s, h.ctx);
        BattleScreenTestApi::setAiSide(s, 0, true);
        BattleScreenTestApi::modelForTest(s).state.units[0].mp = 5;
        REQUIRE(s.devIssueDigIn().ok);
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kDigin) == 1);
    }
}

TEST_CASE("#142 [RE 0048aba0:407,760 / 00490290]: an executed attack resets the row; a refused one leaves "
          "it set, so the next click disarms") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    SECTION("executed (a free Charge)") {
        BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/90), /*rngSeed=*/42);
        enterAndDismissTurnModal(s, h.ctx);
        clickConfedModeIcon(s, h.ctx);
        s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
        REQUIRE(s.model().state.units[0].fired);
        CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        REQUIRE(s.turnModalOpen());
        CHECK(s.hud().chargeArmed(0));  // the HUD holds the icon beyond the logical reset (#276)
        while (s.turnModalOpen()) {
            cwg2::test::pressEnter(s, h.ctx);
            cwg2::test::finishWalks(s, h.ctx);
        }
        CHECK_FALSE(s.hud().chargeArmed(0));
    }
    SECTION("refused (code 7, kLosingHeart)") {
        BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/99, /*attackerSupply=*/8,
                                                 /*moralePool=*/1000, /*attackerStat7=*/60));
        enterAndDismissTurnModal(s, h.ctx);
        clickConfedModeIcon(s, h.ctx);
        s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
        REQUIRE_FALSE(s.model().state.units[0].fired);
        while (s.turnModalOpen()) cwg2::test::pressEnter(s, h.ctx);
        CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));  // 00491260:74 clears on code 7 (#153)
        CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        clickConfedModeIcon(s, h.ctx);  // row 2: the disarm branch, nothing armed
        CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
        clickConfedModeIcon(s, h.ctx);
        CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    }
}

TEST_CASE("#142 [RE 004c4050:276 -> 0042af20, after the player flip]: the half change resets both rows") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    if (s.resupplyModalOpen()) BattleScreenTestApi::devConfirmResupply(s, h.ctx, SupplyTier::kNo);
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
}

TEST_CASE("Stage 33 [RE 0043d060 zones 0x35d/0x35e]: a click on the portrait, stat or terrain rect "
          "toggles that row and does not arm the charge; only the mode icon arms") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    using Row = BattleHud::PanelRow;
    // Left portrait (6,369,69,58), stat (77,368,145,60), terrain (226,369,75,34).
    const struct { int x, y; Row row; } clicks[3] = {{40, 398, Row::kLeader}, {149, 398, Row::kStat},
                                                     {263, 386, Row::kTerrain}};
    for (const auto& c : clicks) {
        s.handleEvent(h.ctx, UiEvent::mouseDown(c.x, c.y));
        CHECK(s.hud().rowExpanded(0, c.row));
        CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    }
    clickConfedModeIcon(s, h.ctx);
    CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));
}

TEST_CASE("[RE 00417d20:29-41] Charge?==0 refuses to arm -- no state change") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel();
    m.state.units[0].unitTypeIdx = m.state.units[1].unitTypeIdx;  // swap onto the HQ row (9001, Charge?=0)
    BattleScreen s(std::move(m));
    enterAndDismissTurnModal(s, h.ctx);

    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
}

TEST_CASE("[RE 00417d20:29-41] mp<=1 refuses to arm -- no state change") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/1));
    enterAndDismissTurnModal(s, h.ctx);

    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
}

TEST_CASE("[RE 00417d20] a routed unit's own panel click is ALWAYS the Rally gesture, never arms Charge") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel();
    m.state.units[0].outcomeCode = 2;  // routed
    m.state.units[0].stat9 = 99;
    m.state.moralePool[0] = 1000;
    BattleScreen s(std::move(m));
    enterAndDismissTurnModal(s, h.ctx);

    clickConfedModeIcon(s, h.ctx);
    CHECK(BattleScreenTestApi::rallyModalOpen(s));   // the Rally gesture applied instead
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));  // 417d8f: 0x502 twice or not at all
}

TEST_CASE("#142 [RE 417d8f]: armed, then routed, the click is Rally and leaves the row set") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
    BattleModel& m = BattleScreenTestApi::modelForTest(s);
    m.state.units[0].outcomeCode = 2;  // routed
    m.state.units[0].stat9 = 99;
    m.state.moralePool[0] = 1000;
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::rallyModalOpen(s));
    CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
}

// ---------------------------------------------------------------------------
// Clearing the armed flag
// ---------------------------------------------------------------------------

TEST_CASE("a fresh selection (right-click another unit) clears the armed flag") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    // A THIRD unit (a second Confederate, same side) to reselect onto --
    // built into the roster BEFORE buildFixtureModel (unlike a push_back
    // after the fact, which would leave state.unitsAt() -- computed once, at
    // construction time -- unaware of it).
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

    UnitRecord confed;
    confed.id = 1;
    confed.side = 0;
    confed.hexId = 505;
    confed.movePoints = 10;
    confed.unitTypeId = 9002;
    confed.orgNodeId = confedOrg.id;
    confed.weaponId = 501;
    confed.origMen = confed.men = 100;

    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 506;
    unionUnit.movePoints = 5;
    unionUnit.unitTypeId = 9001;
    unionUnit.orgNodeId = unionOrg.id;
    unionUnit.weaponId = 501;
    unionUnit.origMen = unionUnit.men = 100;

    UnitRecord confed2;
    confed2.id = 3;
    confed2.side = 0;
    confed2.hexId = 507;
    confed2.unitTypeId = 9002;
    confed2.orgNodeId = confedOrg.id;
    confed2.movePoints = 5;
    confed2.origMen = confed2.men = 50;

    set.roster = resolveChargeRoster({confed, unionUnit, confed2}, {confedOrg, unionOrg});
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    m.state.units[0].stat9 = 99;
    m.state.moralePool[0] = 1000;
    BattleScreen s(std::move(m));
    enterAndDismissTurnModal(s, h.ctx);

    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    // Right-click the second Confederate unit's own hex (5,7) -- a fresh
    // selection for side 0.
    s.handleEvent(h.ctx, UiEvent::mouseDown(hexToScreen(*s.camera(), 5, 7).x + 35,
                                            hexToScreen(*s.camera(), 5, 7).y + 30, /*right=*/true));
    REQUIRE(*s.model().selectedUnit == 2);  // the reselect actually landed on unit index 2
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
}

TEST_CASE("finishEndTurn clears the armed flag") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);

    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // End Turn accelerator -- opens the bulk-resupply modal
    // Drain the bulk-resupply modal with a straight tier-kNo confirm so the
    // half actually advances (restIdleUnits runs, an
    // ordinary end-turn side effect unrelated to Charge).
    if (s.resupplyModalOpen()) BattleScreenTestApi::devConfirmResupply(s, h.ctx, SupplyTier::kNo);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
}

TEST_CASE("a refused Charge plan clears the armed flag") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    // stat7=60 -> readiness 60*4*0.2*0.02 = 0.96, under threshold(1.4)-0.3=1.1 -> kLosingHeart
    // (00491260 rung 6, code 7); 60 > 24 clears rung 4 (004651c0) first.
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/99, /*attackerSupply=*/8,
                                             /*moralePool=*/1000, /*attackerStat7=*/60));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    const std::string hintBefore = s.hud().messageText();
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));  // attack the adjacent Union unit
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(rec.noticeShown);
    CHECK(s.turnModalOpen());                                // code 7: the 00490330 message arm (string 39)
    CHECK(s.lastQueuedModalMessage() == kChargeLosingHeartText);
    CHECK(s.hud().messageText() == hintBefore);              // modal only, strip untouched
}

// ---------------------------------------------------------------------------
// #153: which refusals keep the armed flag [RE 00491260:24,52,58,74; 00490430]
// ---------------------------------------------------------------------------

namespace {
// Enters at night: Harness TURNTIME row 2 (20:00, column 2 == 1) is turn 3.
void enterAtNight(BattleScreen& s, AppContext& ctx) {
    s.enter(ctx);
    selectKeepingStat9(s, [&] {
        while (s.turnModalOpen()) cwg2::test::pressEnter(s, ctx);
        REQUIRE(s.devSelectHex(505));
    });
}
void dismissModals(BattleScreen& s, AppContext& ctx) {
    while (s.turnModalOpen()) cwg2::test::pressEnter(s, ctx);
}
}  // namespace

TEST_CASE("#306 [RE 00416c10 416e31..416e7c, 0044cee0 44cf29 -> 0045dc00]: a routed unit in column still "
          "reforms for its attack and fires; only the Formation pre-check 0045db30 refuses a routed unit",
          "[stage56]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel();
    m.state.units[0].outcomeCode = kOutcomeRouted;  // every rout leaves formation 0
    m.state.units[0].formation = 0;
    BattleScreen s(std::move(m), /*rngSeed=*/42);
    enterAndDismissTurnModal(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::input(s).checkFormationToggle().ok);  // the button's pre-check
    CHECK_FALSE(s.devIssueFormationToggle().ok);  // the human toggle comes through 0045d9c0 too
    CHECK(s.model().state.units[0].formation == 0);

    // Weapon 501 has Range 0, so the attack reforms first. Its outcome then decides the formation (this seed
    // routs the attacker again, which writes formation 0), so the reform itself is checked in orders_test.
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.ok);
    CHECK(r.reason.empty());
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("#153 [RE 00491260 rung 8, 49149d..4914b2]: code 6 keeps the armed flag, so every retry is refused "
          "until the player disarms; then the attack goes in uncharged", "[charge-153]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    // stat9=90: a free Charge on 00464a70 alone; supply 1 fails rung 8 for an armed Charge only.
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/90, /*attackerSupply=*/1),
                   /*rngSeed=*/42);
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    for (int attempt = 0; attempt < 3; ++attempt) {
        CAPTURE(attempt);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
        CHECK(r.refusal == AttackRefusal::kChargeNoSupply);
        CHECK(s.lastQueuedModalMessage() == kChargeNotEnoughSupplyText);
        CHECK_FALSE(s.model().state.units[0].fired);
        CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));
        CHECK(s.hud().chargeArmed(0));  // the icon stays lit
        CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
        dismissModals(s, h.ctx);
    }
    clickConfedModeIcon(s, h.ctx);  // row 2: disarms
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(s.hud().chargeArmed(0));
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.ok);
    CHECK_FALSE(r.charged);
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("#153 [RE 00491260 rungs 2/3, code 1]: a no-path refusal keeps the flag; the next icon click "
          "disarms", "[charge-153]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    BattleScreenTestApi::modelForTest(s).state.units[1].hexId = 2020;  // nothing in reach
    BattleScreenTestApi::modelForTest(s).state.rebuildUnitIndex();
    const AttackResult r = s.devIssueAttack(h.ctx, 20, 20);
    REQUIRE_FALSE(r.ok);
    CHECK(r.refusal == AttackRefusal::kNoPath);
    CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    dismissModals(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
}

TEST_CASE("#153 [RE 00491260:24, 4912b1..4912d9]: the melee ladder's night refusal clears the flag and "
          "leaves the row set", "[charge-153]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel();
    m.state.turn = 3;
    BattleScreen s(std::move(m));
    enterAtNight(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.refusal == AttackRefusal::kNight);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(s.hud().chargeArmed(0));
    CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
}

TEST_CASE("#153 [RE 00491260:52, 491409..491420]: the melee ladder's code 2 (004651c0) clears the flag and "
          "leaves the row set", "[charge-153]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    // stat7 20 fails Beginner's 004651c0 gate (stat7 > 24).
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/99, /*attackerSupply=*/8,
                                             /*moralePool=*/1000, /*attackerStat7=*/20));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.refusal == AttackRefusal::kNotWorthy);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
}

TEST_CASE("#153 [RE 00490430, 0048e740:39]: a refused ranged or indirect order keeps the armed flag, even on "
          "a code the melee ladder would clear on", "[charge-153]") {
    for (const char* indirect : {"0", "2"}) {
        DYNAMIC_SECTION("Indirect?=" << indirect) {
            Harness h(std::string("ID\tFull Supply\tSupply Cost\tRange\tIndirect?\r\n501\t8\t5\t5\t") + indirect +
                          "\r\n",
                      kUnitTypeTextWithCharge);
            BattleModel m = makeChargeableAttackModel();
            m.state.units[0].weaponIdx = 0;  // WEAPON.TXT row 501, now Range=5
            m.state.turn = 3;
            BattleScreen s(std::move(m));
            enterAtNight(s, h.ctx);
            clickConfedModeIcon(s, h.ctx);
            REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
            const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
            CHECK(r.refusal == AttackRefusal::kNight);  // 00490430 rung 1
            CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));
            CHECK(s.hud().chargeArmed(0));
        }
    }
}

// ---------------------------------------------------------------------------
// Attack while armed: refusal / free charge / confirm modal / Yes / No
// ---------------------------------------------------------------------------

TEST_CASE("[RE 00464a70] refusal kInsufficientMorale: modal text is string 36 verbatim (no %d's), flag "
          "cleared, state untouched") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    // stat9=85 clears the ladder at roll 3 (charge_test.cpp's own derivation:
    // an(3)=(85+3)*0.016=1.408>1.4) -- cost = units[0].men(100)*3/5 = 60 >
    // moralePool(10).
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/85, /*attackerSupply=*/8,
                                             /*moralePool=*/10));
    enterAndDismissTurnModal(s, h.ctx);
    const BattleState before = s.model().state;
    clickConfedModeIcon(s, h.ctx);

    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(rec.noticeShown);
    CHECK(s.turnModalOpen());  // code 5: 00464a70's own modal (string 36), then No_sir
    CHECK(s.lastQueuedModalMessage() == kChargeInsufficientMoraleText);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);
    CHECK(s.model().state == before);
}

TEST_CASE("a free Charge at supply 1 is refused by ladder rung 8 (code 6)") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    // stat9=90 -> an(0)=90*0.016=1.44>1.4 -- a free Charge on 00464a70 alone, but
    // 00491260 rung 8 (supply - 1 - 1 < 0) refuses it with code 6 (string 44).
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/90, /*attackerSupply=*/1));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);

    const std::string hintBefore = s.hud().messageText();
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    CHECK_FALSE(s.model().state.units[0].fired);  // no attack applied
    CHECK_FALSE(rec.noticeShown);
    CHECK(s.turnModalOpen());
    CHECK(s.lastQueuedModalMessage() == kChargeNotEnoughSupplyText);
    CHECK(s.hud().messageText() == hintBefore);   // modal only: string 44 is 610 px, wider than the strip
}

TEST_CASE("[RE 00464a70] a FREE charge (an>threshold at roll 0) resolves at once -- no modal, "
          "charged==true, pool unchanged, a CHARGE| log line with rolls=0") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    TempDir logDir("charge_screen_free");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    // stat9=90 -> an(0)=1.44>1.4 -- free charge. Fixed rngSeed (this
    // constructor's own 2nd param, defaulted to std::random_device{}() for
    // every OTHER test in this file) makes the attack's own casualty/
    // morale-swing terms reproducible -- a REAL resolved attack (charge or
    // not) also runs resolveAttack's ordinary comboMoraleAndVp accounting,
    // which can shift moralePool independent of the charge debit; the point
    // under test here is specifically that the CHARGE debit itself is 0
    // (asserted via the CHARGE| log's own "cost=0" field below, which is
    // pure planCharge/AttackOptions arithmetic, not RNG-dependent), not that
    // the pool is byte-identical to its pre-attack value.
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/90, /*attackerSupply=*/8,
                                             /*moralePool=*/1000),
                   /*rngSeed=*/42);
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
    CHECK(s.model().state.units[0].fired);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    const std::vector<std::string> lines = readLines(logPath);
    const std::vector<std::string> charge = linesWithPrefix(lines, "CHARGE|");
    REQUIRE(charge.size() == 1);
    CHECK(charge.back().find("rolls=0") != std::string::npos);
    CHECK(charge.back().find("cost=0") != std::string::npos);
}

TEST_CASE("[RE 00464a70] a plan needing confirm opens the charge modal with format 37's cost") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    // stat9=85 clears at roll 3 -- cost = 100*3/5 = 60.
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/85, /*attackerSupply=*/8,
                                             /*moralePool=*/1000));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);

    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    REQUIRE(BattleScreenTestApi::chargeModalOpen(s));

    char expected[512];
    std::snprintf(expected, sizeof(expected), kChargeConfirmFormat, /*cost=*/60);
    CHECK(BattleScreenTestApi::chargeModal(s)->message() == expected);
}

TEST_CASE("#246: Ctrl-C does not open the tent under the 0x70 Charge confirm; the modal swallows it") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/85, /*attackerSupply=*/8,
                                             /*moralePool=*/1000));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    REQUIRE(BattleScreenTestApi::chargeModalOpen(s));
    s.handleEvent(h.ctx, UiEvent::ctrl('C'));
    CHECK_FALSE(s.overlayOpen());
    CHECK(BattleScreenTestApi::chargeModalOpen(s));
}

TEST_CASE("[INV] Yes on the charge confirm commits the plan -- historyStat credited by rollsUsed, a "
          "CHARGE| log line with the right cost, flag cleared") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    TempDir logDir("charge_screen_yes");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    // The confirm/replay path debits moralePool by planCharge's own cost
    // (60 = 100*3/5) BEFORE resolveAttack's ordinary comboMoraleAndVp
    // accounting can shift it further via casualty-driven morale swings --
    // that ordinary component is genuinely RNG-dependent (this constructor's
    // rngSeed defaults to std::random_device{}() for every OTHER test here),
    // so this test does not assert an exact final moralePool total; the
    // CHARGE| log's own "cost=60" field is the deterministic, RNG-independent
    // assertion for the debit magnitude (see free-charge test's own sibling
    // citation).
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/85, /*attackerSupply=*/8,
                                             /*moralePool=*/1000));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    REQUIRE(BattleScreenTestApi::chargeModalOpen(s));

    const int historyBefore = s.model().state.units[0].historyStat;
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK(s.model().state.units[0].historyStat == historyBefore + 3);
    CHECK(s.model().state.units[0].fired);

    const std::vector<std::string> lines = readLines(logPath);
    const std::vector<std::string> charge = linesWithPrefix(lines, "CHARGE|");
    REQUIRE(charge.size() == 1);
    CHECK(charge.back().find("rolls=3") != std::string::npos);
    CHECK(charge.back().find("cost=60") != std::string::npos);
}

TEST_CASE("[INV] No on the charge confirm leaves state byte-unchanged, logs nothing and clears the armed flag", "[charge-153]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    TempDir logDir("charge_screen_no");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/85, /*attackerSupply=*/8,
                                             /*moralePool=*/1000));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    const BattleState before = s.model().state;
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    REQUIRE(BattleScreenTestApi::chargeModalOpen(s));

    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));  // armed while the confirm is open (#153)
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));  // code 5 clears (00491260:74)
    CHECK(s.model().state == before);
    // 00464a70 returns 5 on a declined confirm: 00490330's default arm (No_sir), no modal.
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);
    CHECK_FALSE(s.turnModalOpen());

    const std::vector<std::string> lines = readLines(logPath);
    CHECK(linesWithPrefix(lines, "CHARGE|").empty());
}

// ---------------------------------------------------------------------------
// Move-and-attack: fromHex threads the APPROACH hex, not the current hex
// ---------------------------------------------------------------------------

namespace {
// The charger (9002, MP 15) at 505, two hexes from the Union target at 507; 506 is the
// straight approach. `elev505` / `elev506` set those hexes' elevGrid (507 stays 0).
// Built by hand (not makeChargeableAttackModel(), which only positions its own fixed
// 505/506 pair) so the target's hex is fixed at the ROSTER level, before
// buildBattleState: BattleState::unitsByHex_ is a cache built once at construction
// (addUnit/moveUnit's own citation), so writing an already-built BattleUnit::hexId
// directly would leave the occupancy index stale and the click would resolve as an
// empty-hex MOVE instead of an ATTACK.
BattleModel makeApproachChargeModel(int elev505, int elev506, int stat7) {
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

    UnitRecord confed;
    confed.id = 1;
    confed.side = 0;
    confed.hexId = 505;
    // Elevation costs MP too (movement.cpp: climbing INTO a higher-elevGrid
    // hex adds `toHex.elevGrid - fromHex.elevGrid` on top of the flat
    // terrain cost) -- MP=15 leaves comfortable headroom over the ONE
    // deliberately-elevated step (505->506, cost 1 + 8 = 9) this fixture's
    // own elevation trap (below) charges, so the approach hex stays
    // genuinely reachable rather than starving floodFillMoveRange down to
    // the unit's own origin hex alone (an earlier draft's own bug: too
    // steep an elevation trap made EVERY hex unreachable, not just readiness
    // unfavorable, so selectApproachHex found nothing and silently fell back
    // to sel.hexId -- passing by masking the very bug this test exists to
    // catch).
    confed.movePoints = 15;
    confed.unitTypeId = 9002;
    confed.orgNodeId = confedOrg.id;
    confed.weaponId = 501;
    confed.origMen = confed.men = 100;

    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 507;
    unionUnit.movePoints = 5;
    unionUnit.unitTypeId = 9001;
    unionUnit.orgNodeId = unionOrg.id;
    unionUnit.weaponId = 501;
    unionUnit.origMen = unionUnit.men = 100;

    set.roster = resolveChargeRoster({confed, unionUnit}, {confedOrg, unionOrg});
    // Elevation trap: `elev = target.elevGrid - from.elevGrid` -- engineered
    // so the CORRECT fromHexId (506, the approach hex) gives elev=0 (target
    // and approach share elevGrid=0), while the WRONG fromHexId (the
    // charger's own un-moved 505, elevGrid=-8) gives elev=8, whose
    // `abs(elev)*elev`=64 term fails chargeReadiness (readiness =
    // ((100*4+0)*0.2 - 64)*0.02 = (80-64)*0.02 = 0.32, well under
    // threshold(1.4)-0.3=1.1) -- a real discriminator, not a decoy this test
    // forgets to read. Kept deliberately SMALL (delta 8, not the earlier
    // draft's 100) so the SAME climb doesn't also starve movement (see
    // `confed.movePoints`'s own citation just above): the CORRECT path
    // free-charges (an(0)=90*0.016=1.44>1.4, readiness=1.6 clears
    // threshold-0.3=1.1), the WRONG path refuses kLosingHeart before the
    // unit ever moves.
    const int mapRows = set.map.info.ysize;
    auto elevAt = [&](int hexId) -> int& {
        return set.map.hexes[size_t(HexGeometry::colOf(hexId)) * size_t(mapRows) + size_t(HexGeometry::rowOf(hexId))]
            .elevGrid;
    };
    elevAt(505) = elev505;
    elevAt(506) = elev506;
    elevAt(507) = 0;

    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    m.state.units[0].stat7 = stat7;
    m.state.units[0].stat9 = 90;
    rules_test::passDifficultyGate(m.state.units[0]);
    m.state.moralePool[0] = 1000;
    // The target stands (Stage 16 T7): a zero-stat one breaks before the volleys and the charger would
    // capture its hex, moving off the approach hex these tests read.
    BattleUnit& target = m.state.units[1];
    target.stat7 = target.stat8 = target.stat9 = target.stat10 = target.stat11 = 99;
    return m;
}
}  // namespace

TEST_CASE("[RE 00464a70:16,45] move-and-attack threads the approach hex into planCharge's fromHexId, "
          "not the charger's current hex") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    // The charger starts TWO hexes from the target (505 -> 507, straight
    // down column 5) so it must move-and-attack through the intervening
    // approach hex (506, adjacent to 507) to reach melee range at all.
    // See makeApproachChargeModel's construction notes on the elevation trap: the correct
    // fromHexId (506) has elev 0, the wrong one (505) elev 8 -> readiness 0.32 < 1.1.
    BattleModel m = makeApproachChargeModel(/*elev505=*/-8, /*elev506=*/0, /*stat7=*/100);
    BattleScreen s(std::move(m));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    // Click the (now 2-away) Union unit -- issueAttackOrderWithChoice's own
    // move-and-attack branch relocates to hex 506 first.
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 7));
    CHECK(s.model().state.units[0].hexId == 506);  // the charger actually relocated to the approach hex
    CHECK(s.model().state.units[0].fired);         // and the charge went through -- proves fromHexId==506, not 505
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
}

TEST_CASE("An armed Charge executes the approach it was planned with, even where kNone would pick another",
          "[stage15][melee-screen]") {
    // 506 sits 2 below the target: readiness there is (70*4*0.2 - 2*2) * 0.02 = 1.04 < 1.1,
    // so the armed plan (rung 6, code 7 at 506) takes 406 (cost 2, the lower id of 406/606),
    // while an ordinary plan would take 506 (cost 1). executeAttackPlan re-plans with the
    // same Charge intent; a kNone re-plan would differ and reject "this attack has changed".
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeApproachChargeModel(/*elev505=*/0, /*elev506=*/-2, /*stat7=*/70);
    m.state.units[0].stat9 = 99;  // an(0) 1.584 > 1.4: a free Charge at a flat approach
    BattleScreen s(std::move(m));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
    CHECK(r.ok);
    CHECK(r.charged);
    CHECK(s.model().state.units[0].hexId == 406);
}

// ---------------------------------------------------------------------------
// AI half: panel click inert; AI attacker issues an ORDINARY attack
// ---------------------------------------------------------------------------

TEST_CASE("[INV] an AI-controlled current side's own panel click never arms Charge") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    BattleModel m = makeChargeableAttackModel();
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    enterAndDismissTurnModal(s, h.ctx);
    REQUIRE(s.hud().lastSelected(0));  // the panel holds the chargeable unit: only the #137 gate refuses

    clickConfedModeIcon(s, h.ctx);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    CHECK_FALSE(BattleScreenTestApi::devChargeRowSetForTest(s, 0));
}

// Stage 11 Task 6 SUPERSEDES this test's own pre-Task-6 title/claim ("an AI
// attack is always ordinary") -- the AI seat now has its OWN charge decision
// (`aiShouldCharge`/`FUN_004373d0`, `ai_planner.h`), independent of the
// human-only `chargeArmed_` UI gesture this file's OWN sibling test just
// above still correctly pins as never-activating-for-AI. This fixture's own
// `kWeaponText` (battle_screen_test_util.h) carries NO "Power" column at all
// -- `weaponIntCol(...,"Power",0)`'s own fallback -- so BOTH sides'
// `unitFireEstimate` read 0 regardless of stats, making the defender's own
// `hexFireEstimate` (`def`) unconditionally `0 < 1`: `aiShouldCharge` returns
// true here no matter the own/def ratio (ai_planner_test.cpp's own term-level
// coverage has the ratio/mounted/supply teeth this shell-integration file
// doesn't re-derive). `attackerStat9=90` is the SAME free-charge derivation
// this file's own human free-charge test uses (an(0)=90*0.016=1.44>1.4).
TEST_CASE("[RE 004373d0/00476e60] an AI-controlled attacker now makes its OWN charge decision -- "
         "charges here (weak defender), but the UI-arm gesture (chargeArmed_) never activates") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    TempDir logDir("charge_screen_ai_charges");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    BattleModel m = makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/90, /*attackerSupply=*/8,
                                              /*moralePool=*/1000);
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    selectKeepingStat9(s, [&] { s.enter(h.ctx); });
    selectKeepingStat9(s, [&] { s.aiSelectUnit(0); });

    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.ok);
    CHECK(r.charged);
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));        // AI never opens a modal, charge or not
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));  // the UI-arm gesture itself never activates for AI

    const std::vector<std::string> lines = readLines(logPath);
    CHECK(linesWithPrefix(lines, "CHARGE|").size() == 1);
}

TEST_CASE("[RE 004373d0] the SAME AI fixture with supply==3 makes an ORDINARY attack instead -- "
         "aiShouldCharge's own supply<4 gate") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    TempDir logDir("charge_screen_ai_no_charge");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    BattleModel m = makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/90, /*attackerSupply=*/3,
                                              /*moralePool=*/1000);
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    selectKeepingStat9(s, [&] { s.enter(h.ctx); });
    selectKeepingStat9(s, [&] { s.aiSelectUnit(0); });

    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.ok);
    CHECK_FALSE(r.charged);
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));

    const std::vector<std::string> lines = readLines(logPath);
    CHECK(linesWithPrefix(lines, "CHARGE|").empty());
}

TEST_CASE("[RE 00477660 case 0x70] the AI auto-answer says YES when the charge is affordable -- "
         "a needs-confirm plan (not the free-charge shortcut) that actually commits [mutation: "
         "skip the auto-answer entirely]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    TempDir logDir("charge_screen_ai_autoyes");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    // stat9=85 clears at roll 3 -> cost = 100*3/5 = 60 (the SAME derivation
    // this file's own human confirm-modal tests use) -- NOT a free charge,
    // so the auto-answer actually has to run. moralePool[0]=1000 (this
    // fixture's attacker IS Confederate/side 0, so this is both "the
    // attacker's own pool" and "the Confederate slot" at once -- the OTHER
    // test in this file isolates which one matters) -> 1000>>2=250 > 60 --
    // affordable, so this should charge. A mutant that always answers "no"
    // (skips the auto-answer / hardcodes it false) would make this an
    // ordinary attack instead -- this test's own reason for existing,
    // distinct from the free-charge tests above which never reach the
    // auto-answer code path at all.
    BattleModel m = makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/85, /*attackerSupply=*/8,
                                              /*moralePool=*/1000);
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    selectKeepingStat9(s, [&] { s.enter(h.ctx); });
    selectKeepingStat9(s, [&] { s.aiSelectUnit(0); });

    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.ok);
    CHECK(r.charged);
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));

    const std::vector<std::string> lines = readLines(logPath);
    const std::vector<std::string> charge = linesWithPrefix(lines, "CHARGE|");
    REQUIRE(charge.size() == 1);
    CHECK(charge.back().find("rolls=3") != std::string::npos);
    CHECK(charge.back().find("cost=60") != std::string::npos);
}

TEST_CASE("#302 DEVIATION [RE 00477660 case 0x70, 4777ab]: the AI auto-answer reads the attacker's own "
         "side's pool, not the Confederate one the original reads for either side (deviations.md row 33)",
         "[stage57]") {
    for (const bool ownPoolRich : {false, true}) {
        CAPTURE(ownPoolRich);
        Harness h(kWeaponText, kUnitTypeTextWithCharge);

        // A hand-built mirror of makeChargeableAttackModel with sides SWAPPED --
        // idx0 (hex 505, the attacker) is now UNION, idx1 (hex 506, the
        // defender) is now CONFEDERATE. stat9=85 is the SAME "clears at roll 3"
        // derivation this file's own confirm-modal tests use (cost = 100*3/5 =
        // 60), so this attack needs a confirm rather than free-charging or
        // refusing outright -- the ONLY outcome shape where the auto-answer
        // logic actually runs.
        OrgRecord unionOrg;
        unionOrg.id = 100;
        unionOrg.side = 1;
        unionOrg.corpsOrgId = 100;
        OrgRecord confedOrg;
        confedOrg.id = 200;
        confedOrg.side = 0;
        confedOrg.corpsOrgId = 200;

        UnitRecord unionAttacker;
        unionAttacker.id = 1;
        unionAttacker.side = 1;
        unionAttacker.hexId = 505;
        unionAttacker.arrivalTurn = 0;
        unionAttacker.movePoints = 10;
        unionAttacker.unitTypeId = 9002;  // Cavalry -- class 1, Charge?=1 (kUnitTypeTextWithCharge)
        unionAttacker.orgNodeId = unionOrg.id;
        unionAttacker.weaponId = 501;
        unionAttacker.origMen = 100;
        unionAttacker.men = 100;
        unionAttacker.u7 = 0;
        unionAttacker.u8 = 85;

        UnitRecord confedDefender;
        confedDefender.id = 2;
        confedDefender.side = 0;
        confedDefender.hexId = 506;
        confedDefender.arrivalTurn = 0;
        confedDefender.movePoints = 5;
        confedDefender.unitTypeId = 9001;
        confedDefender.orgNodeId = confedOrg.id;
        confedDefender.weaponId = 501;
        confedDefender.origMen = 100;
        confedDefender.men = 100;
        confedDefender.u7 = 82;
        confedDefender.u8 = 85;

        ScenarioSet set = makeBareMap();
        set.roster = resolveChargeRoster({unionAttacker, confedDefender}, {unionOrg, confedOrg});
        set.placement = buildPlacement(set.roster.units);
        BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/1, /*supply=*/8);
        m.state.currentSide = 1;  // the Union attacker's own half -- issueAttackOrder gates on this
        m.state.units[0].mp = 10;
        m.state.units[0].stat7 = 100;
        m.state.units[0].stat9 = 85;  // clears at roll 3 -> cost = 100*3/5 = 60
        m.state.units[1].stat7 = 50;
        m.state.units[1].stat8 = 50;  // troopsInHex(506) nonzero divisor, same convention as makeChargeableAttackModel
        m.state.aiControlled[1] = true;     // the attacker's OWN side (Union)
        // planCharge's own "pool[unit.side] < cost" gate (step 9) reads the
        // ATTACKER's real side (moralePool[1]) -- ample here so it resolves to
        // needsConfirm==true rather than refusing outright, which is what puts
        // the auto-answer decision in play at all.
        // The Union attacker's own pool decides: 1000 >> 2 = 250 > 60 says Yes, 100 >> 2 = 25 says No. The
        // Confederate pool is the other way round each time, so reading it (the original) flips the answer.
        // planCharge's own pool gate (pool[side] >= cost) passes at 100 too.
        m.state.moralePool[1] = ownPoolRich ? 1000 : 100;
        m.state.moralePool[0] = ownPoolRich ? 100 : 1000;

        BattleScreen s(std::move(m));
        selectKeepingStat9(s, [&] { s.enter(h.ctx); });
        selectKeepingStat9(s, [&] { s.aiSelectUnit(0); });

        const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
        if (ownPoolRich) {
            CHECK(r.ok);
            CHECK(r.charged);
            CHECK(r.chargeCost == 60);
        } else {
            // No: 00464a70 returns 5 and the attack is refused (00491260 rung 6; silently, Q12).
            CHECK_FALSE(r.ok);
            CHECK(r.refusal == AttackRefusal::kChargeRefused);
            CHECK_FALSE(r.charged);
        }
    }
}

// ---------------------------------------------------------------------------
// render(): the mode icon and the open charge confirm modal
// ---------------------------------------------------------------------------

TEST_CASE("[INV] drawUnitPanel blits the charge-off cell when eligible-but-unarmed, and charge-on once "
          "armed") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    writeChargeIconSheet(h.dir / "PICS" / "SCRNPART.LBM");
    installSmallFont(h.ctx);

    BattleScreen s(makeChargeableAttackModel());
    enterAndDismissTurnModal(s, h.ctx);

    IndexedFramebuffer fbUnarmed;
    s.render(h.ctx, fbUnarmed);
    CHECK(sampleConfedModeIcon(fbUnarmed) == kFillConfedOff);

    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    IndexedFramebuffer fbArmed;
    s.render(h.ctx, fbArmed);
    CHECK(sampleConfedModeIcon(fbArmed) == kFillConfedOn);
}

TEST_CASE("A human Charge stays lit through the result and clears at the melee tail", "[charge276]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    writeChargeIconSheet(h.dir / "PICS" / "SCRNPART.LBM");
    installSmallFont(h.ctx);
    BattleScreen s(makeChargeableAttackModel(10, 90, 8, 1000));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    const auto result = s.devIssueAttack(h.ctx, 5, 6);
    REQUIRE(result.ok);
    REQUIRE(result.charged);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
    REQUIRE(s.turnModalOpen());
    IndexedFramebuffer during;
    s.render(h.ctx, during);
    CHECK(sampleConfedModeIcon(during) == kFillConfedOn);
    for (int i = 0; i < 16 && s.turnModalOpen(); ++i) {
        CHECK(s.hud().chargeArmed(0));
        cwg2::test::pressEnter(s, h.ctx);
        cwg2::test::finishWalks(s, h.ctx);
    }
    REQUIRE_FALSE(s.turnModalOpen());
    CHECK_FALSE(s.hud().chargeArmed(0));
}

// #254: the computer's Charge lights the panel's icon (00476e60 sets the shared flag at 477436; 0049af00
// draws from it) from the decision through the melee's presentation, until the melee tail resets it
// (0042af20). The attack zeroes the charger's MP, so the icon keeps the decision's mode, not the live one.
TEST_CASE("#254 [RE 00476e60:477436, 0049af00, 0048aba0:43]: an executed computer Charge lights the icon "
          "until presentation ends or another selection resets it", "[charge-254][charge276]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    writeChargeIconSheet(h.dir / "PICS" / "SCRNPART.LBM");
    installSmallFont(h.ctx);
    // The "AI charges here" fixture above: a free Charge (stat9 90) the AI decides on.
    BattleModel m = makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/90, /*attackerSupply=*/8,
                                              /*moralePool=*/1000);
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    selectKeepingStat9(s, [&] { s.enter(h.ctx); });
    selectKeepingStat9(s, [&] { s.aiSelectUnit(0); });
    IndexedFramebuffer before;
    s.render(h.ctx, before);
    REQUIRE(sampleConfedModeIcon(before) == kFillConfedOff);

    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    REQUIRE(r.ok);
    REQUIRE(r.charged);
    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));  // not the human's arm
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeTextWithCharge.data()), kUnitTypeTextWithCharge.size(),
        "UNITTYPE.TXT");
    REQUIRE(selectedUnitMode(s.model().state, 0, unitTypes) == UnitPanelMode::kNone);  // the live mode
    IndexedFramebuffer during;
    s.render(h.ctx, during);
    CHECK(sampleConfedModeIcon(during) == kFillConfedOn);

    SECTION("the melee tail resets the icon without another order") {
        cwg2::test::finishWalks(s, h.ctx);
        REQUIRE(s.turnModalOpen());
        for (int i = 0; i < 16 && s.turnModalOpen(); ++i) {
            CHECK(s.hud().chargeArmed(0));
            cwg2::test::pressEnter(s, h.ctx);
        }
        REQUIRE_FALSE(s.turnModalOpen());
    }
    SECTION("the computer's next order selects (4773b1 -> 0042af20)") { s.aiSelectUnit(0); }
    // The port's choice (BattleHud::releaseChargeIcon): the original never reaches 0042af20 from the other
    // side's selection (00417010:115-124) and takes no selection click during the computer's half.
    SECTION("any selection, the other side's too (the port's choice)") {
        const int defenderHex = s.model().state.units[1].hexId;
        REQUIRE(s.model().state.unitsAt(defenderHex).front() == 1);
        REQUIRE(s.devSelectHex(defenderHex));
        REQUIRE(s.hud().lastSelected(1) == 1);
    }
    CHECK_FALSE(s.hud().chargeArmed(0));
    IndexedFramebuffer after;
    s.render(h.ctx, after);
    CHECK(sampleConfedModeIcon(after) == kFillNone);  // the live mode again: MP 0
}

TEST_CASE("#254 [RE 00491260 rungs 2/3, code 1 / 491477, code 5]: a computer Charge's refusal keeps the "
          "icon lit where the flag stays, and clears it where the rung clears the flag", "[charge-254]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    writeChargeIconSheet(h.dir / "PICS" / "SCRNPART.LBM");
    installSmallFont(h.ctx);
    SECTION("code 1 (no path) keeps it until the next selection") {
        BattleModel m = makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/90, /*attackerSupply=*/8,
                                                  /*moralePool=*/1000);
        m.state.aiControlled[0] = true;
        m.state.units[1].hexId = 2020;  // nothing in reach
        m.state.rebuildUnitIndex();
        BattleScreen s(std::move(m));
        selectKeepingStat9(s, [&] { s.enter(h.ctx); });
        selectKeepingStat9(s, [&] { s.aiSelectUnit(0); });
        const AttackResult r = s.devIssueAttack(h.ctx, 20, 20);
        REQUIRE(r.refusal == AttackRefusal::kNoPath);
        CHECK(s.hud().chargeArmed(0));
        CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
        s.aiSelectUnit(0);
        CHECK_FALSE(s.hud().chargeArmed(0));
    }
    SECTION("code 5 (the auto-answer's No) clears it") {
        // stat9 85: a paid Charge (cost 60); moralePool[0] 200 >> 2 = 50 < 60, so the auto-answer says No.
        BattleModel m = makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/85, /*attackerSupply=*/8,
                                                  /*moralePool=*/200);
        m.state.aiControlled[0] = true;
        BattleScreen s(std::move(m));
        selectKeepingStat9(s, [&] { s.enter(h.ctx); });
        selectKeepingStat9(s, [&] { s.aiSelectUnit(0); });
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
        REQUIRE(r.refusal == AttackRefusal::kChargeRefused);
        CHECK_FALSE(s.hud().chargeArmed(0));
        IndexedFramebuffer fb;
        s.render(h.ctx, fb);
        CHECK(sampleConfedModeIcon(fb) == kFillConfedOff);
    }
}

TEST_CASE("[INV] drawUnitPanel blits the blank 'none' cell for an ineligible unit (Charge?==0)") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    writeChargeIconSheet(h.dir / "PICS" / "SCRNPART.LBM");
    installSmallFont(h.ctx);

    BattleModel m = makeChargeableAttackModel();
    m.state.units[0].unitTypeIdx = m.state.units[1].unitTypeIdx;  // the HQ row, Charge?=0
    BattleScreen s(std::move(m));
    enterAndDismissTurnModal(s, h.ctx);

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    CHECK(sampleConfedModeIcon(fb) == kFillNone);
}

TEST_CASE("[INV] drawUnitPanel blits the Union row's own charge-on cell for the Union panel") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    writeChargeIconSheet(h.dir / "PICS" / "SCRNPART.LBM");
    installSmallFont(h.ctx);

    // A genuine Union-side Cavalry charger (own org, own side, both
    // consistent -- findFirstPlayerUnit's own org-then-unit double-check
    // requires BOTH to agree, battle_screen.cpp's own citation) alongside
    // the base Confederate charger, so turn 1 auto-selects the Confederate
    // unit as usual and ending its half hands the turn to this Union one.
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

    UnitRecord confed;
    confed.id = 1;
    confed.side = 0;
    confed.hexId = 505;
    confed.movePoints = 10;
    confed.unitTypeId = 9002;
    confed.orgNodeId = confedOrg.id;
    confed.weaponId = 501;
    confed.origMen = confed.men = 100;

    // Adjacent to the Confederate unit (505) -- selectedUnitMode's own class
    // 1 ladder needs an enemy within radius 2 (countEnemiesWithinRange,
    // battle_hud.h's own citation) or it refuses kNone regardless of
    // everything else; an earlier draft placed this unit alone at hex 1010,
    // far from any enemy, which is why THIS test's own first failing run
    // sampled the "none" cell instead of the Union charge-on cell -- not a
    // production bug (diagnosis (d) of the four the team lead asked to rule
    // out; (a)/(b)/(c) all check out on inspection: drawUnitPanel keys both
    // the row and the armed lookup off its own `side` parameter, and the
    // fixture sheet's Confederate/Union cell rows (0x133/0x14d, each 0x19
    // tall) don't overlap).
    UnitRecord unionCharger;
    unionCharger.id = 2;
    unionCharger.side = 1;
    unionCharger.hexId = 506;
    unionCharger.movePoints = 10;
    unionCharger.unitTypeId = 9002;  // Cavalry -- Charge?=1
    unionCharger.orgNodeId = unionOrg.id;
    unionCharger.weaponId = 501;
    unionCharger.origMen = unionCharger.men = 100;

    set.roster = resolveChargeRoster({confed, unionCharger}, {confedOrg, unionOrg});
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss turn 1's modal -- auto-selects the Confederate
    REQUIRE(*s.model().selectedUnit == 0);

    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // End Turn -- opens the bulk-resupply modal
    REQUIRE(s.resupplyModalOpen());
    BattleScreenTestApi::devConfirmResupply(s, h.ctx, SupplyTier::kNo);
    REQUIRE(s.turnModalOpen());  // the Union handover modal
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().state.currentSide == 1);
    REQUIRE(*s.model().selectedUnit == 1);  // auto-selected the Union charger

    // TurnController::endHalf() resets the INCOMING side's own mp to
    // unitFullMp() -- UNITTYPE.TXT's own "MP" column, 5 for row 9002
    // (kUnitTypeTextWithCharge) -- overwriting the roster's movePoints=10
    // stamped above regardless. toggleCharge()'s own gate only needs mp>1 (so
    // arming below still succeeds at mp=5, which is why this test's OWN
    // first two failing runs got past the REQUIRE just above and only
    // tripped on the render sample) but selectedUnitMode's class-1-
    // formation-0 icon ladder needs mp>9 -- re-stamped here to prove the
    // ICON, not re-derive turn.cpp's own MP-reset mechanic.
    BattleScreenTestApi::modelForTest(s).state.units[1].mp = 10;

    s.handleEvent(h.ctx, UiEvent::mouseDown(BattleHud::modeIconRect(1).x + 5, BattleHud::modeIconRect(1).y + 5));
    REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 1));

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    CHECK(sampleUnionModeIcon(fb) == kFillUnionOn);
}

TEST_CASE("[INV] render() draws the open Charge confirm modal -- every new modal gets a pixel render "
          "test (S10-5's own rule)") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    installMenuFont(h.ctx);
    BattleScreen s(makeChargeableAttackModel(/*attackerMp=*/10, /*attackerStat9=*/85));
    enterAndDismissTurnModal(s, h.ctx);
    clickConfedModeIcon(s, h.ctx);

    IndexedFramebuffer fbBefore;
    s.render(h.ctx, fbBefore);
    REQUIRE(countIndex(fbBefore, 63) == 0);

    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    REQUIRE(BattleScreenTestApi::chargeModalOpen(s));

    IndexedFramebuffer fbOpen;
    s.render(h.ctx, fbOpen);
    CHECK(countIndex(fbOpen, 63) > 100);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    REQUIRE_FALSE(BattleScreenTestApi::chargeModalOpen(s));
    IndexedFramebuffer fbClosed;
    s.render(h.ctx, fbClosed);
    CHECK(countIndex(fbClosed, 63) == 0);
}


namespace {
// Additional geometry and high-stat stand-fast setup on the existing fixture.
void forceChargeApproach(BattleModel& m) {
    m.state.moveUnit(0, 504);
    m.set.roster.units[0].hexId = 504;
    for (auto& hex : m.set.map.hexes) test::setHarnessHexTerrain(hex, 999);
    for (int idx : {154, 155, 156}) test::setHarnessHexTerrain(m.set.map.hexes[size_t(idx)], 1);
}
void standFastChargeDefender(BattleModel& m, bool combatClass = false) {
    // HQ class4 has retreat threshold2.15 against melee: use the existing
    // class1 row for success-position assertions (approved recipe correction).
    if (combatClass) {
        m.state.units[1].unitTypeIdx = 1;
        m.set.roster.units[1].unitTypeId = 9002;
        rules_test::standInLine(m.state.units[1]);  // class 1 in formation 0 would be a 00463840 surprise target
    }
    auto& d = m.state.units[1];
    d.stat7 = d.stat8 = 90;
    d.stat9 = d.stat10 = d.stat11 = 99;
    m.state.units[0].stat8 = 90;
    m.state.units[0].stat10 = m.state.units[0].stat11 = 99;
    m.state.units[0].dugIn = true;
}
AttackPlanResult chargeScreenPlan(const Harness& h, const BattleScreen& s, int attacker = 0, int target = 506) {
    return planAttack(s.model().state, attacker, target,
        loadSpreadTable(h.dir / "SPREAD/UNITTYPE.TXT"), loadSpreadTable(h.dir / "SPREAD/WEAPON.TXT"),
        s.model().set.map, loadTileInfo(h.dir / "SPREAD/TILEINFO.TXT"),
        loadTerrFx(h.dir / "SPREAD/TERRFX.TXT"), loadTransFx(h.dir / "SPREAD/TRANSFX.TXT"), AttackEligibilityOptions{});
}
void checkChargePurity(const BattleScreen& s, const BattleState& before, const SaveGame& saved,
                       const fs::path& logPath, bool undoBefore) {
    const auto& after = s.model().state;
    CHECK(after == before);
    CHECK(s.buildSaveGame().rngState == saved.rngState);
    CHECK(s.buildSaveGame().aiRngState == saved.aiRngState);
    CHECK(after.moralePool == before.moralePool);
    CHECK(after.supplyPool == before.supplyPool);
    CHECK(after.vpAccrued == before.vpAccrued);
    CHECK(after.vpHexValue == before.vpHexValue);
    CHECK(after.vpOwner == before.vpOwner);
    for (size_t i = 0; i < before.units.size(); ++i) {
        const auto& u = before.units[i];
        CHECK(after.unitsAt(u.hexId) == before.unitsAt(u.hexId));
        CHECK(after.units[i].mp == u.mp);
        CHECK(after.units[i].formation == u.formation);
        CHECK(after.units[i].dugIn == u.dugIn);
        CHECK(after.units[i].supply == u.supply);
        CHECK(after.units[i].historyStat == u.historyStat);
    }
    CHECK(s.undoEmpty() == undoBefore);
    CHECK_FALSE(s.moveAnimating());
    for (const auto* prefix : {"MOV|", "ATK|", "CHARGE|"})
        CHECK(linesWithPrefix(readLines(logPath), prefix).empty());
}
}

TEST_CASE("Stale accepted price roll and payer are rejected", "[stage13][charge-integration]") {
    for (bool approach : {false, true}) {
        for (const std::string mutation : {"price", "roll", "pool", "supply", "history"}) {
            DYNAMIC_SECTION("approach=" << approach << " " << mutation) {
                Harness h(kWeaponText, kUnitTypeTextWithCharge);
                auto m = makeChargeableAttackModel(10, 85, 8, 1000);
                standFastChargeDefender(m);
                if (approach) forceChargeApproach(m);
                CombatLog log;
                const auto logPath = h.dir / "combat.log";
                REQUIRE(log.open(logPath, "# stage13"));
                h.ctx.combatLog = &log;
                BattleScreen s(std::move(m), 42, 43);
                enterAndDismissTurnModal(s, h.ctx);
                clickConfedModeIcon(s, h.ctx);
                s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
                REQUIRE(BattleScreenTestApi::chargeModalOpen(s));
                auto& state = const_cast<BattleModel&>(s.model()).state;
                if (mutation == "price") state.units[0].men = 105;
                if (mutation == "roll") state.units[0].stat9 = 86;
                if (mutation == "pool") state.moralePool[0] = 999;
                if (mutation == "supply") state.units[0].supply = 1;
                if (mutation == "history") ++state.units[0].historyStat;
                const auto ordinary = chargeScreenPlan(h, s);
                REQUIRE(ordinary.result.ok);
                const auto terms = planCharge(state, 0, 506, ordinary.plan->fromHexId,
                    loadSpreadTable(h.dir / "SPREAD/UNITTYPE.TXT"),
                    loadSpreadTable(h.dir / "SPREAD/WEAPON.TXT"),
                    loadTerrFx(h.dir / "SPREAD/TERRFX.TXT"), loadTransFx(h.dir / "SPREAD/TRANSFX.TXT"),
                    loadTileInfo(h.dir / "SPREAD/TILEINFO.TXT"), s.model().set.map);
                if (mutation == "price") { CHECK(terms.cost == 63); CHECK(terms.rollsUsed == 3); }
                if (mutation == "roll") { CHECK(terms.cost == 40); CHECK(terms.rollsUsed == 2); }
                if (mutation == "pool") { CHECK(terms.cost == 60); CHECK(terms.pool == 999); }
                // supply-minus-Charge is ladder rung 8
                if (mutation == "supply") CHECK(terms.refusal == ChargeRefusal::kNone);
                const auto before = state;
                const auto saved = s.buildSaveGame();
                const bool undo = s.undoEmpty();
                s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
                CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
                checkChargePurity(s, before, saved, logPath, undo);
            }
        }
    }
}


namespace {
// These fixtures stand fast. Account the independently owned combat pool/VP
// contribution using the actual logged casualties, separate from Charge cost.
void checkChargeSuccess(const BattleScreen& s, const BattleState& before, const fs::path& logPath,
                        bool approach, bool charged, int rolls, int price, int attacker = 0,
                        CombatOutcomeKind attackerAggregate = CombatOutcomeKind::kNone) {
    const auto& state = s.model().state;
    const int defender = attacker + 1;
    const auto& a = state.units[size_t(attacker)];
    const auto& d = state.units[size_t(defender)];
    const auto lines = readLines(logPath);
    const auto moves = linesWithPrefix(lines, "MOV|");
    const auto charges = linesWithPrefix(lines, "CHARGE|");
    const auto attacks = linesWithPrefix(lines, "ATK|");
    REQUIRE(attacks.size() == 1);
    REQUIRE(moves.size() == (approach ? 1 : 0));
    REQUIRE(charges.size() == (charged ? 1 : 0));
    if (approach) {
        CHECK(moves[0].find("from=504 to=505|mp=9") != std::string::npos);
        CHECK(std::find(lines.begin(), lines.end(), moves[0]) < std::find(lines.begin(), lines.end(), attacks[0]));
        CHECK(state.unitsAt(504).empty());
        CHECK(s.moveAnimating());
    } else CHECK_FALSE(s.moveAnimating());
    if (charged) {
        CHECK(charges[0].find("rolls=" + std::to_string(rolls)) != std::string::npos);
        CHECK(charges[0].find("cost=" + std::to_string(price)) != std::string::npos);
        CHECK(std::find(lines.begin(), lines.end(), charges[0]) < std::find(lines.begin(), lines.end(), attacks[0]));
    }
    INFO(attacks[0]);
    // T7: an attacker whose slot outcome broke relocates (00498990): 1 withdraws (string 29, supply -2).
    const char* attackerOut = attackerAggregate == CombatOutcomeKind::kRetreat ? "retreat"
                              : attackerAggregate == CombatOutcomeKind::kRout  ? "rout"
                                                                               : "none";
    REQUIRE(attacks[0].find(std::string("|out=att:") + attackerOut + "/def:none") != std::string::npos);
    const auto cas = attacks[0].find("|cas=att:");
    REQUIRE(cas != std::string::npos);
    const int attackerCas = std::stoi(attacks[0].substr(cas + 9));
    const int defenderCas = std::stoi(attacks[0].substr(attacks[0].find("/def:", cas) + 5));
    CHECK(a.men == before.units[size_t(attacker)].men - attackerCas);
    CHECK(d.men == before.units[size_t(defender)].men - defenderCas);
    const auto morale = comboMoraleAndVp(a.men, attackerAggregate, {{d.men, CombatOutcomeKind::kNone}},
        {a.origMen, a.men, attackerCas}, {{d.origMen, d.men, defenderCas}});
    CHECK(state.moralePool[0] == before.moralePool[0] + morale.attackerPoolDelta - price);
    CHECK(state.moralePool[1] == before.moralePool[1] + morale.defenderPoolDelta);
    CHECK(state.vpAccrued[0] == before.vpAccrued[0] + morale.attackerVp);
    CHECK(state.vpAccrued[1] == before.vpAccrued[1] + morale.defenderVp);
    CHECK(state.vpHexValue[0] == before.vpHexValue[0] + morale.attackerVp);
    CHECK(state.vpHexValue[1] == before.vpHexValue[1] + morale.defenderVp);
    // High organization/morale prevents the existing melee rout-history -3
    // writer in this fixture; its contribution is zero, independent of rolls.
    CHECK(state.units[0].historyStat == before.units[0].historyStat + rolls);
    if (attacker != 0) CHECK(a.historyStat == before.units[size_t(attacker)].historyStat);
    CHECK(a.hexId == 505);
    CHECK(state.unitsAt(505) == std::vector<int>{attacker});
    CHECK(state.unitsAt(506) == std::vector<int>{defender});
    CHECK(a.mp == 0);
    CHECK(a.fired);
    // The exchange's -1, a second -1 when a held Charge fights exchange 2 (48bed2, T8), and 498b6a's -2 on a
    // withdrawal.
    const auto meleeLines = linesWithPrefix(lines, "MELEE|");
    REQUIRE(meleeLines.size() == 1);
    const bool exchange2 = meleeLines[0].find("|exch=2|") != std::string::npos;
    CHECK(a.supply == 8 - 1 - (exchange2 ? 1 : 0) - (attackerAggregate == CombatOutcomeKind::kRetreat ? 2 : 0));
    CHECK_FALSE(a.dugIn);
    // The approach step writes 505's owner (0045c1e0); without one, the lifted attacker's re-place on 505
    // (00497550 -> 00412950, 412b1d) writes it (#63).
    auto expectedOwners = before.vpOwner;
    expectedOwners[505] = 0;
    CHECK(state.vpOwner == expectedOwners);
    // #210: a withdrawal's 2 (498bac) goes to the defender's side, on the attacker's men after the fire:
    // kWeaponText's 501, Supply Cost 5 x men x 2 / Full Supply 8, truncated.
    const int captured = attackerAggregate == CombatOutcomeKind::kRetreat ? 5 * a.men * 2 / 8 : 0;
    CHECK(state.supplyPool == std::array<int, 2>{before.supplyPool[0], before.supplyPool[1] + captured});
    CHECK(s.undoEmpty());
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
}
void checkForcedChargePlan(const AttackPlan& p) {
    CHECK(p.fromHexId == 505);
    CHECK(p.movement.path == std::vector<int>{505});
    CHECK(p.movement.originHexId == 504);
    CHECK(p.movement.destinationHexId == 505);
    CHECK(p.movement.terrainCost == 1);
    CHECK(p.movement.executionDebit == 1);
    CHECK(p.movement.resultMp == 9);
    CHECK(p.needsReform);
    CHECK(p.formationCost == 3);
    CHECK(p.resultFormation == 1);
    CHECK(p.mpAfterFormation == 6);
    CHECK(p.attackCostResolved);
    CHECK(p.attackCost == 0);
    CHECK(p.mpAfterAttackBudget == 6);
    CHECK(p.finalAttackMp == 0);
}
}

TEST_CASE("Approach paid consent Yes and No", "[stage13][charge-integration]") {
    for (bool approach : {false, true}) {
        for (bool rear : {false, true}) {
            for (bool yes : {false, true}) {
                DYNAMIC_SECTION("approach=" << approach << " rear=" << rear << " Yes=" << yes) {
                    Harness h(kWeaponText, kUnitTypeTextWithCharge);
                    auto m = makeChargeableAttackModel(10, 85, 8, 1000);
                    standFastChargeDefender(m, true);
                    if (approach) forceChargeApproach(m);
                    if (rear) m.state.units[1].attackedFromDir.fill(true);
                    CombatLog log;
                    const auto logPath = h.dir / "combat.log";
                    REQUIRE(log.open(logPath, "# stage13"));
                    h.ctx.combatLog = &log;
                    BattleScreen s(std::move(m), 42, 43);
                    enterAndDismissTurnModal(s, h.ctx);
                    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(approach ? 504 : 505)); });
                    const auto planned = chargeScreenPlan(h, s);
                    REQUIRE(planned.result.ok);
                    if (approach) checkForcedChargePlan(*planned.plan);
                    clickConfedModeIcon(s, h.ctx);
                    const auto before = s.model().state;
                    const auto saved = s.buildSaveGame();
                    const bool undo = s.undoEmpty();
                    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
                    REQUIRE(BattleScreenTestApi::chargeModalOpen(s));
                    CHECK(BattleScreenTestApi::chargeModal(s)->message().find("60") != std::string::npos);
                    checkChargePurity(s, before, saved, logPath, undo);
                    s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
                    if (yes && rear) {
                        // 00491260 4915be: after the Charge consent (rung 6), the rear notice; OK attacks.
                        REQUIRE(BattleScreenTestApi::orderNoticeOpen(s));
                        CHECK(BattleScreenTestApi::orderNoticeTitle(s) == kNoticeTitleText);
                        CHECK(BattleScreenTestApi::orderNoticeText(s) == kAttackFromBehindText);
                        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
                    }
                    if (yes) {
                        checkChargeSuccess(s, before, logPath, approach, true, 3, 60);
                        // Return fire changes pricing-unit strength, but the accepted
                        // pre-exchange price remains60 in both melee-family wrappers.
                        // (one man per exchange: two when the held Charge fights exchange 2, T8)
                        CHECK(s.model().state.units[0].men < 100);
                        const auto attackLog = linesWithPrefix(readLines(logPath), "ATK|");
                        REQUIRE(attackLog.size() == 1);
                        CHECK(attackLog[0].find(rear ? "|kind=rearAttack" : "|kind=melee") != std::string::npos);
                        CHECK(s.buildSaveGame().rngState != saved.rngState);
                        CHECK(s.buildSaveGame().aiRngState == saved.aiRngState);
                        CHECK(s.model().state.units[0].formation == 1);
                    } else checkChargePurity(s, before, saved, logPath, undo);
                    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
                    CHECK_FALSE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
                }
            }
        }
    }
}

TEST_CASE("Direct and approach free Charge", "[stage13][charge-integration]") {
    for (bool approach : {false, true}) {
        DYNAMIC_SECTION("approach=" << approach) {
            Harness h(kWeaponText, kUnitTypeTextWithCharge);
            auto m = makeChargeableAttackModel(10, 90, 8, 1000);
            standFastChargeDefender(m, true);
            if (approach) forceChargeApproach(m);
            CombatLog log;
            const auto logPath = h.dir / "combat.log";
            REQUIRE(log.open(logPath, "# stage13"));
            h.ctx.combatLog = &log;
            BattleScreen s(std::move(m), 42, 43);
            enterAndDismissTurnModal(s, h.ctx);
            if (approach) {
                const auto plan = chargeScreenPlan(h, s);
                REQUIRE(plan.result.ok);
                checkForcedChargePlan(*plan.plan);
            }
            clickConfedModeIcon(s, h.ctx);
            const auto before = s.model().state;
            s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
            checkChargeSuccess(s, before, logPath, approach, true, 0, 0);
            CHECK(s.model().state.units[0].formation == 1);
        }
    }
}

TEST_CASE("Stale accepted route is not replaced", "[stage13][charge-integration]") {
    for (const std::string mutation : {"route", "MP", "formation", "target move", "target death", "endpoint cap", "side"}) {
        DYNAMIC_SECTION(mutation) {
            Harness h(kWeaponText, kUnitTypeTextWithCharge);
            auto m = makeChargeableAttackModel(10, 85, 8, 1000);
            standFastChargeDefender(m);
            const int target = mutation == "route" ? 705 : 506;
            if (mutation == "route") {
                m.state.moveUnit(1, 705);
                m.set.roster.units[1].hexId = 705;
            } else forceChargeApproach(m);
            CombatLog log;
            const auto logPath = h.dir / "combat.log";
            REQUIRE(log.open(logPath, "# stage13"));
            h.ctx.combatLog = &log;
            BattleScreen s(std::move(m), 42, 43);
            enterAndDismissTurnModal(s, h.ctx);
            const auto plan = chargeScreenPlan(h, s, 0, target);
            REQUIRE(plan.result.ok);
            CHECK(plan.plan->fromHexId == (mutation == "route" ? 604 : 505));
            CHECK(plan.plan->movement.terrainCost == 1);
            clickConfedModeIcon(s, h.ctx);
            s.handleEvent(h.ctx, leftClickHex(*s.camera(), target / 100, target % 100));
            REQUIRE(BattleScreenTestApi::chargeModalOpen(s));
            auto& live = const_cast<BattleModel&>(s.model());
            auto& state = live.state;
            if (mutation == "route") {
                test::setHarnessHexTerrain(live.set.map.hexes[184], 999);
                const auto replacement = chargeScreenPlan(h, s, 0, target);
                REQUIRE(replacement.result.ok);
                CHECK(replacement.plan->fromHexId == 605);
                CHECK(replacement.plan->movement.terrainCost == 1);
            }
            if (mutation == "MP") state.units[0].mp = 9;
            if (mutation == "formation") state.units[0].formation = 1;
            if (mutation == "target move") state.moveUnit(1, 507);
            if (mutation == "target death") { state.units[1].men = 0; state.rebuildUnitIndex(); }
            if (mutation == "side") state.currentSide = 1;
            if (mutation == "endpoint cap") {
                auto friendUnit = state.units[0];
                friendUnit.hexId = 505;
                state.units.push_back(friendUnit);
                state.units.push_back(friendUnit);
                state.rebuildUnitIndex();
            }
            const auto before = state;
            const auto saved = s.buildSaveGame();
            const bool undo = s.undoEmpty();
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            checkChargePurity(s, before, saved, logPath, undo);
            CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
        }
    }
}

TEST_CASE("Nonzero attacker binds unit zero pricing and history", "[stage13][charge-integration]") {
    for (bool changePayer : {false, true}) {
        DYNAMIC_SECTION("changed payer=" << changePayer) {
            Harness h(kWeaponText, kUnitTypeTextWithCharge);
            auto m = makeChargeableAttackModel(10, 85, 8, 1000);
            standFastChargeDefender(m, true);
            auto payerRecord = m.set.roster.units[0];
            payerRecord.id = 3; payerRecord.name = "Pricing unit"; payerRecord.hexId = 0;
            payerRecord.unitTypeId = 9001;
            payerRecord.men = payerRecord.origMen = 97;
            m.set.roster.units.insert(m.set.roster.units.begin(), payerRecord);
            auto payer = m.state.units[0];
            payer.hexId = 0; payer.unitTypeIdx = 0; payer.men = payer.origMen = 97;
            m.state.units.insert(m.state.units.begin(), payer);
            for (size_t i = 0; i < m.state.units.size(); ++i) m.state.units[i].rosterIndex = int(i);
            m.state.rebuildUnitIndex();
            CombatLog log;
            const auto logPath = h.dir / "combat.log";
            REQUIRE(log.open(logPath, "# stage13"));
            h.ctx.combatLog = &log;
            BattleScreen s(std::move(m), 42, 43);
            enterAndDismissTurnModal(s, h.ctx);
            selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
            const auto plan = chargeScreenPlan(h, s, 1);
            REQUIRE(plan.result.ok);
            clickConfedModeIcon(s, h.ctx);
            REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
            s.devIssueAttack(h.ctx, 5, 6);
            REQUIRE(BattleScreenTestApi::chargeModalOpen(s));
            CHECK(BattleScreenTestApi::chargeModal(s)->message().find("58") != std::string::npos);
            if (changePayer) const_cast<BattleModel&>(s.model()).state.units[0].men = 100;
            const auto before = s.model().state;
            const auto saved = s.buildSaveGame();
            const auto newPlan = chargeScreenPlan(h, s, 1);
            REQUIRE(newPlan.result.ok);
            CHECK(equivalentAttackPlan(*plan.plan, *newPlan.plan));
            const bool undo = s.undoEmpty();
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            if (changePayer) checkChargePurity(s, before, saved, logPath, undo);
            else checkChargeSuccess(s, before, logPath, false, true, 3, 58, 1);
        }
    }
}

TEST_CASE("Ordinary shading is not Charge consent", "[stage13][charge-integration]") {
    for (bool supplyRefusal : {false, true}) {
        DYNAMIC_SECTION("supply refusal=" << supplyRefusal) {
            Harness h(kWeaponText, kUnitTypeTextWithCharge);
            RecordingScreenManager manager;
            h.ctx.screens = &manager;
            auto m = makeChargeableAttackModel(10, supplyRefusal ? 90 : 85, supplyRefusal ? 1 : 8,
                                               supplyRefusal ? 1000 : 10);
            standFastChargeDefender(m);
            forceChargeApproach(m);
            CombatLog log;
            const auto logPath = h.dir / "combat.log";
            REQUIRE(log.open(logPath, "# stage13"));
            h.ctx.combatLog = &log;
            BattleScreen s(std::move(m), 42, 43);
            enterAndDismissTurnModal(s, h.ctx);
            REQUIRE(chargeScreenPlan(h, s).result.ok);
            REQUIRE(s.devAttackRangePtr());
            CHECK(s.devAttackRangePtr()->count(506) == 1);
            clickConfedModeIcon(s, h.ctx);
            REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
            const auto before = s.model().state;
            const auto saved = s.buildSaveGame();
            const bool undo = s.undoEmpty();
            const std::string hintBefore = s.hud().messageText();
            s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
            // #153: code 6 keeps the flag (no 00491260 write); code 5 clears it (:74).
            CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0) == supplyRefusal);
            CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
            // The 00490330 table: code 6 (string 44) or code 5 (00464a70's string 36), modal only.
            CHECK_FALSE(manager.noticeShown);
            CHECK(s.turnModalOpen());
            CHECK(s.lastQueuedModalMessage() ==
                  (supplyRefusal ? kChargeNotEnoughSupplyText : kChargeInsufficientMoraleText));
            CHECK(s.hud().messageText() == hintBefore);
            checkChargePurity(s, before, saved, logPath, undo);
        }
    }
}

TEST_CASE("AI approach uses the shared plan and policy", "[stage13][charge-integration]") {
    for (int pool : {1000, 240, 10}) {
        DYNAMIC_SECTION("pool=" << pool) {
            std::string types = kUnitTypeTextWithCharge;
            types.replace(types.find("9002\t1\t1"), 8, "9002\t1\t5");
            // Keep row9002/index1 as the actual class5 attacker. A local
            // appended class1 row gives its defender the stand-fast contract.
            types += "9005\t1\t1\t1\t0\tDefender\t1\t5\t0\t0\t1\r\n";
            Harness h(kWeaponText, types);
            std::string terrain = cwg2::test::kTerrFxText;
            for (int form : {0, 1}) {
                const auto start = terrain.find("1\tGrass\t1\t" + std::to_string(form));
                auto row = terrain.substr(start, terrain.find("\r\n", start) + 2 - start);
                row.replace(8, 1, "5");
                terrain += row;
            }
            cwg2::test::writeTextFile(h.dir / "SPREAD/TERRFX.TXT", terrain);
            // stat9 72: the leaderless attacker's +0x70 slot reads 1 (0044aed0 clamp), so the
            // Charge ladder needs three rolls, (4 * (72 + 3) + 1) * 0.004 = 1.204 > 1.2.
            auto m = makeChargeableAttackModel(10, 72, 8, pool);
            standFastChargeDefender(m);
            // CR 1 setup refreshes the attacker's stat9 (#99). stat11 49 lowers the refreshed value from
            // the helper's (stat11 99) so the attacker predictor still answers Retreat, as the hand-set 72 did.
            m.state.units[0].stat11 = 49;
            m.state.units[1].unitTypeIdx = 4;
            m.set.roster.units[1].unitTypeId = 9005;
            // Resolve the appended authored type too, keeping the roster's
            // ID lookup consistent with the exact tables the screen loads.
            m.set.roster = resolveRoster(m.set.roster.units, m.set.roster.leaders, m.set.roster.orgs,
                loadSpreadTable(h.dir / "SPREAD/UNITTYPE.TXT"), loadSpreadTable(h.dir / "SPREAD/WEAPON.TXT"));
            forceChargeApproach(m);
            m.state.aiControlled[0] = true;
            CombatLog log;
            const auto logPath = h.dir / "combat.log";
            REQUIRE(log.open(logPath, "# stage13"));
            h.ctx.combatLog = &log;
            BattleScreen s(std::move(m), 42, 43);
            s.enter(h.ctx);
            selectKeepingStat9(s, [&] {
                s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
                REQUIRE(s.devSelectHex(504));
            });
            const auto planned = chargeScreenPlan(h, s);
            REQUIRE(planned.result.ok);
            CHECK(planned.plan->fromHexId == 505);
            CHECK(planned.plan->movement.path == std::vector<int>{505});
            CHECK(planned.plan->movement.resultMp == 9);
            CHECK_FALSE(planned.plan->needsReform);
            CHECK(planned.plan->mpAfterFormation == 9);
            const auto before = s.model().state;
            const auto result = s.devIssueAttack(h.ctx, 5, 6);
            if (pool != 1000) {
                // pool 240: the 00477660 auto-answer says No (cost 60 is not < 240 >> 2);
                // pool 10: 00464a70 refuses (pool short). Either way 00464a70 returns 5
                // and 00491260 rung 6 refuses the attack, silently for the AI (Q12).
                CHECK_FALSE(result.ok);
                CHECK(result.refusal == AttackRefusal::kChargeRefused);
                CHECK(s.model().state == before);
                CHECK_FALSE(s.turnModalOpen());
                continue;
            }
            REQUIRE(result.ok);
            CHECK(result.charged == (pool == 1000));
            CHECK(result.chargeCost == (pool == 1000 ? 60 : 0));
            CHECK(s.model().state.units[0].men == 99);
            // stat9=72 gives 1.156<1.2 but>0.9 with insufficient relative
            // support, so the existing attacker predictor contributes Retreat
            // to pool accounting even though the unit stays at505.
            CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
            CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
            checkChargeSuccess(s, before, logPath, true, pool == 1000, pool == 1000 ? 3 : 0, pool == 1000 ? 60 : 0, 0, CombatOutcomeKind::kRetreat);
            CHECK(s.model().state.units[0].formation == 0);
        }
    }
}


TEST_CASE("Rejected Charge plans are pure before commit", "[stage13][charge-integration]") {
    for (bool approach : {false, true}) {
        DYNAMIC_SECTION("approach=" << approach) {
            Harness h(kWeaponText, kUnitTypeTextWithCharge);
            std::string terrain = cwg2::test::kTerrFxText;
            const std::string row = "1\tGrass\t1\t1\tTest\t0\t1\t3\t0";
            terrain.replace(terrain.find(row), row.size(), "1\tGrass\t1\t1\tTest\t0\t1\t3\t1");
            cwg2::test::writeTextFile(h.dir / "SPREAD/TERRFX.TXT", terrain);
            auto m = makeChargeableAttackModel(approach ? 5 : 4, 85, 8, 1000);
            standFastChargeDefender(m);
            if (approach) forceChargeApproach(m);
            CombatLog log;
            const auto logPath = h.dir / "combat.log";
            REQUIRE(log.open(logPath, "# stage13"));
            h.ctx.combatLog = &log;
            BattleScreen s(std::move(m), 42, 43);
            enterAndDismissTurnModal(s, h.ctx);
            // MP4 minus Form3 collapses1 to0, insufficient for Attack1.
            // The approach first pays Move1 to arrive at that same budget.
            REQUIRE_FALSE(chargeScreenPlan(h, s).result.ok);
            clickConfedModeIcon(s, h.ctx);
            REQUIRE(BattleScreenTestApi::devChargeArmedForTest(s, 0));
            const auto before = s.model().state;
            const auto saved = s.buildSaveGame();
            const bool undo = s.undoEmpty();
            s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
            CHECK(BattleScreenTestApi::devChargeArmedForTest(s, 0));  // code 1 keeps the flag (#153)
            CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));
            checkChargePurity(s, before, saved, logPath, undo);
        }
    }
}

TEST_CASE("An approach whose attack the port's second ladder refuses after the move keeps the move's stat9 store "
          "(port-only path; 0045c1e0 45cbc7, #104)", "[stage28][move-stat9]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    auto m = makeChargeableAttackModel(10, 90, 8, 1000);
    standFastChargeDefender(m, true);
    forceChargeApproach(m);
    BattleScreen s(std::move(m), 42, 43);
    enterAndDismissTurnModal(s, h.ctx);
    REQUIRE(chargeScreenPlan(h, s).result.ok);
    // After the move commits, the attacker is marked fired, so resolveAttack's ladder refuses.
    BattleScreenTestApi::setAfterApproachMoveForTest(s, [](BattleState& st) { st.units[0].fired = true; });
    clickConfedModeIcon(s, h.ctx);
    const int stat9Before = s.model().state.units[0].stat9;
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    const BattleState& after = s.model().state;
    REQUIRE(after.units[0].hexId == 505);  // the approach move stands
    REQUIRE(after.units[1].men == s.model().set.roster.units[1].men);  // no attack ran
    BattleState refreshed = after;
    const RuleTables tables{loadSpreadTable(h.dir / "SPREAD/UNITTYPE.TXT"), loadSpreadTable(h.dir / "SPREAD/WEAPON.TXT"),
                            s.model().set.map, loadTileInfo(h.dir / "SPREAD/TILEINFO.TXT"),
                            loadTerrFx(h.dir / "SPREAD/TERRFX.TXT"), loadTransFx(h.dir / "SPREAD/TRANSFX.TXT")};
    const int moveStore = refreshUnitMorale(refreshed, 0, tables);
    REQUIRE(moveStore != stat9Before);
    CHECK(after.units[0].stat9 == moveStore);
}

TEST_CASE("An approach rechecks eligibility with pre-march stats and fights with depleted stats", "[march]") {
    Harness h(kWeaponText, kUnitTypeTextWithCharge);
    auto m = makeChargeableAttackModel(10, 90, 8, 1000);
    standFastChargeDefender(m, true);
    forceChargeApproach(m);
    BattleScreen screen(std::move(m), 42, 43);
    enterAndDismissTurnModal(screen, h.ctx);
    REQUIRE(chargeScreenPlan(h, screen).result.ok);
    bool walked = false;
    BattleScreenTestApi::setAfterApproachMoveForTest(screen, [&](BattleState& state) {
        walked = true;
        state.units[0].stat7 = state.units[0].stat8 = 24;
    });
    const auto result = screen.devIssueAttack(h.ctx, 5, 6);
    REQUIRE(walked);
    REQUIRE(result.ok);
    CHECK(screen.model().state.units[0].stat7 <= 24);
    CHECK(screen.model().state.units[0].stat8 <= 24);
}
