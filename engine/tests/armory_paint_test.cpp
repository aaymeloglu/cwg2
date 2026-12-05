// Stage 42 lane D: the Armory's painter (shell/screens/armory_paint.h) against the pins
// (re/export/stage42-evidence/pins-armory-paint.md, "AP") and the owner's captures 46 and 47 (AP §10).
//
// Lane A's rules (rules/armory.h) are stubs on this lane, so each test builds its ArmoryView and the
// derived values (current gun, trade-in, full supply) by hand from BULL1's files and the pins; only the
// whole paint through armoryDerive waits for the merge ([stage42-merge]).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "battle/battle_model.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "oracle_fixture_util.h"
#include "platform/framebuffer.h"
#include "rules/campaign_army.h"
#include "rules/campaign_interlude.h"
#include "rules/orders.h"
#include "rules/org_chart.h"
#include "shell/screen.h"
#include "shell/screens/armory_paint.h"
#include "shell/screens/battle_hud.h"
#include "ui/unit_panel_art.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::differingFromFixture;
using cwg2::test::loadOracleFixture;

namespace {

LeaderState leader(int u6, int u7, int u8, int health) {
    LeaderState l;
    l.u6 = u6;
    l.u7 = u7;
    l.u8 = u8;
    l.health = health;
    return l;
}

// Capture 47's state (AP §10, "The scenario"): BULL1, Confederate, Bonham's Bde (org 1002) under
// 1st Division (1001) and Potomac Army (1000), mode 0, page 0, card 10 (US '55-Hrprs Ferry) selected,
// $850, every slot in portrait view, the compact strip. Capture 46 is the same screen at open, with the
// current gun's card selected.
struct Bull1Armory {
    GameDataPaths paths;
    std::unique_ptr<BattleModel> model;
    SpreadTable weaponTable, unitTypes;
    std::vector<CompactWeapon> weapons;
    ArmoryView view;
    ArmoryDerived derived;
    int bonham = -1;

    int orgIndex(int id) const {
        const auto& orgs = model->set.roster.orgs;
        const auto it = std::find_if(orgs.begin(), orgs.end(), [&](const OrgRecord& o) { return o.id == id; });
        REQUIRE(it != orgs.end());
        return int(it - orgs.begin());
    }

    // 004ae690 / 004ae650 (AP §4): (cost[current] - cost[card]) * men and men * bullet cost[card].
    void selectCard(int pos) {
        view.selectedCard = pos;
        const OrgRecord& o = model->set.roster.orgs[size_t(bonham)];
        const CompactWeapon& sel = weapons[size_t(view.cards[size_t(pos)])];
        derived.tradeIn = (weapons[size_t(derived.currentWeapon)].cost - sel.cost) * o.men;
        derived.fullSupply = o.men * sel.bulletCost;
    }
};

std::unique_ptr<Bull1Armory> loadBull1OrSkip() {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    auto a = std::make_unique<Bull1Armory>();
    a->paths = GameDataPaths{root};
    a->model = std::make_unique<BattleModel>(loadScenarioSet(a->paths, a->paths.scenarioDir() / "BULL1.NSC"));
    a->weaponTable = loadSpreadTable(a->paths.spreadDir() / "WEAPON.TXT");
    a->unitTypes = loadSpreadTable(a->paths.spreadDir() / "UNITTYPE.TXT");
    a->weapons = compactWeapons(a->weaponTable);

    ArmoryView& v = a->view;
    v.midBattle = true;  // turn 5 of 48: no dismiss row (cut from both captures anyway)
    v.side = 0;
    v.money = 850;
    v.orgs = &a->model->set.roster.orgs;
    v.leaders = &a->model->state;
    v.weapons = &a->weapons;
    v.weaponTable = &a->weaponTable;
    v.unitTypes = &a->unitTypes;
    v.leaderRecords = &a->model->set.roster.leaders;
    v.ranks = &a->model->set.ranks;
    a->bonham = a->orgIndex(1002);
    v.corpsOrg = a->orgIndex(1000);
    v.divisionOrg = a->orgIndex(1001);
    v.brigadeOrg = a->bonham;

    // The lists (AL §4, mode 0, side 0, the f24 brigades): corps Potomac and Shenandoah, one division
    // under Potomac, 15 brigades under 1st Division, Bonham's first. Only the steppers reach the paint:
    // pos 0 and max = count - 1, so no thumb for the one-entry division list. The entries are placeholders.
    v.corps = {v.corpsOrg, v.corpsOrg};
    v.divisions = {v.divisionOrg};
    v.brigades.assign(15, a->bonham);
    v.corpsPos = v.divisionPos = v.brigadePos = 0;
    v.thumbMax = {1, 0, 14};

    // The cards and stock for Bonham's type and side in 1861, from 004ae460 / 004cde90 on BULL1's files
    // (re/export/stage42-evidence/armory_stock_check.py, whose Avail column matches capture 47's twelve):
    // fourteen weapons, compact indices 0..13, the current gun first.
    const int avail[14] = {13, 10, 8, 1, 10, 2, 2, 6, 5, 4, 7, 10, 1, 4};
    v.stock.assign(a->weapons.size(), 0);
    for (int k = 0; k < 14; ++k) {
        v.cards.push_back(k);
        v.stock[size_t(k)] = avail[k];
    }
    // The brigade's +0x60: the first weapon row with the org's weapon id.
    const OrgRecord& o = a->model->set.roster.orgs[size_t(a->bonham)];
    const auto cur = std::find_if(a->weapons.begin(), a->weapons.end(),
                                  [&](const CompactWeapon& w) { return w.id == o.weaponId; });
    REQUIRE(cur != a->weapons.end());
    a->derived.currentWeapon = int(cur - a->weapons.begin());
    a->selectCard(10);
    return a;
}

ArmoryPainter loadPainter(AppContext& ctx, const GameDataPaths& paths) {
    ctx.paths = paths;
    ArmoryPainter p;
    REQUIRE(p.load(ctx));
    return p;
}

// CWG2_ARMORY_RENDER_DIR set: write the render as a 640x480 PGM, the input of
// re/scripts/oracle47_armory_fixtures.py (its --render-dir).
void dumpRender(const IndexedFramebuffer& fb, const char* name) {
    const char* dir = std::getenv("CWG2_ARMORY_RENDER_DIR");
    if (!dir) return;
    std::ofstream f(fs::path(dir) / name, std::ios::binary);
    f << "P5\n640 480\n255\n";
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) f.put(char(fb.pixel(x, y)));
}

