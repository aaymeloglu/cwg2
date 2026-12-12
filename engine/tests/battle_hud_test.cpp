// Tests for BattleHud (shell/screens/battle_hud.h, Stage 5 Task 11): the
// at-start battle HUD -- dual unit panels (independent per-side persistence),
// button strip + hover hints, message strip, and the floating minimap window
// (drag, click-recenter, map-proportional unit dots, clamped viewport rect).
// Font/harness pattern follows briefing_screen_test.cpp: a solid-ink
// synthetic sheet carved with the real kMenuFontSpec, and a rectHasInk probe
// (Stage 4's origin-pin pattern) rather than pixel-exact glyph shapes.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/tile_set.h"
#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "gamedata/tileinfo.h"
#include "oracle_fixture_util.h"
#include "platform/framebuffer.h"
#include "rules/combat.h"
#include "rules/fire_estimate.h"
#include "rules/movement.h"
#include "rules/rng.h"
#include "rules_test_util.h"
#include "shell/screens/battle_hud.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::TempDir;
using cwg2::test::differingFromFixture;
using cwg2::test::loadOracleFixture;

namespace {

// SCRNPART.LBM, synthetic: a 640x480 uncompressed PBM marking the exact
// source regions battle_hud.cpp's button-strip composition reads --
// kStripSrcY=418's two content blocks (kTurnGroupSrc x=2..192, kBbGroupSrc
// x=450..640) get their OWN distinct fills so a test can tell WHICH block
// landed in a given destination slot (a single uniform strip fill, the old
// fixture's approach, can't distinguish "swapped" from "not swapped" once
// both groups source from the same row). Row 450 stays a single marker,
// unused by BattleHud::render (see that file's own kStripSrcY citation) --
// kept as a regression tripwire, not read by any assertion below. Every fill
// is distinct from the others, the font's ink index, and every literal color
// battle_hud.cpp itself uses (200/80/135/149/255/126), so a test can tell
// "real content drew here" from "background show-through".
constexpr int kTurnSrcFill = 210;  // row 418, x<200 -- flag/undo/zoom/turn group's own source block
constexpr int kBbSrcFill = 212;    // row 418, x>=440 -- BB1+BB2 group's own source block
constexpr int kRow2Fill = 211;     // row 450, whole row -- unused-by-render marker
constexpr int kBackgroundFill = 50;

// The unit strip's SCRNPART cells (re/notes/unit-panel-strip.md), each its
// own index. Pip cells keep column 0 at index 0 to show the colour key.
constexpr uint8_t kIconFill[2][3] = {{220, 221, 222}, {223, 224, 225}};  // boot, supply, rifleman
// Compact stat-block plates: left SCRNPART (0x91,0x99), right (0,0xd5), 145x60.
constexpr uint8_t kPlateFill[2] = {226, 227};
// Expanded stat-block plates (state 2): left (0x122,0x99), right (0x91,0xd5).
constexpr uint8_t kPlate2Fill[2] = {228, 229};
// Synthetic WEAP_SML.LBM: cell i (128x19 at (128*(i/21), 19*(i%21))) is index
// 60 + i, except column 0 at index 0 to show the colour key.
constexpr uint8_t weapSmlIndex(int cell) { return uint8_t(60 + cell); }
constexpr uint8_t kMeterFrameFill = 230;
constexpr uint8_t kMeterFillByTier[3] = {231, 232, 233};  // low, mid, high
constexpr uint8_t kStrengthEffFill = 234, kStrengthMenFill = 235;
constexpr uint8_t kPipFullFill[2] = {236, 238}, kPipSingleFill[2] = {237, 239};
constexpr uint8_t kTerrainInk = 7;  // the synthetic FONTS.LBM, terrain-data font
// Leader-box plates (portrait row state 2): left (0x8a,0x5f), right (0x159,0x5f), 69x58.
constexpr uint8_t kLeaderPlateFill[2] = {216, 217};
// Compact portrait plates (portrait row state 1): left (0x45,0x5f), right (0x114,0x5f), 69x58.
constexpr uint8_t kPortraitPlateFill[2] = {218, 219};
// Terrain row plates, 75x34 at y 0x111, [side][state - 1]: left (0x4b) / (0x96),
// right (0x12c) / (0x177).
constexpr uint8_t kTerrainPlateFill[2][2] = {{194, 195}, {196, 197}};
// Leader-rating sabres, 18x10 at y 0x5f: full left (0x1f0) / right (0x216), half
// left (0x1de) / right (0x204). Column 0 at index 0 to show the colour key.
constexpr uint8_t kSabreFullFill[2] = {190, 191}, kSabreHalfFill[2] = {192, 193};
// Leader-box pips (FUN_0049bf60), 8x8 at y 0x60, one pair for both panels: big (0x19f), small
// (0x1a7). Column 0 at index 0 to show the colour key.
constexpr uint8_t kLeaderPipBigFill = 198, kLeaderPipSmallFill = 199;

// Synthetic WEAPPART.LBM: every cell's pixels encode its frame. Figurine
// group g (0..5: panel-0 org/health/morale, then panel 1) frame f (0..7) ->
// 100 + 8g + f; type cards panel 0 frame f (0..25) -> 150 + f, panel 1 -> 20 + f.
constexpr uint8_t figurineIndex(int group, int frame) { return uint8_t(100 + 8 * group + frame); }
constexpr uint8_t cardIndex(int panel, int frame) { return uint8_t((panel == 0 ? 150 : 20) + frame); }

void writePbm(const fs::path& path, const std::vector<uint8_t>& body);

void writeWeappart(const fs::path& path) {
    constexpr int w = 640;
    std::vector<uint8_t> body(size_t(w) * 480, 0);
    auto fill = [&](int x0, int y0, uint8_t v) {
        for (int y = y0; y < y0 + 52; ++y)
            for (int x = x0; x < x0 + 20; ++x) body[size_t(y) * w + x] = v;
    };
    for (int g = 0; g < 6; ++g)
        for (int f = 0; f < 8; ++f) fill(g * 80 + (f % 4) * 20, f < 4 ? 0xbb : 0xf0, figurineIndex(g, f));
    for (int p = 0; p < 2; ++p)
        for (int f = 0; f < 26; ++f)
            fill((p == 0 ? 0 : 0x104) + (f % 13) * 20, f < 13 ? 0x139 : 0x16e, cardIndex(p, f));
    writePbm(path, body);
}

void writeWeapSml(const fs::path& path) {
    constexpr int w = 640;
    std::vector<uint8_t> body(size_t(w) * 480, 0);
    for (int i = 0; i < 63; ++i) {
        const int x0 = 128 * (i / 21), y0 = 19 * (i % 21);
        for (int y = y0; y < y0 + 19; ++y)
            for (int x = x0 + 1; x < x0 + 128; ++x) body[size_t(y) * w + x] = weapSmlIndex(i);
    }
    writePbm(path, body);
}

void writeScrnpart(const fs::path& path) {
    constexpr int w = 640, h = 480;
    std::vector<uint8_t> body(size_t(w) * h, uint8_t(kBackgroundFill));
    for (int y = 418; y < 440; ++y) {
        for (int x = 0; x < 200; ++x) body[size_t(y) * w + x] = uint8_t(kTurnSrcFill);
        for (int x = 440; x < w; ++x) body[size_t(y) * w + x] = uint8_t(kBbSrcFill);
    }
    for (int y = 450; y < 472; ++y)
        for (int x = 0; x < w; ++x) body[size_t(y) * w + x] = uint8_t(kRow2Fill);

    auto fill = [&](int x0, int y0, int cw, int ch, uint8_t v) {
        for (int y = y0; y < y0 + ch; ++y)
            for (int x = x0; x < x0 + cw; ++x) body[size_t(y) * w + x] = v;
    };
    const int iconX[2] = {0x228, 0x244};
    for (int p = 0; p < 2; ++p) {
        fill(iconX[p], 0x5f, 28, 18, kIconFill[p][0]);
        fill(iconX[p], 0x71, 28, 17, kIconFill[p][1]);
        fill(iconX[p], 0x82, 28, 17, kIconFill[p][2]);
    }
    fill(0x91, 0x99, 0x91, 0x3c, kPlateFill[0]);
    fill(0, 0xd5, 0x91, 0x3c, kPlateFill[1]);
    fill(0x122, 0x99, 0x91, 0x3c, kPlate2Fill[0]);
    fill(0x91, 0xd5, 0x91, 0x3c, kPlate2Fill[1]);
    const int sabreX[2][2] = {{0x1f0, 0x1de}, {0x216, 0x204}};  // [side] full, half
    for (int p = 0; p < 2; ++p) {
        fill(sabreX[p][0] + 1, 0x5f, 0x11, 10, kSabreFullFill[p]);
        fill(sabreX[p][1] + 1, 0x5f, 0x11, 10, kSabreHalfFill[p]);
        fill(sabreX[p][0], 0x5f, 1, 10, 0);
        fill(sabreX[p][1], 0x5f, 1, 10, 0);
    }
    fill(0x4b, 0x111, 0x4b, 0x22, kTerrainPlateFill[0][0]);
    fill(0x96, 0x111, 0x4b, 0x22, kTerrainPlateFill[0][1]);
    fill(0x12c, 0x111, 0x4b, 0x22, kTerrainPlateFill[1][0]);
    fill(0x177, 0x111, 0x4b, 0x22, kTerrainPlateFill[1][1]);
    fill(0x45, 0x5f, 0x45, 0x3a, kPortraitPlateFill[0]);
    fill(0x114, 0x5f, 0x45, 0x3a, kPortraitPlateFill[1]);
    fill(0x8a, 0x5f, 0x45, 0x3a, kLeaderPlateFill[0]);
    fill(0x159, 0x5f, 0x45, 0x3a, kLeaderPlateFill[1]);
    fill(0x19f + 1, 0x60, 7, 8, kLeaderPipBigFill);
    fill(0x1a7 + 1, 0x60, 7, 8, kLeaderPipSmallFill);
    fill(0x19f, 0x60, 1, 8, 0);
    fill(0x1a7, 0x60, 1, 8, 0);
    fill(0x260, 0x5f, 3, 52, kMeterFrameFill);
    for (int t = 0; t < 3; ++t) fill(0x266 + 3 * t, 0x5f, 3, 1, kMeterFillByTier[t]);
    fill(0x270, 0x5f, 4, 1, kStrengthEffFill);
    fill(0x274, 0x5f, 4, 1, kStrengthMenFill);
    const int pipFullX[2] = {0x266, 0x273}, pipSingleX[2] = {0x26b, 0x278};
    for (int p = 0; p < 2; ++p) {
        fill(pipFullX[p] + 1, 0x60, 4, 12, kPipFullFill[p]);
        fill(pipSingleX[p] + 1, 0x60, 4, 12, kPipSingleFill[p]);
        fill(pipFullX[p], 0x60, 1, 12, 0);
        fill(pipSingleX[p], 0x60, 1, 12, 0);
    }
    writePbm(path, body);
}

void writePbm(const fs::path& path, const std::vector<uint8_t>& body) {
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

struct Harness {
    TempDir dir{"battle_hud"};
    AppContext ctx{};

    Harness() {
        fs::create_directories(dir / "PICS");
        writeScrnpart(dir / "PICS" / "SCRNPART.LBM");
        writeWeappart(dir / "PICS" / "WEAPPART.LBM");
        writeWeapSml(dir / "PICS" / "WEAP_SML.LBM");
        // The terrain-data font (kTerrainDataFontSpec) carved from a solid
        // kTerrainInk sheet, so every glyph cell inks.
        ctx.terrainDataFont = std::make_unique<FontAtlas>(FontAtlas::carve(terrainInkSheet(), kTerrainDataFontSpec));
        ctx.paths = GameDataPaths{dir.path()};
        // briefing_screen_test.cpp's fontSheet(): a 640px-wide solid-ink
        // sheet (font_atlas.cpp's row-stride assumption), carved with the
        // real kMenuFontSpec (row 0, 10x8 cells) -- reused for BOTH
        // ctx.menuFont (minimap title) and ctx.smallFont (panel/message
        // text, what battle_hud.cpp actually draws with) so every glyph
        // paints the same deterministic ink index (1).
        ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
        ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet(), kMenuFontSpec));
    }

    // Also holds the panel digit strips at y 0x19: 6x8 cell d (0..9) solid,
    // index digitIndex(d) for the black strip at x 0, oliveIndex(d) at 0x92 and
    // redIndex(d) at 0xdb; each blank cell 10 at index 0.
    static IndexedImage terrainInkSheet() {
        IndexedImage img;
        img.width = 640;
        img.height = 480;
        img.pixels.assign(size_t(img.width) * img.height, kTerrainInk);
        return img;
    }
    static IndexedImage fontSheet() {
        IndexedImage img;
        img.width = 640;
        img.height = 40;
        img.pixels.assign(size_t(img.width) * img.height, 1);  // solid ink, index 1
        const struct { int x; uint8_t (*index)(int); } strips[3] = {{0, digitIndex}, {0x92, oliveIndex}, {0xdb, redIndex}};
        for (const auto& st : strips)
            for (int y = 0x19; y < 0x19 + 8; ++y)
                for (int x = 0; x < 66; ++x)
                    img.pixels[size_t(y) * 640 + size_t(st.x + x)] = x < 60 ? st.index(x / 6) : 0;
        for (auto& c : img.palette) c = Color{200, 200, 200};
        return img;
    }
    static constexpr uint8_t digitIndex(int d) { return uint8_t(240 + d); }
    static constexpr uint8_t oliveIndex(int d) { return uint8_t(10 + d); }
    static constexpr uint8_t redIndex(int d) { return uint8_t(180 + d); }
};

constexpr uint8_t kFontInk = 1;
constexpr uint8_t kInkGold = 126;  // battle_hud.cpp's own literal (Task 13 re-pin)
constexpr uint8_t kRedDot = 135;
constexpr uint8_t kBlueDot = 149;

bool rectHasIndex(const IndexedFramebuffer& fb, int x0, int y0, int w, int h, uint8_t index) {
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x)
            if (fb.pixel(x, y) == index) return true;
    return false;
}

// Unit strip geometry (re/notes/unit-panel-strip.md): offsets are relative to
// the stat sub-rect, abs {77,368} (left) / {410,368} (right).
constexpr int kStatX[2] = {77, 410};
constexpr int kStatY = 368;

// Renders unit 0 of `m` in panel `side` and returns the framebuffer.
IndexedFramebuffer renderPanel(Harness& h, BattleHud& hud, const BattleModel& m, int side) {
    hud.noteSelection(side, 0);
    IndexedFramebuffer fb;
    Camera cam(10, 10);
    hud.render(h.ctx, fb, m, cam);
    return fb;
}

// Rows stamped by a vertical bar in column x, counted up from baseY while
// the pixel matches one of `fills`.
int barRows(const IndexedFramebuffer& fb, int x, int baseY, std::initializer_list<uint8_t> fills) {
    int rows = 0;
    while (std::find(fills.begin(), fills.end(), fb.pixel(x, baseY - rows)) != fills.end()) ++rows;
    return rows;
}

SpreadTable idOnlyTable() {
    SpreadTable t;
    t.header = {"ID"};
    return t;
}

ScenarioSet makeSet(const std::vector<UnitRecord>& units, const std::vector<LeaderRecord>& leaders,
                    const std::vector<OrgRecord>& orgs, int mapCols = 10, int mapRows = 10) {
    ScenarioSet set;
    set.info.fullName = "Test Battle";
    set.map.info.xsize = mapCols;
    set.map.info.ysize = mapRows;
    set.map.hexes.assign(size_t(mapCols) * size_t(mapRows), MapHex{});
    set.roster = resolveRoster(units, leaders, orgs, idOnlyTable(), idOnlyTable());
    set.placement = buildPlacement(set.roster.units);
    set.labels = buildMapLabels({});
    return set;
}

BattleModel makeModel(int side, const std::vector<UnitRecord>& units,
                      const std::vector<LeaderRecord>& leaders = {},
                      const std::vector<OrgRecord>& orgs = {}, int mapCols = 10, int mapRows = 10) {
    BattleModel m(makeSet(units, leaders, orgs, mapCols, mapRows));
    m.playerSide = side;
    return m;
}

// Every unit makeUnit() below builds is placed at battle start (arrivalTurn
// 0, a real hexId) -- buildBattleState's three-way split therefore keeps
// state.units in the exact same order as roster.units for every fixture in
// this file, so a literal like hud.noteSelection(0, 0) means the same unit
// whether read as a roster index (pre-Task 6) or a state.units index (Task
// 6). This helper builds a BattleUnit directly for the effectiveStrength
// tests below, which exercise the formula in isolation (no ScenarioSet/
// BattleModel needed).
// `men` defaults to `origMen` (a fresh/full-strength synthetic unit, men ==
// origMen -- the same shape every BULL1 corpus pair has at turn 1) unless a
// test passes its own (a unit that has taken casualties). Stage 6 Task 11
// Step 3b: effectiveStrength() reads `men` (current strength), not
// `origMen` -- see battle_hud.h's own citation -- so tests that want a
// FRESH unit's badge to equal `origMen` (most of this file's fixtures) get
// that for free from the default; tests that want to exercise the
// men-vs-origMen distinction pass `men` explicitly.
BattleUnit makeBattleUnit(int stat7, int stat8, int origMen, int men = -1) {
    BattleUnit u;
    u.stat7 = stat7;
    u.stat8 = stat8;
    u.origMen = origMen;
    u.men = (men < 0) ? origMen : men;
    return u;
}

// Seeds both `men` and `origMen` from the same `men` argument -- this
// file's other (non-strength) fixtures don't care which field
// effectiveStrength() reads, so keeping them equal sidesteps the question
// for every consumer except the dedicated strength tests above/below.
UnitRecord makeUnit(int id, int side, int leaderId, int orgNodeId, int hexId, int movePoints, int men) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.leaderId = leaderId;
    u.orgNodeId = orgNodeId;
    u.hexId = hexId;
    u.arrivalTurn = 0;
    u.movePoints = movePoints;
    u.men = men;
    u.origMen = men;
    return u;
}

}  // namespace

TEST_CASE("bottomBarRect/panelRect are the code-exact ui_RegisterUiWindows rects", "[battle_hud]") {
    // Unit1WindowClass: x=0,y=DAT_005f4de8+0x16d,w=0x140,h=0x4a (DAT_005f4de8
    // treated as 0 -- see battle_hud.cpp's citation).
    CHECK(BattleHud::panelRect(0).x == 0);
    CHECK(BattleHud::panelRect(0).y == 365);
    CHECK(BattleHud::panelRect(0).w == 320);
    CHECK(BattleHud::panelRect(0).h == 74);
    // Unit2WindowClass: x=0x140=320, same y/w/h.
    CHECK(BattleHud::panelRect(1).x == 320);
    CHECK(BattleHud::panelRect(1).y == 365);
    CHECK(BattleHud::bottomBarRect().x == 0);
    CHECK(BattleHud::bottomBarRect().y == 365);
    CHECK(BattleHud::bottomBarRect().w == 640);
}

TEST_CASE("buttonHint returns battlefield.md's verbatim table; the flag (index 5) has none",
         "[battle_hud]") {
    CHECK(std::string(BattleHud::buttonHint(0)) == "Dig-in and Resupply this unit");
    CHECK(std::string(BattleHud::buttonHint(1)) == "Rest and Resupply this unit");
    CHECK(std::string(BattleHud::buttonHint(2)) == "Change Formations");
    CHECK(std::string(BattleHud::buttonHint(3)) == "Go to the Command Tent");
    CHECK(std::string(BattleHud::buttonHint(4)) == "Toggle the Menu Bar");
    CHECK(BattleHud::buttonHint(5) == nullptr);
    CHECK(std::string(BattleHud::buttonHint(6)) == "Undo");
    CHECK(std::string(BattleHud::buttonHint(7)) == "Zoom");
    CHECK(std::string(BattleHud::buttonHint(8)) == "End This Turn");
}

TEST_CASE("buttonRect hit-test rects mirror per side, matching the visual composition",
         "[battle_hud]") {
    // battlefield.md's Union-reorder pin: TurnDisplay -> x=3,w=191; ButtonBar1
    // -> x=450,w=111; ButtonBar2 -> x=561,w=80 (shard-exact totals; this
    // port's own per-button sub-split is a documented judgment call, see
    // battle_hud.cpp's kBB1Union/kTurnUnion citation). `index`'s own meaning
    // (which physical button) must NOT change with side -- only where it is.
    for (int i = 0; i < BattleHud::kButtonCount; ++i) {
        CAPTURE(i);
        const Rect confed = BattleHud::buttonRect(i, 0);
        const Rect unionR = BattleHud::buttonRect(i, 1);
        CHECK(confed.x != unionR.x);   // every button actually moves
        CHECK(confed.y == unionR.y);   // same row, both sides (flush-bottom strip)
        CHECK(confed.w == unionR.w);   // same physical button, same width
    }
    // Confederate: BB1/BB2 on the LEFT (x<194), TurnDisplay on the RIGHT.
    for (int i = 0; i < 5; ++i) CHECK(BattleHud::buttonRect(i, 0).x < 194);
    for (int i = 5; i < 9; ++i) CHECK(BattleHud::buttonRect(i, 0).x >= 450);
    // Union: the whole arrangement mirrors -- TurnDisplay on the LEFT,
    // BB1/BB2 on the RIGHT.
    for (int i = 5; i < 9; ++i) CHECK(BattleHud::buttonRect(i, 1).x < 194);
    for (int i = 0; i < 5; ++i) CHECK(BattleHud::buttonRect(i, 1).x >= 450);

    // Shard-exact totals (the group's own start x and OWN width, not the
    // per-button sub-split): TurnDisplay x=3,w=191 for Union; ButtonBar1
    // x=450,w=111 for Union.
    CHECK(BattleHud::buttonRect(5, 1).x == 3);
    CHECK(BattleHud::buttonRect(0, 1).x == 450);
}

