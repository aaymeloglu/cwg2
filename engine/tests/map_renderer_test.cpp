// Tests for the terrain compositor (battle/map_renderer.h, Stage 5 Task 7).
// Synthetic sheets + marked pixels, mirroring tile_set_test.cpp's pattern:
// every sheet pixel is 0 (transparent under colorKey0) except a hand-placed
// marker, so a marker's presence/absence/final-value pins draw order without
// needing real corpus art.
#include <catch2/catch_test_macros.hpp>

#include "assets/lbm.h"
#include "battle/camera.h"
#include "battle/hex_geometry.h"
#include "battle/map_bits.h"
#include "battle/map_renderer.h"
#include "battle/map_report_paint.h"
#include "battle/modifier_cells.h"
#include "battle/tile_set.h"
#include "battle/unit_sprites.h"
#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/tileinfo.h"
#include "render/palette.h"
#include "rules/attack_plan.h"
#include "rules/los.h"
#include "ui/font_atlas.h"

using namespace cwg2;

namespace {

// TILEINFO row text mirroring tile_set_test.cpp's kMini fixture: id 5 -> page
// 0, cellX 4, cellY 0 (rect 280,0,70,60); id 6 -> page 0, cellX 0, cellY 1
// (rect 0,60,70,60).
const std::string kTileInfoText =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "5\t1\tBase\t0\t4\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
    "6\t1\tOverlay\t0\t0\t1\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";

TileInfoTable miniTileInfo() {
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTileInfoText.data()), kTileInfoText.size(),
                        "TILEINFO.TXT");
}

IndexedImage blankSheet(int w, int h) {
    IndexedImage img;
    img.width = w;
    img.height = h;
    img.pixels.assign(size_t(w) * h, 0);
    return img;
}

MapHex makeHex(int tileId, std::vector<int> list3 = {}, int terrModIdx = 99999, int labelId = 99999) {
    MapHex h;
    h.tileId = tileId;
    h.list3 = std::move(list3);
    h.terrModIdx = terrModIdx;
    h.labelId = labelId;
    return h;
}

// A 2x2 map (column-major storage, matching mhx.md field 0's verified
// orientation: index = col*ysize + row).
ScenarioSet makeSet(std::vector<MapHex> hexes, std::vector<MapLabel> labels = {}) {
    ScenarioSet set;
    set.map.info.xsize = 2;
    set.map.info.ysize = 2;
    set.map.hexes = std::move(hexes);
    set.labels = buildMapLabels(std::move(labels));
    return set;
}

// ---- Unit-layer fixtures (battle/map_renderer.h renderUnits, Task 9) ----

UnitSpriteSet blankUnitSprites() {
    std::vector<IndexedImage> sheets;
    sheets.reserve(8);
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    return UnitSpriteSet::forTest(std::move(sheets));
}

MapBitsSet blankMapBits() { return MapBitsSet::forTest(blankSheet(640, 480)); }

MapBitsSet objectiveBits() {
    IndexedImage sheet = blankSheet(640, 480);
    sheet.pixels[64 * 640 + 354] = 7;  // owner 0
    sheet.pixels[64 * 640 + 424] = 8;  // owner 1
    sheet.pixels[64 * 640 + 284] = 9;  // neutral
    sheet.pixels[424 * 640 + 4] = 10;  // movement shading
    return MapBitsSet::forTest(std::move(sheet));
}

UnitChromeSet blankChrome() { return {}; }

SpreadTable blankUnitTypesTable() {
    static const std::string text = "ID\tGfx id#\tclass\tStack\t3Sizes?\r\n";
    return parseSpreadTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "UNITTYPE.TXT");
}

// UNITTYPE.TXT columns actually consumed by renderUnits (spread.md/unitgfx.md
// gap 1 + Task 9's "Stack" column find): ID, "Gfx id#" (col 5, record +0x38
// — selects the sprite sheet cell), "class" (col 2, record +0x2c — the
// figure-forcing condition's naval-ship test; a DIFFERENT column from "Gfx
// id#", conflating the two was spec review round 1's bug), "Stack" (col 4,
// record +0x34 — the stack-position slot used only on a stacked hex, gating
// org/dug-in marker placement), "3Sizes?" (col 13, record +0x5c — gates
// whether the type has strength-tier art at all).
// Type 1: ordinary (class 1), Gfx id# 0, stack-slot 1, no tier art.
// Type 2: ordinary (class 2), Gfx id# 0, stack-slot 0, HAS tier art (for the
// strength-tier test).
// Type 3: class 0xb (Frigate/naval — the figure-forcing condition's actual
// input) with an ORDINARY Gfx id# (5), to prove the condition reads class,
// not Gfx id#.
// Type 4: the inverse pair — an ORDINARY class (1) with Gfx id# 0xb (looks
// naval by sheet-selection id, but must NOT force-figure).
// Type 5: ordinary (class 3), Gfx id# 4 (for the stacked-hex test's second
// unit — any distinct Gfx id# works there since night==false already forces
// the figure branch regardless of class).
// Type 6 (Wave 5 Task G): a SECOND unit type sharing type 2's class (2), tier
// art enabled, DIFFERENT Gfx id# (1, sheet 0 still since fileIndex=1/4=0) --
// proves classStrengthThreshold() groups by the "class" column across
// distinct unit TYPES, not by unitTypeId (map_renderer.cpp's own citation on
// why this must be class-wide, not per-type).
SpreadTable miniUnitTypes() {
    static const std::string text =
        "ID\tGfx id#\tclass\tStack\t3Sizes?\r\n"
        "1\t0\t1\t1\t0\r\n"
        "2\t0\t2\t0\t1\r\n"
        "3\t5\t11\t0\t0\r\n"
        "4\t11\t1\t0\t0\r\n"
        "5\t4\t3\t0\t0\r\n"
        "6\t1\t2\t0\t1\r\n";
    return parseSpreadTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "UNITTYPE.TXT");
}

std::vector<std::string> makeRaw(int attachedOrgId = 99999, int dugIn = 0) {
    std::vector<std::string> raw(35, "0");
    raw[22] = std::to_string(attachedOrgId);
    raw[25] = std::to_string(dugIn);  // .UDT f25 -> +0xd0 (#205)
    return raw;
}

// movePoints defaults >0 so an at-rest friendly unit draws its blue outline
// (Item 1: the blue at-rest outline gates on mp > 0 — a unit at battle start
// has a full MP pool, so a positive default is the realistic baseline; only
// the mp==0 "spent its movement" tests set it to 0 explicitly).
// u7/u8 default to 100 (full quality): organizationStrength's own f(x)
// formula (gamedata/roster.h) gives f(100)==1.0 exactly, so
// organizationStrength(100,100,men)==men -- i.e. every strength-tier test
// that predates issue #14's quality-adjusted-numerator wiring keeps its
// existing "numerator == men" arithmetic unchanged unless a test
// deliberately passes degraded stats to exercise the new behavior.
UnitRecord makeUnit(int id, int side, int col, int row, int unitTypeId, int men = 50, int origMen = 50,
                    int attachedOrgId = 99999, int dugIn = 0, int movePoints = 50, int u7 = 100,
                    int u8 = 100) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.hexId = col * 100 + row;
    u.arrivalTurn = 0;  // on the map from the start (placement.h precondition)
    u.unitTypeId = unitTypeId;
    u.men = men;
    u.origMen = origMen;
    u.movePoints = movePoints;
    u.u7 = u7;
    u.u8 = u8;
    u.attachedOrgId = attachedOrgId;
    u.raw = makeRaw(attachedOrgId, dugIn);
    return u;
}

// A roster-backed ScenarioSet on a `cols`x`rows` map, resolved against
// miniUnitTypes() (WEAPON.TXT isn't consumed by renderUnits — an empty table
// with just the required "ID" header column is enough).
ScenarioSet makeRosterSet(std::vector<UnitRecord> units, int cols = 3, int rows = 3) {
    static const std::string kEmptyWeapons = "ID\r\n";
    const SpreadTable weapons =
        parseSpreadTable(reinterpret_cast<const uint8_t*>(kEmptyWeapons.data()), kEmptyWeapons.size(),
                        "WEAPON.TXT");
    ScenarioSet set;
    set.map.info.xsize = cols;
    set.map.info.ysize = rows;
    OrgRecord division;
    division.id = 555;
    division.orgLevel = 1;
    division.divisionOrgId = division.id;
    set.info.level = 2;
    set.roster = resolveRoster(std::move(units), {}, {division}, miniUnitTypes(), weapons);
    set.placement = buildPlacement(set.roster.units);
    return set;
}

}  // namespace