struct Crop {
    const char* fixture;
    int x, y, w, h;
};

void checkFixtures(const IndexedFramebuffer& fb, std::initializer_list<Crop> crops) {
    for (const Crop& c : crops) {
        INFO(c.fixture);
        const std::vector<uint8_t> want = loadOracleFixture(c.fixture, c.w, c.h);
        REQUIRE(want.size() == size_t(c.w) * size_t(c.h));
        CHECK(differingFromFixture(fb, c.x, c.y, c.w, c.h, want) == 0);
    }
}

// Pixels differing between two framebuffers inside a rect.
int differingIn(const IndexedFramebuffer& a, const IndexedFramebuffer& b, int x0, int y0, int w, int h) {
    int n = 0;
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x) n += a.pixel(x, y) != b.pixel(x, y);
    return n;
}

// The WEAPPART sheet cut `id` (AP §1.2's table) blitted alone, for the bytes-only states.
struct Cut {
    int x, y, w, h;
    bool keyed;
};
constexpr Cut kCut[26] = {
    {0, 0, 183, 57, false},    {183, 0, 26, 22, false},   {209, 0, 26, 22, false},   {235, 0, 26, 22, false},
    {261, 0, 26, 22, false},   {287, 0, 26, 22, false},   {313, 0, 26, 22, false},   {339, 0, 26, 22, false},
    {365, 0, 26, 22, false},   {391, 0, 57, 18, false},   {448, 0, 57, 18, false},   {505, 0, 57, 18, false},
    {183, 29, 35, 22, false},  {218, 29, 35, 22, false},  {253, 29, 35, 22, false},  {288, 29, 35, 22, false},
    {0, 117, 183, 57, true},   {183, 117, 183, 57, true}, {366, 118, 9, 4, false},   {0, 420, 13, 58, false},
    {13, 420, 71, 58, false},  {557, 189, 63, 71, false}, {557, 117, 63, 71, false}, {0, 0, 182, 56, false},
    {0, 56, 65, 60, false},    {66, 56, 65, 60, false}};
// `rows` limits the check to the cut's top rows, for a picture the price text overlaps.
bool showsCut(const IndexedFramebuffer& fb, const IndexedImage& sheet, int id, int x, int y, int rows = 1000) {
    const Cut& c = kCut[id];
    for (int yy = 0; yy < std::min(c.h, rows); ++yy)
        for (int xx = 0; xx < c.w; ++xx) {
            const uint8_t s = sheet.pixels[size_t(c.y + yy) * size_t(sheet.width) + size_t(c.x + xx)];
            if (c.keyed && s == 0) continue;
            if (fb.pixel(x + xx, y + yy) != s) return false;
        }
    return true;
}

