// Shared BattleScreen test fixture harness -- Stage 11 Task 5a's own DRY
// fold: charge_screen_test.cpp became the SECOND consumer of the base
// PICS/SPREAD fixture text + Harness + makeTestModel/clickConfedPanel
// battle_screen_test.cpp originated (Stage 5/6), so the 2nd-consumer rule
// moves them here rather than letting a second copy grow in a second file
// (battle_screen_test.cpp is already 4900+ lines -- see QUALITY-LEDGER.md
// S7-9's own "stop growing this file" watch, a sibling instance of the same
// pressure). Everything below is copied VERBATIM from battle_screen_test.cpp
// (no behavior change) except namespacing into cwg2::test and marking each
// free function `inline` (required once a definition lives in a header
// included by more than one translation unit -- shell_test_util.h's own
// established convention, reused here rather than invented fresh). Fixtures
// NOT shared by charge_screen_test.cpp (kArtilleryStackWeaponText,
// makeStackedTestModel, makeArtilleryStackTestModel,
// makeSpecialistStackTestModel, rightClickHex/hoverHex, and the combat-log/
// menu-bar-only helpers below) stay put in battle_screen_test.cpp -- moving
// them here would just be relocation, not a fold, since nothing else needs
// them yet.
#pragma once

#include <fstream>
#include <string>
#include <vector>

#include "assets/indexed_image.h"
#include "battle/battle_model.h"
#include "combat_test_util.h"  // rules_test::setHexTerrain
#include "gamedata/game_set.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/battle_screen.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"