TEST_CASE("terrain compose: base tile pixels land at the hex's screen position") {
    IndexedImage sheet = blankSheet(640, 480);
    // id 5 -> rect (280,0,70,60); mark local (3,3) (checked at hex (1,1),
    // matching the plan's worked example) and local (10,10) (checked at hex
    // (0,0), whose screen origin is (-5,25) — (3,3) there would be off-frame
    // in x). Stage 7 Task 9 hex-parity fix: (1,0) is no longer safe -- EVEN
    // columns now carry the +30 y-offset (hex_geometry.h's own citation), so
    // (1,0) (odd column) sits at y=-5; (1,1) keeps the same x and pushes y
    // safely positive via its own row term.
    sheet.pixels[3 * 640 + (280 + 3)] = 42;
    sheet.pixels[10 * 640 + (280 + 10)] = 42;
    TileSet tiles = TileSet::forTest(miniTileInfo(), {std::move(sheet)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeSet({makeHex(5), makeHex(5), makeHex(5), makeHex(5)});
    BattleModel model{std::move(set)};

    Camera cam(2, 2);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = blankUnitTypesTable();
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderTerrain(fb, cam, model, nullptr);

    // Hex (1,1): odd column (no y-offset), kCenter==0 -> screen (53-5, 60-5) = (48, 55).
    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(pos.x == 48);
    REQUIRE(pos.y == 55);
    REQUIRE(fb.pixel(pos.x + 3, pos.y + 3) == 42);
    // Hex (0,0) shares the same tile id but a different screen cell; its copy
    // of the marker lands at its own position, not hex (1,1)'s.
    const ScreenXY pos00 = hexToScreen(cam, 0, 0);
    REQUIRE(fb.pixel(pos00.x + 10, pos00.y + 10) == 42);
}

TEST_CASE("terrain compose: overlay tiles draw after the base tile") {
    IndexedImage sheet = blankSheet(640, 480);
    // Base (id 5, rect 280,0,70,60) and overlay (id 6, rect 0,60,70,60) both
    // mark the SAME cell-local offset (2,2) with distinct values: if overlay
    // draws after base, the final framebuffer pixel is the overlay's value.
    sheet.pixels[(0 + 2) * 640 + (280 + 2)] = 10;   // base marker
    sheet.pixels[(60 + 2) * 640 + (0 + 2)] = 20;    // overlay marker
    TileSet tiles = TileSet::forTest(miniTileInfo(), {std::move(sheet)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // Column-major storage (index = col*ysize + row, mhx.md field 0): index 3
    // is hex (col=1, row=1), whose screen origin (48,55) is on-frame — hex
    // (1,0) sits at (48,-5) since Stage 7 Task 9's hex-parity fix moved the
    // y-offset to EVEN columns (hex_geometry.h's own citation), where a
    // local offset as small as (2,2) would read off the framebuffer's edge.
    ScenarioSet set = makeSet({makeHex(5), makeHex(5), makeHex(5), makeHex(5, {6, 99999, 99999, 99999})});
    BattleModel model{std::move(set)};

    Camera cam(2, 2);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = blankUnitTypesTable();
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderTerrain(fb, cam, model, nullptr);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x + 2, pos.y + 2) == 20);  // overlay overwrote base
}

TEST_CASE("terrain compose: the terrain-mod cell draws after overlays") {
    IndexedImage sheet = blankSheet(640, 480);
    sheet.pixels[(0 + 2) * 640 + (280 + 2)] = 10;  // base marker (same local offset)
    sheet.pixels[(60 + 2) * 640 + (0 + 2)] = 20;   // overlay marker (same local offset)
    TileSet tiles = TileSet::forTest(miniTileInfo(), {std::move(sheet)});

    // Mod idx 0 -> rect (0,0,70,60) on its own sheet; mark the same local
    // offset (2,2) with a third distinct value.
    IndexedImage modSheet = blankSheet(70, 60);
    modSheet.pixels[2 * 70 + 2] = 30;
    ModifierCells mods = ModifierCells::forTest(std::move(modSheet));

    // Index 3 == hex (col=1, row=1) — see the previous test's comment on why
    // (1,0)'s (48,-5) origin is unsafe for a (2,2) local offset (Stage 7
    // Task 9 hex-parity fix).
    ScenarioSet set = makeSet(
        {makeHex(5), makeHex(5), makeHex(5), makeHex(5, {6, 99999, 99999, 99999}, /*terrModIdx=*/0)});
    BattleModel model{std::move(set)};

    Camera cam(2, 2);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = blankUnitTypesTable();
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderTerrain(fb, cam, model, nullptr);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x + 2, pos.y + 2) == 30);  // mod cell overwrote the overlay
}

TEST_CASE("terrain compose: map label text draws for a hex with a resolved label") {
    // A synthetic FontAtlas: the carve() precondition is a 640-wide sheet
    // (font_atlas.cpp), so build one and fill the entire first glyph row
    // (y in [0,8)) with a non-background index — every glyph carved from
    // that row (any char up to 0x5f) then renders as a solid ink block,
    // avoiding the need to hand-derive one glyph's exact sheet offset.
    IndexedImage fontSheet = blankSheet(640, 8);
    for (int i = 0; i < 640 * 8; ++i) fontSheet.pixels[i] = 9;
    FontAtlas::CarveSpec spec{/*primaryCol=*/0,   /*primaryRow=*/0,
                             /*extCol=*/FontAtlas::kNoExtended, /*extRow=*/0,
                             /*cellWidth=*/10,    /*cellHeight=*/8,
                             /*lineAdvance=*/10,  /*name=*/"test"};
    FontAtlas font = FontAtlas::carve(fontSheet, spec);

    IndexedImage sheet = blankSheet(640, 480);
    TileSet tiles = TileSet::forTest(miniTileInfo(), {std::move(sheet)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // Index 2 == hex (col=1, row=0), screen origin (48,25) — hex (0,0) sits
    // at (-5,-5), where the label's +13 y offset still leaves x=-5 off-frame.
    ScenarioSet set = makeSet(
        {makeHex(5), makeHex(5), makeHex(5, {}, 99999, /*labelId=*/42), makeHex(5)}, {MapLabel{42, "H"}});
    BattleModel model{std::move(set)};

    Camera cam(2, 2);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = blankUnitTypesTable();
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderTerrain(fb, cam, model, &font);

    // render_DrawMapLabel's full-zoom offset from the hex's own screen
    // position: +0xd (13px) applied to the y coordinate, then both the
    // measure and blit calls draw at a further (+3, +3) — final origin
    // (hexX+3, hexY+16).
    const ScreenXY pos = hexToScreen(cam, 1, 0);
    bool anyInk = false;
    for (int y = 0; y < font.height(); ++y)
        for (int x = 0; x < font.glyphWidth('H'); ++x)
            if (fb.pixel(pos.x + 3 + x, pos.y + 16 + y) == 9) anyInk = true;
    REQUIRE(anyInk);
}

TEST_CASE("terrain compose: labelFont == nullptr skips the label pass without crashing") {
    ScenarioSet set = makeSet({makeHex(5, {}, 99999, /*labelId=*/42), makeHex(5), makeHex(5), makeHex(5)},
                              {MapLabel{42, "H"}});
    BattleModel model{std::move(set)};
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));
    Camera cam(2, 2);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = blankUnitTypesTable();
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    REQUIRE_NOTHROW(renderer.renderTerrain(fb, cam, model, nullptr));
}

TEST_CASE("terrain compose: a hex with an unresolved tile id is skipped, never thrown") {
    IndexedImage sheet = blankSheet(640, 480);
    // id 5's cell marker at local (10,10) — a resolvable hex must still draw
    // normally alongside the unresolved one.
    sheet.pixels[(0 + 10) * 640 + (280 + 10)] = 42;
    TileSet tiles = TileSet::forTest(miniTileInfo(), {std::move(sheet)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // id 12345 is absent from the mini TILEINFO fixture.
    ScenarioSet set = makeSet({makeHex(12345), makeHex(5), makeHex(5), makeHex(5)});
    BattleModel model{std::move(set)};

    Camera cam(2, 2);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = blankUnitTypesTable();
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    REQUIRE_NOTHROW(renderer.renderTerrain(fb, cam, model, nullptr));

    // Hex (0,0) (the unresolved id) draws nothing at its own on-screen corner
    // (a point no neighbouring hex's 70x60 rect reaches).
    const ScreenXY pos00 = hexToScreen(cam, 0, 0);
    REQUIRE(fb.pixel(pos00.x + 10, pos00.y + 10) == 0);
    // Hex (1,0) (a resolvable id) still draws its marker normally — the skip
    // is local to the bad hex, not a frame-wide bail-out.
    const ScreenXY pos10 = hexToScreen(cam, 1, 0);
    REQUIRE(fb.pixel(pos10.x + 10, pos10.y + 10) == 42);
}

// ============================================================================
// Unit layer (Stage 5 Task 9, renderUnits). Every test below shares the
// per-layer marked-pixel technique above, but marks each layer's cell at
// LOCAL (0,0) so a shared destination pixel's FINAL value pins draw order —
// see the sub-draw-order test's comment for the citation. Camera is always a
// 3x3 map at scroll (0,0); hexToScreen(cam,col,row) gives each hex's screen
// origin (see hex_geometry.h) — renderUnits doesn't read MapHex content at
// all (no tileId/terrain lookups), only map.info.xsize/ysize for bounds, so
// makeRosterSet's ScenarioSet leaves `map.hexes` empty.
// ============================================================================

TEST_CASE("renderUnits: unit figure draws at its hex; markers stack in original order") {
    // sprite_DrawUnit (004d9180) sub-draw order, read directly off the shard:
    // figure/counter -> org/leader marker -> stack pips -> dug-in marker ->
    // render_DrawUnitOutline (hex-outline chrome), ALL at the exact same
    // render_HexToScreen(*param_3,*param_4) destination — no layer applies a
    // per-marker offset. Marking every layer's cell at local (0,0) means the
    // final framebuffer pixel at the hex origin is whichever layer drew LAST;
    // this single pixel therefore pins the full order figure(1)->org(2)->
    // dugIn(4)->outline(5) in one assertion (the defense count is zero).
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    sheets[0].pixels[0 * 640 + 0] = 1;  // type1/gfxClass0,state0,facing0,tier0 -> rect(0,0,70,60)
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));

    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[0 * 640 + 0] = 2;      // orgMarker(0,0) -> rect(0,0,70,60)
    mapBitsSheet.pixels[0 * 640 + 140] = 4;    // dugInMarker(0,0) -> rect(140,0,70,60)
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));

    IndexedImage chromeSheet = blankSheet(640, 480);
    chromeSheet.pixels[0 * 640 + 0] = 5;  // outline(kBlueAtRest) -> rect(0,0,71,61)
    UnitChromeSet chrome = UnitChromeSet::forTestOutline(std::move(chromeSheet));

    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // side0, unitTypeId1 (gfxClass0), attachedOrgId=555 (org marker gate),
    // dugIn=1 (dug-in gate), no defenses this turn.
    // row=1, not 0 (Stage 7 Task 9 hex-parity fix): odd column 1 no longer
    // carries the +30 y-offset (hex_geometry.h's own citation), so (1,0)'s
    // own screen y goes negative -- row=1 keeps this test's own hex safely
    // on-frame via its own row term, unrelated to the parity question this
    // test isn't about.
    ScenarioSet set = makeRosterSet(
        {makeUnit(1, /*side=*/0, /*col=*/1, /*row=*/1, /*unitTypeId=*/1, 50, 50,
                 /*attachedOrgId=*/555, /*dugIn=*/1)});
    BattleModel model{std::move(set)};
    model.night = false;  // daytime: figure branch regardless of selection/stacking
    // model.state.currentSide defaults to 0 (buildBattleState -- Confederate
    // opens) and this fixture's unit is side 0 too, so it reads as friendly,
    // unselected -> blue at-rest outline (the active side).

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 5);
}