TEST_CASE("hover hit-testing moves with the button strip's own side", "[battle_hud]") {
    // Task 13 live-session round 2: hover hints must follow the SAME
    // relocation the visual strip does -- a stale hit-test rect (e.g. left
    // over from Confederate's layout while rendering Union's) would show the
    // wrong button's hint or none at all.
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);

    hud.setCurrentSide(1);  // Union
    const Rect bb0Union = BattleHud::buttonRect(0, 1);  // now on the RIGHT
    hud.handleEvent(UiEvent::mouseMove(bb0Union.x + 2, bb0Union.y + 2), cam);
    CHECK(hud.messageText() == "Dig-in and Resupply this unit");

    // The SAME screen point that hosted button 0 under Confederate's layout
    // (x<194) hosts the "turn" button (index 8) under Union's -- hovering it
    // must report button 8's hint, not button 0's (which is why hover
    // hit-testing has to be side-aware, not just the visual blit).
    const Rect turnUnion = BattleHud::buttonRect(8, 1);
    hud.handleEvent(UiEvent::mouseMove(turnUnion.x + 2, turnUnion.y + 2), cam);
    CHECK(hud.messageText() == "End This Turn");
}

TEST_CASE("render composes the button strip MIRRORED per side: BB left/Turn right for Confederate, "
         "Turn left/BB right for Union",
         "[battle_hud]") {
    // Task 13 live-session round 2 (capture-proven both sides: 23/27-*.png
    // Confederate, 24-*.png Union; battle_hud.cpp's own citation on
    // kTurnGroupSrc/kBbGroupSrc). This fixture marks the two SOURCE content
    // blocks with distinct fills specifically so a test can tell which one
    // landed in which destination slot after the side-dependent swap (a
    // single uniform strip fill can't distinguish "swapped" from "not").
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);

    // Confederate (side 0): BB content -> LEFT slot (buttonRect(0,0), a BB1
    // button); Turn content -> RIGHT slot (buttonRect(5,0), the flag).
    hud.setCurrentSide(0);
    BattleModel confed = makeModel(/*side=*/0, {});
    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, confed, cam);
    const Rect bbSlotConfed = BattleHud::buttonRect(0, 0);
    const Rect turnSlotConfed = BattleHud::buttonRect(5, 0);
    CHECK(fb.pixel(bbSlotConfed.x + 2, bbSlotConfed.y + 2) == kBbSrcFill);
    CHECK(fb.pixel(turnSlotConfed.x + 2, turnSlotConfed.y + 2) == kTurnSrcFill);

    // Union (side 1): the whole arrangement mirrors -- Turn content -> LEFT
    // slot, BB content -> RIGHT slot. This is the case a pre-round-2 build
    // (unconditional single-row blit) got backwards for Confederate above.
    hud.setCurrentSide(1);
    BattleModel unionM = makeModel(/*side=*/1, {});
    IndexedFramebuffer fb2;
    hud.render(h.ctx, fb2, unionM, cam);
    const Rect turnSlotUnion = BattleHud::buttonRect(5, 1);
    const Rect bbSlotUnion = BattleHud::buttonRect(0, 1);
    CHECK(fb2.pixel(turnSlotUnion.x + 2, turnSlotUnion.y + 2) == kTurnSrcFill);
    CHECK(fb2.pixel(bbSlotUnion.x + 2, bbSlotUnion.y + 2) == kBbSrcFill);
}

TEST_CASE("TurnDisplay uses the current army and TURNTIME flag (#158)", "[corpus][battle_hud]") {
    const auto root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("missing data");
    Harness h;
    h.ctx.paths = GameDataPaths{root};
    const auto sheet = loadLbm(h.ctx.paths.picsDir() / "SCRNPART.LBM");
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);
    constexpr int turns[] = {2, 3, 27, 28};
    for (int cell = 0; cell < 8; ++cell) {
        const int side = cell / 4, origin = side ? 3 : 451;
        CAPTURE(cell);
        hud.setCurrentSide(side);
        IndexedFramebuffer fb;
        auto model = makeModel(side, {});
        model.set.info.firstTurn.hour = 0;
        model.state.turn = turns[cell % 4];
        hud.render(h.ctx, fb, model, cam);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 28; ++x) {
                const auto pixel = sheet.pixels[size_t((213 + y) * sheet.width + 290 + cell * 28 + x)];
                if (pixel) CHECK(fb.pixel(origin + 3 + x, 458 + y) == pixel);
            }
        const Rect end = BattleHud::buttonRect(8, side);
        CHECK(end.x == origin + 0x8f);
        CHECK(end.contains(origin + 0xb2, 472));
        CHECK_FALSE(end.contains(origin + 0xb3, 472));
        CHECK_FALSE(end.contains(origin + 0x8f, 473));
        CHECK(fb.pixel(origin + 184, 458) == sheet.pixels[size_t(52 * sheet.width + origin + 184)]);
    }
}

// #255: 00485090 draws the pressed MOUSE01 cut (00453f70's table) over the button for 60 ms. The strip's
// resting art is the normal cut (re/export/stage50-evidence/hud_cut_match.py), so the pressed cut sits at
// the normal cut's offset. Each case checks both: the unpressed frame shows the normal cut there, the
// pressed frame the pressed cut, keyed on colour 0, on both sides of the mirror.
TEST_CASE("corpus #255 [RE 00485090, 00453f70]: a pressed strip button shows its MOUSE01 pressed cut over "
          "its normal cut",
          "[corpus][battle_hud]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    Harness h;
    h.ctx.paths = GameDataPaths{root};
    const IndexedImage mouse = loadLbm(h.ctx.paths.picsDir() / "MOUSE01.LBM");
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    hud.setUndoEnabled(true);
    Camera cam(10, 10);
    struct Case {
        int button;
        bool classTwo;
        int pressedX, pressedY, normalX, normalY, w;
        bool turnGroup;
        int dx;
    };
    constexpr bool kBB = false, kTurn = true;
    const Case cases[] = {
        {BattleHud::kDigInButtonIndex, false, 0x61, 0x52, 0x61, 0x3d, 0x24, kBB, 2},
        {BattleHud::kDigInButtonIndex, true, 0xed, 0x11b, 0x111, 0x11b, 0x22, kBB, 2},
        {BattleHud::kRestButtonIndex, false, 0x85, 0x52, 0x85, 0x3d, 0x24, kBB, 39},
        {BattleHud::kFormationButtonIndex, false, 0xa9, 0x52, 0xa9, 0x3d, 0x24, kBB, 76},
        {BattleHud::kTentButtonIndex, false, 0xcd, 0x52, 0xcd, 0x3d, 0x24, kBB, 113},
        {BattleHud::kMenuButtonIndex, false, 0xf1, 0x52, 0xf1, 0x3d, 0x24, kBB, 150},
        {BattleHud::kUndoButtonIndex, false, 0xeb, 0x101, 0xeb, 0xec, 0x22, kTurn, 36},
        {BattleHud::kZoomButtonIndex, false, 0x10f, 0x101, 0x10f, 0xec, 0x22, kTurn, 73},
        {BattleHud::kEndTurnButtonIndex, false, 0x115, 0x52, 0x115, 0x3d, 0x24, kTurn, 143},
    };
    constexpr int kCutH = 0x13, kStripY = 458, kBlockW = 190;
    for (int side = 0; side < 2; ++side) {
        hud.setCurrentSide(side);
        const BattleModel m = makeModel(side, {});
        for (const Case& c : cases) {
            CAPTURE(side, c.button, c.classTwo);
            // The strip's two blocks swap with the side: BB left for side 0, the turn group left for side 1.
            const int slotX = c.turnGroup ? (side == 1 ? 3 : 451) : (side == 1 ? 450 : 3);
            const int x0 = slotX + c.dx;
            // A press follows a passed pre-check, so ButtonBar1 rests on its normal cuts (#274).
            hud.setButtonBar1Art(BattleHud::ButtonBar1Art{c.classTwo, true, true, true});
            hud.setPressedButton(std::nullopt);
            IndexedFramebuffer resting;
            hud.render(h.ctx, resting, m, cam);
            hud.setPressedButton(c.button, c.classTwo);
            IndexedFramebuffer pressed;
            hud.render(h.ctx, pressed, m, cam);
            // The cut lies on the button it belongs to.
            const Rect r = BattleHud::buttonRect(c.button, side);
            CHECK(x0 < r.x + r.w);
            CHECK(x0 + c.w > r.x);
            int restingDiffs = 0, pressedDiffs = 0, inked = 0;
            for (int y = 0; y < kCutH; ++y)
                for (int x = 0; x < c.w && c.dx + x < kBlockW; ++x) {
                    const uint8_t want = mouse.pixels[size_t(c.pressedY + y) * size_t(mouse.width) + size_t(c.pressedX + x)];
                    const uint8_t rest = mouse.pixels[size_t(c.normalY + y) * size_t(mouse.width) + size_t(c.normalX + x)];
                    if (rest != 0 && resting.pixel(x0 + x, kStripY + y) != rest) ++restingDiffs;
                    if (want == 0) continue;
                    ++inked;
                    if (pressed.pixel(x0 + x, kStripY + y) != want) ++pressedDiffs;
                }
            CHECK(inked > 0);
            CHECK(pressedDiffs == 0);
            // Formation's resting cut loses its last two columns to ButtonBar2's wood (0048a110 repaints after).
            CHECK(restingDiffs <= (c.button == BattleHud::kFormationButtonIndex ? 2 * 0x13 : 0));
        }
    }
}

namespace {
// One MOUSE01 cut against the frame at (x0, y0): the pixels that differ.
int cutDiffs(const IndexedImage& mouse, const IndexedFramebuffer& fb, int srcX, int srcY, int w, int x0, int y0) {
    int diffs = 0;
    for (int y = 0; y < 0x13; ++y)
        for (int x = 0; x < w; ++x)
            if (fb.pixel(x0 + x, y0 + y) != mouse.pixels[size_t(srcY + y) * size_t(mouse.width) + size_t(srcX + x)])
                ++diffs;
    return diffs;
}
}  // namespace

TEST_CASE("#274 [RE 004c4bb0, 00453f70]: Undo shows its disabled cut 5812e2 with nothing to undo and the strip's "
          "normal cut 583008 otherwise, on both sides",
          "[corpus][battle_hud][stage56]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    Harness h;
    h.ctx.paths = GameDataPaths{root};
    const IndexedImage mouse = loadLbm(h.ctx.paths.picsDir() / "MOUSE01.LBM");
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);
    constexpr int kStripY = 458, kUndoDx = 36;
    for (int side = 0; side < 2; ++side) {
        CAPTURE(side);
        hud.setCurrentSide(side);
        const BattleModel m = makeModel(side, {});
        const int x0 = (side == 1 ? 3 : 451) + kUndoDx;  // the turn group's block
        hud.setUndoEnabled(false);
        IndexedFramebuffer off;
        hud.render(h.ctx, off, m, cam);
        CHECK(cutDiffs(mouse, off, 200, 0xec, 0x22, x0, kStripY) == 0);
        hud.setUndoEnabled(true);
        IndexedFramebuffer on;
        hud.render(h.ctx, on, m, cam);
        CHECK(cutDiffs(mouse, on, 0xeb, 0xec, 0x22, x0, kStripY) == 0);
        CHECK(cutDiffs(mouse, on, 200, 0xec, 0x22, x0, kStripY) > 0);
    }
}

TEST_CASE("#274 [RE 004bad20 4bb2fc..4bb4d5, 0048a110, 00453f70, 004554b0]: ButtonBar1 shows bare wood with no "
          "unit selected, and each button's normal or disabled cut for the selected unit, the Engineer's for Dig In; "
          "ButtonBar2 repaints after it",
          "[corpus][battle_hud][stage56]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    Harness h;
    h.ctx.paths = GameDataPaths{root};
    const IndexedImage mouse = loadLbm(h.ctx.paths.picsDir() / "MOUSE01.LBM");
    const IndexedImage scrnpart = loadLbm(h.ctx.paths.picsDir() / "SCRNPART.LBM");
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);
    constexpr int kStripY = 458, kWindowY = kStripY - 2, kWindowH = 0x17;
    struct Cut {
        int x, y, w;
    };
    // [button][enabled], and the Engineer's Dig In.
    constexpr Cut kCuts[3][2] = {{{0x11, 0xcd, 0x22}, {0x61, 0x3d, 0x24}},
                                 {{0x35, 0xcd, 0x22}, {0x85, 0x3d, 0x24}},
                                 {{0x59, 0xcd, 0x22}, {0xa9, 0x3d, 0x24}}};
    constexpr Cut kEngineer[2] = {{0xc9, 0x11b, 0x22}, {0x111, 0x11b, 0x22}};
    constexpr int kDx[3] = {2, 39, 76};
    constexpr int kBb2Dx = 110;  // ButtonBar2's window, where ButtonBar1's 0x6f ends on side 0
    for (int side = 0; side < 2; ++side) {
        CAPTURE(side);
        hud.setCurrentSide(side);
        const BattleModel m = makeModel(side, {});
        const int slotX = side == 1 ? 450 : 3;  // the ButtonBar block
        // The windows' wood: ButtonBar1 SCRNPART (3, 0x32) on side 0's half, (0x1c3, 0x32) on side 1's, from one
        // column left of the block; ButtonBar2 (0x72, 0x32) / (0x236, 0x32) from block column 110; both from two
        // rows above the strip. ButtonBar2 paints second.
        const int bb1X = side == 1 ? 0x1c3 : 3, bb2X = side == 1 ? 0x236 : 0x72;
        const auto woodAt = [&](int x, int y) {
            const bool bb2 = x >= slotX + kBb2Dx;
            const int sx = bb2 ? bb2X + x - (slotX + kBb2Dx) : bb1X + x - (slotX - 1);
            return scrnpart.pixels[size_t(0x32 + y - kWindowY) * size_t(scrnpart.width) + size_t(sx)];
        };
        const auto checkBb2 = [&](const IndexedFramebuffer& fb) {
            CHECK(cutDiffs(mouse, fb, 0xcd, 0x3d, 0x24, slotX + 113, kStripY) == 0);  // Tent 58373e
            CHECK(cutDiffs(mouse, fb, 0xf1, 0x3d, 0x24, slotX + 150, kStripY) == 0);  // Menu 5811f0
            int woodDiffs = 0;
            for (int y = kWindowY; y < kWindowY + kWindowH; ++y)
                for (const int dx : {0, 1, 2, 39}) woodDiffs += fb.pixel(slotX + kBb2Dx + dx, y) != woodAt(slotX + kBb2Dx + dx, y);
            CHECK(woodDiffs == 0);
        };

        hud.setButtonBar1Art(std::nullopt);
        IndexedFramebuffer bare;
        hud.render(h.ctx, bare, m, cam);
        int woodDiffs = 0;
        for (int y = kWindowY; y < kWindowY + kWindowH; ++y)
            for (int x = slotX - 1; x < slotX + kBb2Dx; ++x) woodDiffs += bare.pixel(x, y) != woodAt(x, y);
        CHECK(woodDiffs == 0);
        checkBb2(bare);

        for (int mask = 0; mask < 8; ++mask)
            for (const bool engineer : {false, true}) {
                const bool on[3] = {(mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0};
                CAPTURE(mask, engineer);
                hud.setButtonBar1Art(BattleHud::ButtonBar1Art{engineer, on[0], on[1], on[2]});
                IndexedFramebuffer fb;
                hud.render(h.ctx, fb, m, cam);
                for (int b = 0; b < 3; ++b) {
                    CAPTURE(b);
                    const Cut c = b == 0 && engineer ? kEngineer[on[0]] : kCuts[b][on[b]];
                    const int x0 = slotX + kDx[b];
                    CHECK(cutDiffs(mouse, fb, c.x, c.y, std::min(c.w, kBb2Dx - kDx[b]), x0, kStripY) == 0);
                    // A 34-column cut leaves wood in the two columns a 36-column one covers: ButtonBar1's, or for
                    // Formation ButtonBar2's.
                    if (c.w == 0x22)
                        for (int x = x0 + 0x22; x < x0 + 0x24; ++x)
                            for (int y = kStripY; y < kStripY + 0x13; ++y) CHECK(fb.pixel(x, y) == woodAt(x, y));
                }
                // Formation's 36-column normal cut runs two columns into ButtonBar2's window, whose wood covers them.
                if (on[2])
                    for (int y = kStripY; y < kStripY + 0x13; ++y)
                        CHECK(fb.pixel(slotX + kBb2Dx, y) == woodAt(slotX + kBb2Dx, y));
                checkBb2(fb);
            }
    }
}

TEST_CASE("render fills the WHOLE bar height with real art -- strip flush with the screen bottom",
         "[battle_hud]") {
    // Live-session finding #1 (round 1) + #2 (round 2 re-derivation, capture-
    // proven: the strip's bottom edge touches y=479, not y=459) + the panel-
    // body wood-art fix: the panel windows (74px), the gap between them and
    // the (now screen-flush) strip, and the strip itself must ALL be real
    // art, never the sentinel below.
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);
    hud.setCurrentSide(0);
    BattleModel m = makeModel(0, {});

    IndexedFramebuffer fb;
    fb.clear(/*sentinel=*/99);  // distinct from every fill this test checks for
    hud.render(h.ctx, fb, m, cam);

    // Panel area (y=365..439): real background art, not a flat color.
    CHECK(fb.pixel(50, 370) == kBackgroundFill);
    // The gap between the panels and the strip (y=439..458, re-derived this
    // round): still background art, not the sentinel and not strip content.
    CHECK(fb.pixel(50, 445) == kBackgroundFill);
    // The strip itself, flush with the screen bottom (y=458..480) -- x=50
    // lands in Confederate's LEFT slot, which carries the BB content block.
    CHECK(fb.pixel(50, 470) == kBbSrcFill);
    CHECK(fb.pixel(50, 479) == kBbSrcFill);  // the strip's own bottom row

    // Full-bar coverage: every row of bottomBarRect() has SOME known fill,
    // never the sentinel.
    for (int y = 365; y < 480; y += 5) {
        const uint8_t px = fb.pixel(50, y);
        CHECK((px == kBackgroundFill || px == kBbSrcFill || px == kTurnSrcFill));
    }
}

TEST_CASE("left panel shows leader name and org name as two independent text draws", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);

    UnitRecord u = makeUnit(/*id=*/1, /*side=*/0, /*leaderId=*/1, /*orgNodeId=*/1, /*hexId=*/0,
                            /*movePoints=*/18, /*men=*/31);
    LeaderRecord ldr;
    ldr.id = 1;
    ldr.name = "Beauregard";
    OrgRecord org;
    org.id = 1;
    org.name = "Potomac Army";
    BattleModel m = makeModel(0, {u}, {ldr}, {org});
    hud.noteSelection(0, 0);

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);

    // Leader name / org name origins, CODE-EXACT (FUN_0049aa30, see
    // battle_hud.cpp's kLeaderNameX/kOrgNameX citation): left panel's
    // (7,63)/(113,63) offset by panelRect(0)'s {0,365} -> (7,428)/(113,428).
    CHECK(rectHasIndex(fb, 7, 428, 20, 8, kFontInk));
    CHECK(rectHasIndex(fb, 113, 428, 20, 8, kFontInk));
    // The OLD (wrong) reading treated {228,38,74,25} as one concatenated
    // nameOrg rect -- that id (0x35b) is actually the mode/orders icon slot,
    // which this port leaves frame-only (kInkGold border, no text ink).
    CHECK_FALSE(rectHasIndex(fb, 228, 403, 74, 25, kFontInk));
    // Right panel has no selection yet -- its name/org origins ((20,63)/
    // (126,63) offset by panelRect(1)'s {320,365}) must stay untouched.
    CHECK_FALSE(rectHasIndex(fb, 340, 428, 20, 8, kFontInk));
    CHECK_FALSE(rectHasIndex(fb, 446, 428, 20, 8, kFontInk));
}