// Every ink pixel `draw` leaves on a blank buffer appears in fb; false when it inks nothing.
template <class Draw>
bool inkShown(const IndexedFramebuffer& fb, Draw draw) {
    IndexedFramebuffer alone;
    alone.clear(0);
    draw(alone);
    int ink = 0, missing = 0;
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x)
            if (const uint8_t p = alone.pixel(x, y); p != 0) {
                ++ink;
                missing += fb.pixel(x, y) != p;
            }
    return ink > 0 && missing == 0;
}

struct Fonts {
    FontAtlas small, menu;
};
Fonts loadFonts(const GameDataPaths& paths) {
    const IndexedImage sheet = loadLbm(paths.picsDir() / "FONTS.LBM");
    return {FontAtlas::carve(sheet, kSmallFontSpec), FontAtlas::carve(sheet, kMenuFontSpec)};
}

constexpr int kStripX = 0x124, kStripY = 0x16f;  // the brigade's stat block (AP §7)

}  // namespace

// --- Values (pins and corpus) ---------------------------------------------------------------------

TEST_CASE("armoryStatBoxLines: WP / HH at Range <= 1; R / AP with AP = Power at Range > 1 (deviation 23)",
          "[stage42]") {
    // A musket (Range 1): WP Power, HH HandtoHand.
    const auto musket = armoryStatBoxLines(1, 26, 85);
    CHECK(std::string(musket[0].label) == "WP");
    CHECK(musket[0].value == 26);
    CHECK(std::string(musket[1].label) == "HH");
    CHECK(musket[1].value == 85);
    // The 12# Napoleon SB (AP §3.2, corpus: Range 8, Power 15, HandtoHand 30): the original's card read AP 30
    // (+0x60); deviation 23 (#216) shows Power, the panel's AP 15.
    const auto napoleon = armoryStatBoxLines(8, 15, 30);
    CHECK(std::string(napoleon[0].label) == "R");
    CHECK(napoleon[0].value == 8);
    CHECK(std::string(napoleon[1].label) == "AP");
    CHECK(napoleon[1].value == 15);
}

TEST_CASE("armorySabreValue [bytes 4ce370]: the Armory's rating carries the health factor",
          "[stage42]") {
    // AP §6.3's vectors: at health 99 the factor is exactly 1.0; at 98, 70 * 98/99 = 69.29 truncates to 69.
    CHECK(armorySabreValue(leader(70, 72, 68, 99)) == 700);
    CHECK(armorySabreValue(leader(70, 72, 68, 98)) == 690);
    CHECK(armorySabreValue(leader(86, 81, 83, 99)) == 830);  // Beauregard
    CHECK(armorySabreValue(leader(82, 80, 83, 99)) == 810);  // Farnholme
    CHECK(armorySabreValue(leader(99, 99, 99, 0)) == 0);
    CHECK(armorySabreValue(leader(150, 150, 150, 99)) == 1000);  // clamped
    // The marks: 700 is 3 full and a half; 690 is 3 full and no half.
    CHECK(ratingMarksOf(700).full == 3);
    CHECK(ratingMarksOf(700).half);
    CHECK(ratingMarksOf(690).full == 3);
    CHECK_FALSE(ratingMarksOf(690).half);
}

TEST_CASE("corpus: Bonham's Bde's fire power and morale (004ae940, 004aea40) match capture 47",
          "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    const OrgRecord& o = a->model->set.roster.orgs[size_t(a->bonham)];
    const int cmdr = a->model->state.orgs[size_t(a->bonham)].commanderIdx;
    REQUIRE(cmdr >= 0);
    const int u6 = a->model->state.leaders[size_t(cmdr)].u6;
    const int w = a->derived.currentWeapon;
    const auto col = [&](const char* h) {
        return cellIntAt(a->weaponTable, a->weapons[size_t(w)].tableRow, findColumn(a->weaponTable, h), 0);
    };
    CHECK(armoryOrgFirePower(o, u6, col("Power"), col("Range")) == 28);  // capture 47's FP
    CHECK(armoryOrgMorale(o, u6, col("Morale effect")) == 71);
    // The price panels' values (armory_stock_check.py; capture 47 shows $188518 orange and $14883).
    CHECK(*a->derived.tradeIn == -188518);
    CHECK(*a->derived.fullSupply == 14883);
}