TEST_CASE("renderUnits: a mid-move unit draws at its slide hex, not its committed hex "
         "(Stage 6 playtest bug 9)") {
    // gameplay.md §1 "Movement animation: hex-by-hex slide (not instant)": while
    // a move animation is in flight the unit's STATE is already at its
    // destination, but the sprite must be drawn at the hex it's currently
    // passing through. The `animSprite` override names the moving unit + that
    // hex; this proves it (a) suppresses the draw at the committed hex and
    // (b) paints the unit at the slide hex instead.
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    sheets[0].pixels[0 * 640 + 0] = 1;  // type1/gfxClass0,state0,facing0,tier0 -> rect(0,0,70,60)
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));

    IndexedImage chromeSheet = blankSheet(640, 480);
    chromeSheet.pixels[0 * 640 + 0] = 5;  // outline(kBlueAtRest) -> rect(0,0,71,61)
    UnitChromeSet chrome = UnitChromeSet::forTestOutline(std::move(chromeSheet));

    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));
    MapBitsSet mapBits = blankMapBits();

    // One unit, COMMITTED at (1,2) -- as if executeMove already landed it
    // there. (Stage 7 Task 9 hex-parity fix: shifted from (1,1) so the SLIDE
    // hex below, one row "north"/lower, still lands at a safely-positive
    // screen y -- (1,0) would go negative now that odd columns carry no
    // y-offset, hex_geometry.h's own citation. Map is 3x3, row 2 valid.)
    ScenarioSet set = makeRosterSet({makeUnit(1, /*side=*/0, /*col=*/1, /*row=*/2, /*unitTypeId=*/1)});
    BattleModel model{std::move(set)};
    model.night = false;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    // The unit is mid-slide, currently occupying (1,1) -- one hex north of its
    // committed (1,2) destination.
    const MoveAnimSprite anim{/*unitIdx=*/0, /*hexId=*/1 * 100 + 1};
    renderer.renderUnits(fb, cam, model, nullptr, nullptr, &anim);

    const ScreenXY committed = hexToScreen(cam, 1, 2);
    const ScreenXY slide = hexToScreen(cam, 1, 1);
    CHECK(fb.pixel(committed.x, committed.y) == 0);  // NOT drawn at the destination
    CHECK(fb.pixel(slide.x, slide.y) == 5);          // drawn at the hex it's passing through
}

TEST_CASE("renderUnits: stacked hex (2 occupants) draws BOTH figures at the hex origin") {
    // [CORRECTS the plan's "offset vertically" premise.] 004d9180 draws every
    // occupant's figure at the identical render_HexToScreen position — the
    // shard has no per-occupant offset math. The original's visual
    // "stacking" (battlefield.md's 18-battle-stacked-hex.png) comes from
    // each unit type's own distinctly-composed 70x60 art occupying a
    // different part of the cell canvas, not a renderer-computed offset.
    // Proven here with two DIFFERENT unit types whose synthetic markers sit
    // at different LOCAL offsets within their own (same-sized) cell, so both
    // survive independently at the shared destination without one erasing
    // the other.
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    // Unit A: type1 (gfxClass0 -> south1/file0), state1 (stacked) -> row
    // 1+(0&3)*2=1 -> rect(0,60,70,60); mark local (5,5).
    sheets[0].pixels[(60 + 5) * 640 + (0 + 5)] = 10;
    // Unit B: type5 (gfxClass4 -> south2/file1), state1 -> row
    // 1+(4&3)*2=1 -> rect(0,60,70,60) on its OWN sheet; mark local (55,55).
    sheets[1].pixels[(60 + 55) * 640 + (0 + 55)] = 20;
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({makeUnit(1, 0, 1, 1, /*unitTypeId=*/1),
                                     makeUnit(2, 0, 1, 1, /*unitTypeId=*/5)});
    BattleModel model{std::move(set)};
    model.night = false;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x + 5, pos.y + 5) == 10);
    REQUIRE(fb.pixel(pos.x + 55, pos.y + 55) == 20);
}

TEST_CASE("renderUnits: hex outlines — blue at-rest friendly, white selected friendly, red selected enemy") {
    // battlefield.md's selection model: friendly units carry a blue outline
    // at rest, the selected friendly unit's outline turns white, a selected
    // enemy unit gets red, unselected enemy units have none.
    IndexedImage chromeSheet = blankSheet(640, 480);
    chromeSheet.pixels[2 * 640 + 2] = 1;    // outline(kBlueAtRest), local(2,2) -- cell 0, pitch 71
    chromeSheet.pixels[2 * 640 + 73] = 2;   // outline(kWhiteSelected), local(2,2) -- cell 1: 71+2
    chromeSheet.pixels[2 * 640 + 144] = 3;  // outline(kRedSelectedEnemy), local(2,2) -- cell 2: 142+2
    UnitChromeSet chrome = UnitChromeSet::forTestOutline(std::move(chromeSheet));
    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = blankMapBits();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // Rows shifted +1 throughout (Stage 7 Task 9 hex-parity fix): row=0 for
    // an odd column (1) now lands at a negative screen y (hex_geometry.h's
    // own citation) -- (1,1)/(1,2)/(1,3)/(2,2) preserve every ORIGINAL
    // relative relationship (idx0 still one row "north" of idx1, etc.) while
    // staying safely on-frame. Map grown to 3x4 (Camera(3,4)) for the extra row.
    ScenarioSet set = makeRosterSet({
        makeUnit(1, /*side=*/0, 1, 1, /*unitTypeId=*/1),  // idx0: friendly, at rest
        makeUnit(2, /*side=*/0, 1, 2, /*unitTypeId=*/1),  // idx1: friendly, will be selected
        makeUnit(3, /*side=*/1, 1, 3, /*unitTypeId=*/1),  // idx2: enemy, will be selected
        makeUnit(4, /*side=*/1, 2, 2, /*unitTypeId=*/1),  // idx3: enemy, stays unselected
    }, /*cols=*/3, /*rows=*/4);
    BattleModel model{std::move(set)};
    model.night = false;
    // state.currentSide defaults to 0, matching this fixture's "friendly"
    // side-0 units (Stage 6 Task 7: the outline gate reads currentSide, not
    // playerSide -- see map_renderer.cpp's own citation).

    Camera cam(3, 4);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);

    // Pass 1: the friendly unit at hex(1,2) (idx1) is selected -> blue at
    // hex(1,1) (idx0, unselected friendly), white at hex(1,2).
    model.selectedUnit = 1;
    IndexedFramebuffer fb1;
    fb1.clear(0);
    renderer.renderUnits(fb1, cam, model);
    const ScreenXY p10 = hexToScreen(cam, 1, 1);
    const ScreenXY p11 = hexToScreen(cam, 1, 2);
    REQUIRE(fb1.pixel(p10.x + 2, p10.y + 2) == 1);
    REQUIRE(fb1.pixel(p11.x + 2, p11.y + 2) == 2);

    // Pass 2: the enemy unit at hex(1,3) (idx2) is selected -> red; the
    // enemy at hex(2,2) (idx3) stays unselected -> no outline drawn there.
    model.selectedUnit = 2;
    IndexedFramebuffer fb2;
    fb2.clear(0);
    renderer.renderUnits(fb2, cam, model);
    const ScreenXY p12 = hexToScreen(cam, 1, 3);
    const ScreenXY p21 = hexToScreen(cam, 2, 2);
    REQUIRE(fb2.pixel(p12.x + 2, p12.y + 2) == 3);
    REQUIRE(fb2.pixel(p21.x + 2, p21.y + 2) == 0);
}