TEST_CASE("panel numbers use the FONTS.LBM digit strip, right-aligned in 3/3/4-cell fields",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, /*movePoints=*/18, /*men=*/31);
    BattleModel m = makeModel(0, {u});
    m.state.units[0].stat7 = m.state.units[0].stat8 = 100;  // strength == men == 31
    const IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    const int sx = kStatX[0], sy = kStatY;
    using D = Harness;

    // MP "18" at (+0,+7), width 3: one blank cell, then '1', '8'.
    CHECK(fb.pixel(sx + 3, sy + 7) == kIconFill[0][0]);  // blank cell is transparent
    CHECK(fb.pixel(sx + 6, sy + 7) == D::digitIndex(1));
    CHECK(fb.pixel(sx + 12, sy + 7) == D::digitIndex(8));
    CHECK(fb.pixel(sx + 17, sy + 14) == D::digitIndex(8));
    // Strength "31" at (+0x73,+0x30), width 4: two blank cells, then '3', '1'.
    CHECK(fb.pixel(sx + 0x73 + 12, sy + 0x30) == D::digitIndex(3));
    CHECK(fb.pixel(sx + 0x73 + 18, sy + 0x30) == D::digitIndex(1));
    CHECK_FALSE(rectHasIndex(fb, sx + 0x73, sy + 0x30, 12, 8, D::digitIndex(3)));
    // No gold strength frame.
    CHECK_FALSE(rectHasIndex(fb, sx + 0x70, sy, 0x21, 60, kInkGold));
}

TEST_CASE("MP is hidden at 20000 and up", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    auto mpInk = [&](int mp) {
        m.state.units[0].mp = mp;
        const IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
        for (int d = 0; d < 10; ++d)
            if (rectHasIndex(fb, kStatX[0], kStatY + 7, 30, 8, Harness::digitIndex(d))) return true;
        return false;
    };
    CHECK(mpInk(19999));
    CHECK_FALSE(mpInk(20000));
}

TEST_CASE("right panel fills independently when a Union unit is selected; left panel persists",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);

    UnitRecord confed = makeUnit(1, 0, 1, 1, 0, 18, 31);
    UnitRecord unionU = makeUnit(2, 1, 2, 2, 505, 13, 781);
    LeaderRecord l1;
    l1.id = 1;
    l1.name = "Beauregard";
    LeaderRecord l2;
    l2.id = 2;
    l2.name = "Evans";
    OrgRecord o1;
    o1.id = 1;
    o1.name = "PotomacArmy";
    OrgRecord o2;
    o2.id = 2;
    o2.name = "EvansBrigade";
    BattleModel m = makeModel(0, {confed, unionU}, {l1, l2}, {o1, o2});

    hud.noteSelection(0, 0);
    hud.noteSelection(1, 1);
    CHECK(hud.lastSelected(0) == 0);
    CHECK(hud.lastSelected(1) == 1);

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);
    // Leader-name origins: left (7,428) offset by panelRect(0); right
    // (320+20,428) offset by panelRect(1) -- both CODE-EXACT, see the
    // previous test's citation.
    CHECK(rectHasIndex(fb, 7, 428, 20, 8, kFontInk));    // left, still filled
    CHECK(rectHasIndex(fb, 340, 428, 20, 8, kFontInk));  // right, now filled too
}

TEST_CASE("message strip renders the hovered button's hint", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);
    BattleModel m = makeModel(0, {});

    CHECK(hud.messageText().empty());  // no hover yet
    const Rect bb0 = BattleHud::buttonRect(0);  // default side 0 (Confederate)
    hud.handleEvent(UiEvent::mouseMove(bb0.x + 2, bb0.y + 2), cam);
    CHECK(hud.messageText() == "Dig-in and Resupply this unit");

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);
    // Task 13 re-pin (live-session finding #4): the message strip is drawn
    // with ctx.menuFont's own baked preserve ink (solid gold in the real
    // FONTS.LBM -- see battle_hud.cpp's font-routing citation on render()),
    // not an explicit kInkGold color-override draw; the harness carves
    // menuFont/smallFont from the same solid-ink sheet, so kFontInk is what
    // shows up either way.
    const Rect msg = BattleHud::messageRect();
    CHECK(rectHasIndex(fb, msg.x, msg.y, msg.w, msg.h, kFontInk));
}

TEST_CASE("hovering the flag plate (index 5) shows no hint", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    hud.handleEvent(UiEvent::mouseMove(BattleHud::buttonRect(5).x + 1, BattleHud::buttonRect(5).y + 1),
                    cam);
    CHECK(hud.messageText().empty());
}

TEST_CASE("Task 12: setMapHint feeds messageText only when no button is hovered", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);

    hud.setMapHint("LC - Move selected unit to this location");
    CHECK(hud.messageText() == "LC - Move selected unit to this location");

    // A hovered button's own hint wins over the map hint (Task 12's brief:
    // "HUD chrome wins where they'd overlap").
    const Rect bb0 = BattleHud::buttonRect(0);  // default side 0 (Confederate)
    hud.handleEvent(UiEvent::mouseMove(bb0.x + 2, bb0.y + 2), cam);
    CHECK(hud.messageText() == "Dig-in and Resupply this unit");

    // Moving off the button strip falls back to the map hint again.
    hud.handleEvent(UiEvent::mouseMove(10, 10), cam);
    CHECK(hud.messageText() == "LC - Move selected unit to this location");
}

TEST_CASE("Task 12: handleEvent reports whether the point is HUD chrome", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(20, 20);  // lower-right default {578,283,62,72}
    Camera cam(20, 20);

    const Rect mm = hud.minimapRect();
    CHECK(hud.handleEvent(UiEvent::mouseMove(10, 440), cam));    // bottom bar
    CHECK(hud.handleEvent(UiEvent::mouseMove(mm.x + 20, mm.y + 30), cam));  // minimap content
    CHECK_FALSE(hud.handleEvent(UiEvent::mouseMove(10, 10), cam));  // open map

    CHECK(hud.handleEvent(UiEvent::mouseDown(10, 440), cam));    // blank bottom-bar chrome
    CHECK_FALSE(hud.handleEvent(UiEvent::mouseDown(10, 10), cam));  // open map, drops focus

    const Rect start = hud.minimapRect();
    CHECK(hud.handleEvent(UiEvent::mouseDown(start.x + 5, start.y + 2), cam));  // title bar: starts a drag
    CHECK(hud.handleEvent(UiEvent::mouseMove(start.x + 15, start.y + 7), cam));  // still dragging
    CHECK(hud.handleEvent(UiEvent::mouseUp(start.x + 15, start.y + 7), cam));  // the drag's own release
}

TEST_CASE("minimap unit dots draw at map-proportional positions", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);  // lower-right default; content derived below
    Camera cam(10, 10);

    // col2,row2 and col7,row7 -- kept off the map's own edge because a 10x10
    // map is small enough that the camera's visible-hex window covers the
    // WHOLE map, so the viewport-rect outline (drawn on top, at the content
    // rect's own border) would otherwise coincide with an edge dot.
    UnitRecord confed = makeUnit(1, /*side=*/0, 99999, 99999, /*hexId=*/202, 0, 0);
    UnitRecord unionU = makeUnit(2, /*side=*/1, 99999, 99999, /*hexId=*/707, 0, 0);
    BattleModel m = makeModel(0, {confed, unionU});

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);

    // content.x + col*3, content.y + row*3 (BattleHud::kMinimapHexPx = 3).
    const Rect content = hud.minimapContentRect();
    CHECK(fb.pixel(content.x + 2 * 3, content.y + 2 * 3) == kRedDot);   // Confederate, col2 row2
    CHECK(fb.pixel(content.x + 7 * 3, content.y + 7 * 3) == kBlueDot);  // Union, col7 row7
}

TEST_CASE("minimap unit dots: an OFF-DIAGONAL unit lands at (col,row), not (row,col)",
         "[battle_hud]") {
    // The test above only exercises col==row hexes (202 -> col2,row2; 707 ->
    // col7,row7), where a col/row transpose bug would land the dot at the
    // exact SAME pixel and go undetected. This uses col!=row for both units
    // so a swap is a real, distinguishable failure -- a live-session capture
    // (26-minimap-comparison-oracle-vs-port.png) suspected exactly this bug;
    // this port's own dot math (content.x + col*3, content.y + row*3,
    // battle_hud.cpp) was re-verified against real BULL1 corpus unit
    // positions pixel-for-pixel (Task 13 live-session round 2) and found
    // col/row-correct, but had no regression coverage that could actually
    // catch a transpose -- this closes that gap.
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);  // lower-right default; content derived below
    Camera cam(10, 10);

    UnitRecord confed = makeUnit(1, /*side=*/0, 99999, 99999, /*hexId=*/208, 0, 0);  // col2,row8
    UnitRecord unionU = makeUnit(2, /*side=*/1, 99999, 99999, /*hexId=*/803, 0, 0);  // col8,row3
    BattleModel m = makeModel(0, {confed, unionU});

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);

    // Correct (col,row): a mutant that swapped col/row would paint these at
    // (content + 8*3,2*3) and (content + 3*3,8*3) instead -- neither of which
    // is red/blue under the correct formula, so this FAILS under that mutation.
    const Rect content = hud.minimapContentRect();
    CHECK(fb.pixel(content.x + 2 * 3, content.y + 8 * 3) == kRedDot);   // Confederate, col2 row8
    CHECK(fb.pixel(content.x + 8 * 3, content.y + 3 * 3) == kBlueDot);  // Union, col8 row3
    // The transposed positions must NOT show the dot color (confirms this
    // map is small enough, and the two hexes distinct enough, that a
    // transpose bug can't accidentally paint the right pixel anyway).
    CHECK(fb.pixel(content.x + 8 * 3, content.y + 2 * 3) != kRedDot);
    CHECK(fb.pixel(content.x + 3 * 3, content.y + 8 * 3) != kBlueDot);
}

// --- Task 13 live-session round 2: minimap terrain (promoted from deferred) ---

TileInfoTable oneTileTable() {
    static const std::string kTileInfo =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "5\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTileInfo.data()), kTileInfo.size(),
                         "TILEINFO.TXT");
}

TEST_CASE("minimap terrain: attachTileSet draws real per-hex art instead of the flat placeholder",
         "[battle_hud]") {
    // Promoted from battlefield.md's deferred "flat placeholder fill" note --
    // tile_set.h's minimapCellForTileId citation. hex (col5,row5) -- kept off
    // the map's own edge, same reasoning as the unit-dot tests above (a
    // full-map camera's viewport-rect OUTLINE sits right at the content
    // rect's own border and would otherwise coincide with an edge hex) --
    // gets tileId 5, whose TILEINFO row resolves to page 0's cell (0,0),
    // filled uniformly here so any nearest-sample formula still lands on it.
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);

    IndexedImage page;
    page.width = 640;
    page.height = 480;
    page.pixels.assign(640 * 480, 0);
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 70; ++x) page.pixels[size_t(y) * 640 + size_t(x)] = 88;

    std::vector<IndexedImage> pages;
    pages.push_back(std::move(page));
    TileSet tiles = TileSet::forTest(oneTileTable(), std::move(pages));
    hud.attachTileSet(&tiles);

    BattleModel m = makeModel(0, {});  // default 10x10 map
    m.set.map.hexes[size_t(5) * 10 + 5].tileId = 5;  // col5,row5 -> col*mapRows+row

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);

    const Rect content = hud.minimapContentRect();
    const int px = content.x + 5 * 3 + 1, py = content.y + 5 * 3 + 1;  // +1: inside the cell, off its border
    CHECK(fb.pixel(px, py) == 88);  // real terrain, not the flat fill
    CHECK(fb.pixel(px, py) != 80);  // kTerrainFillIndex, for a human reading the diff
}

TEST_CASE("minimap terrain: no attachTileSet -> the flat placeholder fill still degrades gracefully",
         "[battle_hud]") {
    // "Never a blocked screen" (battle_hud.h's own class-doc contract) --
    // tiles_ defaults to nullptr, so a BattleHud that never calls
    // attachTileSet() (or a test harness, like every other test in this
    // file) must keep drawing the flat fallback, unchanged.
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);
    BattleModel m = makeModel(0, {});

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);

    const Rect content = hud.minimapContentRect();
    const int px = content.x + 5 * 3 + 1, py = content.y + 5 * 3 + 1;
    CHECK(fb.pixel(px, py) == 80);  // kTerrainFillIndex
}

TEST_CASE("minimap viewport rect stays fully inside the content rect at an edge camera",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    // A map bigger than the minimap's own hex scale would suggest, so a
    // wrong (unclamped) viewport rect would visibly spill past the window --
    // battlefield.md's documented divergence from the original's own
    // edge-scroll minimap bug (14-battle-edge-scroll-minimap.png).
    hud.resetMinimap(100, 100);
    Camera cam(100, 100);  // starts at the (0,0) edge -- no scroll yet

    const Rect content = hud.minimapContentRect();
    const Rect vp = hud.minimapViewportRect(cam);
    CHECK(vp.x >= content.x);
    CHECK(vp.y >= content.y);
    CHECK(vp.x + vp.w <= content.x + content.w);
    CHECK(vp.y + vp.h <= content.y + content.h);
}

TEST_CASE("minimap: drag by the title bar moves the window; click inside recenters the camera",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(20, 20);
    Camera cam(20, 20);

    const Rect start = hud.minimapRect();
    CHECK_FALSE(hud.minimapFocused());

    // Seed lands in the lower-right corner (FUN_00431bb0 index-0 branch): flush
    // to the 640-wide map area's right edge, 10px above the bottom bar.
    const int mmW = 20 * BattleHud::kMinimapHexPx + 2;
    const int mmH = 20 * BattleHud::kMinimapHexPx + BattleHud::kMinimapTitleH;
    CHECK(start.x == 640 - mmW);
    CHECK(start.y == BattleHud::bottomBarRect().y - mmH - 10);

    // Drag the title bar 10px LEFT, 5px UP. (The window now starts flush in the
    // lower-right corner, so a right/down drag would just clamp against the
    // screen edge -- drag inward to exercise the move.)
    hud.handleEvent(UiEvent::mouseDown(start.x + 5, start.y + 2), cam);
    CHECK(hud.minimapFocused());
    hud.handleEvent(UiEvent::mouseMove(start.x - 5, start.y - 3), cam);
    CHECK(hud.minimapRect().x == start.x - 10);
    CHECK(hud.minimapRect().y == start.y - 5);
    hud.handleEvent(UiEvent::mouseUp(start.x - 5, start.y - 3), cam);

    // Click inside the content area recenters the camera.
    const Rect content = hud.minimapContentRect();
    hud.handleEvent(UiEvent::mouseDown(content.x + 17, content.y + 14), cam);  // (17 - 11, 14 - 5) / 3
    CHECK(cam.scrollCol() == 2);
    CHECK(cam.scrollRow() == 3);

    // A click on the main map (outside the whole minimap window) drops focus.
    hud.handleEvent(UiEvent::mouseDown(10, 10), cam);
    CHECK_FALSE(hud.minimapFocused());
}

TEST_CASE("Stage 52 #271: only the left button drags or recenters the minimap; a right release does not end a drag "
          "[RE 004a8690 0xa1, 004317e0 0x201]",
          "[stage52][battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(20, 20);
    Camera cam(20, 20);
    const Rect start = hud.minimapRect();

    // A right press on the title bar is taken but starts no drag.
    CHECK(hud.handleEvent(UiEvent::mouseDown(start.x + 5, start.y + 2, /*right=*/true), cam));
    CHECK(hud.minimapFocused());
    hud.handleEvent(UiEvent::mouseMove(start.x - 5, start.y - 3), cam);
    CHECK(hud.minimapRect().x == start.x);
    // A right press on the content is taken but does not recenter.
    const Rect content = hud.minimapContentRect();
    CHECK(hud.handleEvent(UiEvent::mouseDown(content.x + 6, content.y + 9, /*right=*/true), cam));
    CHECK(cam.scrollCol() == 0);
    CHECK(cam.scrollRow() == 0);

    // A left drag survives a right release and ends on the left one.
    hud.handleEvent(UiEvent::mouseDown(start.x + 5, start.y + 2), cam);
    hud.handleEvent(UiEvent::mouseUp(start.x + 5, start.y + 2, /*right=*/true), cam);
    hud.handleEvent(UiEvent::mouseMove(start.x - 5, start.y - 3), cam);
    CHECK(hud.minimapRect().x == start.x - 10);
    hud.handleEvent(UiEvent::mouseUp(start.x - 5, start.y - 3), cam);
    hud.handleEvent(UiEvent::mouseMove(start.x - 15, start.y - 3), cam);
    CHECK(hud.minimapRect().x == start.x - 10);

    // Any press inside the window focuses it, the frame included (not pinned: Windows activates on any click).
    const Rect frame = hud.minimapRect();
    const Rect inner = hud.minimapContentRect();
    REQUIRE_FALSE(inner.contains(frame.x + frame.w - 1, frame.y + frame.h - 1));
    hud.handleEvent(UiEvent::mouseDown(10, 10), cam);
    REQUIRE_FALSE(hud.minimapFocused());
    CHECK(hud.handleEvent(UiEvent::mouseDown(frame.x + frame.w - 1, frame.y + frame.h - 1), cam));
    CHECK(hud.minimapFocused());
}

// --- Round-3: leader portrait + terrain thumbnail --------------------------

// terrain.lbm/nterrain.lbm fixture: the real 9-col/71x30 grid, each of the
// 22 cells filled with a DISTINCT index (`fillBase + cellIndex`, all non-zero,
// none colliding with any literal battle_hud.cpp itself uses) so a test can
// tell WHICH cell a given hex's TerrFx mask selected -- writeMinimalLbm's
// generic top/bottom-half split (shell_test_util.h) can't discriminate
// between cells that all live in the sheet's top half. A different fillBase
// tells the night sheet from the day one.
void writeTerrainLbm(const fs::path& path, int fillBase = 10) {
    namespace d = cwg2::test::detail;
    constexpr int w = 640, h = 480, cw = 71, ch = 30, cols = 9, cellCount = 22;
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

    std::vector<uint8_t> body(size_t(w) * h, uint8_t(1));  // background, distinct from every cell fill
    for (int idx = 0; idx < cellCount; ++idx) {
        const int cx = (idx % cols) * cw, cy = (idx / cols) * ch;
        for (int y = cy; y < cy + ch; ++y)
            for (int x = cx; x < cx + cw; ++x) body[size_t(y) * w + x] = uint8_t(fillBase + idx);
    }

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

// TRANSFX.TXT fixture: real corpus rows (TerrFX ID, Index, Graphic id, LOS Block?, Name). The
// combo rows carry the thumbnail cells the oracle shots show (re/notes/unit-panel-strip.md
// "Oracle shots with a thumbnail"). kTransFxSingleBits holds only the three single-bit rows.
const std::string kTransFxHeaderRow = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n";
const std::string kTransFxSingleBits = "1\t1\t0\t0\tGrass\t\t\r\n"
                                       "256\t6\t2\t0\tRoad\t\t\r\n"
                                       "32768\t4\t1\t1\tTree\t\t\r\n";
const std::string kTransFxCombos = "257\t0\t2\t0\tGrass/Road\t\t\r\n"
                                   "33025\t0\t3\t1\tGrass/Road/Tree\t\t\r\n"
                                   "289\t0\t18\t0\tGrass/Stream/Road\t\t\r\n";

TransFxTable transFxFrom(const std::string& rows) {
    const std::string tsv = kTransFxHeaderRow + rows;
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

// TILEINFO.TXT rows whose base + overlay mask (Grass | Road = 257) is NOT the hex's u2 in the
// tests below: the selector reads u2, so these must not change the cell.
TileInfoTable grassRoadTileInfo() {
    static const std::string kTileInfo =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "100\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "101\t256\tRoad\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTileInfo.data()), kTileInfo.size(),
                         "TILEINFO.TXT");
}

TEST_CASE("leader portrait: the state-1 plate at the rect origin, then the portrait at +2,+2",
         "[battle_hud]") {
    Harness h;
    cwg2::test::writeMinimalLbm(h.dir / "PICS" / "CLEADER.LBM", 640, 480, /*fillIndex=*/90);
    BattleHud hud;
    hud.load(h.ctx.paths);

    UnitRecord u = makeUnit(1, /*side=*/0, /*leaderId=*/1, 99999, 0, 18, 31);
    LeaderRecord ldr;
    ldr.id = 1;
    ldr.portraitGfxId = 21;  // Beauregard's real gfx id (ldr.md field 11)
    BattleModel m = makeModel(0, {u}, {ldr});
    hud.noteSelection(0, 0);

    IndexedFramebuffer fb;
    Camera cam(10, 10);
    hud.render(h.ctx, fb, m, cam);

    // Left panel's portrait rect abs origin: panelRect(0) {0,365} +
    // kLeftLayout.portrait {6,4,69,58} -> (6,369). FUN_0049afd0's plate fills
    // the rect; 0049c080 blits the 43x54 portrait at +2,+2.
    CHECK(fb.pixel(6, 369) == kPortraitPlateFill[0]);
    CHECK(fb.pixel(7, 370) == kPortraitPlateFill[0]);
    CHECK(fb.pixel(8, 371) == 90);
    CHECK(fb.pixel(8 + 42, 371 + 53) == 90);
    CHECK(fb.pixel(8 + 43, 371) == kPortraitPlateFill[0]);
    CHECK(fb.pixel(6 + 68, 369 + 57) == kPortraitPlateFill[0]);
}