namespace cwg2::test {

// TILEINFO.TXT: one row, id 1 -> page 0, cellX 0, cellY 0 -- matching
// HEX1.LBM's single 70x60 cell (tile_set_test.cpp's kMini row shape).
inline const std::string kTileInfoText =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "1\t1\tTest\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";

// UNITTYPE.TXT: one data row, id 9001 -> class 4 ("Infantry HQ", the Task 13
// org-priority scan's top-priority group, findFirstPlayerUnit's own
// classPriorityGroups()) -- both sides' test units below use it, so the
// auto-select scan's class-resolution step (roster.unitTypeIndex + this
// table's "class" column, same lookup MapRenderer's drawOccupant already
// makes) has something real to match. id 9002 -> class 1 (the LOWEST scan-
// priority group) is a second row used only by the class-priority-ordering
// test in battle_screen_test.cpp. "Description"/"Form Change" -- see that
// file's own citation history (unchanged by this move).
inline const std::string kUnitTypeText =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\r\n"
    "9001\t1\t4\t1\t0\tInfantry\t1\r\n"
    "9002\t1\t1\t1\t0\tCavalry\t1\r\n"
    "9003\t1\t7\t2\t0\tArtillery\t1\r\n"
    "9004\t1\t3\t1\t0\tSpecialist\t1\r\n";

// WEAPON.TXT: one data row (id 501, "Full Supply"=8, "Supply Cost"=5 --
// Boone's Sharpshooters' own real corpus values, rules/orders.h's own
// citation) plus a Range=5 long-range row (505) -- see
// battle_screen_test.cpp's own history for the full citation (unchanged).
inline const std::string kWeaponText = "ID\tFull Supply\tSupply Cost\tRange\r\n501\t8\t5\t0\r\n505\t8\t5\t5\r\n";

// TERRFX.TXT (Stage 6 Task 8): move cost 1, Form cost 3, Dig In?/Rest both 1,
// Morale (col 16) 0 for every row -- see battle_screen_test.cpp's own history
// for the full per-column citation (unchanged by this move).
inline const std::string kTerrFxText =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t4\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t4\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t1\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t1\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t3\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t3\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n";

// TRANSFX.TXT: bit 1 -> id 1 (Grass), matching kTileInfoText's sole tile row
// and kTerrFxText's id-1 rows above.
inline const std::string kTransFxText =
    "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
    "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n";

// TURNTIME.TXT (headerless, docs/formats/scf.md): 3 rows, index 0 = day
// (col1=0), index 2 = night (col1=1). ftime=0/ltime=1, same calendar day ->
// daySpan=0 -> turn count (1-0) + 0*3 + 1 = 2.
inline const std::string kTurnTimeText = "7:00\t0\r\n10:00\t0\r\n20:00\t1\r\n";
// SPREAD/BRANCH.TXT and RANK.TXT as shipped (docs/formats/branch-rank.md).
inline const std::string kRankText =
    "Rank ID\tName\r\n1001\tAdmiral\r\n1002\tCommodore\r\n1003\tCommander\r\n1004\tNavy Captain\r\n"
    "1005\tGeneral\r\n1006\tLieutenant Gen\r\n1007\tMajor General\r\n1008\tBrigadier Gen\r\n"
    "1009\tColonel\r\n1010\tLieut. Colonel\r\n1011\tMajor\r\n1012\tCaptain\r\n1013\tLieutenant\r\n";
inline const std::string kBranchText =
    "Branch ID\tName\tsuffix 1\tsuffix 2\tsuffix 3\tsuffix 4\tUnion Corps max rank\tConf Corps max rank\t"
    "Union Corps target rank\tConf Corps target rank\tUnion Corps min rank\tConf Corps min rank\t"
    "Union Div max rank\tConf Div max rank\tUnion Div target rank\tConf Div target rank\tUnion Div min rank\t"
    "Conf Div min rank\tUnion Brig max rank\tConf Brig max rank\tUnion Brig target rank\tConf Brig target rank\t"
    "Union Brig min rank\tConf Brig min rank\tUnion Reg max rank\tConf Reg max rank\tUnion Reg target rank\t"
    "Conf Reg target rank\tUnion Reg min rank\tConf Reg min rank\r\n"
    "1001\tInfantry\tCorps\tDiv\tBde\tReg\t1005\t1005\t1007\t1006\t1008\t1007\t1007\t1006\t1008\t1007\t1009\t1008\t"
    "1008\t1007\t1009\t1008\t1010\t1009\t1009\t1008\t1010\t1009\t1013\t1013\r\n"
    "1002\tCavalry\tCorps\tCavDiv\tCavBde\tCav\t1005\t1005\t1007\t1006\t1008\t1007\t1007\t1006\t1008\t1007\t1009\t"
    "1008\t1008\t1007\t1009\t1008\t1010\t1009\t1009\t1008\t1010\t1009\t1013\t1013\r\n"
    "1003\tArtillery\tCorps\tReserve\tBn\tBtry\t1005\t1005\t1008\t1007\t1010\t1009\t1008\t1008\t1010\t1009\t1012\t"
    "1011\t1010\t1009\t1012\t1011\t1013\t1012\t1011\t1010\t1013\t1012\t1013\t1013\r\n"
    "1004\tNaval\tFlotilla\tSquadron\tBoat\tBoat\t1001\t1001\t1001\t1001\t1002\t1002\t1001\t1001\t1002\t1002\t1003\t"
    "1003\t1002\t1002\t1003\t1003\t1004\t1004\t1003\t1003\t1004\t1004\t1004\t1004\r\n";

// SOUNDFX.TXT (Stage 7 Task 6): one legend row + one real data row
// (Infantry, both kUnitTypeText formations, Movement) -- see
// battle_screen_test.cpp's own history for why only the FILE'S PRESENCE
// matters to most callers (unchanged by this move).
inline const std::string kSoundFxText =
    "Infantry = 9001\t\t\r\n"
    "9001\t0\t0\tInf_Mv_N.wav\tInfantry, movement mode\r\n"
    "9001\t1\t0\tInf_Mv_C.wav\tInfantry, combat mode\r\n";

// VIDEO.TXT (Stage 7 Task 9): two data rows (Confederate, UNITTYPE wildcard
// 9, Attacker-fires, Grass or Woods) -- see battle_screen_test.cpp's own
// history (unchanged by this move).
inline const std::string kVideoText =
    "1\t0\t9\t0\t0\tTest.smk\r\n"
    "1\t0\t9\t0\t1\tWoods.smk\r\n";

// The at-start PICS/SPREAD tree every BattleScreen test builds against.
// `weaponText`/`unitTypeText` default to the base fixtures above so every
// pre-existing `Harness h;` / `Harness h(someWeaponText)` call site is
// unaffected; a caller needing extra UNITTYPE.TXT columns (charge_screen_
// test.cpp's own kUnitTypeTextWithCharge, battle_screen_test.cpp's own
// kUnitTypeTextWithMp) passes its own text instead.
struct Harness {
    TempDir dir{"battle_screen"};
    AppContext ctx{};