TEST_CASE("renderUnits: the blue at-rest outline only draws for a friendly unit with movement left") {
    // Item 1 (owner playtest): "units without movement shouldn't have a blue
    // box around them." render_DrawUnitOutline (004b9990:19) gates the blue
    // (unselected) outline on mp > 0 (`unk_0x9c+4`), while the white (selected)
    // outline is unconditional. See map_renderer.cpp's drawOccupant() citation.
    IndexedImage chromeSheet = blankSheet(640, 480);
    chromeSheet.pixels[2 * 640 + 2] = 1;   // outline(kBlueAtRest), local(2,2) -- cell 0, pitch 71
    chromeSheet.pixels[2 * 640 + 73] = 2;  // outline(kWhiteSelected), local(2,2) -- cell 1: 71+2
    UnitChromeSet chrome = UnitChromeSet::forTestOutline(std::move(chromeSheet));
    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = blankMapBits();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // Rows shifted +1 throughout (Stage 7 Task 9 hex-parity fix, same
    // reasoning as the hex-outlines test above); map grown to 3x4.
    ScenarioSet set = makeRosterSet({
        // idx0: friendly, at rest, NO movement left -> must NOT get a blue box.
        makeUnit(1, /*side=*/0, 1, 1, /*unitTypeId=*/1, 50, 50, 99999, 0, /*movePoints=*/0),
        // idx1: friendly, at rest, HAS movement left -> blue box (the control).
        makeUnit(2, /*side=*/0, 1, 2, /*unitTypeId=*/1, 50, 50, 99999, 0, /*movePoints=*/12),
        // idx2: friendly, SELECTED, NO movement left -> white box draws anyway
        // (the selected outline is unconditional, mp-independent).
        makeUnit(3, /*side=*/0, 1, 3, /*unitTypeId=*/1, 50, 50, 99999, 0, /*movePoints=*/0),
    }, /*cols=*/3, /*rows=*/4);
    BattleModel model{std::move(set)};
    model.night = false;
    model.selectedUnit = 2;  // idx2

    Camera cam(3, 4);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    IndexedFramebuffer fb;
    fb.clear(0);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY p10 = hexToScreen(cam, 1, 1);
    const ScreenXY p11 = hexToScreen(cam, 1, 2);
    const ScreenXY p12 = hexToScreen(cam, 1, 3);
    REQUIRE(fb.pixel(p10.x + 2, p10.y + 2) == 0);  // mp==0 at-rest -> no blue box
    REQUIRE(fb.pixel(p11.x + 2, p11.y + 2) == 1);  // mp>0 at-rest -> blue box
    REQUIRE(fb.pixel(p12.x + 2, p12.y + 2) == 2);  // selected -> white box despite mp==0
}

TEST_CASE("renderUnits: strength-tier figure cell rises WITH strength (full-strength shows more figures)") {
    // Item 5 (owner playtest): a defender that took casualties appeared to
    // GAIN figures. The strength-tier axis picks the sprite column
    // (col = facing*3 + tier, facing 0 here); the original maps LOW strength
    // -> tier 0 (fewest figures) and FULL strength -> tier 2 (most figures)
    // (sprite_UnitStrengthTier 004d9880 + FUN_00475180, strength-proportional).
    // Type 2 has 3Sizes?=1 (tier art), Gfx id# 0 -> sheet 0, side 0, state 0,
    // facing(formation) 0 -> the drawn cell is column == tier at row 0.
    IndexedImage sheet0 = blankSheet(640, 480);
    sheet0.pixels[5 * 640 + (0 * 70 + 5)] = 11;    // tier 0 cell, local(5,5)
    sheet0.pixels[5 * 640 + (1 * 70 + 5)] = 12;    // tier 1 cell
    sheet0.pixels[5 * 640 + (2 * 70 + 5)] = 13;    // tier 2 cell
    std::vector<IndexedImage> sheets;
    sheets.reserve(8);
    sheets.push_back(std::move(sheet0));
    for (int i = 1; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();  // no outline sheet -> no ring interference
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // Wave 5 Task G: values RE-DERIVED for the class-wide denominator fix
    // (map_renderer.cpp's classStrengthThreshold citation) — the polarity
    // direction this test guards is unchanged, only the numbers that produce
    // each tier. All three units share type 2 (one class), processed in this
    // roster-file order: unit1 (men=90) sets the class threshold to
    // round(90*0.8)=72 (the largest men seen, so later units don't raise it
    // further); oneThird=72/3=24, twoThird=48. unit1: 90>48 -> tier2. unit2
    // (men=40): 24<40<=48 (and 40!=48) -> tier1. unit3 (men=10): 10<=24 ->
    // tier0. origMen no longer feeds strengthTier at all (kept ==men here,
    // cosmetic only).
    ScenarioSet set = makeRosterSet({
        makeUnit(1, /*side=*/0, 1, 0, /*unitTypeId=*/2, /*men=*/90, /*origMen=*/90),  // -> tier 2
        makeUnit(2, /*side=*/0, 1, 1, /*unitTypeId=*/2, /*men=*/40, /*origMen=*/40),  // -> tier 1
        makeUnit(3, /*side=*/0, 1, 2, /*unitTypeId=*/2, /*men=*/10, /*origMen=*/10),  // -> tier 0
    });
    BattleModel model{std::move(set)};
    model.night = false;  // force the figure branch regardless of selection

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    IndexedFramebuffer fb;
    fb.clear(0);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pFull = hexToScreen(cam, 1, 0);
    const ScreenXY pMid = hexToScreen(cam, 1, 1);
    const ScreenXY pLow = hexToScreen(cam, 1, 2);
    REQUIRE(fb.pixel(pFull.x + 5, pFull.y + 5) == 13);  // full strength -> tier 2 (most figures)
    REQUIRE(fb.pixel(pMid.x + 5, pMid.y + 5) == 12);    // reduced       -> tier 1
    REQUIRE(fb.pixel(pLow.x + 5, pLow.y + 5) == 11);    // depleted      -> tier 0 (fewest figures)
}

TEST_CASE("renderUnits: a routed unit (outcomeCode==2) renders the facing-2 TIER-0 fleeing pose, "
          "OVERRIDING both its own formation AND its live strength tier [RE 004d9740:33-41: the "
          "`unk_0xa4+8==2` branch forces facing=2 AND subframe/tier=0 together, atomically, and "
          "RETURNS before ever calling sprite_UnitStrengthTier -- unk_0xa4+8 IS "
          "BattleUnit::outcomeCode (roster +0xac); see re/notes/unitgfx.md's facing row and Stage "
          "10 Task 12b recon (blank/casualty art at facing2/tier>0 in every shipped sheet)]") {
    // Three units, same class/type (2), so classStrengthThreshold is shared:
    // the two men=90 units set the class threshold to round(90*0.8)=72
    // (oneThird=24, twoThird=48), giving men=90 -> tier2 and men=40 -> tier1
    // when NOT routed. unit0 (normal, men=90) is the "what tier2 draws"
    // control. unit1 (routed, men=90) proves the fix even for a unit that
    // would be FULL-STRENGTH tier2 if it weren't routed -- pre-fix this drew
    // col8 (facing2*3+tier2), which every shipped sheet leaves fully blank
    // (recon Q1), reproducing the reported "routed unit draws nothing" bug.
    // unit2 (routed, men=40) proves the same forcing at a different live
    // tier (tier1) -- pre-fix this drew col7 (facing2*3+tier1), which every
    // shipped sheet populates with a CASUALTY sprite, not a second rout
    // frame (recon Q1). Both routed units must land on col6
    // (facing2*3+tier0), the only facing-2 column any shipped sheet ever
    // populates with the running/scattering rout pose (loader gate
    // 004d8c30:138-142: facing==2 subframe>0 is never extracted for any
    // class, either side).
    IndexedImage sheet0 = blankSheet(640, 480);
    sheet0.pixels[5 * 640 + (5 * 70 + 5)] = 21;  // col=5 (facing1*3+tier2): unit0's cell (control)
    sheet0.pixels[5 * 640 + (6 * 70 + 5)] = 26;  // col=6 (facing2*3+tier0): the routed pose (expected)
    sheet0.pixels[5 * 640 + (7 * 70 + 5)] = 27;  // col=7 (facing2*3+tier1): casualty art (must NOT draw)
    sheet0.pixels[5 * 640 + (8 * 70 + 5)] = 28;  // col=8 (facing2*3+tier2): blank in every sheet (must NOT draw)
    std::vector<IndexedImage> sheets;
    sheets.reserve(8);
    sheets.push_back(std::move(sheet0));
    for (int i = 1; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({
        makeUnit(1, /*side=*/0, 1, 0, /*unitTypeId=*/2, /*men=*/90, /*origMen=*/90),  // normal, tier2 control
        makeUnit(2, /*side=*/0, 1, 1, /*unitTypeId=*/2, /*men=*/90, /*origMen=*/90),  // routed, full strength
        makeUnit(3, /*side=*/0, 1, 2, /*unitTypeId=*/2, /*men=*/40, /*origMen=*/40),  // routed, reduced strength
    });
    BattleModel model{std::move(set)};
    model.night = false;
    model.state.units[0].formation = 1;
    model.state.units[1].formation = 1;
    model.state.units[1].outcomeCode = 2;  // routed, would be tier2 if not routed
    model.state.units[2].formation = 1;
    model.state.units[2].outcomeCode = 2;  // routed, would be tier1 if not routed

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    IndexedFramebuffer fb;
    fb.clear(0);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pNormal = hexToScreen(cam, 1, 0);
    const ScreenXY pRoutedFull = hexToScreen(cam, 1, 1);
    const ScreenXY pRoutedReduced = hexToScreen(cam, 1, 2);
    REQUIRE(fb.pixel(pNormal.x + 5, pNormal.y + 5) == 21);        // formation-driven facing, own tier -- unchanged
    REQUIRE(fb.pixel(pRoutedFull.x + 5, pRoutedFull.y + 5) == 26);     // forced tier0, NOT its natural tier2 (col8)
    REQUIRE(fb.pixel(pRoutedReduced.x + 5, pRoutedReduced.y + 5) == 26);  // forced tier0, NOT its natural tier1 (col7)
}

TEST_CASE("renderUnits: a selected unit with an attached org draws the SAME plain org marker, not a giant selected variant") {
    // EMPIRICALLY PINNED (live Wine oracle, this session — see
    // map_renderer.cpp's drawOccupant() citation and battlefield.md):
    // selecting an org-attached unit does NOT swap to
    // MapBitsSet::orgMarkerSelected()'s big cell — the small, side/pos-
    // indexed orgMarker() cell stays exactly as it was unselected. This
    // supersedes the prior (wrong) "selected -> big variant" reading.
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    // Fill the WHOLE orgMarkerSelected() 70x60 source cell (280,420)-(349,479)
    // with a distinct sentinel -- if drawOccupant regresses back to the old
    // swap, this proves it by showing up at the hex instead of the plain
    // marker below.
    for (int y = 420; y < 480; ++y)
        for (int x = 280; x < 350; ++x) mapBitsSheet.pixels[size_t(y) * 640 + x] = 1;
    mapBitsSheet.pixels[0 * 640 + 0] = 2;  // orgMarker(0,0) rect(0,0,70,60), local(0,0)
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitSpriteSet sprites = blankUnitSprites();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // row=1, not 0 (Stage 7 Task 9 hex-parity fix: (1,0)'s own screen y is
    // now negative, hex_geometry.h's own citation).
    ScenarioSet set = makeRosterSet(
        {makeUnit(1, /*side=*/0, 1, 1, /*unitTypeId=*/1, 50, 50, /*attachedOrgId=*/555)});
    BattleModel model{std::move(set)};
    model.night = false;
    // state.currentSide defaults to 0, matching this fixture's unit's own
    // side and therefore the hotseat viewer.
    model.selectedUnit = 0;  // the roster's only unit

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 2);  // the plain marker drew, not the selected variant
    model.state.units[0].orgIdx = 0;
    model.selectedUnit.reset();  // the global cursor can be off the carrier
    model.placingCommanderOrg = 0;
    fb.clear(0);
    renderer.renderUnits(fb, cam, model);
    CHECK(fb.pixel(pos.x, pos.y) == 1);
    model.placingCommanderOrg.reset();
    model.state.units[0].attachedOrgIdx = -1;
    fb.clear(0);
    renderer.renderUnits(fb, cam, model);
    CHECK(fb.pixel(pos.x, pos.y) == 0);  // detached, despite the authored f22
}

TEST_CASE("renderUnits hides the opposing commander's star even when selected", "[viewer297]") {
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    // Mutation check: fill BOTH the plain orgMarker(1,0) cell (side1) AND the
    // orgMarkerSelected() cell with sentinels -- a gate that's accidentally
    // inverted, or a lingering selected-variant fallback, would still leak a
    // non-zero pixel at the hex; only a correctly-gated "draw nothing at all"
    // passes.
    for (int y = 0; y < 60; ++y)
        for (int x = 70; x < 140; ++x) mapBitsSheet.pixels[size_t(y) * 640 + x] = 3;  // orgMarker(1,0)
    for (int y = 420; y < 480; ++y)
        for (int x = 280; x < 350; ++x) mapBitsSheet.pixels[size_t(y) * 640 + x] = 4;  // orgMarkerSelected()
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitSpriteSet sprites = blankUnitSprites();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // Enemy unit (side1), org-attached, SELECTED -- the case oracle 16/live
    // session directly observed showing no star at all. row=1, not 0 (Stage 7
    // Task 9 hex-parity fix: (1,0)'s own screen y is now negative).
    ScenarioSet set = makeRosterSet(
        {makeUnit(1, /*side=*/1, 1, 1, /*unitTypeId=*/1, 50, 50, /*attachedOrgId=*/555)});
    BattleModel model{std::move(set)};
    model.night = false;
    // state.currentSide defaults to 0 (Confederate's own half); the unit
    // above (side 1) is the enemy relative to it.
    model.selectedUnit = 0;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 0);  // no marker at all -- gated out
}