TEST_CASE("#203: a commander created this battle has a name and portrait before carryover", "[battle_hud]") {
    Harness h;
    std::vector<uint8_t> sheet(640 * 480, 0);
    sheet[54 * 640 + 43] = 90;  // portrait 15, first pixel of column 1, row 1
    writePbm(h.dir / "PICS" / "CLEADER.LBM", sheet);
    BattleHud hud;
    hud.load(h.ctx.paths);

    LeaderRecord own;
    own.id = 1;
    own.name = "A";
    OrgRecord org;
    org.id = 5;
    BattleModel m = makeModel(0, {makeUnit(1, 0, own.id, 99999, 0, 18, 31)}, {own}, {org});
    LeaderState& replacement = m.state.leaders.emplace_back();
    replacement.minted = true;
    replacement.name = "Inf Leader #0";
    replacement.portraitGfxId = 15;
    m.state.orgs[0].commanderIdx = 1;
    m.state.units[0].attachedOrgIdx = 0;

    const auto fb = renderPanel(h, hud, m, 0);
    CHECK(fb.pixel(7 + 45, 428 + 3) == kFontInk);  // beyond the unit leader's one-letter name
    CHECK(fb.pixel(8, 371) == 90);
}

TEST_CASE("leader portrait: an unresolved leader (99999) leaves the plate empty",
         "[battle_hud]") {
    Harness h;
    cwg2::test::writeMinimalLbm(h.dir / "PICS" / "CLEADER.LBM", 640, 480, /*fillIndex=*/90);
    BattleHud hud;
    hud.load(h.ctx.paths);

    UnitRecord u = makeUnit(1, 0, /*leaderId=*/99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    hud.noteSelection(0, 0);

    IndexedFramebuffer fb;
    Camera cam(10, 10);
    hud.render(h.ctx, fb, m, cam);

    CHECK(fb.pixel(6, 369) == kPortraitPlateFill[0]);
    CHECK(fb.pixel(8, 371) == kPortraitPlateFill[0]);
    CHECK_FALSE(rectHasIndex(fb, 6, 369, 69, 58, 90));  // no sheet content anywhere in the rect
    CHECK_FALSE(rectHasIndex(fb, 6, 369, 69, 58, kInkGold));
}

TEST_CASE("leader portrait: a resolved leader but a portrait sheet that failed to load leaves the plate "
          "empty; with no SCRNPART either, the gold frame",
         "[battle_hud]") {
    Harness h;  // no CLEADER.LBM written -- confedPortraitLoaded_ stays false
    BattleHud hud;
    hud.load(h.ctx.paths);

    UnitRecord u = makeUnit(1, 0, /*leaderId=*/1, 99999, 0, 18, 31);
    LeaderRecord ldr;
    ldr.id = 1;
    ldr.portraitGfxId = 21;
    BattleModel m = makeModel(0, {u}, {ldr});
    hud.noteSelection(0, 0);

    IndexedFramebuffer fb;
    Camera cam(10, 10);
    hud.render(h.ctx, fb, m, cam);
    CHECK(fb.pixel(6, 369) == kPortraitPlateFill[0]);
    CHECK(fb.pixel(8, 371) == kPortraitPlateFill[0]);

    fs::remove(h.dir / "PICS" / "SCRNPART.LBM");
    BattleHud bare;
    bare.load(h.ctx.paths);
    bare.noteSelection(0, 0);
    IndexedFramebuffer frameOnly;
    bare.render(h.ctx, frameOnly, m, cam);
    CHECK(frameOnly.pixel(6, 369) == kInkGold);
}

TEST_CASE("terrainThumbCell: the hex's whole u2 word looked up in TRANSFX, its Graphic id; cell 0 on "
          "a miss (FUN_0049b720)",
          "[battle_hud]") {
    const TransFxTable table = transFxFrom(kTransFxSingleBits + kTransFxCombos);
    MapHex hex;
    hex.u2 = 33025;  // Grass | Road | Tree, BULL1 hex 6134
    CHECK(terrainThumbCell(hex, table) == 3);
    hex.u2 = 289;
    CHECK(terrainThumbCell(hex, table) == 18);
    hex.u2 = 256;
    CHECK(terrainThumbCell(hex, table) == 2);
    hex.u2 = 769;  // Grass | Road | Major Road: no row (CHEAT*/EZRA* maps carry it)
    CHECK(terrainThumbCell(hex, table) == 0);

    // No bit decomposition: with only the single-bit rows, 33025 misses outright.
    hex.u2 = 33025;
    CHECK(terrainThumbCell(hex, transFxFrom(kTransFxSingleBits)) == 0);

    // A Graphic id outside the sheet's 22 cells (none ships) also gives cell 0.
    CHECK(terrainThumbCell(hex, transFxFrom("33025\t0\t22\t1\tX\t\t\r\n")) == 0);
    CHECK(terrainThumbCell(hex, transFxFrom("33025\t0\t-1\t1\tX\t\t\r\n")) == 0);
    CHECK(terrainThumbCell(hex, transFxFrom("33025\t0\t21\t1\tX\t\t\r\n")) == 21);
}

TEST_CASE("terrain thumbnail: the plate, then the u2 word's cell at +2,+2 (FUN_0049b890); a miss "
          "draws cell 0",
          "[battle_hud]") {
    Harness h;
    writeTerrainLbm(h.dir / "PICS" / "TERRAIN.LBM");
    BattleHud hud;
    hud.load(h.ctx.paths);
    const TileInfoTable tileInfo = grassRoadTileInfo();
    const TerrFxTable terrFx;
    const TransFxTable transFx = transFxFrom(kTransFxSingleBits + kTransFxCombos);
    hud.attachTerrainTables(&tileInfo, &terrFx, &transFx);

    UnitRecord u = makeUnit(1, 0, 99999, 99999, /*hexId=*/303, 18, 31);  // col3,row3
    BattleModel m = makeModel(0, {u}, {}, {}, /*mapCols=*/10, /*mapRows=*/10);
    MapHex& hex = m.set.map.hexes[size_t(3) * 10 + 3];
    hex.tileId = 100;     // tiles say Grass | Road (257, cell 2) ...
    hex.list3 = {101};
    hex.u2 = 33025;       // ... the word says Grass | Road | Tree: cell 3
    hud.noteSelection(0, 0);

    IndexedFramebuffer fb;
    Camera cam(10, 10);
    hud.render(h.ctx, fb, m, cam);

    // Left panel's terrain-thumb rect abs origin: panelRect(0) {0,365} +
    // kLeftLayout.terrainThumb {226,4,75,34} -> (226,369). FUN_0049afd0's
    // state-1 plate fills the rect; the 71x30 cell blits at +2,+2, leaving the
    // plate's 2px border. writeTerrainLbm fills cell i with 10+i.
    CHECK(fb.pixel(226 + 2, 369 + 2) == 13);
    CHECK(fb.pixel(226 + 72, 369 + 31) == 13);
    CHECK_FALSE(rectHasIndex(fb, 226, 369, 75, 34, 12));  // not the tile mask's cell 2
    CHECK_FALSE(rectHasIndex(fb, 226, 369, 75, 34, kInkGold));
    CHECK(fb.pixel(226, 369) == kTerrainPlateFill[0][0]);
    CHECK(fb.pixel(226 + 1, 369 + 1) == kTerrainPlateFill[0][0]);
    CHECK(fb.pixel(226 + 74, 369 + 33) == kTerrainPlateFill[0][0]);
    CHECK(fb.pixel(226 + 73, 369 + 2) == kTerrainPlateFill[0][0]);

    // Cell 18 sits on the sheet's third row (x 0, y 60).
    hex.u2 = 289;
    IndexedFramebuffer ford;
    hud.render(h.ctx, ford, m, cam);
    CHECK(ford.pixel(226 + 2, 369 + 2) == 28);
    CHECK(ford.pixel(226 + 72, 369 + 31) == 28);

    // A word with no TRANSFX row draws cell 0, not nothing.
    hex.u2 = 769;
    IndexedFramebuffer miss;
    hud.render(h.ctx, miss, m, cam);
    CHECK(miss.pixel(226 + 2, 369 + 2) == 10);
    CHECK(miss.pixel(226 + 72, 369 + 31) == 10);

    // Row 2 on: the state-2 plate (its border shows the same art in the real sheet).
    hex.u2 = 33025;
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(263, 386), cam));
    IndexedFramebuffer ex;
    hud.render(h.ctx, ex, m, cam);
    CHECK(ex.pixel(226, 369) == kTerrainPlateFill[0][1]);
    CHECK(ex.pixel(226 + 3, 369 + 3) == 13);
}

// #134: FUN_0049b760 reloads the sheet whenever the turn schedule crosses day/night, so the
// thumbnail follows the flag of the turn on screen. Which cell is picked does not matter here.
TEST_CASE("terrain thumbnail: the sheet follows the turn schedule's night flag per paint (#134)",
         "[battle_hud][stage36]") {
    Harness h;
    constexpr int kDayBase = 10, kNightBase = 100, kCells = 22;
    writeTerrainLbm(h.dir / "PICS" / "TERRAIN.LBM", kDayBase);
    writeTerrainLbm(h.dir / "PICS" / "NTERRAIN.LBM", kNightBase);
    // Rows 0-1 day, row 2 night; firstTurn.hour 0, so turn 3 is night and turn 4 (row 0) day again.
    fs::create_directories(h.dir / "SPREAD");
    cwg2::test::writeTextFile(h.dir / "SPREAD" / "TURNTIME.TXT", "6\t0\n7\t0\n8\t1\n");
    BattleHud hud;
    hud.load(h.ctx.paths);
    const TileInfoTable tileInfo = grassRoadTileInfo();
    const TerrFxTable terrFx;
    const TransFxTable transFx = transFxFrom(kTransFxSingleBits + kTransFxCombos);
    hud.attachTerrainTables(&tileInfo, &terrFx, &transFx);

    UnitRecord u = makeUnit(1, 0, 99999, 99999, /*hexId=*/303, 18, 31);
    BattleModel m = makeModel(0, {u}, {}, {}, /*mapCols=*/10, /*mapRows=*/10);
    m.set.info.firstTurn.hour = 0;
    m.set.map.hexes[size_t(3) * 10 + 3].u2 = 33025;

    const auto thumbFill = [&](int turn) {
        m.state.turn = turn;
        const IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
        return int(fb.pixel(226 + 2 + 1, 369 + 2 + 1));  // inside the 71x30 cell (FUN_0049b890's +2,+2)
    };
    const auto inSheet = [&](int fill, int base) { return fill >= base && fill < base + kCells; };
    CHECK(inSheet(thumbFill(1), kDayBase));
    CHECK(inSheet(thumbFill(3), kNightBase));
    CHECK(inSheet(thumbFill(4), kDayBase));
}

TEST_CASE("terrain thumbnail: with no TRANSFX table the slot shows the plate alone; the gold frame "
          "only without SCRNPART",
          "[battle_hud]") {
    Harness h;
    writeTerrainLbm(h.dir / "PICS" / "TERRAIN.LBM");
    BattleHud hud;
    hud.load(h.ctx.paths);
    // attachTerrainTables() deliberately not called.

    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    hud.noteSelection(0, 0);

    IndexedFramebuffer fb;
    Camera cam(10, 10);
    hud.render(h.ctx, fb, m, cam);
    CHECK(fb.pixel(226, 369) == kTerrainPlateFill[0][0]);
    CHECK(fb.pixel(226 + 37, 369 + 17) == kTerrainPlateFill[0][0]);
    CHECK_FALSE(rectHasIndex(fb, 226, 369, 75, 34, kInkGold));

    m.state.units[0].side = 1;  // the right panel's own cell
    hud.noteSelection(1, 0);
    IndexedFramebuffer right;
    hud.render(h.ctx, right, m, cam);
    CHECK(right.pixel(320 + 239, 369) == kTerrainPlateFill[1][0]);

    fs::remove(h.dir / "PICS" / "SCRNPART.LBM");
    BattleHud bare;
    bare.load(h.ctx.paths);
    bare.noteSelection(0, 0);
    m.state.units[0].side = 0;
    IndexedFramebuffer frameOnly;
    bare.render(h.ctx, frameOnly, m, cam);
    CHECK(frameOnly.pixel(226, 369) == kInkGold);
}

TEST_CASE("corpus: the thumbnail cell for each oracle unit's start hex (re/notes/unit-panel-strip.md "
          "\"Oracle shots with a thumbnail\")",
          "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    struct Case {
        const char* scenario;
        int unitId, hexId, u2, cell;
    };
    const Case cases[] = {
        {"BULL1.NSC", 1003, 6134, 33025, 3},   // oracle 48, Potomac Army: the forest road
        {"BULL2H.NSC", 1015, 6946, 257, 2},    // oracles 13-15, 23, Potomac Army
        {"BULL2H.NSC", 1021, 4129, 1, 0},      // oracle 16, Pendleton's Bn
        {"BULL2H.NSC", 2006, 2713, 289, 18},   // oracles 16, 21, Porter's Brigade
        {"BULL2H.NSC", 1006, 4126, 32769, 1},  // oracle 17, Evans' Brigade
        {"BULL2H.NSC", 1020, 3938, 33025, 3},  // oracle 22, Beckham's Bn
        {"BULL2H.NSC", 2002, 4526, 513, 13},   // oracle 22, Iron Brigade
        {"GETTY2H.NSC", 1000, 312, 513, 13},   // oracles 27, 28, Archer's Bde
    };
    for (const Case& c : cases) {
        CAPTURE(c.scenario, c.unitId);
        const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / c.scenario);
        const auto& units = set.roster.units;
        const auto it = std::find_if(units.begin(), units.end(), [&](const UnitRecord& u) { return u.id == c.unitId; });
        REQUIRE(it != units.end());
        CHECK(it->hexId == c.hexId);
        const MapHex* hex = hexAt(set.map, it->hexId);
        REQUIRE(hex != nullptr);
        CHECK(hex->u2 == c.u2);
        CHECK(terrainThumbCell(*hex, transFx) == c.cell);
    }
}

// --- Task 13: strength-display formula ------------------------------------

TEST_CASE("panel strength (effectiveStrength): synthetic round-trip and the round-vs-truncate distinction",
         "[battle_hud]") {
    // stat7==stat8==100 is the "full quality" identity case every other test
    // in this file relies on via makeUnit()'s defaults: f(100)==1.0, so
    // displayed == men (== origMen, makeBattleUnit's own default) exactly.
    CHECK(effectiveStrength(makeBattleUnit(100, 100, 781)) == 781);

    // A case that only reconciles under ROUND-to-nearest, not truncation:
    // Potomac Army's own real numbers (stat7=80,stat8=79,men=43) give an
    // unrounded product of 30.7934 -- truncating would show 30, the real
    // oracle (and this formula, round-to-nearest) shows 31.
    CHECK(effectiveStrength(makeBattleUnit(80, 79, 43)) == 31);
}

TEST_CASE("panel strength (effectiveStrength): reads men (current strength), not origMen (starting strength) "
         "-- Stage 6 Task 11 Step 3b's revert",
         "[battle_hud]") {
    // battlefield.md "STRENGTH NUMBER" -- REVERTED. combat.md's "Dyntrace
    // 2026-07-11" section (a live memory dump across a real turn-2 attack)
    // proved the literal displacement `FUN_00475180` reads (+0xbc) is the
    // roster's CURRENT-men field, not origMen (+0xb8 is origMen, static
    // across the same attack) -- correcting the earlier field-identity
    // reading this test previously asserted. This is the one synthetic case
    // that can actually tell the two fields apart -- every BULL1 corpus
    // pair has men == origMen at turn 1, so the corpus test alone can't
    // distinguish them.
    // stat7==stat8==100 -> f(100)==1.0, so displayed == men exactly;
    // origMen=1000 (this unit's authorized/TOE strength) must NOT move it.
    CHECK(effectiveStrength(makeBattleUnit(100, 100, /*origMen=*/1000, /*men=*/400)) == 400);  // NOT 1000
}

TEST_CASE("panel strength (effectiveStrength): a unit that has taken casualties shows a DROPPING badge "
         "(Stage 6 Task 11 Step 3b's own port-side verification, not just a re-cite of the "
         "RE notes)",
         "[battle_hud]") {
    // Drives the same scripted-casualty shape combat.md's Dyntrace section
    // observed live (men drops turn-to-turn, origMen stays fixed) through
    // the port's own effectiveStrength(), confirming the revert actually
    // produces a live casualty display rather than just matching the RE
    // notes' own claim about the original engine.
    const BattleUnit fresh = makeBattleUnit(80, 79, /*origMen=*/676);
    const int before = effectiveStrength(fresh);

    BattleUnit afterCasualties = fresh;
    afterCasualties.men = 646;  // Radford's CavBde's own dyntrace-observed drop, 676->646
    const int after = effectiveStrength(afterCasualties);

    // f(80)*f(79) = 0.85*0.8425 = 0.716125 (f(x) = (x+(100-x)*0.25)*0.01).
    // round(0.716125*676) = 484; round(0.716125*646) = 463.
    CHECK(before == 484);
    CHECK(after == 463);
    CHECK(after < before);
}

TEST_CASE("panel strength (effectiveStrength): floors a unit with authorized strength at 1, but leaves an "
         "unauthorized (men==0) one at 0",
         "[battle_hud]") {
    // FUN_00475180:21-23: `if (0 < X && result < 1) result = 1`, X now `men`
    // (Step 3b's revert). f(0) = 0.25, its minimum -- f(0)*f(0)*men =
    // 0.0625*men, which rounds to 0 for any men < 8. men=1 with
    // stat7==stat8==0 is the smallest such unit.
    CHECK(effectiveStrength(makeBattleUnit(0, 0, 1)) == 1);  // NOT 0 -- the floor clamp fires

    // men == 0 (a destroyed/eliminated unit) is NOT covered by the
    // `0 < men` guard -- it stays 0 regardless of stat7/stat8/origMen.
    // origMen=50 even though that alone would suggest an authorized unit.
    CHECK(effectiveStrength(makeBattleUnit(100, 100, /*origMen=*/50, /*men=*/0)) == 0);
}

TEST_CASE("corpus: strength-display formula matches all 5 oracle pairs (BULL2H) "
         "(battlefield.md STRENGTH NUMBER)",
         "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());

    // The oracle shots are BULL2H (#147); BULL1 carries the same five units with the same stats.
    const std::vector<UnitRecord> units = loadUnits(root / "SCENARIO" / "BULL2H.UDT");
    // find() returns a BattleUnit built straight from the roster's u7/u8/
    // men/origMen (the exact same values buildBattleState would mirror into
    // stat7/stat8/men/origMen -- combat.md's Dyntrace stat-cluster map),
    // since this test exercises the formula directly off the corpus roster
    // rather than through a full ScenarioSet/BattleModel.
    auto find = [&](int id) -> BattleUnit {
        const auto it = std::find_if(units.begin(), units.end(),
                                     [id](const UnitRecord& u) { return u.id == id; });
        REQUIRE(it != units.end());
        BattleUnit bu;
        bu.stat7 = it->u7;
        bu.stat8 = it->u8;
        bu.men = it->men;
        bu.origMen = it->origMen;
        return bu;
    };

    // re/notes/battlefield.md "STRENGTH NUMBER -- ANSWERED"/REVERTED: all 5
    // corpus pairs verified exact against the oracle screenshots.
    // effectiveStrength() reads men (current strength), Stage 6 Task 11
    // Step 3b's revert -- the shots are turn 1/pre-combat, where every pair below
    // has men == origMen, so this test alone can't tell the two fields
    // apart (the synthetic "reads men, not origMen" test above covers that
    // distinction directly).
    CHECK(effectiveStrength(find(1015)) == 31);    // Potomac Army: 43 men
    CHECK(effectiveStrength(find(1009)) == 147);   // Case's Engineers: 200 men
    CHECK(effectiveStrength(find(1006)) == 781);   // Evans' Brigade: 1100 men
    CHECK(effectiveStrength(find(1021)) == 111);   // Pendleton's Bn: 152 men
    CHECK(effectiveStrength(find(2006)) == 2625);  // Porter's Brigade: 3700 men
}

TEST_CASE("corpus: selected Beauregard (BULL1 unit 1003) draws CLEADER.LBM's real gfx-21 cell "
         "at the pinned portrait rect (Round-3 Item 1)",
         "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};

    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    m.playerSide = 0;

    const auto& units = m.set.roster.units;
    const auto it = std::find_if(units.begin(), units.end(), [](const UnitRecord& u) { return u.id == 1003; });
    REQUIRE(it != units.end());
    const int rosterIdx = int(it - units.begin());
    const int leaderIdx = m.set.roster.leaderIndex(*it);
    REQUIRE(leaderIdx >= 0);
    REQUIRE(m.set.roster.leaders[size_t(leaderIdx)].portraitGfxId == 21);  // ldr.md field 11, Beauregard

    // noteSelection takes a state.units index (Task 6), not the roster index
    // found above -- convert.
    const std::optional<int> stateIdx = m.state.stateIndexForRoster(rosterIdx);
    REQUIRE(stateIdx.has_value());

    BattleHud hud;
    hud.load(paths);  // real CLEADER.LBM/ULEADER.LBM/SCRNPART.LBM
    hud.noteSelection(0, *stateIdx);

    AppContext ctx;
    ctx.paths = paths;
    // render()'s whole per-side panel loop (portrait included) is gated on
    // ctx.smallFont being non-null (`if (font) { ... }`, this file's own
    // font citation) -- load the real FONTS.LBM (main.cpp's runScreenshotMode
    // precedent) rather than a synthetic sheet, since this is a corpus test.
    const IndexedImage fontSheet = loadLbm(paths.picsDir() / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kMenuFontSpec));
    ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kSmallFontSpec));
    IndexedFramebuffer fb;
    Camera cam(m.set.map.info.xsize, m.set.map.info.ysize);
    hud.render(ctx, fb, m, cam);

    // Independently decode the real sheet and sample the SAME relative
    // offset the render pulled from -- gfx 21 -> col=21%14=7, row=21/14=1 ->
    // source origin (7*43, 1*54) = (301, 54) -- rather than hardcoding an
    // opaque expected color literal, so this test tracks the real asset.
    const IndexedImage sheet = loadLbm(paths.picsDir() / "CLEADER.LBM");
    const int srcX = 7 * 43, srcY = 1 * 54;
    const uint8_t expected = sheet.pixels[size_t(srcY + 5) * size_t(sheet.width) + size_t(srcX + 5)];

    // Left panel's portrait rect abs origin (6,369); 0049c080 blits at +2,+2 --
    // see the synthetic "state-1 plate ... portrait at +2,+2" test above.
    CHECK(fb.pixel(8 + 5, 371 + 5) == expected);
}