    explicit Harness(const std::string& weaponText = kWeaponText, const std::string& unitTypeText = kUnitTypeText) {
        namespace fs = std::filesystem;
        fs::create_directories(dir / "PICS");
        fs::create_directories(dir / "SPREAD");
        for (const char* name : {"MAINSCRN.LBM", "NMAINSCR.LBM", "HEX1.LBM", "NHEX1.LBM",
                                  "SOUTH1.LBM", "SOUTH2.LBM", "SOUTH3.LBM", "SOUTH4.LBM",
                                  "NORTH1.LBM", "NORTH2.LBM", "NORTH3.LBM", "NORTH4.LBM",
                                  "MAPBITS.LBM", "NMAPBITS.LBM", "MODIFIER.LBM", "NMODIFIR.LBM"})
            writeMinimalLbm(dir / "PICS" / name, 70, 60, /*fillIndex=*/5);
        writeTextFile(dir / "SPREAD" / "TILEINFO.TXT", kTileInfoText);
        writeTextFile(dir / "SPREAD" / "UNITTYPE.TXT", unitTypeText);
        writeTextFile(dir / "SPREAD" / "WEAPON.TXT", weaponText);
        writeTextFile(dir / "SPREAD" / "BRANCH.TXT", kBranchText);
        writeTextFile(dir / "SPREAD" / "RANK.TXT", kRankText);
        writeTextFile(dir / "SPREAD" / "TERRFX.TXT", kTerrFxText);
        writeTextFile(dir / "SPREAD" / "TRANSFX.TXT", kTransFxText);
        writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", kTurnTimeText);
        writeTextFile(dir / "SPREAD" / "SOUNDFX.TXT", kSoundFxText);
        writeTextFile(dir / "SPREAD" / "VIDEO.TXT", kVideoText);
        ctx.paths = GameDataPaths{dir.path()};
    }
};

// Lane D: rules_test::setHexTerrain against the harness's own TILEINFO
// (kTileInfoText) -- a fixture re-tiling a harness hex keeps MapHex::u2 in step.
inline void setHarnessHexTerrain(MapHex& hex, int tileId) {
    static const TileInfoTable kTiles = parseTileInfo(reinterpret_cast<const uint8_t*>(kTileInfoText.data()),
                                                      kTileInfoText.size(), "TILEINFO.TXT");
    rules_test::setHexTerrain(hex, tileId, kTiles);
}

// A 30x30 map (plenty of scroll room), tileId 1 everywhere (resolves to
// HEX1.LBM's sole cell via kTileInfoText above). No roster yet -- callers
// resolve their own via resolveTestRoster() below.
inline ScenarioSet makeBareMap() {
    ScenarioSet set;
    set.info.fullName = "Test Battle";
    set.info.firstTurn = GameDate{/*month=*/1, /*day=*/1, /*year=*/2000, /*hour=*/0};
    set.info.lastTurn = GameDate{/*month=*/1, /*day=*/1, /*year=*/2000, /*hour=*/1};
    set.map.info.xsize = 30;
    set.map.info.ysize = 30;
    set.map.hexes.assign(30 * 30, MapHex{});
    for (MapHex& h : set.map.hexes) {
        h.tileId = 1;
        h.u2 = 1;  // Lane D: the terrain word the rules decompose (Grass, = tile 1's mask)
        h.terrModIdx = 99999;  // no terrain mod
        h.labelId = 99999;  // no label
    }
    set.labels = buildMapLabels({});
    return set;
}

// resolveRoster against kUnitTypeText/kWeaponText -- the SAME text the
// Harness writes to disk, so a unitTypeId of 9001/9002 resolves to the same
// row BattleScreen::enter()'s own unitTypes_ resolves it to.
inline Roster resolveTestRoster(std::vector<UnitRecord> units, std::vector<OrgRecord> orgs) {
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeText.data()), kUnitTypeText.size(), "UNITTYPE.TXT");
    const SpreadTable weapons = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kWeaponText.data()), kWeaponText.size(), "WEAPON.TXT");
    return resolveRoster(std::move(units), {}, std::move(orgs), unitTypes, weapons);
}