TEST_CASE("Command stars follow the viewer while outlines follow the active side", "[viewer297]") {
    IndexedImage chromeSheet = blankSheet(640, 480);
    chromeSheet.pixels[2 * 640 + 2] = 1;  // outline(kBlueAtRest), local(2,2) -- cell 0, pitch 71
    UnitChromeSet chrome = UnitChromeSet::forTestOutline(std::move(chromeSheet));
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[0 * 640 + 70] = 9;  // orgMarker(side=1, pos=0) -> rect(70,0,70,60)
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitSpriteSet sprites = blankUnitSprites();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // A single side-1 (Union) unit, org-attached, left UNselected so the
    // outline check exercises kBlueAtRest (friendly-at-rest) specifically.
    // row=1, not 0 (Stage 7 Task 9 hex-parity fix: (1,0)'s own screen y is
    // now negative).
    ScenarioSet set = makeRosterSet(
        {makeUnit(1, /*side=*/1, 1, 1, /*unitTypeId=*/1, 50, 50, /*attachedOrgId=*/555)});
    BattleModel model{std::move(set)};
    model.night = false;
    model.playerSide = 0;
    model.state.currentSide = 1;
    bool showStar = true;
    bool showOutline = true;
    SECTION("hotseat hands the map to side one") {}
    SECTION("a human watches side one's AI move") {
        model.state.aiControlled = {false, true};
        showStar = false;
    }
    SECTION("side one's human watches the other army move") {
        model.state.currentSide = 0;
        model.playerSide = 1;
        model.state.aiControlled = {true, false};
        showOutline = false;
    }
    SECTION("a spectator watches both computers from side zero") {
        model.state.aiControlled = {true, true};
        model.state.spectatorSide = 0;
        showStar = false;
    }

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    CHECK(fb.pixel(pos.x + 2, pos.y + 2) == (showOutline ? 1 : 0));
    CHECK(fb.pixel(pos.x, pos.y) == (showStar ? 9 : 0));
}

TEST_CASE("renderUnits: dug-in unit draws the entrenchment (shovel) marker") {
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    // dugInMarker(side=0, occ=0) -> cellX=2, cellY=0 -> rect(140,0,70,60).
    mapBitsSheet.pixels[3 * 640 + 143] = 9;
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitSpriteSet sprites = blankUnitSprites();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // idx0 moved from (1,0) to (1,2) (Stage 7 Task 9 hex-parity fix: (1,0)'s
    // own screen y is now negative, hex_geometry.h's own citation); idx1
    // stays at (1,1), already safe.
    ScenarioSet set = makeRosterSet({
        makeUnit(1, 0, 1, 2, /*unitTypeId=*/1, 50, 50, /*attachedOrgId=*/99999, /*dugIn=*/1),
        makeUnit(2, 0, 1, 1, /*unitTypeId=*/1, 50, 50, /*attachedOrgId=*/99999, /*dugIn=*/0),
    });
    BattleModel model{std::move(set)};
    model.night = false;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY p10 = hexToScreen(cam, 1, 2);
    REQUIRE(fb.pixel(p10.x + 3, p10.y + 3) == 9);
    const ScreenXY p11 = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(p11.x + 3, p11.y + 3) == 0);  // not dug in: no marker
}

TEST_CASE("renderUnits: VP flag marker draws at its hex in the owning side's art") {
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = objectiveBits();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // hexes shifted from (1,0)/(1,1) to (1,1)/(1,2) (Stage 7 Task 9
    // hex-parity fix: (1,0)'s own screen y is now negative).
    ScenarioSet set = makeRosterSet({});  // no units needed
    set.map.hexes.resize(9);                // column-major, 3x3
    set.map.hexes[1 * 3 + 1].list8 = {0, 5};  // hex(1,1): a VP hex (either side's value counts)
    set.map.hexes[1 * 3 + 2].list8 = {5, 0};  // hex(1,2)
    BattleModel model{std::move(set)};
    model.state.vpOwner[1 * 100 + 1] = 0;  // hex(1,1) captured by side0
    model.state.vpOwner[1 * 100 + 2] = 1;  // hex(1,2) captured by side1

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY p10 = hexToScreen(cam, 1, 1);
    const ScreenXY p11 = hexToScreen(cam, 1, 2);
    REQUIRE(fb.pixel(p10.x + 4, p10.y + 4) == 7);
    REQUIRE(fb.pixel(p11.x + 4, p11.y + 4) == 8);

    // 00442890 draws flags before the movement shading in 004b7a40.
    const std::unordered_map<int, int> reachable;
    renderer.renderUnits(fb, cam, model, &reachable);
    CHECK(fb.pixel(p11.x + 4, p11.y + 4) == 10);
}

// #77 (0045ae60, pins-77.md R1): the flag is gated on the map, not on an owner entry. An owned hex
// without a VP value draws nothing, a supply hex (.MHX field 18) draws no flag whoever owns it, and an
// unowned VP hex uses the neutral flag.
TEST_CASE("renderUnits: VP flag needs a VP value and no supply flag; owner 2 is neutral (#77, #109)") {
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = objectiveBits();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({});
    set.map.hexes.resize(9);
    set.map.hexes[1 * 3 + 1].list8 = {0, 0};                              // hex(1,1): owned, no VP value
    set.map.hexes[1 * 3 + 2].list8 = {5, 5};                              // hex(1,2): VP and supply
    set.map.hexes[1 * 3 + 2].list18 = {0, 1};
    set.map.hexes[2 * 3 + 1].list8 = {5, 5};                              // hex(2,1): VP, unowned
    BattleModel model{std::move(set)};
    model.state.vpOwner[1 * 100 + 1] = 0;
    model.state.vpOwner[1 * 100 + 2] = 1;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY a = hexToScreen(cam, 1, 1), b = hexToScreen(cam, 1, 2), c = hexToScreen(cam, 2, 1);
    CHECK(fb.pixel(a.x + 4, a.y + 4) == 0);
    CHECK(fb.pixel(b.x + 4, b.y + 4) == 0);
    CHECK(fb.pixel(c.x + 4, c.y + 4) == 9);
}

