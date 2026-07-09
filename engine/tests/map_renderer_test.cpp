// Tests for the terrain compositor (battle/map_renderer.h, Stage 5 Task 7).
// Synthetic sheets + marked pixels, mirroring tile_set_test.cpp's pattern:
// every sheet pixel is 0 (transparent under colorKey0) except a hand-placed
// marker, so a marker's presence/absence/final-value pins draw order without
// needing real corpus art.
#include <catch2/catch_test_macros.hpp>

#include "battle/camera.h"
#include "battle/hex_geometry.h"
#include "battle/map_renderer.h"
#include "battle/modifier_cells.h"
#include "battle/tile_set.h"
#include "gamedata/game_set.h"
#include "gamedata/tileinfo.h"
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
    h.u16 = terrModIdx;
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

}  // namespace

TEST_CASE("terrain compose: base tile pixels land at the hex's screen position") {
    IndexedImage sheet = blankSheet(640, 480);
    // id 5 -> rect (280,0,70,60); mark local (3,3) (checked at hex (1,0),
    // matching the plan's worked example) and local (10,10) (checked at hex
    // (0,0), whose screen origin is (-5,-5) — (3,3) there would be off-frame).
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

    MapRenderer renderer(tiles, mods);
    renderer.renderTerrain(fb, cam, model, nullptr);

    // Hex (1,0): odd column, kCenter==0 -> screen (53-5, 30-5) = (48, 25).
    const ScreenXY pos = hexToScreen(cam, 1, 0);
    REQUIRE(pos.x == 48);
    REQUIRE(pos.y == 25);
    REQUIRE(fb.pixel(pos.x + 3, pos.y + 3) == 42);
    // Hex (0,0) shares the same tile id but a different screen cell; its copy
    // of the marker lands at its own position, not hex (1,0)'s.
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

    // Column-major storage (index = col*ysize + row, mhx.md field 0): index 2
    // is hex (col=1, row=0), whose screen origin (48,25) is on-frame — hex
    // (0,0) sits at (-5,-5), where a local offset as small as (2,2) would
    // read off the framebuffer's edge.
    ScenarioSet set = makeSet({makeHex(5), makeHex(5), makeHex(5, {6, 99999, 99999, 99999}), makeHex(5)});
    BattleModel model{std::move(set)};

    Camera cam(2, 2);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods);
    renderer.renderTerrain(fb, cam, model, nullptr);

    const ScreenXY pos = hexToScreen(cam, 1, 0);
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

    // Index 2 == hex (col=1, row=0) — see the previous test's comment on why
    // (0,0)'s (-5,-5) origin is unsafe for a (2,2) local offset.
    ScenarioSet set = makeSet(
        {makeHex(5), makeHex(5), makeHex(5, {6, 99999, 99999, 99999}, /*terrModIdx=*/0), makeHex(5)});
    BattleModel model{std::move(set)};

    Camera cam(2, 2);
    cam.scrollTo(0, 0);
    IndexedFramebuffer fb;
    fb.clear(0);

    MapRenderer renderer(tiles, mods);
    renderer.renderTerrain(fb, cam, model, nullptr);

    const ScreenXY pos = hexToScreen(cam, 1, 0);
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

    MapRenderer renderer(tiles, mods);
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

    MapRenderer renderer(tiles, mods);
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

    MapRenderer renderer(tiles, mods);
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