// --- Captures 47 and 46 (AP §10) -------------------------------------------------------------------

TEST_CASE("corpus: the Armory matches capture 47 in every fixture rect", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    dumpRender(fb, "armory47.pgm");
    // engine/tests/fixtures/oracle47-*.pgm: re/scripts/oracle47_armory_fixtures.py (each file's header).
    checkFixtures(fb, {{"oracle47-card0.pgm", 0x18, 0x12, 183, 57},
                       {"oracle47-card10.pgm", 0xe4, 0x111, 183, 57},
                       {"oracle47-leader-slots.pgm", 5, 0x171, 0x11f, 0x45},
                       {"oracle47-stat-strip.pgm", 0x124, 0x16f, 145, 72},
                       {"oracle47-prices.pgm", 0x1ba, 0x165, 0xc0, 0x52},
                       {"oracle47-selected-weapon.pgm", 0xcb, 0x158, 0xe3, 22}});
}

TEST_CASE("corpus: the Armory matches capture 46 at open: green trade-in, white outline over red",
          "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    a->selectCard(0);  // at open the current gun's card is selected: trade-in 0, full supply 4961
    CHECK(*a->derived.tradeIn == 0);
    CHECK(*a->derived.fullSupply == 4961);
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    dumpRender(fb, "armory46.pgm");
    // Card 0 is both the selected card and the current gun; the tips modal covers all but its left part.
    checkFixtures(fb, {{"oracle46-trade-in.pgm", 0x1fc, 0x1ac, 60, 9},
                       {"oracle46-card0-left.pgm", 0x18, 0x12, 40, 57}});
}

// --- Bytes-only states (AP §10: no capture covers them) ---------------------------------------------

TEST_CASE("corpus: the selected filter shows its inset frame, in AP §5's mode order", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const IndexedImage sheet = loadLbm(a->paths.picsDir() / "WEAPPART.LBM");
    // Button k (x 0x52 + 27k) is selected in mode {1, 2, 4, 3}[k] (004cd1b0): infantry, cavalry, artillery,
    // specialist (the enum carries the original's mode numbers).
    const ArmoryFilter modeOf[4] = {ArmoryFilter::kInfantry, ArmoryFilter::kCavalry, ArmoryFilter::kArtillery,
                                    ArmoryFilter::kSpecialist};
    for (int k = 0; k < 4; ++k) {
        INFO("button " << k);
        a->view.filter = modeOf[k];
        IndexedFramebuffer fb;
        painter.paint(a->view, a->derived, fb);
        for (int j = 0; j < 4; ++j) CHECK(showsCut(fb, sheet, j == k ? 1 + j : 5 + j, 0x52 + 27 * j, 0x159));
    }
    // Mode 0 (capture 47): all four normal.
    a->view.filter = ArmoryFilter::kChain;
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    for (int j = 0; j < 4; ++j) CHECK(showsCut(fb, sheet, 5 + j, 0x52 + 27 * j, 0x159));
}

TEST_CASE("corpus: the page arrows draw only when they can page, and flash the swapped inset cut",
          "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const IndexedImage sheet = loadLbm(a->paths.picsDir() / "WEAPPART.LBM");
    IndexedFramebuffer page0, page1, pressed;
    painter.paint(a->view, a->derived, page0);  // 14 cards: next only
    CHECK(showsCut(page0, sheet, 0xd, 600, 0x159));
    CHECK_FALSE(showsCut(page0, sheet, 0xc, 5, 0x159));
    a->view.page = 12;
    painter.paint(a->view, a->derived, page1);  // cards 12, 13: prev only
    CHECK(showsCut(page1, sheet, 0xc, 5, 0x159));
    CHECK_FALSE(showsCut(page1, sheet, 0xd, 600, 0x159));
    // AP §8: prev flashes 0xf (the inset right arrow), next 0xe.
    a->view.pressedControl = 1;
    painter.paint(a->view, a->derived, pressed);
    CHECK(showsCut(pressed, sheet, 0xf, 5, 0x159));
    a->view.page = 0;
    a->view.pressedControl = 2;
    painter.paint(a->view, a->derived, pressed);
    CHECK(showsCut(pressed, sheet, 0xe, 600, 0x159));
}