TEST_CASE("corpus: the compact portrait reads the gated record (FUN_0049d720 = 0044b7a0 + 0x7c): BULL1 "
          "unit 2002 shows its attached commander Daniel Tyler on the Union half, Sherman otherwise",
          "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    const auto& units = m.set.roster.units;
    const auto it = std::find_if(units.begin(), units.end(), [](const UnitRecord& u) { return u.id == 2002; });
    REQUIRE(it != units.end());  // "Iron Brigade": own leader W.T. Sherman (portrait 34)
    const std::optional<int> stateIdx = m.state.stateIndexForRoster(int(it - units.begin()));
    REQUIRE(stateIdx.has_value());
    const BattleUnit& bu = m.state.units[size_t(*stateIdx)];
    REQUIRE(bu.attachedOrgIdx >= 0);
    const int tylerIdx = m.state.orgs[size_t(bu.attachedOrgIdx)].commanderIdx;
    REQUIRE(tylerIdx >= 0);
    REQUIRE(m.set.roster.leaders[size_t(tylerIdx)].portraitGfxId == 25);      // Daniel Tyler
    REQUIRE(m.set.roster.leaders[size_t(bu.leaderIdx)].portraitGfxId == 34);  // W.T. Sherman

    BattleHud hud;
    hud.load(paths);
    hud.noteSelection(1, *stateIdx);
    AppContext ctx;
    ctx.paths = paths;
    const IndexedImage fontSheet = loadLbm(paths.picsDir() / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kMenuFontSpec));
    ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kSmallFontSpec));
    const IndexedImage sheet = loadLbm(paths.picsDir() / "ULEADER.LBM");
    // Pixels of the right portrait (rect (320+19, 369) + 2,2) that differ from ULEADER cell `gfx`.
    auto differsFromCell = [&](const IndexedFramebuffer& fb, int gfx) {
        const int sx = (gfx % 14) * 43, sy = (gfx / 14) * 54;
        int n = 0;
        for (int y = 0; y < 54; ++y)
            for (int x = 0; x < 43; ++x)
                n += fb.pixel(341 + x, 371 + y) != sheet.pixels[size_t(sy + y) * size_t(sheet.width) + size_t(sx + x)];
        return n;
    };
    Camera cam(m.set.map.info.xsize, m.set.map.info.ysize);
    for (const int side : {1, 0}) {
        m.state.currentSide = side;
        IndexedFramebuffer fb;
        hud.render(ctx, fb, m, cam);
        CHECK(differsFromCell(fb, side == 1 ? 25 : 34) == 0);
        CHECK(differsFromCell(fb, side == 1 ? 34 : 25) > 0);
    }
}

TEST_CASE("corpus: UNITTYPE.TXT has the \"4th dude\" column; BULL1 unit 1003 (Infantry HQ) takes card 9",
         "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    REQUIRE(findColumn(unitTypes, "4th dude") >= 0);  // last column: a trailing-CR miss reads 0 for all

    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    const auto& units = m.set.roster.units;
    const auto it = std::find_if(units.begin(), units.end(), [](const UnitRecord& u) { return u.id == 1003; });
    REQUIRE(it != units.end());
    const std::optional<int> stateIdx = m.state.stateIndexForRoster(int(it - units.begin()));
    REQUIRE(stateIdx.has_value());
    CHECK(unitTypeCardFrame(m.state.units[size_t(*stateIdx)], unitTypes, false) == 9);
}

// engine/tests/fixtures/oracle48-*.pgm (and oracle17-*.pgm, same format; there native = port - (4,5)): a rect of
// re/oracle/48-endturn-resupply-modal-and-full-panel.png (an exact 2x of a native
// 630x450 crop whose origin is the port's (7, 1); unit-panel-strip.md), each of
// its colours mapped one-to-one to a SCRNPART palette index. The mapping was
// learned from this port's render (the capture's colours sit up to 45 per channel
// off the palette), so the match is structural: every pixel lands in the colour
// class the oracle's does, and no oracle colour splits across two indices.
// The mapping is not circular: the capture is SCRNPART's palette after one colour-profile conversion,
// and a single global affine fit (linear light) from the real palette alone recovers the fixture's
// index for 91 of 95 colours (the misses are near-black). A wrong cell or count breaks the bijection.
// Loaded by oracle_fixture_util.h's loadOracleFixture; compared by differingFromFixture.

TEST_CASE("corpus: BULL1 unit 1003's expanded view matches oracle 48's stat rect pixel for pixel "
          "once the unit holds the oracle's state",
          "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");

    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    m.playerSide = 0;
    const auto& units = m.set.roster.units;
    const auto it = std::find_if(units.begin(), units.end(), [](const UnitRecord& u) { return u.id == 1003; });
    REQUIRE(it != units.end());
    const std::optional<int> stateIdx = m.state.stateIndexForRoster(int(it - units.begin()));
    REQUIRE(stateIdx.has_value());
    // Oracle 48 is a later capture (an end-turn press, gameplay.md section 6)
    // showing Org 99, Hlth 99, Mor 91, SP 8. BULL1's opening 80/79 match the
    // original's own opening (the oracle-exact strength 31 above needs them),
    // so the 99s are taken as later state, not a load difference. Mor 91 vs
    // the opening 90 is not explained. Everything else (Qual 81, Exp 64,
    // #Men 43/43, MP 18, FP 0, the weapon) is the corpus's own.
    BattleUnit& bu = m.state.units[size_t(*stateIdx)];
    CHECK(bu.stat7 == 80);
    CHECK(bu.stat8 == 79);
    CHECK(bu.supply == 6);
    bu.stat7 = 99;
    bu.stat8 = 99;
    bu.stat9 = 91;
    bu.supply = 8;

    BattleHud hud;
    hud.load(paths);
    hud.attachCombatTables(&unitTypes, &weapons);
    hud.noteSelection(0, *stateIdx);
    Camera cam(m.set.map.info.xsize, m.set.map.info.ysize);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
    AppContext ctx;
    ctx.paths = paths;
    const IndexedImage fontSheet = loadLbm(paths.picsDir() / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kMenuFontSpec));
    ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kSmallFontSpec));
    IndexedFramebuffer fb;
    hud.render(ctx, fb, m, cam);

    const std::vector<uint8_t> oracle = loadOracleFixture("oracle48-left-stat-expanded.pgm", 145, 60);
    REQUIRE(oracle.size() == 145u * 60u);
    CHECK(differingFromFixture(fb, kStatX[0], kStatY, 145, 60, oracle) == 0);
}

TEST_CASE("corpus: BULL1 unit 1003's leader box, rank line and terrain slot (plate border and "
          "thumbnail) match oracle 48 pixel for pixel",
          "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};

    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    m.playerSide = 0;
    const auto& units = m.set.roster.units;
    const auto it = std::find_if(units.begin(), units.end(), [](const UnitRecord& u) { return u.id == 1003; });
    REQUIRE(it != units.end());
    const std::optional<int> stateIdx = m.state.stateIndexForRoster(int(it - units.begin()));
    REQUIRE(stateIdx.has_value());
    // Beauregard (BULL1.LDR 1000): f6/f7/f8/f10 = 86/81/83/99, rank 1008. Health 99
    // rescales to identity, so no deltas, as the oracle shows.
    const LeaderBoxStats box = leaderBoxStats(m.state, m.state.units[size_t(*stateIdx)]);
    CHECK(box.value == std::array<int, 3>{86, 81, 83});
    CHECK(box.delta == std::array<int, 3>{0, 0, 0});
    CHECK(box.health == 99);
    REQUIRE(box.leaderIdx >= 0);
    const int rankIdx = m.state.leaders[size_t(box.leaderIdx)].rankIdx;
    REQUIRE(rankIdx >= 0);
    CHECK(m.set.ranks.rows[size_t(rankIdx)].raw.at(1) == "Brigadier Gen");

    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    BattleHud hud;
    hud.load(paths);
    hud.attachTerrainTables(nullptr, nullptr, &transFx);
    hud.noteSelection(0, *stateIdx);
    Camera cam(m.set.map.info.xsize, m.set.map.info.ysize);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(40, 398), cam));  // row 0 only
    AppContext ctx;
    ctx.paths = paths;
    const IndexedImage fontSheet = loadLbm(paths.picsDir() / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kMenuFontSpec));
    ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kSmallFontSpec));
    IndexedFramebuffer fb;
    hud.render(ctx, fb, m, cam);

    // The plate's column 0 (port x 6) is native x -1, off the capture: 68 columns.
    const std::vector<uint8_t> boxFixture = loadOracleFixture("oracle48-left-leader-box.pgm", 68, 58);
    REQUIRE(boxFixture.size() == 68u * 58u);
    CHECK(differingFromFixture(fb, 7, 369, 68, 58, boxFixture) == 0);
    // The leader slot, from its origin (7, 428) to the org slot at x 113.
    const std::vector<uint8_t> rankFixture = loadOracleFixture("oracle48-left-rank-line.pgm", 106, 9);
    REQUIRE(rankFixture.size() == 106u * 9u);
    CHECK(differingFromFixture(fb, 7, 428, 106, 9, rankFixture) == 0);
    // The terrain slot: the state-1 plate's 2px border and, inside it, hex 6134's thumbnail (u2
    // 33025, cell 3, the forest road). The fixture header gives the colour mapping.
    const std::vector<uint8_t> slot = loadOracleFixture("oracle48-left-terrain-slot.pgm", 75, 34);
    REQUIRE(slot.size() == 75u * 34u);
    CHECK(differingFromFixture(fb, 226, 369, 75, 34, slot) == 0);
}

TEST_CASE("corpus: BULL1 unit 1003's expanded terrain lines read its own hex and class (hand-derived)",
          "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");

    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    const auto& units = m.set.roster.units;
    const auto it = std::find_if(units.begin(), units.end(), [](const UnitRecord& u) { return u.id == 1003; });
    REQUIRE(it != units.end());
    const std::optional<int> stateIdx = m.state.stateIndexForRoster(int(it - units.begin()));
    REQUIRE(stateIdx.has_value());
    const BattleUnit& bu = m.state.units[size_t(*stateIdx)];
    // By hand from the files: hex 6134 has MHX elevation 5, terrain word 33025 =
    // Grass 1 | Road 256 | Tree 32768 (TRANSFX: the combo row's Index is 0, so it
    // decomposes to TERRFX ids 1, 6, 4) and no .TMD row. Unit type 2001 Infantry HQ
    // is class 4, formation 0. TERRFX (class 4, formation 0) Natural / Prepared /
    // Morale: Grass -4/0/0, Trees 2/0/0, Road 1/0/0.
    REQUIRE(bu.hexId == 6134);
    const MapHex& hex = m.set.map.hexes[size_t(61) * size_t(m.set.map.info.ysize) + 34];
    const TerrainDataText text = terrainDataText(bu, hex, unitTypes, m.set.map, tileInfo, terrFx, transFx);
    CHECK(text.height == "Height : 5");
    CHECK(text.cover == "Cvr : -1/0");
    CHECK(text.morale == "Morale : 0");
}

TEST_CASE("corpus: the compact portrait slots match oracle 17 pixel for pixel: plate, portrait at +2,+2, "
          "and the sabres (Evans 3, Porter 3 and a half)",
          "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    // Oracle 17 is BULL2H (#147; re/notes/unit-panel-strip.md "Oracle shots with a thumbnail").
    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL2H.NSC"));
    m.playerSide = 0;
    auto stateIdxOf = [&](int id) {
        const auto& units = m.set.roster.units;
        const auto it = std::find_if(units.begin(), units.end(), [id](const UnitRecord& u) { return u.id == id; });
        REQUIRE(it != units.end());
        const std::optional<int> idx = m.state.stateIndexForRoster(int(it - units.begin()));
        REQUIRE(idx.has_value());
        return *idx;
    };
    const int evans = stateIdxOf(1006), porter = stateIdxOf(2006);  // Evans' Brigade, Porter's Brigade
    const LeaderBoxStats evansBox = leaderBoxStats(m.state, m.state.units[size_t(evans)]);
    const LeaderBoxStats porterBox = leaderBoxStats(m.state, m.state.units[size_t(porter)]);
    CHECK(evansBox.value == std::array<int, 3>{73, 62, 64});   // v 670
    CHECK(porterBox.value == std::array<int, 3>{81, 79, 78});  // v 790
    CHECK(leaderRatingMarks(evansBox) == LeaderRatingMarks{3, false});
    CHECK(leaderRatingMarks(porterBox) == LeaderRatingMarks{3, true});

    BattleHud hud;
    hud.load(paths);
    hud.noteSelection(0, evans);
    hud.noteSelection(1, porter);
    AppContext ctx;
    ctx.paths = paths;
    const IndexedImage fontSheet = loadLbm(paths.picsDir() / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kMenuFontSpec));
    ctx.smallFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kSmallFontSpec));
    Camera cam(m.set.map.info.xsize, m.set.map.info.ysize);
    IndexedFramebuffer fb;
    hud.render(ctx, fb, m, cam);

    // engine/tests/fixtures/oracle17-*-portrait-slot.pgm: the whole 69x58 portrait slot
    // (plate, portrait at +2,+2, sabres) from re/oracle/17-battle-two-panels-vpflag.png
    // (2x, native = port - (4,5)); the oracle's 85 and 73 colours map one to one onto
    // SCRNPART indices. 0 marks a pixel not compared: the minimap window's border
    // covers the right slot's x 58..68, y 0..1.
    for (const auto& [name, x0] :
         {std::pair{"oracle17-left-portrait-slot.pgm", 6}, {"oracle17-right-portrait-slot.pgm", 339}}) {
        const std::vector<uint8_t> fixture = loadOracleFixture(name, 69, 58);
        REQUIRE(fixture.size() == 69u * 58u);
        int compared = 0, differing = 0;
        for (int y = 0; y < 58; ++y)
            for (int x = 0; x < 69; ++x)
                if (const uint8_t want = fixture[size_t(y) * 69 + size_t(x)]; want != 0) {
                    ++compared;
                    differing += fb.pixel(x0 + x, 369 + y) != want;
                }
        CHECK(compared >= 69 * 58 - 22);
        CHECK(differing == 0);
    }
}

// --- Stage 31: the compact strip (re/notes/unit-panel-strip.md) -----------

TEST_CASE("figurine selectors: each ladder's tier boundaries, clamped, +4 at night", "[battle_hud]") {
    // 0049dc70 org: <=55 / <=65 / <=86 / else.
    CHECK(orgFigurineFrame(55, false) == 0);
    CHECK(orgFigurineFrame(56, false) == 1);
    CHECK(orgFigurineFrame(65, false) == 1);
    CHECK(orgFigurineFrame(66, false) == 2);
    CHECK(orgFigurineFrame(86, false) == 2);
    CHECK(orgFigurineFrame(87, false) == 3);
    // 0049dbb0 health: <=40 / <=60 / <=86 / else.
    CHECK(healthFigurineFrame(40, false) == 0);
    CHECK(healthFigurineFrame(41, false) == 1);
    CHECK(healthFigurineFrame(60, false) == 1);
    CHECK(healthFigurineFrame(61, false) == 2);
    CHECK(healthFigurineFrame(86, false) == 2);
    CHECK(healthFigurineFrame(87, false) == 3);
    // 0049daf0 morale: <=45 / <=60 / <=71 / else.
    CHECK(moraleFigurineFrame(45, false) == 0);
    CHECK(moraleFigurineFrame(46, false) == 1);
    CHECK(moraleFigurineFrame(60, false) == 1);
    CHECK(moraleFigurineFrame(61, false) == 2);
    CHECK(moraleFigurineFrame(71, false) == 2);
    CHECK(moraleFigurineFrame(72, false) == 3);
    // Out of range clamps instead of asserting.
    CHECK(orgFigurineFrame(-5, false) == 0);
    CHECK(moraleFigurineFrame(150, false) == 3);
    // Night adds 4.
    CHECK(orgFigurineFrame(0, true) == 4);
    CHECK(healthFigurineFrame(61, true) == 6);
    CHECK(moraleFigurineFrame(100, true) == 7);
}

TEST_CASE("type card: UNITTYPE \"4th dude\" clamped to 0..13, +13 at night", "[battle_hud]") {
    SpreadTable t;
    t.header = {"ID", "4th dude"};
    t.rows = {{"1001", "5"}, {"1002", "-1"}, {"1003", "13"}, {"1004", "20"}};
    auto frame = [&](int row, bool night) {
        BattleUnit u;
        u.unitTypeIdx = row;
        return unitTypeCardFrame(u, t, night);
    };
    CHECK(frame(0, false) == 5);
    CHECK(frame(1, false) == 0);
    CHECK(frame(2, false) == 13);
    CHECK(frame(3, false) == 13);
    CHECK(frame(0, true) == 18);
    CHECK(frame(3, true) == 26);
}

TEST_CASE("meter fill tier: FUN_0047a0c0's <40 / 40-59 / >=60", "[battle_hud]") {
    CHECK(meterFillTier(0) == 0);
    CHECK(meterFillTier(39) == 0);
    CHECK(meterFillTier(40) == 1);
    CHECK(meterFillTier(59) == 1);
    CHECK(meterFillTier(60) == 2);
}

TEST_CASE("compact strip: icon column, figurines and type card from each panel's own cells",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    SpreadTable types;
    types.header = {"ID", "4th dude"};
    types.rows = {{"1001", "9"}};
    hud.attachCombatTables(&types, nullptr);  // the card needs only UNITTYPE; no FP

    for (int side = 0; side < 2; ++side) {
        UnitRecord u = makeUnit(1, side, 99999, 99999, 0, 18, 31);
        BattleModel m = makeModel(side, {u});
        BattleUnit& bu = m.state.units[0];
        bu.unitTypeIdx = 0;
        bu.stat7 = 60;  // org tier 1
        bu.stat8 = 90;  // health tier 3
        bu.stat9 = 50;  // morale tier 1
        const IndexedFramebuffer fb = renderPanel(h, hud, m, side);
        const int sx = kStatX[side], sy = kStatY;
        INFO("side " << side);
        CHECK(fb.pixel(sx, sy) == kPlateFill[side]);                        // each panel's own plate
        CHECK(fb.pixel(sx + 144, sy + 59) == kPlateFill[side]);
        CHECK(fb.pixel(sx + 3 + 27, sy + 4) == kIconFill[side][0]);       // boot
        CHECK(fb.pixel(sx + 3 + 27, sy + 0x16) == kIconFill[side][1]);    // supply (no pips: supply 0)
        CHECK(fb.pixel(sx + 3 + 27, sy + 0x27 + 16) == kIconFill[side][2]);  // rifleman
        CHECK(fb.pixel(sx + 0x20, sy + 4) == figurineIndex(3 * side + 0, 1));  // org
        CHECK(fb.pixel(sx + 0x3c, sy + 4) == figurineIndex(3 * side + 1, 3));  // health
        CHECK(fb.pixel(sx + 0x58 + 19, sy + 55) == figurineIndex(3 * side + 2, 1));  // morale
        CHECK(fb.pixel(sx + 0x73, sy + 4) == cardIndex(side, 9));
        // Strength (20) paints after the card, so its digits sit on top.
        CHECK(fb.pixel(sx + 0x73 + 18, sy + 0x30) == Harness::digitIndex(0));
        CHECK(fb.pixel(sx + 0x73 + 12, sy + 0x30) == Harness::digitIndex(2));
    }
}

TEST_CASE("an empty panel draws nothing over the stat sub-rect (FUN_0049afd0 returns early)",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    Camera cam(10, 10);
    for (const bool expand : {false, true}) {
        if (expand) REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
        IndexedFramebuffer fb;
        hud.render(h.ctx, fb, m, cam);
        for (int side = 0; side < 2; ++side) {
            INFO("side " << side << " expanded " << expand);
            bool onlyBackground = true;
            for (int y = kStatY; y < kStatY + 60; ++y)
                for (int x = kStatX[side]; x < kStatX[side] + 145; ++x)
                    if (fb.pixel(x, y) != kBackgroundFill) onlyBackground = false;
            CHECK(onlyBackground);
        }
    }
}