TEST_CASE("renderUnits: supply icons use both sides, coast terrain and live F11 values", "[vp][map-reports]") {
    IndexedImage sheet = blankSheet(640, 480);
    sheet.pixels[364 * 640 + 4] = 10;    // land side 0
    sheet.pixels[364 * 640 + 74] = 11;   // land side 1
    sheet.pixels[364 * 640 + 75] = 11;
    sheet.pixels[364 * 640 + 354] = 12;  // water side 0
    sheet.pixels[364 * 640 + 425] = 13;  // water side 1
    sheet.pixels[4 * 640 + 494] = 14;    // F11 side 0
    sheet.pixels[64 * 640 + 495] = 15;   // F11 side 1
    sheet.pixels[4 * 640 + 286] = 16;    // neutral F11 owner
    sheet.pixels[64 * 640 + 286] = 17;   // neutral plain owner

    MapBitsSet bits = MapBitsSet::forTest(std::move(sheet));
    UnitChromeSet chrome;
    UnitSpriteSet sprites = blankUnitSprites();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));
    const test::CorpusRuleTables tables;
    MapRenderer renderer(tiles, mods, sprites, bits, chrome, tables.unitTypes);
    BattleModel model{makeRosterSet({})};
    auto& map = model.set.map;
    map.hexes.resize(9);
    map.terrainMods.push_back({{0, 1}});
    auto& hex = map.hexes[4];  // (1,1)
    hex.terrModIdx = 99999;
    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    const auto pos = hexToScreen(cam, 1, 1);
    IndexedFramebuffer fb;
    auto paint = [&](const MapReportPaint* reports = nullptr) {
        fb.clear(0);
        renderer.renderUnits(fb, cam, model, nullptr, nullptr, nullptr, nullptr, reports);
    };
    auto pixel = [&](int x) { return fb.pixel(pos.x + x, pos.y + 4); };

    // Zero VP value. Both sides paint in order, so the second wins an overlap.
    hex.list18 = {1, 0};
    paint();
    CHECK(pixel(4) == 10);
    CHECK(pixel(5) == 0);
    hex.list18 = {1, 1};
    paint();
    CHECK(pixel(4) == 11);
    CHECK(pixel(5) == 11);
    hex.u12 = 1101000;  // water centre, two separated water edges
    paint();
    CHECK(pixel(4) == 12);
    CHECK(pixel(5) == 13);
    hex.u12 = 1100001;  // matching ends are an adjacent pair
    paint();
    CHECK(pixel(4) == 11);
    hex.u12 = 1111000;
    hex.terrModIdx = 0;  // positive TMD column 1 forces ground
    paint();
    CHECK(pixel(4) == 11);
    hex.u12 = 1111111;  // all water wins even with the modifier
    model.state.setVpPair(101, {0, -3});
    paint();
    CHECK(pixel(4) == 12);
    CHECK(pixel(5) == 13);
    CHECK(pixel(6) == 0);

    MapReports reports;
    reports.toggle(MapReport::VictoryPoints);
    const auto font = FontAtlas::carve(blankSheet(640, 32), kMenuFontSpec);
    const MapReportPaint f11{reports, tables.view(map), font, 0, {}};
    paint(&f11);
    CHECK(pixel(4) == 12);  // zero value leaves the supply icon
    CHECK(pixel(5) == 15);  // side 1 value over the icon
    CHECK(pixel(6) == 0);   // still no owner
    model.state.setVpPair(101, {4, -3});
    hex.list18.clear();
    paint(&f11);
    CHECK(pixel(4) == 14);
    CHECK(pixel(5) == 15);
    CHECK(pixel(6) == 16);
}

// Stage 38 A3: the flag gate reads the cell's live list8, so a melee-created VP hex gains its flag and a
// hex the battle zeroed loses it.
TEST_CASE("renderUnits: the VP flag gate reads the live list8, not the loaded field 8", "[stage38][vp]") {
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    MapBitsSet mapBits = objectiveBits();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({});
    set.map.hexes.resize(9);
    set.map.hexes[1 * 3 + 2].list8 = {5, 0};  // hex(1,2): a VP hex on the map
    BattleModel model{std::move(set)};
    model.state.vpOwner[1 * 100 + 1] = 0;
    model.state.vpOwner[1 * 100 + 2] = 1;
    model.state.setVpPair(1 * 100 + 1, {5, 5});  // created by melee
    model.state.setVpPair(1 * 100 + 2, {0, 0});  // zeroed in battle

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY a = hexToScreen(cam, 1, 1), b = hexToScreen(cam, 1, 2);
    CHECK(fb.pixel(a.x + 4, a.y + 4) == 7);
    CHECK(fb.pixel(b.x + 4, b.y + 4) == 0);
}

TEST_CASE("renderUnits: movement-range shading draws over hexes absent from reachableHexes, "
         "and is skipped entirely when reachableHexes is nullptr") {
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    // MapBitsSet::moveRangeUnreachable() -> cellX=0,cellY=7 -> rect(0,420,70,60).
    mapBitsSheet.pixels[424 * 640 + 4] = 9;
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({});
    BattleModel model{std::move(set)};
    Camera cam(3, 3);
    cam.scrollTo(0, 0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);

    // Hexes (1,1)/(1,2) -- the same pair the VP-flag test above uses (Stage 7
    // Task 9 hex-parity fix: (1,0) now clips off-screen, hex_geometry.h's
    // own citation, so it's no longer the safe on-screen choice it once was).
    const std::unordered_map<int, int> reachable = {{1 * 100 + 1, 0}};  // only hex(1,1) reachable
    IndexedFramebuffer fbShaded;
    fbShaded.clear(0);
    renderer.renderUnits(fbShaded, cam, model, &reachable);

    const ScreenXY p10 = hexToScreen(cam, 1, 1);  // reachable -- no shade
    const ScreenXY p11 = hexToScreen(cam, 1, 2);  // not reachable -- shaded
    CHECK(fbShaded.pixel(p10.x + 4, p10.y + 4) == 0);
    CHECK(fbShaded.pixel(p11.x + 4, p11.y + 4) == 9);

    IndexedFramebuffer fbNoSelection;
    fbNoSelection.clear(0);
    renderer.renderUnits(fbNoSelection, cam, model, nullptr);
    CHECK(fbNoSelection.pixel(p11.x + 4, p11.y + 4) == 0);  // nullptr -- no shading at all
}

TEST_CASE("renderUnits: an attackable enemy hex is excluded from the move-range shading") {
    // Stage 6 playtest bug 10: an enemy hex the selected unit can attack is
    // NEVER a legal move destination (so it's absent from reachableHexes and
    // would otherwise shade), but it must render UNSHADED so it reads as
    // attackable, not greyed (orders.md §3a: the shade tile draws only where
    // BOTH the reached flag and the attack/LOS flag are 0). MapRenderer takes
    // the caller's planAttack-derived `attackableHexes` set for exactly this.
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[424 * 640 + 4] = 9;  // moveRangeUnreachable() -> rect(0,420,70,60)
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({});
    BattleModel model{std::move(set)};
    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);

    // Nothing reachable; hex(1,2) is attackable, hex(1,1) is neither (Stage 7
    // Task 9 hex-parity fix: shifted from (1,0)/(1,1), see the sibling test
    // above).
    const std::unordered_map<int, int> reachable = {};
    const std::unordered_set<int> attackable = {1 * 100 + 2};
    IndexedFramebuffer fb;
    fb.clear(0);
    renderer.renderUnits(fb, cam, model, &reachable, &attackable);

    const ScreenXY p10 = hexToScreen(cam, 1, 1);  // unreachable + not attackable -> shaded
    const ScreenXY p11 = hexToScreen(cam, 1, 2);  // attackable -> NOT shaded
    CHECK(fb.pixel(p10.x + 4, p10.y + 4) == 9);
    CHECK(fb.pixel(p11.x + 4, p11.y + 4) == 0);
}

TEST_CASE("renderUnits: strength tier — a depleted unit picks the tier-0 (fewest-figures) cell") {
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    // type2: gfxClass0, "3Sizes?"=1 (tier art enabled). state0 (single
    // occupant) -> row0. tier maps to column (facing0*3+tier): tier0->srcX0,
    // tier1->srcX70, tier2->srcX140.
    sheets[0].pixels[0 * 640 + 0] = 33;  // tier0 cell, local (0,0)
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // Wave 5 Task G: re-derived for the class-wide denominator fix
    // (map_renderer.cpp's classStrengthThreshold citation). The tier is
    // relative to the whole CLASS's threshold, not this unit's own origMen
    // -- so a second, much larger same-class (type 2) sibling is needed to
    // give the class a real ceiling to be depleted RELATIVE TO; without one,
    // a lone unit's own men always sets its own class's threshold and lands
    // at tier 2 regardless of size (the "single-unit class" continuity guard
    // this file's own dedicated test below covers). Sibling men=200 sets the
    // class threshold to round(200*0.8)=160 (oneThird=53, twoThird=106); the
    // unit under test (men=20) is well under oneThird -> tier0. Placed off
    // at hex(2,2), far from the checked hex and never itself pixel-checked.
    ScenarioSet set = makeRosterSet({
        makeUnit(1, 0, 1, 1, /*unitTypeId=*/2, /*men=*/20, /*origMen=*/90),
        makeUnit(2, 0, 2, 2, /*unitTypeId=*/2, /*men=*/200, /*origMen=*/200),
    });
    BattleModel model{std::move(set)};
    model.night = false;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 33);
}