TEST_CASE("corpus: the dismiss row draws between battles only, disabled for a dismissed org",
          "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const IndexedImage sheet = loadLbm(a->paths.picsDir() / "WEAPPART.LBM");
    const int slotX[3] = {0x15, 0x79, 0xdd};
    IndexedFramebuffer mid;
    painter.paint(a->view, a->derived, mid);
    for (const int x : slotX) CHECK_FALSE(showsCut(mid, sheet, 9, x, 0x1b8));

    InterludeReport report;
    report.orgDeltas.resize(a->model->set.roster.orgs.size());
    report.leaderDeltas.resize(a->model->state.leaders.size());
    report.orgDeltas[size_t(a->view.divisionOrg)].dismissed = true;
    a->view.midBattle = false;
    a->view.deltas = &report;
    a->view.pressedControl = 7 + 2;
    IndexedFramebuffer between;
    painter.paint(a->view, a->derived, between);
    CHECK(showsCut(between, sheet, 9, slotX[0], 0x1b8));
    CHECK(showsCut(between, sheet, 0xb, slotX[1], 0x1b8));  // the gate fails: disabled
    CHECK(showsCut(between, sheet, 10, slotX[2], 0x1b8));   // the press frame
}

TEST_CASE("corpus: the ratings box shows raw values, olive and red deltas at +0x31, and ?? when dismissed",
          "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const Fonts fonts = loadFonts(a->paths);
    const FontAtlas& small = fonts.small;
    InterludeReport report;
    report.orgDeltas.resize(a->model->set.roster.orgs.size());
    report.leaderDeltas.resize(a->model->state.leaders.size());
    const int corpsCmdr = a->model->state.orgs[size_t(a->view.corpsOrg)].commanderIdx;
    REQUIRE(corpsCmdr >= 0);
    report.leaderDeltas[size_t(corpsCmdr)].u6 = 3;     // olive
    report.leaderDeltas[size_t(corpsCmdr)].heal = -12;  // red, Hlth has one too; <= -10 stays at +0x31
    report.orgDeltas[size_t(a->view.divisionOrg)].dismissed = true;
    a->view.deltas = &report;
    a->view.slotPortrait = {false, false, true};
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);

    // Expected cells drawn alone with the hoisted helpers at AP §6.2's offsets.
    using namespace unit_panel_art;
    const int x0 = 0x15, x1 = 0x79, y = 0x171;
    const LeaderState& L = a->model->state.leaders[size_t(corpsCmdr)];
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { drawPanelNumber(f, small, x0 + 0x22, y + 5, L.u6, 2); }));
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { drawPanelNumber(f, small, x0 + 0x31, y + 5, 3, 2, kOliveDigitStripX); }));
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { drawPanelNumber(f, small, x0 + 0x31, y + 0x26, -12, 2, kRedDigitStripX); }));
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { drawTextRightAligned(f, small, x1 + 0x32, y + 0x10, "??"); }));
    // The corps commander's org is not a brigade, so the last line is that org's name (clipped at x + 100).
    const std::optional<int> home = firstOrgWithId(a->model->state, L.homeOrgId);
    REQUIRE(home.has_value());
    const OrgRecord& homeOrg = a->model->set.roster.orgs[size_t(*home)];
    REQUIRE(homeOrg.orgLevel != 2);
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) {
        fonts.menu.drawTextPreserveClipped(f, x0, y + 0x3b, homeOrg.name, x0 + 100);
    }));
    // The plate is the left state-2 portrait plate for both sides.
    const IndexedImage scrn = loadLbm(a->paths.picsDir() / "SCRNPART.LBM");
    CHECK(scrn.pixels[size_t(0x5f) * size_t(scrn.width) + 0x8a] == fb.pixel(x0, y));
}

TEST_CASE("corpus: the expanded block draws the org's stats at 004ceb10's offsets", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const FontAtlas small = loadFonts(a->paths).small;
    a->view.brigadeExpanded = true;
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    const OrgRecord& o = a->model->set.roster.orgs[size_t(a->bonham)];
    using namespace unit_panel_art;
    const int sx = kStripX, sy = kStripY;
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) {
        drawPanelNumber(f, small, sx + kOrgStat.valueX, sy + kOrgStat.labelY, o.f6, 2);
        drawPanelNumber(f, small, sx + 0x7f, sy + 0x2e, 28, 2);  // FP at +0x2e, not the battle's +0x2f
        drawPanelNumber(f, small, sx + kMenStat.valueX, sy + kMenStat.labelY, o.men, 4);
    }));
    // The plate is the left expanded one.
    const IndexedImage scrn = loadLbm(a->paths.picsDir() / "SCRNPART.LBM");
    CHECK(fb.pixel(sx + 1, sy + 1) == scrn.pixels[size_t(0x99 + 1) * size_t(scrn.width) + 0x122 + 1]);
}