TEST_CASE("compact strip: night is read per paint from the turn schedule, not fixed at load",
         "[battle_hud]") {
    Harness h;
    // TURNTIME.TXT rows 0-1 day, row 2 night (column 1 == 1); firstTurn.hour 0,
    // so turn 1 is row 0 and turn 3 is row 2.
    fs::create_directories(h.dir / "SPREAD");
    cwg2::test::writeTextFile(h.dir / "SPREAD" / "TURNTIME.TXT", "6\t0\n7\t0\n8\t1\n");
    BattleHud hud;
    hud.load(h.ctx.paths);
    SpreadTable types;
    types.header = {"ID", "4th dude"};
    types.rows = {{"1001", "2"}};
    hud.attachCombatTables(&types, nullptr);
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    m.set.info.firstTurn.hour = 0;
    m.state.units[0].unitTypeIdx = 0;
    m.state.units[0].stat7 = 100;
    const int sx = kStatX[0], sy = kStatY;

    m.state.turn = 1;
    IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    CHECK(fb.pixel(sx + 0x20, sy + 4) == figurineIndex(0, 3));
    CHECK(fb.pixel(sx + 0x73, sy + 4) == cardIndex(0, 2));

    m.state.turn = 3;  // the schedule turns night mid-battle
    fb = renderPanel(h, hud, m, 0);
    CHECK(fb.pixel(sx + 0x20, sy + 4) == figurineIndex(0, 7));
    CHECK(fb.pixel(sx + 0x73, sy + 4) == cardIndex(0, 15));
}

TEST_CASE("compact strip: supply pips are supply/5 full groups then supply%5 singles", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    for (int side = 0; side < 2; ++side) {
        UnitRecord u = makeUnit(1, side, 99999, 99999, 0, 18, 31);
        BattleModel m = makeModel(side, {u});
        m.state.units[0].supply = 12;  // 2 full at x+7, x+12; 2 singles at x+17, x+20
        const IndexedFramebuffer fb = renderPanel(h, hud, m, side);
        const int sx = kStatX[side], y = kStatY + 0x1a;
        INFO("side " << side);
        // Each pip's column 0 is keyed out, so its ink starts one pixel in.
        CHECK(fb.pixel(sx + 7, y) == kIconFill[side][1]);
        CHECK(fb.pixel(sx + 8, y) == kPipFullFill[side]);
        CHECK(fb.pixel(sx + 13, y + 11) == kPipFullFill[side]);
        CHECK(fb.pixel(sx + 18, y) == kPipSingleFill[side]);
        CHECK(fb.pixel(sx + 21, y) == kPipSingleFill[side]);
        CHECK(fb.pixel(sx + 24, y) == kPipSingleFill[side]);  // second single's last column
        CHECK(fb.pixel(sx + 25, y) == kIconFill[side][1]);
        CHECK(fb.pixel(sx + 8, y + 12) != kPipFullFill[side]);
    }
}

TEST_CASE("compact strip: meters stamp (value+1)/2 rows up from y+0x37, org and health in the FUN_0047a0c0 "
          "colour and morale in FUN_0047a030's",
         "[battle_hud][stage37]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    BattleUnit& bu = m.state.units[0];
    bu.stat7 = 90;  // org: high, 45 rows
    bu.stat8 = 39;  // health: low, 20 rows
    bu.stat9 = 10;  // morale: (4 * 10 + 1) * 0.004 = 0.164, not above 1.2: low, 5 rows
    const int sx = kStatX[0], base = kStatY + 0x37;
    // Without the combat tables the morale fill is skipped, like FP.
    CHECK(barRows(renderPanel(h, hud, m, 0), sx + 0x6d, base,
                  {kMeterFillByTier[0], kMeterFillByTier[1], kMeterFillByTier[2]}) == 0);
    // Class 1, "Charge?" 0 (no column), weapon 501 (Range 0): base 1.2, strong test 0.2 + 1.2.
    SpreadTable types;
    types.header = {"ID", "class"};
    types.rows = {{"1001", "1"}};
    const SpreadTable weapons = cwg2::rules_test::makeWeapons();
    hud.attachCombatTables(&types, &weapons);
    bu.unitTypeIdx = 0;
    bu.weaponIdx = 0;
    const IndexedFramebuffer fb = renderPanel(h, hud, m, 0);

    CHECK(barRows(fb, sx + 0x35, base, {kMeterFillByTier[2]}) == 45);
    CHECK(barRows(fb, sx + 0x51, base, {kMeterFillByTier[0]}) == 20);
    CHECK(barRows(fb, sx + 0x6d, base, {kMeterFillByTier[0]}) == 5);
    // Frames above each fill, from y+4.
    CHECK(fb.pixel(sx + 0x35, kStatY + 4) == kMeterFrameFill);
    CHECK(fb.pixel(sx + 0x51 + 2, base - 20) == kMeterFrameFill);
    CHECK(fb.pixel(sx + 0x6d, base - 5) == kMeterFrameFill);

    // "Charge?" reads 0, so the strong test is 00464d50(u, 0.2) against 1.4. Leaderless,
    // the u8 slot reads 1: stat9 76 gives 1.22 (mid), 87 gives 1.396 (mid), 88 gives 1.412 (high).
    bu.stat9 = 76;
    CHECK(barRows(renderPanel(h, hud, m, 0), sx + 0x6d, base, {kMeterFillByTier[1]}) == 38);
    bu.stat9 = 87;
    CHECK(barRows(renderPanel(h, hud, m, 0), sx + 0x6d, base, {kMeterFillByTier[1]}) == 44);
    bu.stat9 = 88;
    CHECK(barRows(renderPanel(h, hud, m, 0), sx + 0x6d, base, {kMeterFillByTier[2]}) == 44);

    // A zero stat stamps nothing.
    bu.stat9 = 0;
    CHECK(barRows(renderPanel(h, hud, m, 0), sx + 0x6d, base, {kMeterFillByTier[0]}) == 0);
}

// FUN_0047a030's strong test by UNITTYPE "Charge?" (47a05e): 00464ca0 when set, 00464d50(u, 0.2) when 0. Each
// unit fails exactly one of the two, so a swapped branch moves its tier. Leaderless: both slots read 1.
TEST_CASE("morale fill tier: the strong test follows UNITTYPE \"Charge?\" (FUN_0047a030 47a05e)",
          "[battle_hud][stage37]") {
    SpreadTable types;
    types.header = {"ID", "MP", "class", "Stack", "Charge?"};
    types.rows = {{"9001", "5", "1", "1", "0"}, {"9005", "5", "5", "1", "1"}};
    const SpreadTable weapons = cwg2::rules_test::makeWeapons();
    const auto tier = [&](int typeIdx, int formation, int stat7, int stat9) {
        BattleState st;
        BattleUnit u;
        u.unitTypeIdx = typeIdx;
        u.formation = formation;
        u.stat7 = stat7;
        u.stat9 = stat9;
        st.addUnit(u);
        return moraleFillTier(st, 0, types, weapons);
    };
    // "Charge?" 0, class 1: attack number (4*99+1)*0.004 = 1.588 > 1.4 (high), though readiness (4*20+1)*0.004
    // = 0.324 is short of 1.4 - 0.3.
    CHECK(tier(0, 1, 20, 99) == 2);
    // "Charge?" 1, class 5 in formation 0: 00464ca0's threshold 1.2 < (4*78+1)*0.004 = 1.252 with readiness
    // 1.588 (high), though 1.252 is not above 0.2 + 1.1.
    CHECK(tier(1, 0, 99, 78) == 2);
    // Each low on the other test alone: mid.
    CHECK(tier(0, 1, 99, 80) == 1);  // 1.284: above 1.2, not 1.4
    CHECK(tier(1, 0, 20, 99) == 1);  // readiness 0.324 short of 0.9
}

// #130 with #103: re/notes/unit-panel-strip.md "#130. Evidence". Oracle 13's BULL1 1003 (class 4,
// "Charge?" 0, u8 83) is green at its refreshed 77; 2012 (68) and 1006 (71), both "Charge?" 1, are green
// at the carried 90 and mid once refreshed, so the colour needs the store.
TEST_CASE("corpus: BULL1's morale fill, 1003 high at 77, 2012 and 1006 high at 90 and mid once refreshed "
          "(FUN_0047a030)", "[battle_hud][corpus][stage37]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    const cwg2::test::CorpusRuleTables tables = cwg2::test::loadCorpusRuleTables(paths);
    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    const auto tier = [&](int rosterId, std::optional<int> refreshed) {
        const std::optional<int> idx = unitIndexByRosterId(m.state, m.set.roster, rosterId);
        REQUIRE(idx.has_value());
        REQUIRE(m.state.units[size_t(*idx)].stat9 == 90);
        if (refreshed) {
            refreshUnitMorale(m.state, *idx, tables.view(m.set.map));
            CHECK(m.state.units[size_t(*idx)].stat9 == *refreshed);
        }
        return moraleFillTier(m.state, *idx, tables.unitTypes, tables.weapons);
    };
    CHECK(tier(2012, std::nullopt) == 2);
    CHECK(tier(1006, std::nullopt) == 2);
    CHECK(tier(1003, 77) == 2);
    CHECK(tier(2012, 68) == 1);
    CHECK(tier(1006, 71) == 1);
}

TEST_CASE("compact strip: strength bar layers men*84/origMen under effective*84/origMen",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 100);
    BattleModel m = makeModel(0, {u});
    BattleUnit& bu = m.state.units[0];
    const int x = kStatX[0] + 0x88, base = kStatY + 0x2e;

    // men 100/100 -> 84 -> 42 rows; effective = round(0.25*0.25*100) = 6 -> 6*84/100 = 5 -> 3 rows.
    bu.stat7 = bu.stat8 = 0;
    IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    CHECK(barRows(fb, x, base, {kStrengthEffFill}) == 3);
    CHECK(barRows(fb, x, base, {kStrengthEffFill, kStrengthMenFill}) == 42);
    CHECK(fb.pixel(x + 3, base - 41) == kStrengthMenFill);

    // men 50 of 100 at full stats: both layers 42 -> 21 rows.
    bu.stat7 = bu.stat8 = 100;
    bu.men = 50;
    fb = renderPanel(h, hud, m, 0);
    CHECK(barRows(fb, x, base, {kStrengthEffFill}) == 21);
    CHECK(barRows(fb, x, base, {kStrengthEffFill, kStrengthMenFill}) == 21);

    // origMen 0 reads as full: 84 -> 42 rows of the effective layer.
    bu.origMen = 0;
    fb = renderPanel(h, hud, m, 0);
    CHECK(barRows(fb, x, base, {kStrengthEffFill}) == 42);
}

TEST_CASE("compact strip: a missing WEAPPART or SCRNPART drops that art but keeps the numbers",
         "[battle_hud]") {
    Harness h;
    fs::remove(h.dir / "PICS" / "WEAPPART.LBM");
    BattleHud hud;
    hud.load(h.ctx.paths);
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    m.state.units[0].stat7 = 100;
    IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    CHECK_FALSE(rectHasIndex(fb, kStatX[0] + 0x20, kStatY + 4, 20, 52, figurineIndex(0, 3)));
    CHECK(fb.pixel(kStatX[0] + 0x35, kStatY + 4) == kMeterFrameFill);  // SCRNPART art still draws
    CHECK(rectHasIndex(fb, kStatX[0], kStatY + 7, 18, 8, Harness::digitIndex(8)));

    fs::remove(h.dir / "PICS" / "SCRNPART.LBM");
    BattleHud bare;
    bare.load(h.ctx.paths);
    fb = renderPanel(h, bare, m, 0);
    CHECK_FALSE(rectHasIndex(fb, kStatX[0], kStatY, 145, 60, kMeterFrameFill));
    CHECK(rectHasIndex(fb, kStatX[0], kStatY + 7, 18, 8, Harness::digitIndex(8)));
}

TEST_CASE("Stage 8: a left click on a panel's stat sub-rect toggles that side's expanded view; "
         "right-click and off-target clicks don't; each side toggles independently",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    // Both panels hold a unit: an empty panel's click only turns the view on
    // (the empty-panel test below).
    hud.noteSelection(0, 0);
    hud.noteSelection(1, 0);

    CHECK_FALSE(hud.expandedView(0));
    CHECK_FALSE(hud.expandedView(1));

    // Left panel's statRect center: (77+222)/2=149, (368+428)/2=398.
    CHECK(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
    CHECK(hud.expandedView(0));
    CHECK_FALSE(hud.expandedView(1));  // the OTHER side is untouched

    CHECK(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));  // clicking again flips it back
    CHECK_FALSE(hud.expandedView(0));

    // Right-click: NOT a toggle gesture (right-click is reserved for unit
    // selection everywhere else in this HUD/map -- battlefield.md's
    // "Selection model" -- so the stat rect must not double as both).
    hud.handleEvent(UiEvent::mouseDown(149, 398, /*right=*/true), cam);
    CHECK_FALSE(hud.expandedView(0));

    // A click on the bottom bar but OUTSIDE either stat sub-rect (left
    // panel's own body, x=10 -- well clear of statRect's x=77..222) doesn't
    // toggle anything.
    hud.handleEvent(UiEvent::mouseDown(10, 436), cam);
    CHECK_FALSE(hud.expandedView(0));
    CHECK_FALSE(hud.expandedView(1));

    // Right panel's statRect center: (410+555)/2=482, same y=398.
    CHECK(hud.handleEvent(UiEvent::mouseDown(482, 398), cam));
    CHECK(hud.expandedView(1));
    CHECK_FALSE(hud.expandedView(0));
}

TEST_CASE("Stage 33: each panel row toggles on its own sub-rect; toggle-all flips the three rows "
          "independently and leaves the other side alone",
          "[battle_hud]") {
    using Row = BattleHud::PanelRow;
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    hud.noteSelection(0, 0);
    hud.noteSelection(1, 0);
    auto rows = [&](int side) {
        return std::array<bool, 3>{hud.rowExpanded(side, Row::kLeader), hud.rowExpanded(side, Row::kStat),
                                   hud.rowExpanded(side, Row::kTerrain)};
    };
    CHECK(rows(0) == std::array<bool, 3>{false, false, false});

    // Left portrait rect (6,369,69,58), terrain rect (226,369,75,34); right
    // panel rects sit 333 px further right (320 + 13).
    CHECK(hud.handleEvent(UiEvent::mouseDown(40, 398), cam));
    CHECK(rows(0) == std::array<bool, 3>{true, false, false});
    CHECK(hud.handleEvent(UiEvent::mouseDown(263, 386), cam));
    CHECK(rows(0) == std::array<bool, 3>{true, false, true});
    CHECK(hud.handleEvent(UiEvent::mouseDown(40, 398), cam));
    CHECK(rows(0) == std::array<bool, 3>{false, false, true});
    hud.handleEvent(UiEvent::mouseDown(40, 398, /*right=*/true), cam);
    CHECK(rows(0) == std::array<bool, 3>{false, false, true});
    CHECK(hud.handleEvent(UiEvent::mouseDown(263 + 333, 386), cam));
    CHECK(rows(1) == std::array<bool, 3>{false, false, true});

    // {1, 2, 1} -> {2, 1, 2}: no sync.
    hud.handleEvent(UiEvent::mouseDown(263, 386), cam);
    hud.handleEvent(UiEvent::mouseDown(149, 398), cam);
    REQUIRE(rows(0) == std::array<bool, 3>{false, true, false});
    hud.toggleAllRows(0);
    CHECK(rows(0) == std::array<bool, 3>{true, false, true});
    CHECK(rows(1) == std::array<bool, 3>{false, false, true});
    hud.toggleAllRows(0);
    CHECK(rows(0) == std::array<bool, 3>{false, true, false});

    // An empty panel (row states 0) goes to all on, and stays on.
    hud.noteSelection(1, -1);
    hud.toggleAllRows(1);
    CHECK(rows(1) == std::array<bool, 3>{true, true, true});
    hud.toggleAllRows(1);
    CHECK(rows(1) == std::array<bool, 3>{true, true, true});
}

// --- Stage 34 #144: the toggle hover hints (unit-panel-strip.md "Toggle hints") ---

namespace {
// Stat element origins: left (77, 368), right (410, 368). Portrait / terrain
// centres as in the Stage 33 test; the right panel sits 333 px further right.
constexpr int kStatTopBandY = 368 + 1;  // above the inner areas' y 4..0x38
std::string hoverAt(BattleHud& hud, Camera& cam, int x, int y) {
    hud.handleEvent(UiEvent::mouseMove(x, y), cam);
    return hud.messageText();
}
// Leaves every area first (the map), so the hint is recomputed on entry.
std::string enterAt(BattleHud& hud, Camera& cam, int x, int y) {
    hud.handleEvent(UiEvent::mouseMove(320, 100), cam);
    return hoverAt(hud, cam, x, y);
}
}  // namespace

TEST_CASE("#144 [RE 0043d060, 0042a150]: the portrait, stat and terrain areas show strings 104, 103 and "
          "106 on both panels; the stat block's inner areas, registered first, win over 103",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    hud.noteSelection(0, 0);
    hud.noteSelection(1, 0);
    for (const int dx : {0, 333}) {
        CAPTURE(dx);
        CHECK(enterAt(hud, cam, 40 + dx, 398) == "Toggle Leader Data");
        CHECK(enterAt(hud, cam, 263 + dx, 386) == "Toggle Terrain Data");
        CHECK(enterAt(hud, cam, 149 + dx, kStatTopBandY) == "Toggle Unit Data");
        CHECK(enterAt(hud, cam, 77 + 1 + dx, 398) == "Toggle Unit Data");     // the 3 px left column
        CHECK(enterAt(hud, cam, 77 + 0x20 + dx, 398) == "Toggle Unit Data");  // the gap at +0x20
        CHECK(enterAt(hud, cam, 149 + dx, 398) == "Unit's Health");
        CHECK(enterAt(hud, cam, 77 + 10 + dx, 398) == "Unit's Supply Points");
        CHECK(enterAt(hud, cam, 10 + dx, 436).empty());                       // the panel, no area
        // Inclusive inner bounds: 0x408's right edge x 0x1f, 0x402's bottom edge y 0x38; the band
        // below y 0x38 is the stat block's own.
        CHECK(enterAt(hud, cam, 77 + 0x1f + dx, 368 + 10) == "Movement Points Remaining");
        CHECK(enterAt(hud, cam, 77 + 0x30 + dx, 368 + 0x38) == "Unit's Organization");
        CHECK(enterAt(hud, cam, 77 + 0x30 + dx, 368 + 0x39) == "Toggle Unit Data");
    }

    // The minimap window floats above the panels: over it, no panel hint.
    hud.resetMinimap(30, 30);
    const Rect mm = hud.minimapRect();
    hud.handleEvent(UiEvent::mouseDown(mm.x + 5, mm.y + 2), cam);
    hud.handleEvent(UiEvent::mouseMove(5, 370), cam);
    hud.handleEvent(UiEvent::mouseUp(5, 370), cam);
    REQUIRE(hud.minimapRect().contains(40, 398));
    CHECK(enterAt(hud, cam, 40, 398).empty());

    // The whole minimap window takes a click, its frame included: the portrait
    // zone under the frame's left column does not toggle.
    hud.handleEvent(UiEvent::mouseDown(hud.minimapRect().x + 5, hud.minimapRect().y + 2), cam);
    hud.handleEvent(UiEvent::mouseMove(25, 370), cam);
    hud.handleEvent(UiEvent::mouseUp(25, 370), cam);
    const Rect frame = hud.minimapRect();
    const int fx = frame.x, fy = 400;
    REQUIRE(frame.contains(fx, fy));
    REQUIRE_FALSE(hud.minimapContentRect().contains(fx, fy));
    REQUIRE(fx >= 6);
    REQUIRE(fx < 6 + 69);  // inside the left portrait zone
    REQUIRE(fy >= 369);
    REQUIRE(fy < 369 + 58);
    CHECK(hud.handleEvent(UiEvent::mouseDown(fx, fy), cam));
    CHECK_FALSE(hud.rowExpanded(0, BattleHud::PanelRow::kLeader));
}

TEST_CASE("#148: inner stat hints and both name strips use the first registered area", "[battle_hud]") {
    BattleHud hud;
    Camera cam(10, 10);
    for (int side : {0, 1}) {
        CAPTURE(side);
        hud.noteSelection(side, 0);
        const int dx = side * 333;
        const auto stat = [&](int x, int y) { return hoverAt(hud, cam, 77 + dx + x, 368 + y); };
        CHECK(stat(3, 0x15) == "Movement Points Remaining");
        CHECK(stat(3, 0x16) == "Unit's Supply Points");
        CHECK(stat(3, 0x26) == "Unit's Firepower");
        CHECK(stat(0x21, 4) == "Unit's Organization");
        CHECK(stat(0x3d, 4) == "Unit's Health");
        CHECK(stat(0x5a, 4) == "Unit's Morale");
        CHECK(stat(0x90, 4) == "Unit Type");
        CHECK(hoverAt(hud, cam, 120 + dx, 428) == "Toggle Unit Data"); // stat bottom edge wins
        CHECK(hoverAt(hud, cam, 120 + dx, 429) == "Change Unit's Name");
        CHECK(hoverAt(hud, cam, 20 + dx, 428) == "Change Leader's Name");
        hud.toggleAllRows(side);
        CHECK(stat(0x21, 4).empty());
        CHECK(hoverAt(hud, cam, 110 + dx, 438) == "Change Leader's Name");
        CHECK(hoverAt(hud, cam, 111 + dx, 438).empty());
        CHECK(hoverAt(hud, cam, 210 + dx, 438) == "Change Unit's Name");
    }
}