// One unit per side. Task 13: findFirstPlayerUnit() scans by ORG-table-order
// + UNITTYPE class priority -- each side needs its own Corps-level
// (orgLevel==0) org, and each unit needs a class-4 unitTypeId, nonzero
// movePoints, and an orgNodeId resolving to that side's org to be a
// selectable candidate at all.
inline ScenarioSet makeSet() {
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
    confed.side = 0;
    confed.hexId = 505;  // col 5, row 5
    confed.arrivalTurn = 0;
    confed.movePoints = 5;
    confed.unitTypeId = 9001;
    confed.orgNodeId = confedOrg.id;
    confed.weaponId = 501;  // kWeaponText's own row -- resupply-ladder tests
    confed.origMen = 100;
    confed.men = 100;
    confed.u7 = 82;
    confed.u8 = 85;
    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 1010;  // col 10, row 10
    unionUnit.arrivalTurn = 0;
    unionUnit.movePoints = 5;
    unionUnit.unitTypeId = 9001;
    unionUnit.orgNodeId = unionOrg.id;
    unionUnit.weaponId = 501;
    unionUnit.origMen = 100;
    unionUnit.men = 100;
    unionUnit.u7 = 82;
    unionUnit.u8 = 85;

    set.roster = resolveTestRoster({confed, unionUnit}, {confedOrg, unionOrg});
    set.placement = buildPlacement(set.roster.units);
    return set;
}

inline BattleModel makeTestModel(int side = 0, bool night = false) {
    BattleModel m = buildFixtureModel(makeSet(), side);
    m.night = night;
    return m;
}

inline Rect confedPanel() { return BattleHud::panelRect(0); }
inline void clickConfedPanel(BattleScreen& s, AppContext& ctx) {
    const Rect panel = confedPanel();
    s.handleEvent(ctx, UiEvent::mouseDown(panel.x + 5, panel.y + 5));
}

// A solid-ink menu font so BattleScreen::enter() lays the bar out (its
// hit-test rects need real text metrics) -- the same synthetic-sheet trick
// the WoodStyle test in battle_screen_test.cpp uses. Also needed by any
// render() pixel test that must resolve menuBar_ layout before painting.
inline void installMenuFont(AppContext& ctx) {
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 32;
    sheet.pixels.assign(size_t(sheet.width) * sheet.height, 1);
    for (auto& c : sheet.palette) c = Color{200, 200, 200};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(sheet, kMenuFontSpec));
}

// Stage 8 W1-C --combat-log diagnostics: the two small helpers every
// combat-log-reading test (battle_screen_test.cpp's own, and
// charge_screen_test.cpp's own CHARGE| line test) shares.
inline std::vector<std::string> readLines(const std::filesystem::path& path) {
    std::vector<std::string> lines;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    return lines;
}

inline std::vector<std::string> linesWithPrefix(const std::vector<std::string>& lines, const std::string& prefix) {
    std::vector<std::string> out;
    for (const std::string& l : lines)
        if (l.rfind(prefix, 0) == 0) out.push_back(l);
    return out;
}

// A left mouse-down inside hex (col,row)'s drawn cell at the current camera
// (charge_screen_test.cpp / indirect_fire_screen_test.cpp map clicks).
inline UiEvent leftClickHex(const Camera& cam, int col, int row) {
    const ScreenXY sxy = hexToScreen(cam, col, row);
    return UiEvent::mouseDown(sxy.x + 35, sxy.y + 30);
}

// How many framebuffer pixels hold palette index `idx` -- the modal render
// tests' "was the wood frame (63) painted" probe (S10-5's standing rule).
inline int countIndex(const IndexedFramebuffer& f, uint8_t idx) {
    int n = 0;
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x)
            if (f.pixel(x, y) == idx) ++n;
    return n;
}
}  // namespace cwg2::test
