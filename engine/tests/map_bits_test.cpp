#include <catch2/catch_test_macros.hpp>

#include "battle/map_bits.h"
#include "corpus_util.h"

using namespace cwg2;

namespace {

IndexedImage blankSheet() {
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);
    return sheet;
}

}  // namespace

// Bank rects below are the pixel-rect literals passed to render_RegisterTileCell
// in render_LoadMapBits (00443dd0); cellX/cellY = rect / (70,60).

TEST_CASE("MapBitsSet::counter — g_UnitBoxCounterFull (005acbf0)") {
    // 00443dd0 line ~356: side0 rect (0x8c,0x168,0x46,0x3c) = (140,360,70,60);
    // side1 one column right at (0xd2,0x168) = (210,360,70,60).
    IndexedImage sheet = blankSheet();
    sheet.pixels[360 * 640 + 141] = 7;  // inside side0's cell
    MapBitsSet mb = MapBitsSet::forTest(std::move(sheet));

    auto c0 = mb.counter(0);
    REQUIRE(c0.has_value());
    REQUIRE(c0->srcX == 140);
    REQUIRE(c0->srcY == 360);
    REQUIRE(c0->w == 70);
    REQUIRE(c0->h == 60);
    REQUIRE(c0->sheet->pixels[360 * 640 + 141] == 7);

    auto c1 = mb.counter(1);
    REQUIRE(c1.has_value());
    REQUIRE(c1->srcX == 210);
    REQUIRE(c1->srcY == 360);

    REQUIRE_FALSE(mb.counter(-1).has_value());
    REQUIRE_FALSE(mb.counter(2).has_value());
}

TEST_CASE("MapBitsSet::orgMarker — g_UnitOrgMarkerTable (005acdf0)") {
    // 00443dd0 lines 72-125 pack the 6 (side,pos) slots SIDE-MAJOR: 3
    // consecutive records per side stepping y by 60, then the other side's
    // 3 at x+70. Record index = (pixel-ptr-field - 0x24 - base)/0x28:
    // index0 (0,0); index1 (0,0x3c)=(0,60); index2 (0,0x78)=(0,120);
    // index3 (0x46,0)=(70,0); index4 (0x46,0x3c)=(70,60); index5 (0x46,0x78)=(70,120).
    MapBitsSet mb = MapBitsSet::forTest(blankSheet());

    auto p00 = mb.orgMarker(0, 0);  // index 0
    REQUIRE(p00.has_value());
    REQUIRE(p00->srcX == 0);
    REQUIRE(p00->srcY == 0);

    auto p01 = mb.orgMarker(0, 1);  // index 1
    REQUIRE(p01.has_value());
    REQUIRE(p01->srcX == 0);
    REQUIRE(p01->srcY == 60);

    auto p02 = mb.orgMarker(0, 2);  // index 2
    REQUIRE(p02.has_value());
    REQUIRE(p02->srcX == 0);
    REQUIRE(p02->srcY == 120);

    auto p10 = mb.orgMarker(1, 0);  // index 3
    REQUIRE(p10.has_value());
    REQUIRE(p10->srcX == 70);
    REQUIRE(p10->srcY == 0);

    auto p12 = mb.orgMarker(1, 2);  // index 5
    REQUIRE(p12.has_value());
    REQUIRE(p12->srcX == 70);
    REQUIRE(p12->srcY == 120);

    REQUIRE_FALSE(mb.orgMarker(2, 0).has_value());
    REQUIRE_FALSE(mb.orgMarker(0, 3).has_value());
}

TEST_CASE("MapBitsSet::stackPip — g_UnitStackPipsFull (005a86f0)") {
    // 00443dd0's side/occ/n nested loop (~lines 322-354) derives pixel x from
    // `side*3+(n-1)` (NOT occ) and pixel y from `3+occ`:
    // side0,occ0,n1 -> cellX=0,cellY=3 -> (0,180,70,60)
    // side0,occ0,n3 -> cellX=2,cellY=3 -> (140,180)
    // side1,occ2,n3 -> cellX=5,cellY=5 -> (350,300)
    MapBitsSet mb = MapBitsSet::forTest(blankSheet());

    auto s0o0n1 = mb.stackPip(0, 0, 1);
    REQUIRE(s0o0n1.has_value());
    REQUIRE(s0o0n1->srcX == 0);
    REQUIRE(s0o0n1->srcY == 180);

    auto s0o0n3 = mb.stackPip(0, 0, 3);
    REQUIRE(s0o0n3.has_value());
    REQUIRE(s0o0n3->srcX == 140);
    REQUIRE(s0o0n3->srcY == 180);

    auto s1o2n3 = mb.stackPip(1, 2, 3);
    REQUIRE(s1o2n3.has_value());
    REQUIRE(s1o2n3->srcX == 350);
    REQUIRE(s1o2n3->srcY == 300);

    REQUIRE_FALSE(mb.stackPip(0, 0, 0).has_value());  // n is 1-based
    REQUIRE_FALSE(mb.stackPip(0, 0, 4).has_value());
    REQUIRE_FALSE(mb.stackPip(0, 3, 1).has_value());
}