TEST_CASE("#148: either mode icon uses the selected unit on entry", "[battle_hud]") {
    SpreadTable types;
    types.header = {"ID", "Class", "MP", "Charge?"};
    types.rows = {{"9001", "1", "10", "1"}};
    BattleHud hud;
    hud.attachCombatTables(&types, nullptr);
    Camera cam(10, 10);
    BattleModel m = makeModel(0, {makeUnit(1, 0, 99999, 99999, 303, 10, 100),
                                  makeUnit(2, 1, 99999, 99999, 304, 10, 100)});
    BattleUnit& unit = m.state.units[0];
    unit.unitTypeIdx = 0;
    unit.mp = 10;
    unit.supply = 5;
    const auto hover = [&](int side) {
        const Rect r = BattleHud::modeIconRect(side);
        hud.handleEvent(UiEvent::mouseMove(r.x + 5, r.y + 5), cam, &m);
        return hud.messageText();
    };
    CHECK(hover(0).empty());
    m.selectedUnit = 0;
    CHECK(hover(1) == "LC - Order a Charge");
    unit.outcomeCode = kOutcomeRouted;
    CHECK(hover(1) == "LC - Order a Charge");  // same area, still latched
    CHECK(hover(0) == "LC - Rally this Routed Unit");
    unit.mp = 0;
    CHECK(hover(1).empty());
}

TEST_CASE("#144 [RE input_IsHoverCmdBlocked 0042ae30]: no hint while that panel's stat row is expanded, "
          "nor over the other side's empty panel; the playing side's empty panel still shows them",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    hud.setCurrentSide(0);
    // Both panels empty: the playing side's (left) still shows, the other's doesn't.
    CHECK(enterAt(hud, cam, 40, 398) == "Toggle Leader Data");
    CHECK(enterAt(hud, cam, 40 + 333, 398).empty());
    hud.noteSelection(1, 0);
    CHECK(enterAt(hud, cam, 40 + 333, 398) == "Toggle Leader Data");

    hud.noteSelection(0, 0);
    hud.toggleAllRows(0);  // rows 0-2 all on: the stat row is expanded
    REQUIRE(hud.expandedView(0));
    CHECK(enterAt(hud, cam, 40, 398).empty());
    CHECK(enterAt(hud, cam, 263, 386).empty());
    CHECK(enterAt(hud, cam, 149, kStatTopBandY).empty());
    CHECK(enterAt(hud, cam, 263 + 333, 386) == "Toggle Terrain Data");  // the other panel is its own
}

TEST_CASE("#144 [RE 0044fa80, 00478560:74-75]: the hint is latched on entering an area; a stat click "
          "resets it until the pointer enters another area, a portrait click doesn't",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    hud.noteSelection(0, 0);

    CHECK(hoverAt(hud, cam, 149, kStatTopBandY) == "Toggle Unit Data");
    hud.handleEvent(UiEvent::mouseDown(149, kStatTopBandY), cam);
    REQUIRE(hud.expandedView(0));
    CHECK(hud.messageText().empty());
    hud.handleEvent(UiEvent::mouseDown(149, kStatTopBandY), cam);  // collapse: still reset
    REQUIRE_FALSE(hud.expandedView(0));
    CHECK(hoverAt(hud, cam, 150, kStatTopBandY).empty());  // same area: no redispatch
    CHECK(hoverAt(hud, cam, 10, 436).empty());
    CHECK(hoverAt(hud, cam, 149, kStatTopBandY) == "Toggle Unit Data");  // re-entered

    CHECK(hoverAt(hud, cam, 40, 398) == "Toggle Leader Data");
    hud.handleEvent(UiEvent::mouseDown(40, 398), cam);
    REQUIRE(hud.rowExpanded(0, BattleHud::PanelRow::kLeader));
    CHECK(hud.messageText() == "Toggle Leader Data");

    // The right stat zone (0x351, 44e19c-44e1be) does not reset the bar.
    hud.noteSelection(1, 0);
    CHECK(hoverAt(hud, cam, 149 + 333, kStatTopBandY) == "Toggle Unit Data");
    hud.handleEvent(UiEvent::mouseDown(149 + 333, kStatTopBandY), cam);
    REQUIRE(hud.expandedView(1));
    CHECK(hud.messageText() == "Toggle Unit Data");
}

TEST_CASE("#144 [RE 00434b70, 0044fa80]: an AI status write replaces a latched hint, which stays away while "
          "the pointer stays in its area; leaving every area blanks the bar",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    hud.noteSelection(0, 0);

    CHECK(hoverAt(hud, cam, 40, 398) == "Toggle Leader Data");
    hud.setStatusText("Computer status");
    CHECK(hud.messageText() == "Computer status");
    CHECK(hoverAt(hud, cam, 41, 399) == "Computer status");  // same area: no redispatch
    CHECK(hoverAt(hud, cam, 10, 436).empty());               // no area: blank, the status too

    hud.setMapHint("a map hint");
    CHECK(hoverAt(hud, cam, 40, 398) == "Toggle Leader Data");
    CHECK(hoverAt(hud, cam, 10, 436).empty());
}

// --- Stage 33: the leader box (FUN_0049ba10) ------------------------------

TEST_CASE("leaderBoxStats: the attached commander only for a current-side unit; rescale, clamp and "
          "delta per stat",
          "[battle_hud]") {
    BattleState s;
    LeaderState own;
    own.u6 = 86;
    own.u7 = 81;
    own.u8 = 83;
    own.health = 99;
    LeaderState commander;
    commander.u6 = 50;
    commander.u7 = 60;
    commander.u8 = 99;
    commander.health = 60;  // factor 100 + (60 - 99) / 2 = 81
    s.leaders = {own, commander};
    s.orgs.resize(1);
    s.orgs[0].commanderIdx = 1;
    BattleUnit bu;
    bu.side = 0;
    bu.leaderIdx = 0;
    bu.attachedOrgIdx = 0;

    s.currentSide = 0;  // own side: 0044b220 / 0044b7a0 take the commander
    LeaderBoxStats box = leaderBoxStats(s, bu);
    CHECK(box.leaderIdx == 1);
    CHECK(box.value == std::array<int, 3>{40, 48, 80});  // 50*81/100, 60*81/100, 99*81/100
    CHECK(box.delta == std::array<int, 3>{-10, -12, -19});
    CHECK(box.health == 60);

    s.currentSide = 1;  // enemy side: the unit's own leader, health 99 -> identity
    box = leaderBoxStats(s, bu);
    CHECK(box.leaderIdx == 0);
    CHECK(box.value == std::array<int, 3>{86, 81, 83});
    CHECK(box.delta == std::array<int, 3>{0, 0, 0});
    CHECK(box.health == 99);
    // 0044aed0 has no side gate: combat still reads the commander.
    CHECK(leaderInfluenceValue(s, bu, LeaderInfluenceSlot::kMoraleBlend) == 40.0);

    // Clamp both B and I to 1..99; health above 99 raises I (the olive case).
    s.leaders[0].u6 = 0;
    s.leaders[0].u7 = 120;
    s.leaders[0].u8 = 50;
    s.leaders[0].health = 119;  // factor 110
    box = leaderBoxStats(s, bu);
    CHECK(box.value == std::array<int, 3>{1, 99, 55});
    CHECK(box.delta == std::array<int, 3>{0, 0, 5});

    bu.attachedOrgIdx = -1;
    bu.leaderIdx = -1;  // no leader: 1s and no Hlth
    box = leaderBoxStats(s, bu);
    CHECK(box.leaderIdx == -1);
    CHECK(box.value == std::array<int, 3>{1, 1, 1});
    CHECK(box.delta == std::array<int, 3>{0, 0, 0});
    CHECK_FALSE(box.health.has_value());
}

TEST_CASE("leaderBoxDeltaX: +0x31 for 1..9, >= 10 and -9..-1; +0x2f for <= -10; nothing at 0",
          "[battle_hud]") {
    for (const int d : {1, 9, 10, 42, -1, -9}) CHECK(leaderBoxDeltaX(d) == 0x31);
    for (const int d : {-10, -19, -98}) CHECK(leaderBoxDeltaX(d) == 0x2f);
    CHECK(leaderBoxDeltaX(0) == std::nullopt);
}

TEST_CASE("leader box: row 0 draws the state-2 plate, right-aligned labels, values and the signed "
          "deltas in the olive and red strips; the name slot shows the rank",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    LeaderRecord ldr;
    ldr.id = 1;
    ldr.name = "A";  // 10px
    BattleModel m = makeModel(0, {makeUnit(1, 0, /*leaderId=*/1, 99999, 0, 18, 31)}, {ldr});
    LeaderState& L = m.state.leaders[0];
    L.u6 = 50;   // health 119 (factor 110): I 55, delta +5 (olive)
    L.u7 = 99;   // I 99 (clamped), delta 0
    L.u8 = 10;   // I 11, delta +1
    L.health = 119;
    m.set.ranks.rows = {RankRow{1008, {"1008", "ABCDEFGH"}}};  // 80px
    L.rankIdx = 0;
    Camera cam(10, 10);
    const int px = 6, py = 369;
    auto cellIs = [](const IndexedFramebuffer& fb, int x, int y, uint8_t index) {
        return fb.pixel(x, y + 2) == index && fb.pixel(x + 5, y + 2) == index;
    };

    const IndexedFramebuffer portrait = renderPanel(h, hud, m, 0);
    CHECK_FALSE(rectHasIndex(portrait, px, py, 69, 58, kLeaderPlateFill[0]));
    CHECK(portrait.pixel(7 + 5, 428 + 3) == kFontInk);    // leader name "A"
    CHECK(portrait.pixel(7 + 60, 428 + 3) != kFontInk);

    REQUIRE(hud.handleEvent(UiEvent::mouseDown(40, 398), cam));
    const IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    CHECK(fb.pixel(px, py) == kLeaderPlateFill[0]);
    CHECK(fb.pixel(px + 68, py + 57) == kLeaderPlateFill[0]);
    for (const int y : {5, 0x10, 0x1b, 0x26}) {
        CHECK(fb.pixel(px + 0x1e, y + py) == kFontInk);  // label ends at +0x20 - 2
        CHECK(fb.pixel(px + 0x1f, y + py) == kLeaderPlateFill[0]);
    }
    // Infl 55 +5 olive; Org 99, no delta; Loyl 11 +1 olive; Hlth 119 in a w2 field.
    CHECK(cellIs(fb, px + 0x22, py + 5, Harness::digitIndex(5)));
    CHECK(cellIs(fb, px + 0x28, py + 5, Harness::digitIndex(5)));
    CHECK(fb.pixel(px + 0x31, py + 5 + 2) == kLeaderPlateFill[0]);  // the pad cell is empty
    CHECK(cellIs(fb, px + 0x37, py + 5, Harness::oliveIndex(5)));
    CHECK(cellIs(fb, px + 0x28, py + 0x10, Harness::digitIndex(9)));
    CHECK_FALSE(rectHasIndex(fb, px + 0x2f, py + 0x10, 0x14, 8, Harness::redIndex(0)));
    CHECK(fb.pixel(px + 0x37, py + 0x10 + 2) == kLeaderPlateFill[0]);
    CHECK(cellIs(fb, px + 0x22, py + 0x1b, Harness::digitIndex(1)));
    CHECK(cellIs(fb, px + 0x37, py + 0x1b, Harness::oliveIndex(1)));
    CHECK(cellIs(fb, px + 0x22, py + 0x26, Harness::digitIndex(1)));
    CHECK(cellIs(fb, px + 0x28, py + 0x26, Harness::digitIndex(1)));
    CHECK(cellIs(fb, px + 0x2e, py + 0x26, Harness::digitIndex(9)));
    CHECK(fb.pixel(px + 0x37, py + 0x26 + 2) == kLeaderPlateFill[0]);  // Hlth has no delta
    // The leader slot shows the rank name.
    CHECK(fb.pixel(7 + 60, 428 + 3) == kFontInk);

    // A two-digit positive delta fills both cells from +0x31: u6 50 at health
    // 139 (factor 120) -> I 60, +10.
    L.health = 139;
    const IndexedFramebuffer olive10 = renderPanel(h, hud, m, 0);
    CHECK(cellIs(olive10, px + 0x31, py + 5, Harness::oliveIndex(1)));
    CHECK(cellIs(olive10, px + 0x37, py + 5, Harness::oliveIndex(0)));

    // Red deltas: -5 (blank, 5 at +0x31) and -10 (blank, 1, 0 at +0x2f).
    L.u6 = 50;
    L.u7 = 60;
    L.u8 = 99;
    L.health = 79;  // factor 90: 45 / 54 / 89 -> -5 / -6 / -10
    const IndexedFramebuffer red = renderPanel(h, hud, m, 0);
    CHECK(red.pixel(px + 0x31, py + 5 + 2) == kLeaderPlateFill[0]);
    CHECK(cellIs(red, px + 0x37, py + 5, Harness::redIndex(5)));
    CHECK(cellIs(red, px + 0x37, py + 0x10, Harness::redIndex(6)));
    CHECK(red.pixel(px + 0x2f, py + 0x1b + 2) == kLeaderPlateFill[0]);
    CHECK(cellIs(red, px + 0x35, py + 0x1b, Harness::redIndex(1)));
    CHECK(cellIs(red, px + 0x3b, py + 0x1b, Harness::redIndex(0)));
    CHECK(cellIs(red, px + 0x22, py + 0x26, Harness::digitIndex(7)));
}

TEST_CASE("leader box: the right panel uses its own plate; an own-side unit's attached commander "
          "names the leader slot",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    LeaderRecord own;
    own.id = 1;
    own.name = "A";
    LeaderRecord cmd;
    cmd.id = 2;
    cmd.name = "ABCDEFGH";
    OrgRecord org;
    org.id = 5;
    BattleModel m = makeModel(1, {makeUnit(1, 1, /*leaderId=*/1, 99999, 0, 18, 31)}, {own, cmd}, {org});
    REQUIRE(m.state.orgs.size() == 1);
    m.state.orgs[0].commanderIdx = 1;
    m.state.units[0].attachedOrgIdx = 0;
    const int nameX = 320 + 20;

    m.state.currentSide = 0;  // the unit is the enemy's: its own leader
    IndexedFramebuffer fb = renderPanel(h, hud, m, 1);
    CHECK(fb.pixel(nameX + 60, 428 + 3) != kFontInk);
    m.state.currentSide = 1;
    fb = renderPanel(h, hud, m, 1);
    CHECK(fb.pixel(nameX + 60, 428 + 3) == kFontInk);

    Camera cam(10, 10);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(40 + 333, 398), cam));
    fb = renderPanel(h, hud, m, 1);
    CHECK(fb.pixel(320 + 19, 369) == kLeaderPlateFill[1]);
    CHECK(fb.pixel(320 + 19 + 68, 369 + 57) == kLeaderPlateFill[1]);
}

// --- Stage 41: the leader box's pips (FUN_0049bf60, #140) ------------------

TEST_CASE("leaderBoxPips: n = v/2, n/5 big and n%5 small; above 20, 4 big and no small",
          "[battle_hud][stage41]") {
    CHECK(leaderBoxPips(0) == LeaderBoxPips{0, 0});
    CHECK(leaderBoxPips(1) == LeaderBoxPips{0, 0});
    CHECK(leaderBoxPips(9) == LeaderBoxPips{0, 4});
    CHECK(leaderBoxPips(10) == LeaderBoxPips{1, 0});
    CHECK(leaderBoxPips(19) == LeaderBoxPips{1, 4});
    CHECK(leaderBoxPips(20) == LeaderBoxPips{2, 0});  // 49bfb1 cmp edi, 0x14; jle: 20 is not over
    CHECK(leaderBoxPips(21) == LeaderBoxPips{4, 0});
    CHECK(leaderBoxPips(40) == LeaderBoxPips{4, 0});
}

TEST_CASE("leader box pips: big 8 apart from +10, then back 2 and small 7 apart, at +0x2e, colour 0 keyed, "
          "from the panel unit's counter with or without a leader",
          "[battle_hud][stage41]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    LeaderRecord ldr;
    ldr.id = 1;
    BattleModel m = makeModel(0, {makeUnit(1, 0, /*leaderId=*/1, 99999, 0, 18, 31)}, {ldr});
    Camera cam(10, 10);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(40, 398), cam));  // row 0 on: the leader box
    const int px = 6, py = 369, y = py + 0x2e;

    // {v, big, small}: the five the plan names, and 19, the one that draws both kinds.
    struct Case { int v, big, small; };
    for (const Case c : {Case{0, 0, 0}, Case{9, 0, 4}, Case{19, 1, 4}, Case{20, 2, 0}, Case{21, 4, 0},
                         Case{40, 4, 0}}) {
        CAPTURE(c.v);
        m.state.units[0].combatCounter = c.v;
        const IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
        int x = px + 10;
        for (int k = 0; k < c.big; ++k, x += 8) {
            CHECK(fb.pixel(x, y) != kLeaderPipBigFill);  // column 0 keyed
            CHECK(fb.pixel(x + 1, y) == kLeaderPipBigFill);
            // The first small pip's column 1 covers the last big pip's column 7.
            if (k < c.big - 1 || c.small == 0) CHECK(fb.pixel(x + 7, y + 7) == kLeaderPipBigFill);
        }
        CHECK(fb.pixel(x + 1, y) != kLeaderPipBigFill);  // no big pip past the last
        x -= 2;
        for (int k = 0; k < c.small; ++k, x += 7) {
            CHECK(fb.pixel(x + 1, y) == kLeaderPipSmallFill);
            CHECK(fb.pixel(x + 7, y + 7) == kLeaderPipSmallFill);
        }
        CHECK_FALSE(rectHasIndex(fb, x + 1, y, px + 69 - (x + 1), 8, kLeaderPipSmallFill));
        if (c.big == 0) CHECK_FALSE(rectHasIndex(fb, px, py, 69, 58, kLeaderPipBigFill));
        if (c.small == 0) CHECK_FALSE(rectHasIndex(fb, px, py, 69, 58, kLeaderPipSmallFill));
        CHECK_FALSE(rectHasIndex(fb, px, py, 69, y - py, kLeaderPipBigFill));  // nothing above +0x2e
    }

    // No leader: 0049ba10 has no leader test before the call, so the unit's pips still draw.
    m.state.units[0].leaderIdx = -1;
    m.state.units[0].combatCounter = 10;
    IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    CHECK(fb.pixel(px + 11, y) == kLeaderPipBigFill);
    CHECK(fb.pixel(px + 19, y) != kLeaderPipBigFill);

    // The right panel uses the same cells at its own origin.
    m.state.units[0].side = 1;
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(40 + 333, 398), cam));
    fb = renderPanel(h, hud, m, 1);
    CHECK(fb.pixel(320 + 19 + 11, y) == kLeaderPipBigFill);

    // Row 0 off: the compact portrait, no pips.
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(40 + 333, 398), cam));
    fb = renderPanel(h, hud, m, 1);
    CHECK_FALSE(rectHasIndex(fb, 320 + 19, py, 69, 58, kLeaderPipBigFill));
}

// --- Stage 33: the leader-rating sabres (FUN_0049d7e0) ---------------------

TEST_CASE("leaderRatingMarks: v = trunc(sum * 0.1) * 10 clamped to 0..1000; v/200 full marks, a half "
          "at a remainder of 100 or more",
          "[battle_hud]") {
    auto marks = [](int infl, int org, int loyl) {
        LeaderBoxStats box;
        box.value = {infl, org, loyl};
        return leaderRatingMarks(box);
    };
    CHECK(marks(1, 1, 1) == LeaderRatingMarks{0, false});     // no leader: sum 10, v 10
    CHECK(marks(9, 10, 11) == LeaderRatingMarks{0, false});   // sum 99, v 90
    CHECK(marks(10, 10, 10) == LeaderRatingMarks{0, true});   // sum 100, v 100
    CHECK(marks(20, 20, 20) == LeaderRatingMarks{1, false});  // v 200
    CHECK(marks(29, 29, 30) == LeaderRatingMarks{1, false});  // sum 293, v 290: remainder 90
    CHECK(marks(30, 30, 30) == LeaderRatingMarks{1, true});   // v 300
    CHECK(marks(73, 62, 64) == LeaderRatingMarks{3, false});  // oracle 17 Evans, v 670
    CHECK(marks(81, 79, 78) == LeaderRatingMarks{3, true});   // oracle 17 Porter, v 790
    CHECK(marks(99, 99, 99) == LeaderRatingMarks{4, true});   // v 990, the most there can be
}