TEST_CASE("renderUnits: strength-tier class threshold is computed across unit TYPES sharing a class, "
         "not per-type") {
    // Wave 5 Task G item (a): classStrengthThreshold() must group by
    // UNITTYPE.TXT's "class" column (record +0x2c), not by unitTypeId --
    // miniUnitTypes()'s type 6 shares type 2's class (2) but is a DIFFERENT
    // type. A small type-2 unit (men=30) sharing its class with a much
    // bigger type-6 sibling (men=90) must be judged against the SIBLING's
    // threshold: round(90*0.8)=72, oneThird=24, twoThird=48; 24<30<=48 ->
    // tier1. A wrongly type-scoped implementation would instead see the
    // small unit as the max of ITS OWN type (30), giving threshold
    // round(30*0.8)=24, oneThird=8, twoThird=16, and 30>16 -> tier2 --
    // distinguishable from tier1 by the sprite cell actually drawn.
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    sheets[0].pixels[0 * 640 + 0] = 11;    // tier0 cell, local(0,0)
    sheets[0].pixels[0 * 640 + 70] = 12;   // tier1 cell
    sheets[0].pixels[0 * 640 + 140] = 13;  // tier2 cell
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    // type2 unit (checked) at hex(1,1); type6 sibling (bigger, same class,
    // never itself checked) at hex(2,2).
    ScenarioSet set = makeRosterSet({
        makeUnit(1, 0, 1, 1, /*unitTypeId=*/2, /*men=*/30, /*origMen=*/30),
        makeUnit(2, 0, 2, 2, /*unitTypeId=*/6, /*men=*/90, /*origMen=*/90),
    });
    BattleModel model{std::move(set)};
    model.night = false;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 12);  // tier1, judged against the CLASS's threshold
}

TEST_CASE("renderUnits: strength tier — an undamaged unit well below its class's max is NOT tier 2 "
         "(the muzzle-flash regression)") {
    // Wave 5 Task G item (c), THE reported defect: the port drew the
    // muzzle-flash sprite (tier 2's deployed-pose cell) for a small,
    // UNDAMAGED artillery unit next to a much bigger sibling of the same
    // class, because the old code compared `men` against 1/3 and 2/3 of the
    // SAME unit's own `origMen` -- for ANY undamaged unit (men==origMen>0),
    // `men*3 <= origMen*2` reduces to `3 <= 2`, always false, so the old code
    // ALWAYS returned tier2, no matter how small that unit is next to its
    // class. Pre-fix-fail: `strengthTier(sizesGate, /*men=*/30, /*origMen=*/30)`
    // returns 2 under the old signature. Fixed: the sibling (men=200) sets
    // the class threshold to round(200*0.8)=160 (oneThird=53, twoThird=106);
    // the undamaged unit under test (men=origMen=30) is well under oneThird
    // -> tier0.
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    sheets[0].pixels[0 * 640 + 0] = 11;    // tier0 cell, local(0,0)
    sheets[0].pixels[0 * 640 + 140] = 13;  // tier2 cell -- the muzzle-flash regression's own cell
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({
        makeUnit(1, 0, 1, 1, /*unitTypeId=*/2, /*men=*/30, /*origMen=*/30),   // undamaged, checked
        makeUnit(2, 0, 2, 2, /*unitTypeId=*/2, /*men=*/200, /*origMen=*/200),  // bigger sibling, same class
    });
    BattleModel model{std::move(set)};
    model.night = false;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 11);  // tier0, NOT the tier2 muzzle-flash cell (== 13)
}

TEST_CASE("renderUnits: strength tier — a single-unit class always draws full strength (continuity guard)") {
    // Wave 5 Task G item (d): when a unit is the ONLY member of its class in
    // the scenario, its own men value IS the class max -- classStrengthThreshold
    // sets threshold=round(men*0.8), and for any men>0 that's always
    // comfortably above 2/3 of ITSELF (round(x*0.8) < x, and dividing by 3
    // then doubling shrinks it further), so a lone, fully healthy unit must
    // still draw tier2 -- this is NOT a special case in the implementation,
    // just a consequence of the general formula, guarded here so a future
    // change can't silently break the common "only one artillery unit in
    // this scenario" case.
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    sheets[0].pixels[0 * 640 + 140] = 13;  // tier2 cell, local(0,0)
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({makeUnit(1, 0, 1, 1, /*unitTypeId=*/2, /*men=*/50, /*origMen=*/50)});
    BattleModel model{std::move(set)};
    model.night = false;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 13);
}

TEST_CASE("renderUnits: strength tier — degraded stat7/stat8 lands a LOWER tier than raw men alone "
          "would give [RE issue #14: the numerator is organizationStrength(stat7,stat8,men), not "
          "bare men -- combat.cpp's own already-ported quality-adjusted composite]") {
    // Two type-2 (class 2) siblings with EQUAL men=90 -- classStrengthThreshold's
    // raw-men-scaled denominator is therefore IDENTICAL for both:
    // threshold=round(90*0.8)=72, oneThird=24, twoThird=48. The only
    // difference is quality: unit1 is full-quality (u7=u8=100, makeUnit's own
    // default), unit2 is degraded (u7=u8=50).
    //   unit1 numerator = organizationStrength(100,100,90) = 90 (f(100)==1.0
    //     exactly) -> 90>48 -> tier2.
    //   unit2 numerator: f(50) = (50 + (100-50)*0.25)*0.01 = 0.625;
    //     organizationStrength = round(0.625*0.625*90) = round(35.15625) = 35
    //     -> 24<35<=48 (and 35!=48) -> tier1.
    // Bare `men` (90 for both) would put BOTH at tier2 -- the tier split
    // here is only possible because the numerator reads stat7/stat8.
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    sheets[0].pixels[0 * 640 + 70] = 12;   // tier1 cell, local(0,0)
    sheets[0].pixels[0 * 640 + 140] = 13;  // tier2 cell, local(0,0)
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));
    MapBitsSet mapBits = blankMapBits();
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({
        makeUnit(1, 0, 1, 1, /*unitTypeId=*/2, /*men=*/90, /*origMen=*/90),  // full quality, checked
        makeUnit(2, 0, 2, 2, /*unitTypeId=*/2, /*men=*/90, /*origMen=*/90, /*attachedOrgId=*/99999,
                 /*dugIn=*/0, /*movePoints=*/50, /*u7=*/50, /*u8=*/50),  // degraded, checked
    });
    BattleModel model{std::move(set)};
    model.night = false;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pFull = hexToScreen(cam, 1, 1);
    const ScreenXY pDegraded = hexToScreen(cam, 2, 2);
    REQUIRE(fb.pixel(pFull.x, pFull.y) == 13);          // equal men, full quality -> tier2
    REQUIRE(fb.pixel(pDegraded.x, pDegraded.y) == 12);  // SAME men, degraded quality -> tier1
}

TEST_CASE("renderUnits: class 0xb/0xc (naval) forces the figure even at night, regardless of Gfx id#") {
    // 004d9180 line 49's OR condition reads UNITTYPE.TXT's "class" column
    // (record +0x2c) — Frigate=0xb, Gunboat/Mortar Gunboat=0xc — NOT the
    // "Gfx id#" column (+0x38) used for sprite-cell selection (a DIFFERENT
    // column; conflating the two was spec review round 1's bug). Type 3 has
    // class=0xb but an ORDINARY Gfx id# (5), proving the condition reads
    // class.
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    // type3: Gfx id#=5, side0 -> fileIndex 5/4=1 (south2, sheets[1]).
    // state0 (single occupant), facing0, tier0 -> row (0)+(5&3)*2=2 -> srcY=120.
    sheets[1].pixels[120 * 640 + 0] = 44;
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));

    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[360 * 640 + 140] = 99;  // counter(0) rect(140,360,70,60), local(0,0)
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({makeUnit(1, 0, 1, 1, /*unitTypeId=*/3)});
    BattleModel model{std::move(set)};
    model.night = true;  // night would normally force the box/counter fallback

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 44);  // the figure drew, not the counter
}

TEST_CASE("renderUnits: a Gfx id# of 0xb/0xc alone does NOT force the figure — ordinary class still counters at night") {
    // The inverse of the previous test: type 4 has Gfx id#=0xb (11, looks
    // naval by sprite-sheet-selection id) but an ORDINARY class (1) — the
    // figure-forcing condition must ignore Gfx id# entirely and fall back
    // to the box/counter at night, unselected, unstacked.
    std::vector<IndexedImage> sheets;
    for (int i = 0; i < 8; ++i) sheets.push_back(blankSheet(640, 480));
    // type4: Gfx id#=11, side0 -> fileIndex 11/4=2 (south3, sheets[2]).
    // state0, facing0, tier0 -> row (0)+(11&3)*2=6 -> srcY=360. Marked so a
    // wrongly-fired figure branch would be visible at the same destination.
    sheets[2].pixels[360 * 640 + 0] = 77;
    UnitSpriteSet sprites = UnitSpriteSet::forTest(std::move(sheets));

    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[360 * 640 + 140] = 55;  // counter(0) rect(140,360,70,60), local(0,0)
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitChromeSet chrome = blankChrome();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));

    ScenarioSet set = makeRosterSet({makeUnit(1, 0, 1, 1, /*unitTypeId=*/4)});
    BattleModel model{std::move(set)};
    model.night = true;

    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    renderer.renderUnits(fb, cam, model);

    const ScreenXY pos = hexToScreen(cam, 1, 1);
    REQUIRE(fb.pixel(pos.x, pos.y) == 55);  // the counter drew, not the figure
}

TEST_CASE("MOUSE01 day and night map overlays both skip every pixel", "[map-overlays]") {
    const auto sheet = loadLbm(test::bundledGamePaths().picsDir() / "MOUSE01.LBM");
    REQUIRE(sheet.width == 640);
    REQUIRE(sheet.height == 480);
    const auto nonzero = [&](int x, int y, int w, int h) {
        int count = 0;
        for (int row = y; row < y + h; ++row)
            for (int col = x; col < x + w; ++col)
                count += sheet.pixels[row * sheet.width + col] != 0;
        return count;
    };
    CHECK(nonzero(455, 136, 70, 60) == 0);   // 004f2c40, day
    CHECK(nonzero(530, 136, 70, 60) == 0);   // 004f2c44, night
    CHECK(nonzero(290, 137, 71, 61) == 190); // the grid on the same sheet
}