TEST_CASE("corpus: an R / AP card shows Power on its AP line (deviation 23, #216)", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    // The 12# Napoleon SB (Range 8, Power 15, HandtoHand 30) as the only card.
    const int nap = findColumn(a->weaponTable, "Weapon Name");
    int w = -1;
    for (size_t i = 0; i < a->weapons.size(); ++i)
        if (cellStringAt(a->weaponTable, a->weapons[i].tableRow, nap, "").rfind("12# Napoleon", 0) == 0) {
            w = int(i);
            break;
        }
    REQUIRE(w >= 0);
    a->view.cards = {w};
    a->view.selectedCard = -1;
    a->derived.tradeIn.reset();
    a->derived.fullSupply.reset();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    // Line 2 of the card's stat box (cx + 0x8e, cy + 0x1c): rect (x+2 .. x+0x23, y+0xe), "AP" at align 0 and
    // the value at align 2, so the value ends at x + 0x23.
    const FontAtlas small = loadFonts(a->paths).small;
    const int x = 0x18 + 0x8e, y = 0x12 + 0x1c;
    const auto lineMatches = [&](const std::string& value) {
        return inkShown(fb, [&](IndexedFramebuffer& f) {
            small.drawTextPreserve(f, x + 2, y + 0xe, "AP", false);
            small.drawTextPreserve(f, x + 0x23 - small.textWidth(value), y + 0xe, value, false);
        });
    };
    CHECK(lineMatches("15"));
    CHECK_FALSE(lineMatches("30"));
}

TEST_CASE("corpus: the purchase and done buttons show their pressed frames", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const IndexedImage sheet = loadLbm(a->paths.picsDir() / "WEAPPART.LBM");
    const IndexedImage mouse = loadLbm(a->paths.picsDir() / "MOUSE01.LBM");
    // MOUSE01's done cuts (AP §1.4): normal (0x1eb, 8), pressed (0x1eb, 0x1e), 35x18 keyed, at (600, 0x1b9).
    const auto showsDone = [&](const IndexedFramebuffer& fb, int srcY) {
        for (int y = 0; y < 18; ++y)
            for (int x = 0; x < 35; ++x)
                if (const uint8_t s = mouse.pixels[size_t(srcY + y) * size_t(mouse.width) + size_t(0x1eb + x)];
                    s != 0 && fb.pixel(600 + x, 0x1b9 + y) != s)
                    return false;
        return true;
    };
    IndexedFramebuffer normal, purchase, done;
    painter.paint(a->view, a->derived, normal);
    CHECK(showsCut(normal, sheet, 0x18, 0x1fc, 0x170, 40));
    CHECK(showsDone(normal, 8));
    a->view.pressedControl = 10;
    painter.paint(a->view, a->derived, purchase);
    CHECK(showsCut(purchase, sheet, 0x19, 0x1fc, 0x170, 40));
    a->view.pressedControl = 0;
    painter.paint(a->view, a->derived, done);
    CHECK(showsDone(done, 0x1e));
    CHECK_FALSE(showsDone(done, 8));
}

TEST_CASE("corpus: a card's WEAP_BIG cell past the first column comes from the 174-px column pitch",
          "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    // AP §1.3: cell i at (174 * (i / 21), 22 * (i % 21)); the art's own pitch is 175, so column 1 is cut a
    // pixel left of its drawing (ported).
    const int gfx = findColumn(a->weaponTable, "Graphic ID");
    int w = -1, cell = -1;
    for (size_t i = 0; i < a->weapons.size() && w < 0; ++i)
        if (const auto c = weaponPictureCell(cellIntAt(a->weaponTable, a->weapons[i].tableRow, gfx, 0));
            c && *c >= 21 && *c < 42) {
            w = int(i);
            cell = *c;
        }
    REQUIRE(w >= 0);
    a->view.cards = {w};
    a->view.selectedCard = -1;
    a->derived.tradeIn.reset();
    a->derived.fullSupply.reset();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    const IndexedImage big = loadLbm(a->paths.picsDir() / "WEAP_BIG.LBM");
    int differing = 0;
    for (int y = 0; y < 22; ++y)
        for (int x = 0; x < 174; ++x)
            differing += fb.pixel(0x18 + 4 + x, 0x12 + 4 + y) !=
                         big.pixels[size_t(22 * (cell % 21) + y) * size_t(big.width) + size_t(174 * (cell / 21) + x)];
    CHECK(differing == 0);
}