TEST_CASE("MapBitsSet::dugInMarker — g_UnitDugInMarkerFull (005a89c0)") {
    // 00443dd0 lines 132-185: same side-major pack as orgMarker, shifted 2
    // columns right. index=side*3+occ -> cellX=2+side, cellY=occ.
    // index0 (0x8c,0)=(140,0); index3 (0xd2,0)=(210,0); index5 (0xd2,0x78)=(210,120).
    MapBitsSet mb = MapBitsSet::forTest(blankSheet());

    auto d00 = mb.dugInMarker(0, 0);  // index 0
    REQUIRE(d00.has_value());
    REQUIRE(d00->srcX == 140);
    REQUIRE(d00->srcY == 0);

    auto d10 = mb.dugInMarker(1, 0);  // index 3
    REQUIRE(d10.has_value());
    REQUIRE(d10->srcX == 210);
    REQUIRE(d10->srcY == 0);

    auto d12 = mb.dugInMarker(1, 2);  // index 5
    REQUIRE(d12.has_value());
    REQUIRE(d12->srcX == 210);
    REQUIRE(d12->srcY == 120);

    REQUIRE_FALSE(mb.dugInMarker(-1, 0).has_value());
    REQUIRE_FALSE(mb.dugInMarker(0, -1).has_value());
}

TEST_CASE("MapBitsSet::orgMarkerSelected — g_UnitOrgMarkerSelected") {
    // 00443dd0 line 62: render_RegisterTileCell(&g_UnitOrgMarkerSelected, ...,
    // 0x118,0x1a4,0x46,0x3c,...) = rect (280,420,70,60) -> cellX 4, cellY 7.
    // Single fixed cell: sprite_DrawUnit (004d9180) uses
    // `puVar3 = &g_UnitOrgMarkerSelected` directly, no side/pos offset.
    IndexedImage sheet = blankSheet();
    sheet.pixels[420 * 640 + 281] = 9;  // inside the cell
    MapBitsSet mb = MapBitsSet::forTest(std::move(sheet));

    auto c = mb.orgMarkerSelected();
    REQUIRE(c.has_value());
    REQUIRE(c->srcX == 280);
    REQUIRE(c->srcY == 420);
    REQUIRE(c->w == 70);
    REQUIRE(c->h == 60);
    REQUIRE(c->sheet->pixels[420 * 640 + 281] == 9);
}

TEST_CASE("MapBitsSet::moveRangeUnreachable — g_MoveRangeUnreachableTile") {
    // re/export/decomp/00443dd0_render_LoadMapBits.c line 222:
    // render_RegisterTileCell(&g_MoveRangeUnreachableTile, ..., 0,0x1a4,0x46,
    // 0x3c,...) = rect (0,420,70,60) -> cellX 0, cellY 7. CODE-EXACT (Stage 6
    // Task 8 research), not a candidate/guess -- see map_bits.h's own
    // citation.
    IndexedImage sheet = blankSheet();
    sheet.pixels[420 * 640 + 1] = 5;  // inside the cell
    MapBitsSet mb = MapBitsSet::forTest(std::move(sheet));

    auto c = mb.moveRangeUnreachable();
    REQUIRE(c.has_value());
    REQUIRE(c->srcX == 0);
    REQUIRE(c->srcY == 420);
    REQUIRE(c->w == 70);
    REQUIRE(c->h == 60);
    REQUIRE(c->sheet->pixels[420 * 640 + 1] == 5);
}

TEST_CASE("MapBitsSet accessors yield nullopt with no sheet loaded") {
    MapBitsSet mb;  // default-constructed: sheet_ is null
    REQUIRE_FALSE(mb.counter(0).has_value());
    REQUIRE_FALSE(mb.orgMarker(0, 0).has_value());
    REQUIRE_FALSE(mb.stackPip(0, 0, 1).has_value());
    REQUIRE_FALSE(mb.dugInMarker(0, 0).has_value());
    REQUIRE_FALSE(mb.orgMarkerSelected().has_value());
    REQUIRE_FALSE(mb.moveRangeUnreachable().has_value());
}

TEST_CASE("Bundled objective flags use the active MAPBITS sheet at both scales", "[vp]") {
    for (bool half : {false, true}) {
        for (bool night : {false, true}) {
            const auto bits = MapBitsSet::load(test::bundledGamePaths(), night, half);
            CHECK_FALSE(bits.vpOwner(-1, false));
            CHECK_FALSE(bits.vpOwner(3, false));
            const int width = half ? 35 : 70, height = half ? 30 : 60;
            constexpr int columns[] = {5, 6, 4};
            for (int owner : {0, 1, 2}) {
                CAPTURE(half, night, owner);
                const auto flag = bits.vpOwner(owner, false);
                REQUIRE(flag);
                CHECK(flag->srcX == columns[owner] * width);
                CHECK(flag->srcY == height);
                CHECK(flag->w == width);
                CHECK(flag->h == height);
                int painted = 0;
                for (int y = 0; y < height; ++y)
                    for (int x = 0; x < width; ++x)
                        painted += flag->sheet->pixels[(flag->srcY + y) * flag->sheet->width + flag->srcX + x] != 0;
                CHECK(painted > 0);
                CHECK(painted < width * height);
            }
        }
    }
}