// ============================================================================
// UnitChromeSet::generate() (Item 2, hex-outline ring). A synthetic 4-entry
// palette with the three oracle-sampled ring colors at known, easily
// distinguished indices (everything else black) — the same nearestIndex
// mechanism win95_style_test.cpp/wood_style_test.cpp already exercise for
// their own generated chrome, applied here.
// ============================================================================

TEST_CASE("UnitChromeSet::generate produces a distinctly-colored, hollow hex ring per Outline state") {
    std::array<Color, 256> pal{};
    pal[10] = Color{0, 0, 245};      // blue -> kBlueAtRest
    pal[20] = Color{255, 255, 255};  // white -> kWhiteSelected
    pal[30] = Color{234, 51, 35};    // red -> kRedSelectedEnemy

    UnitChromeSet chrome = UnitChromeSet::generate(pal);

    const auto blue = chrome.outline(UnitChromeSet::Outline::kBlueAtRest);
    const auto white = chrome.outline(UnitChromeSet::Outline::kWhiteSelected);
    const auto red = chrome.outline(UnitChromeSet::Outline::kRedSelectedEnemy);
    REQUIRE(blue.has_value());
    REQUIRE(white.has_value());
    REQUIRE(red.has_value());

    // Cell size is the round-5b-pinned 71x61 (kCellW/kCellH + 1), not the
    // ordinary 70x60 unit-art cell.
    REQUIRE(blue->w == 71);
    REQUIRE(blue->h == 61);
    // Three non-overlapping cells, laid out left to right.
    REQUIRE(blue->srcX == 0);
    REQUIRE(white->srcX == 71);
    REQUIRE(red->srcX == 142);

    auto sample = [](const CellRef& c, int localX, int localY) {
        return c.sheet->pixels[size_t(c.srcY + localY) * size_t(c.sheet->width) + size_t(c.srcX + localX)];
    };

    // Flat top edge (y=0): a continuous run of the cell's own color, wide
    // enough to be unmistakably the flat hex edge, not a stray pixel.
    int topRunBlue = 0;
    for (int x = 0; x < 71; ++x)
        if (sample(*blue, x, 0) == nearestIndex(pal, Color{0, 0, 245})) ++topRunBlue;
    REQUIRE(topRunBlue > 20);

    // Hollow: the cell's own center pixel is background (transparent index
    // 0), not filled -- this is a RING, not a solid hex.
    REQUIRE(sample(*blue, 35, 30) == 0);
    REQUIRE(sample(*white, 35, 30) == 0);
    REQUIRE(sample(*red, 35, 30) == 0);

    // Left/right points (x=0 and x=70) both present at the ring's own split
    // row (y=31 -- map_renderer.cpp's own tuned kRingSplitY) -- the two ends
    // of the same ring, not just one edge drawn.
    REQUIRE(sample(*white, 0, 31) != 0);
    REQUIRE(sample(*white, 70, 31) != 0);

    // Each state's ring is colored with ITS OWN nearest-index color, not a
    // shared/copy-pasted one.
    REQUIRE(sample(*blue, 0, 31) == nearestIndex(pal, Color{0, 0, 245}));
    REQUIRE(sample(*white, 0, 31) == nearestIndex(pal, Color{255, 255, 255}));
    REQUIRE(sample(*red, 0, 31) == nearestIndex(pal, Color{234, 51, 35}));
}

TEST_CASE("renderUnits: a direct-fire target without LOS shades when Line of Fire is on",
          "[stage14][line-of-fire]") {
    // Rules side: artillery at 106 (Range 5), enemy at 102, tree at 104 on a 10x10 map.
    // planAttack's attackable set is what BattleScreenInput feeds the renderer.
    // X-1: no TILEINFO Tree row -- LOS keys MapHex::u2; this TILEINFO only feeds terrain lookups.
    const auto rulesTiles = rules_test::makeUniformTileInfo();
    const auto rulesTrans = rules_test::treeTransFx();
    ScenarioMap rulesMap = rules_test::makeUniformMap(10, 10);
    rulesMap.hexes[size_t(1 * 10 + 4)].u2 = 32768;  // hex 104: TRANSFX Tree key (P-9/X-1)
    BattleState st;
    BattleUnit gun; gun.side = 0; gun.hexId = 106; gun.unitTypeIdx = 4; gun.weaponIdx = 2;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    st.addUnit(gun);
    BattleUnit foe = gun; foe.side = 1; foe.hexId = 102; foe.unitTypeIdx = 0; foe.weaponIdx = 0;
    st.addUnit(foe);
    rules_test::passWorthiness(st.units[0]);
    const auto attackable = [&](bool lof) {
        std::unordered_set<int> s;
        if (planAttack(st, 0, 102, rules_test::makeUnitTypes(), rules_test::makeWeapons(), rulesMap, rulesTiles,
                       rules_test::makeUniformTerrFx(), rulesTrans, AttackEligibilityOptions{.lineOfFire = lof})
                .result.ok)
            s.insert(102);
        return s;
    };
    // Renderer side: the same shape as the existing attackable-exclusion test above.
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[424 * 640 + 4] = 9;
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));
    BattleModel model{makeRosterSet({})};
    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    const std::unordered_map<int, int> reachable;  // nothing reachable: only the attack set un-shades
    const ScreenXY p = hexToScreen(cam, 1, 2);
    for (bool lof : {true, false}) {
        INFO("lineOfFire=" << lof);
        const auto set = attackable(lof);
        IndexedFramebuffer fb;
        fb.clear(0);
        renderer.renderUnits(fb, cam, model, &reachable, &set);
        CHECK(fb.pixel(p.x + 4, p.y + 4) == (lof ? 9 : 0));
    }
}

TEST_CASE("renderUnits: an indirect target without LOS draws the mark-2 cell", "[stage14][line-of-fire]") {
    // 004b7a40 draws DAT_005a8da0 (MAPBITS (70,420,70,60) = cell (1,7)) for mark 2; mark 1 draws nothing.
    const auto rulesTrans = rules_test::treeTransFx();
    ScenarioMap rulesMap = rules_test::makeUniformMap(10, 10);
    rulesMap.hexes[size_t(1 * 10 + 4)].u2 = 32768;  // tree on 106 -> 102
    IndexedImage mapBitsSheet = blankSheet(640, 480);
    mapBitsSheet.pixels[424 * 640 + 4] = 9;    // cell (0,7): the shade tile
    mapBitsSheet.pixels[424 * 640 + 74] = 11;  // cell (1,7): the mark-2 tile
    MapBitsSet mapBits = MapBitsSet::forTest(std::move(mapBitsSheet));
    UnitChromeSet chrome = blankChrome();
    UnitSpriteSet sprites = blankUnitSprites();
    SpreadTable unitTypes = miniUnitTypes();
    TileSet tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    ModifierCells mods = ModifierCells::forTest(blankSheet(70, 60));
    BattleModel model{makeRosterSet({})};
    Camera cam(3, 3);
    cam.scrollTo(0, 0);
    MapRenderer renderer(tiles, mods, sprites, mapBits, chrome, unitTypes);
    const std::unordered_map<int, int> reachable;
    const std::unordered_set<int> attackable{102};  // an indirect weapon is never blocked (0xc cleared)
    const ScreenXY p = hexToScreen(cam, 1, 2);
    for (bool lof : {true, false}) {
        INFO("lineOfFire=" << lof);
        std::unordered_set<int> blind;
        if (attackRangeMark(106, 102, 5, /*weaponIndirect=*/true, lof, rulesMap, rulesTrans) ==
            AttackRangeMark::kIndirectBlind)
            blind.insert(102);
        IndexedFramebuffer fb;
        fb.clear(0);
        renderer.renderUnits(fb, cam, model, &reachable, &attackable, nullptr, &blind);
        CHECK(fb.pixel(p.x + 4, p.y + 4) == (lof ? 11 : 0));
    }
}

TEST_CASE("Times Defended draws the side's capped count even for a lone unit", "[display]") {
    IndexedImage sheet = blankSheet(640, 480);
    // Side 1, no stack, n = 1..3. The center is clear of outlines.
    for (int n = 1; n <= 3; ++n)
        sheet.pixels[(3 * 60 + 30) * 640 + (2 + n) * 70 + 35] = uint8_t(100 + n);
    auto bits = MapBitsSet::forTest(std::move(sheet));
    auto sprites = blankUnitSprites();
    auto chrome = blankChrome();
    auto types = miniUnitTypes();
    auto tiles = TileSet::forTest(miniTileInfo(), {blankSheet(640, 480)});
    auto mods = ModifierCells::forTest(blankSheet(70, 60));
    MapRenderer renderer(tiles, mods, sprites, bits, chrome, types);
    BattleModel model(makeRosterSet({makeUnit(1, 1, 1, 1, 1, 100, 100)}));
    Camera cam(3, 3);
    const auto pos = hexToScreen(cam, 1, 1);
    IndexedFramebuffer fb;
    auto pixel = [&]() {
        fb.clear(0);
        renderer.renderUnits(fb, cam, model);
        return fb.pixel(pos.x + 35, pos.y + 30);
    };
    CHECK(pixel() == 0);
    for (int n : {1, 2, 3, 4}) {
        model.state.units[0].defensesThisTurn = n;
        CHECK(pixel() == 100 + std::min(3, n));
    }
    model.display.defended = false;
    CHECK(pixel() == 0);
}