TEST_CASE("corpus: the brigade commander's ratings box ends with his rank name", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    a->view.slotPortrait = {true, true, false};
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    // AP §6.2: the leader commands a brigade (+0xd4 == 2), so the last line is RANK.TXT's name for his
    // rank, menu font, at (x, y + 0x3b) clipped to x + 100.
    const int cmdr = a->model->state.orgs[size_t(a->bonham)].commanderIdx;
    REQUIRE(cmdr >= 0);
    const LeaderState& L = a->model->state.leaders[size_t(cmdr)];
    REQUIRE(L.rankIdx >= 0);
    const std::string rank = a->model->set.ranks.rows[size_t(L.rankIdx)].raw.at(1);
    REQUIRE_FALSE(rank.empty());
    const FontAtlas menu = loadFonts(a->paths).menu;
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { menu.drawTextPreserveClipped(f, 0xdd, 0x171 + 0x3b, rank, 0xdd + 100); }));
}

TEST_CASE("corpus: in a filter mode only the brigade's strip and stepper draw (AP §6.1, §6.4)",
          "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const IndexedImage sheet = loadLbm(a->paths.picsDir() / "WEAPPART.LBM");
    const int stripX[3] = {5, 0x68, 0xcb}, listX[3] = {7, 106, 205};
    const auto paintIn = [&](ArmoryFilter f) {
        a->view.filter = f;
        IndexedFramebuffer fb;
        painter.paint(a->view, a->derived, fb);
        return fb;
    };
    // The strips alone first: no thumb over them.
    a->view.thumbMax = {0, 0, 0};
    const IndexedFramebuffer chainStrips = paintIn(ArmoryFilter::kChain);
    const IndexedFramebuffer filterStrips = paintIn(ArmoryFilter::kInfantry);
    for (int k = 0; k < 3; ++k) {
        INFO("slot " << k);
        CHECK(showsCut(chainStrips, sheet, 0x13, stripX[k], 0x171));
        CHECK(showsCut(filterStrips, sheet, 0x13, stripX[k], 0x171) == (k == 2));
    }
    // The thumbs, every stepper at pos 0 with a nonzero max.
    a->view.thumbMax = {1, 1, 14};
    const IndexedFramebuffer chain = paintIn(ArmoryFilter::kChain);
    const IndexedFramebuffer filter = paintIn(ArmoryFilter::kCavalry);
    for (int k = 0; k < 3; ++k) {
        INFO("stepper " << k);
        CHECK(showsCut(chain, sheet, 0x12, listX[k], 371 + 9));
        CHECK(showsCut(filter, sheet, 0x12, listX[k], 371 + 9) == (k == 2));
    }
}

TEST_CASE("corpus: a stepper's thumb sits at 371 + 9 + 30*pos/max", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const IndexedImage sheet = loadLbm(a->paths.picsDir() / "WEAPPART.LBM");
    a->view.thumbPos[2] = 5;  // of max 14: 30*5/14 = 10
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    CHECK(showsCut(fb, sheet, 0x12, 205, 371 + 9 + 10));
    CHECK_FALSE(showsCut(fb, sheet, 0x12, 205, 371 + 9));
}

TEST_CASE("corpus: the expanded block underlines Org when it sits at the rest cap", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const FontAtlas small = loadFonts(a->paths).small;
    a->view.brigadeExpanded = true;
    // M.L. Bonham's u7 72 at full strength: restCap = clamp(round(72 * 1.4), 1, 99) = 99.
    const int cmdr = a->model->state.orgs[size_t(a->bonham)].commanderIdx;
    REQUIRE(cmdr >= 0);
    OrgRecord& o = a->model->set.roster.orgs[size_t(a->bonham)];
    REQUIRE(restCap(a->model->state.leaders[size_t(cmdr)].u7, o.men, o.f14) == 99);
    // The dashes: the value's digit count in '-' at (+0x1d, Org's y + 4).
    const auto dashes = [&](IndexedFramebuffer& f) {
        small.drawTextPreserve(f, kStripX + 0x1d, kStripY + 0x1b + 4, "--", false);
    };
    IndexedFramebuffer below, at;
    painter.paint(a->view, a->derived, below);  // Org 80
    CHECK_FALSE(inkShown(below, dashes));
    o.f6 = 99;
    painter.paint(a->view, a->derived, at);
    CHECK(inkShown(at, dashes));
}