TEST_CASE("leader-rating sabres: drawn in the compact portrait slot at +0x30 from +0x2e up, 0xb apart, "
          "full marks then the half, colour 0 keyed, per-side cells; not with row 0 on",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    LeaderRecord ldr;
    ldr.id = 1;
    BattleModel m = makeModel(0, {makeUnit(1, 0, /*leaderId=*/1, 99999, 0, 18, 31)}, {ldr});
    LeaderState& L = m.state.leaders[0];
    L.u6 = L.u7 = L.u8 = 35;  // sum 4*35 + 3*70 = 350, v 350: one full mark and a half
    const int px = 6, py = 369, sx = px + 0x30;

    IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    CHECK(fb.pixel(sx + 1, py + 0x2e) == kSabreFullFill[0]);
    CHECK(fb.pixel(sx + 17, py + 0x2e + 9) == kSabreFullFill[0]);
    CHECK(fb.pixel(sx, py + 0x2e) != kSabreFullFill[0]);  // column 0 keyed
    CHECK(fb.pixel(sx + 1, py + 0x2e - 0xb) == kSabreHalfFill[0]);
    CHECK_FALSE(rectHasIndex(fb, sx, py + 0x2e - 0x16, 18, 10, kSabreFullFill[0]));
    CHECK_FALSE(rectHasIndex(fb, sx, py + 0x2e - 0x16, 18, 10, kSabreHalfFill[0]));

    // The right panel: its own cells; 99/99/99 -> four full marks and a half at +2.
    m.state.units[0].side = 1;
    L.u6 = L.u7 = L.u8 = 99;
    const int rsx = 320 + 19 + 0x30;
    fb = renderPanel(h, hud, m, 1);
    for (int i = 0; i < 4; ++i) CHECK(fb.pixel(rsx + 1, py + 0x2e - 0xb * i) == kSabreFullFill[1]);
    CHECK(fb.pixel(rsx + 1, py + 0x2e - 0xb * 4) == kSabreHalfFill[1]);

    // Row 0 on: the leader box replaces the portrait and its sabres.
    Camera cam(10, 10);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(40 + 333, 398), cam));
    fb = renderPanel(h, hud, m, 1);
    CHECK_FALSE(rectHasIndex(fb, rsx, py, 18, 58, kSabreFullFill[1]));
}

// --- Stage 33: the expanded terrain view (FUN_0049b420) -------------------

TEST_CASE("terrainDataText: Height from elevGrid; Cvr natural/prepared and Morale from the unit's own "
          "terrain effects; Cvr/Morale skipped when the lookup misses",
          "[battle_hud]") {
    rules_test::CombatFixture fx;
    BattleModel m(rules_test::buildCombatSet(fx, {{1000, 0, 101, 9001, 501, 100}}));
    fx.map.hexes[size_t(1 * 6 + 1)].elevGrid = 7;  // hexId 101
    const BattleUnit& bu = m.state.units[0];
    REQUIRE(bu.hexId == 101);
    // The uniform Grass row: Prepared (col 12) 6, Natural (col 13) 2, Morale (col 16) 3.
    const MapHex& hex = fx.map.hexes[size_t(1 * 6 + 1)];
    TerrainDataText text = terrainDataText(bu, hex, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx, fx.transFx);
    CHECK(text.height == "Height : 7");
    CHECK(text.cover == "Cvr : 2/6");
    CHECK(text.morale == "Morale : 3");

    BattleUnit unresolved = bu;
    unresolved.unitTypeIdx = -1;
    text = terrainDataText(unresolved, hex, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx, fx.transFx);
    CHECK(text.height == "Height : 7");
    CHECK(text.cover.empty());
    CHECK(text.morale.empty());
}

TEST_CASE("expanded terrain view: row 2 draws the three lines at +7 in the terrain-data font; without "
          "the terrain tables only Height",
          "[battle_hud]") {
    Harness h;
    rules_test::CombatFixture fx;
    BattleModel m(rules_test::buildCombatSet(fx, {{1000, 0, 1, 9001, 501, 100}}));
    m.set.map = fx.map;
    Camera cam(10, 10);
    const int tx = 226, ty = 369;
    auto lineInked = [](const IndexedFramebuffer& fb, int x, int y) {
        return rectHasIndex(fb, x, y, 10, 9, kTerrainInk);
    };

    BattleHud hud;
    hud.load(h.ctx.paths);
    IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    CHECK_FALSE(rectHasIndex(fb, tx, ty, 75, 34, kTerrainInk));

    REQUIRE(hud.handleEvent(UiEvent::mouseDown(263, 386), cam));
    fb = renderPanel(h, hud, m, 0);
    CHECK(fb.pixel(tx + 7, ty + 4) == kTerrainInk);
    CHECK(fb.pixel(tx + 6, ty + 4) != kTerrainInk);
    CHECK_FALSE(rectHasIndex(fb, tx + 7, ty + 0xd, 10, 7, kTerrainInk));  // no Cvr line
    CHECK_FALSE(lineInked(fb, tx + 7, ty + 0x15));                        // no Morale line
    CHECK(fb.pixel(tx + 7, ty + 0xc - 1) == kTerrainInk);  // Height's last row (+4..+0xc)

    hud.attachCombatTables(&fx.unitTypes, nullptr);
    hud.attachTerrainTables(&fx.tileInfo, &fx.terrFx, &fx.transFx);
    fb = renderPanel(h, hud, m, 0);
    CHECK(fb.pixel(tx + 7, ty + 0x10) == kTerrainInk);      // Cvr
    CHECK(fb.pixel(tx + 7, ty + 0x14 + 8) == kTerrainInk);  // Morale's last row
    CHECK(fb.pixel(tx + 7, ty + 0x14 + 9) != kTerrainInk);
}

TEST_CASE("expanded view helpers: weapon cell = Graphic ID - 1 within 63 cells; the Range branch "
          "picks the name line and the number pair",
          "[battle_hud]") {
    CHECK(weaponPictureCell(1) == 0);
    CHECK(weaponPictureCell(29) == 28);  // oracle 48: Palmetto & Saber -> cell 28 at (128,133)
    CHECK(weaponPictureCell(63) == 62);
    CHECK(weaponPictureCell(0) == std::nullopt);
    CHECK(weaponPictureCell(64) == std::nullopt);

    for (const int range : {0, 1}) {
        const WeaponTextLines melee = weaponTextLines(range, 12, 93);
        CHECK_FALSE(melee.nameOnTop);
        CHECK(melee.upper == "12");
        CHECK(melee.lower == "93");
    }
    const WeaponTextLines ranged = weaponTextLines(2, 40, 7);
    CHECK(ranged.nameOnTop);
    CHECK(ranged.upper == "R 2");
    CHECK(ranged.lower == "AP 40");
}

TEST_CASE("expanded view underlines Org/Hlth only when the stat equals the rest/dig-in cap",
          "[battle_hud]") {
    LeaderRecord ldr;
    ldr.id = 1;
    ldr.u7 = 50;  // full strength: cap = round(50 * 1.4) = 70
    UnitRecord u = makeUnit(1, 0, /*leaderId=*/1, 99999, 0, 18, 100);
    BattleModel m = makeModel(0, {u}, {ldr});
    BattleUnit& bu = m.state.units[0];
    bu.stat7 = 70;
    bu.stat8 = 69;
    CHECK(statCapUnderlines(m.state, bu) == std::array<bool, 2>{true, false});
    bu.stat7 = 71;  // above the cap (not clamped here) is not "at" it
    bu.stat8 = 70;
    CHECK(statCapUnderlines(m.state, bu) == std::array<bool, 2>{false, true});
    bu.men = 0;  // no cap
    CHECK(statCapUnderlines(m.state, bu) == std::array<bool, 2>{false, false});
}

TEST_CASE("expanded view replaces the compact strip: state-2 plate, labelled values, no strip art "
          "or compact numbers; toggling back restores the strip",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);

    LeaderRecord ldr;
    ldr.id = 1;
    ldr.u7 = 50;  // men 25 of 31: cap = round(50 * ((31-25)*0.5+25)/25 * 1.4) = 78
    UnitRecord u = makeUnit(1, 0, /*leaderId=*/1, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u}, {ldr});
    BattleUnit& bu = m.state.units[0];
    bu.stat7 = 78;  // at the cap: underlined
    bu.stat8 = 50;
    bu.stat9 = 10;
    bu.stat10 = 44;
    bu.stat11 = 33;
    bu.supply = 8;
    bu.men = 25;  // origMen 31
    hud.noteSelection(0, 0);
    Camera cam(10, 10);
    const int sx = kStatX[0], sy = kStatY;
    // Row 2 of the cell: the solid-ink fixture's Org underline (y+0x1f..+0x26)
    // covers the Org digits' lower rows and the Hlth digits' top row.
    auto digitAt = [](const IndexedFramebuffer& fb, int x, int y, int d) {
        return fb.pixel(x, y + 2) == Harness::digitIndex(d) && fb.pixel(x + 5, y + 2) == Harness::digitIndex(d);
    };

    IndexedFramebuffer compact;
    hud.render(h.ctx, compact, m, cam);
    CHECK(compact.pixel(sx + 0x35, sy + 4) == kMeterFrameFill);

    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
    REQUIRE(hud.expandedView(0));
    IndexedFramebuffer ex;
    hud.render(h.ctx, ex, m, cam);
    CHECK(ex.pixel(sx, sy) == kPlate2Fill[0]);
    CHECK(ex.pixel(sx + 144, sy + 59) == kPlate2Fill[0]);
    for (const uint8_t art : {kPlateFill[0], kIconFill[0][0], kMeterFrameFill, kMeterFillByTier[2], kPipFullFill[0],
                              kStrengthMenFill})
        CHECK_FALSE(rectHasIndex(ex, sx, sy, 145, 60, art));
    // No compact MP (x+0,y+7) or strength (x+0x73,y+0x30) numbers.
    CHECK(ex.pixel(sx + 12, sy + 7) == kPlate2Fill[0]);
    CHECK_FALSE(rectHasIndex(ex, sx + 0x73, sy + 0x30 + 8, 24, 2, Harness::digitIndex(2)));

    // Labels in the small font at their own origins (solid ink fixture).
    for (const auto& [lx, ly] : {std::pair{6, 0x1b}, {6, 0x25}, {6, 0x2f}, {0x2e, 0x1b}, {0x61, 0x1b},
                                 {0x2e, 0x25}, {0x2e, 0x2f}, {0x51, 0x2f}, {0x71, 0x2f}})
        CHECK(ex.pixel(sx + lx, sy + ly) == kFontInk);
    // Values, right-aligned in their cells (each paints over its label).
    CHECK(digitAt(ex, sx + 0x1e, sy + 0x1b, 7));      // Org 78
    CHECK(digitAt(ex, sx + 0x1e + 6, sy + 0x25, 0));  // Hlth 50
    CHECK(digitAt(ex, sx + 0x1e, sy + 0x2f, 1));      // Mor 10
    CHECK(digitAt(ex, sx + 0x49, sy + 0x1b, 4));      // Qual 44
    CHECK(digitAt(ex, sx + 0x77, sy + 0x1b, 3));      // Exp 33
    CHECK(digitAt(ex, sx + 0x4f + 12, sy + 0x25, 3)); // #Men origMen 31
    CHECK(digitAt(ex, sx + 0x4f + 18, sy + 0x25, 1));
    CHECK(digitAt(ex, sx + 0x73 + 12, sy + 0x25, 2)); // then men 25
    CHECK(digitAt(ex, sx + 0x73 + 18, sy + 0x25, 5));
    CHECK(digitAt(ex, sx + 0x3f, sy + 0x2f, 1));      // MP 18
    CHECK(digitAt(ex, sx + 0x3f + 6, sy + 0x2f, 8));
    CHECK(digitAt(ex, sx + 0x5f + 6, sy + 0x2f, 8));  // SP 8
    // Org's underline (below its value, y+0x1f..), Hlth's absent.
    CHECK(ex.pixel(sx + 0x20, sy + 0x24) == kFontInk);
    CHECK(ex.pixel(sx + 0x20, sy + 0x2d) == kPlate2Fill[0]);

    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
    IndexedFramebuffer backToCompact;
    hud.render(h.ctx, backToCompact, m, cam);
    CHECK(backToCompact.pixel(sx + 0x35, sy + 4) == kMeterFrameFill);
}

TEST_CASE("expanded view: MP hidden at 20000 and up; the right panel uses its own state-2 plate",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149 + 333, 398), cam));  // right stat rect
    REQUIRE(hud.expandedView(1));
    UnitRecord u = makeUnit(1, 1, 99999, 99999, 0, 20000, 31);
    BattleModel m = makeModel(1, {u});
    const IndexedFramebuffer fb = renderPanel(h, hud, m, 1);
    const int sx = kStatX[1], sy = kStatY;
    CHECK(fb.pixel(sx, sy) == kPlate2Fill[1]);
    CHECK_FALSE(rectHasIndex(fb, sx + 0x3f, sy + 0x2f, 12, 8, Harness::digitIndex(0)));
    CHECK_FALSE(rectHasIndex(fb, sx + 0x3f, sy + 0x2f, 12, 8, Harness::digitIndex(2)));
}

TEST_CASE("expanded view: weapon picture from WEAP_SML.LBM, name and number pair on the Range "
          "branch, and the FP value",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    SpreadTable types;
    types.header = {"ID"};
    types.rows = {{"1001"}};
    SpreadTable weapons;
    weapons.header = {"ID", "Nickname", "Power", "HandtoHand", "Graphic ID", "Range"};
    weapons.rows = {{"101", "Pal", "12", "93", "29", "0"}, {"102", "Gun", "40", "7", "2", "5"}};
    hud.attachCombatTables(&types, &weapons);
    Camera cam(10, 10);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));

    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    m.state.units[0].unitTypeIdx = 0;
    const int sx = kStatX[0], sy = kStatY;

    m.state.units[0].weaponIdx = 0;  // Range 0
    IndexedFramebuffer melee = renderPanel(h, hud, m, 0);
    CHECK(melee.pixel(sx + 3, sy + 4) == kPlate2Fill[0]);  // column 0 keyed
    CHECK(melee.pixel(sx + 4, sy + 4 + 18) == weapSmlIndex(28));
    CHECK(melee.pixel(sx + 3 + 127, sy + 4) == weapSmlIndex(28));
    // Name on the lower line at x+0x26 (drawn over the picture).
    CHECK(melee.pixel(sx + 0x26, sy + 0xe + 7) == kFontInk);
    CHECK(melee.pixel(sx + 0x26, sy + 5 + 1) == weapSmlIndex(28));
    // "12" / "93": right bound x+0x8c (start = x+0x8c - glyph-width sum).
    for (const int y : {5, 0xe}) {
        CHECK(melee.pixel(sx + 0x8b, sy + y) == kFontInk);
        CHECK(melee.pixel(sx + 0x8c, sy + y) == kPlate2Fill[0]);
        CHECK(melee.pixel(sx + 0x8c - 20, sy + y) == kFontInk);
        CHECK(melee.pixel(sx + 0x8c - 21, sy + y + 1) != kFontInk);
    }
    // FP at x+0x7f, two cells.
    const int fp = fireEstimateForOwnUnit(m.state, 0, types, weapons, 0);
    CHECK(rectHasIndex(melee, sx + 0x7f, sy + 0x2f, 12, 8, Harness::digitIndex(fp % 10)));

    m.state.units[0].weaponIdx = 1;  // Range 5: name on the upper line
    IndexedFramebuffer ranged = renderPanel(h, hud, m, 0);
    CHECK(ranged.pixel(sx + 4, sy + 4) == weapSmlIndex(1));
    CHECK(ranged.pixel(sx + 0x26, sy + 5 + 1) == kFontInk);
    CHECK(ranged.pixel(sx + 0x26, sy + 0xe + 7) == weapSmlIndex(1));
}

TEST_CASE("expanded view: the weapon name kerns like FUN_004d5760 (0049c7ab); the number pair does not",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    SpreadTable types;
    types.header = {"ID"};
    types.rows = {{"1001"}};
    SpreadTable weapons;
    weapons.header = {"ID", "Nickname", "Power", "HandtoHand", "Graphic ID", "Range"};
    weapons.rows = {{"101", "Enfield", "12", "93", "1", "0"}};
    hud.attachCombatTables(&types, &weapons);
    Camera cam(10, 10);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    m.state.units[0].unitTypeIdx = 0;
    m.state.units[0].weaponIdx = 0;
    const IndexedFramebuffer fb = renderPanel(h, hud, m, 0);
    const int sx = kStatX[0], sy = kStatY + 0xe + 3;
    // Solid 10px glyphs from x+0x26: "En" to +0x3a, 'f' kerned 1px left before
    // and the pen 1px left after, so "ield" ends at +0x69 (unkerned: +0x6b).
    CHECK(fb.pixel(sx + 0x69, sy) == kFontInk);
    CHECK(fb.pixel(sx + 0x6a, sy) == weapSmlIndex(0));
}

TEST_CASE("expanded view: a click on an empty panel's stat rect turns the view on, never off "
          "(FUN_00478b00 from row state 0)",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    UnitRecord u = makeUnit(1, 0, 99999, 99999, 0, 18, 31);
    BattleModel m = makeModel(0, {u});
    hud.noteSelection(0, 0);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
    REQUIRE(hud.expandedView(0));
    hud.noteSelection(0, -1);  // the panel empties
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
    CHECK(hud.expandedView(0));
    const IndexedFramebuffer fb = renderPanel(h, hud, m, 0);  // selects unit 0 again
    CHECK(hud.expandedView(0));
    CHECK(fb.pixel(kStatX[0], kStatY) == kPlate2Fill[0]);
}

TEST_CASE("expanded view: the org-name slot shows the unit's commandStructure (.UDT field 3)",
          "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    Camera cam(10, 10);
    UnitRecord u = makeUnit(1, 0, 99999, /*orgNodeId=*/1, 0, 18, 31);
    u.commandStructure = "ABCDEFGH";  // 8 solid glyphs, 80px
    OrgRecord org;
    org.id = 1;
    org.name = "A";  // 10px
    BattleModel m = makeModel(0, {u}, {}, {org});

    const IndexedFramebuffer compact = renderPanel(h, hud, m, 0);
    CHECK(compact.pixel(113 + 5, 428 + 3) == kFontInk);
    CHECK(compact.pixel(113 + 60, 428 + 3) != kFontInk);

    REQUIRE(hud.handleEvent(UiEvent::mouseDown(149, 398), cam));
    const IndexedFramebuffer ex = renderPanel(h, hud, m, 0);
    CHECK(ex.pixel(113 + 60, 428 + 3) == kFontInk);
}

TEST_CASE("[INV] a real attack through resolveAttack (the rules API, not a hand-set stub) changes "
         "the defender's live stat9, and the SAME BattleHud re-render reflects the new value",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);

    // Same adjacent-melee recipe attrition_test.cpp's own "melee second
    // exchange" test already proves legal (hex 0 -> hex 1, unitType 9001,
    // weapon 501/melee, FixedRng(0)) -- reused
    // rather than re-derived, since this test's own point is BattleHud's
    // wiring to live state, not combat's legality rules (already covered
    // by attrition_test.cpp/combat_morale_test.cpp).
    const SpreadTable unitTypes = rules_test::makeUnitTypes();
    const SpreadTable weapons = rules_test::makeWeapons();
    ScenarioMap map = rules_test::makeUniformMap(6, 6);
    const TileInfoTable tileInfo = rules_test::makeUniformTileInfo();
    const TerrFxTable terrFx = rules_test::makeUniformTerrFx();
    const TransFxTable transFx = rules_test::makeUniformTransFx();

    ScenarioSet set = rules_test::makeSet(
        {
            rules_test::makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500),  // attacker (Confederate), hex 0
            rules_test::makeUnit(2000, 1, 1, 0, 9001, 5, 500, 500),  // defender (Union), hex 1
        },
        unitTypes, weapons);
    for (auto& ur : set.roster.units) ur.weaponId = 501;  // melee, Range 0
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);

    BattleModel m(std::move(set));
    m.playerSide = 0;
    for (auto& bu : m.state.units) {
        bu.stat7 = bu.stat8 = bu.stat10 = bu.stat11 = 80;
        bu.supply = 8;
    }
    m.state.units[1].stat9 = 60;  // defender's starting morale, mid-range (no clamp edge)
    hud.noteSelection(1, 1);      // right panel shows the defender (state index 1)
    hud.attachCombatTables(&unitTypes, &weapons);  // the morale fill's colour (FUN_0047a030) reads them

    Camera cam(6, 6);
    IndexedFramebuffer before;
    hud.render(h.ctx, before, m, cam);
    const int moraleBefore = m.state.units[1].stat9;

    FixedRng rng(0);
    rules_test::passWorthiness(m.state.units[0]);
    const AttackResult r = resolveAttack(m.state, /*attackerIdx=*/0, /*targetHexId=*/1,
                                         {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    REQUIRE(r.ok);
    const int moraleAfter = m.state.units[1].stat9;
    // The core [INV] claim: a real rules-API call changed the live field the
    // panel reads -- not a hand-set stub, and refreshUnitMorale (the same
    // function this stage's attrition work wired up) is what wrote it.
    CHECK(moraleAfter != moraleBefore);

    IndexedFramebuffer after;
    hud.render(h.ctx, after, m, cam);

    // Right panel's morale meter column {x+0x6d, y+4, 3, 52}. A changed stat9
    // must move the fill's top edge; BattleHud caches nothing, so a stale
    // render would be pixel-identical to `before` here.
    bool differs = false;
    for (int y = kStatY + 4; y < kStatY + 56 && !differs; ++y) {
        for (int x = kStatX[1] + 0x6d; x < kStatX[1] + 0x6d + 3; ++x) {
            if (before.pixel(x, y) != after.pixel(x, y)) {
                differs = true;
                break;
            }
        }
    }
    CHECK(differs);
}