TEST_CASE("corpus: the expanded block with an artillery gun and Qual / Exp deltas", "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const FontAtlas small = loadFonts(a->paths).small;
    // The 12# Napoleon SB (UnitType 1006, Range 8, Power 15) as the brigade's current gun.
    const int nameCol = findColumn(a->weaponTable, "Weapon Name");
    int w = -1;
    for (size_t i = 0; i < a->weapons.size() && w < 0; ++i)
        if (cellStringAt(a->weaponTable, a->weapons[i].tableRow, nameCol, "").rfind("12# Napoleon", 0) == 0) w = int(i);
    REQUIRE(w >= 0);
    REQUIRE(a->weapons[size_t(w)].unitTypeId == 1006);
    a->derived.currentWeapon = w;
    InterludeReport report;
    report.orgDeltas.resize(a->model->set.roster.orgs.size());
    report.leaderDeltas.resize(a->model->state.leaders.size());
    report.orgDeltas[size_t(a->bonham)].f9 = 2;    // Qual, olive
    report.orgDeltas[size_t(a->bonham)].f10 = -3;  // Exp, red
    a->view.deltas = &report;
    a->view.brigadeExpanded = true;
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    using namespace unit_panel_art;
    const int sx = kStripX, sy = kStripY;
    const std::string nick =
        cellStringAt(a->weaponTable, a->weapons[size_t(w)].tableRow, findColumn(a->weaponTable, "Nickname"), "");
    REQUIRE_FALSE(nick.empty());
    // UnitType 1006..1012: the name on the upper line, "R <range>" above "AP <power>".
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { small.drawTextPreserve(f, sx + 0x26, sy + 5, nick); }));
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { drawTextRightAligned(f, small, sx + 0x8d, sy + 5, "R 8"); }));
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { drawTextRightAligned(f, small, sx + 0x8d, sy + 0xe, "AP 15"); }));
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { drawPanelNumber(f, small, sx + 0x51, sy + 0x1b, 2, 2, kOliveDigitStripX); }));
    CHECK(inkShown(fb, [&](IndexedFramebuffer& f) { drawPanelNumber(f, small, sx + 0x7f, sy + 0x1b, -3, 2, kRedDigitStripX); }));
}

TEST_CASE("corpus: the compact strip's type card is UNITTYPE Gfx id clamped to 0..3, not the battle's column",
          "[stage42][corpus]") {
    const auto a = loadBull1OrSkip();
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    const IndexedImage sheet = loadLbm(a->paths.picsDir() / "WEAPPART.LBM");
    // Horse Artillery (1007): Gfx id# 3, "4th dude" 6 (corpus UNITTYPE.TXT). The Armory shows card 3; the
    // battle HUD would show card 6.
    a->model->set.roster.orgs[size_t(a->bonham)].unitTypeId = 1007;
    IndexedFramebuffer fb;
    painter.paint(a->view, a->derived, fb);
    using namespace unit_panel_art;
    const auto showsCard = [&](int card) {
        for (int y = 0; y < 40; ++y)  // above the men count drawn over the card at +0x30
            for (int x = 0; x < kWeapCellW; ++x)
                if (fb.pixel(kStripX + kCardX + x, kStripY + kCardY + y) !=
                    sheet.pixels[size_t(kCardDayY + y) * size_t(sheet.width) + size_t(kCardBaseX[0] + card * kWeapCellW + x)])
                    return false;
        return true;
    };
    CHECK(showsCard(3));
    CHECK_FALSE(showsCard(6));
}

// --- Merge ---------------------------------------------------------------------------------------

TEST_CASE("corpus: paint(view) derives what capture 47's hand values give", "[stage42-merge][corpus]") {
    const auto a = loadBull1OrSkip();
    const ArmoryDerived d = armoryDerive(a->view);
    if (d.currentWeapon < 0) SKIP("needs lane A's rules/armory.cpp (armoryCurrentWeapon is a stub here)");
    CHECK(d.currentWeapon == a->derived.currentWeapon);
    CHECK(d.tradeIn == a->derived.tradeIn);
    CHECK(d.fullSupply == a->derived.fullSupply);
    AppContext ctx;
    const ArmoryPainter painter = loadPainter(ctx, a->paths);
    IndexedFramebuffer derived, byHand;
    painter.paint(a->view, derived);
    painter.paint(a->view, a->derived, byHand);
    CHECK(differingIn(derived, byHand, 0, 0, IndexedFramebuffer::kWidth, IndexedFramebuffer::kHeight) == 0);
}
