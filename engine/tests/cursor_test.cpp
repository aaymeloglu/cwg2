// Tests for the game-drawn mouse cursor (ui/cursor.h). Corpus-gated: the frames
// are carved from the real MOUSE02.LBM, so these SKIP when the shipped data is
// absent, using the same CWG2_DATA convention as the other corpus tests. Exact
// values are sourced from the decomp (input_LoadCursors 0044f3f0, the sheet
// builder FUN_004b4460, sprite_PutSprite 004b4530) — see cursor.h and
// re/notes/av.md "Sprite cursor".
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <stdexcept>
#include <vector>

#include "corpus_util.h"
#include "ui/cursor.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;

namespace {

// The cursor art lives at <root>/CWG2DATA/PICS/MOUSE02.LBM.
fs::path corpusPicsDirOrSkip() {
    fs::path pics = corpusDataRoot() / "CWG2DATA" / "PICS";
    if (!fs::exists(pics / "MOUSE02.LBM"))
        SKIP("cursor art not present at " + (pics / "MOUSE02.LBM").string());
    return pics;
}

}  // namespace

TEST_CASE("loads 0x2e frames of 32x32") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    REQUIRE(cur.frameCount() == 0x2e);
}

TEST_CASE("draw composites the shape with color-key transparency") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    IndexedFramebuffer fb;
    fb.clear(123);
    cur.setShape(0);
    cur.draw(fb, 100, 100);
    int changed = 0, kept = 0;
    for (int y = 100; y < 132; ++y)
        for (int x = 100; x < 132; ++x)
            (fb.pixel(x, y) == 123 ? kept : changed)++;
    REQUIRE(changed > 0);
    REQUIRE(kept > 0);  // the arrow shape leaves transparent (index-0) pixels
}

TEST_CASE("draw writes nothing outside the 32x32 cell") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    IndexedFramebuffer fb;
    fb.clear(7);
    cur.setShape(0);
    cur.draw(fb, 100, 100);
    // A border ring just outside the cell must stay canvas — the cut is exactly
    // 32 wide/tall, so a too-large crop would bleed here.
    for (int x = 99; x <= 132; ++x) {
        REQUIRE(fb.pixel(x, 99) == 7);
        REQUIRE(fb.pixel(x, 132) == 7);
    }
    for (int y = 99; y <= 132; ++y) {
        REQUIRE(fb.pixel(99, y) == 7);
        REQUIRE(fb.pixel(132, y) == 7);
    }
}

TEST_CASE("shape 0 arrow tip is pinned to the top-left pixel") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    IndexedFramebuffer fb;
    fb.clear(200);
    cur.setShape(0);
    cur.draw(fb, 100, 100);
    // Shape 0 is the up-left arrow whose tip sits at cell (0,0). Its ink there is
    // palette index 111 (measured from MOUSE02.LBM). An off-by-one grid cut would
    // move the tip or change this index.
    REQUIRE(fb.pixel(100, 100) == 111);
    // The top-right corner of the cell is transparent, so the canvas shows through.
    REQUIRE(fb.pixel(131, 100) == 200);
}

TEST_CASE("draw anchors the frame at the hotspot (no offset for shape 0)") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    // Hotspots default to (0,0) per the decomp, so the tip lands exactly on the
    // passed position wherever it is drawn.
    IndexedFramebuffer a, b;
    a.clear(0);
    b.clear(0);
    cur.setShape(0);
    cur.draw(a, 40, 40);
    cur.draw(b, 250, 300);
    REQUIRE(a.pixel(40, 40) == 111);
    REQUIRE(b.pixel(250, 300) == 111);
}

TEST_CASE("setShape clamps out-of-range indices") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    cur.setShape(-5);
    REQUIRE(cur.shape() == 0);
    cur.setShape(9999);
    REQUIRE(cur.shape() == cur.frameCount() - 1);
    cur.setShape(3);
    REQUIRE(cur.shape() == 3);
}

TEST_CASE("draw clips at screen edges without wrapping") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    IndexedFramebuffer fb;
    fb.clear(9);
    cur.setShape(0);
    cur.draw(fb, 630, 470);  // bottom-right, most of the cell off-screen
    cur.draw(fb, -10, -10);  // top-left, origin off-screen
    // Far-side pixels must stay canvas — a bad clip would wrap the crop around
    // to the opposite edge. (The -10,-10 draw legitimately covers the top-left
    // corner, so we probe the corners away from both draws.)
    REQUIRE(fb.pixel(0, 470) == 9);
    REQUIRE(fb.pixel(629, 0) == 9);
}

TEST_CASE("load throws when the cursor art is missing") {
    // Point at a real but art-free directory (corpus-free, always runs).
    fs::path empty = fs::temp_directory_path() / "cwg2_cursor_test_no_art";
    fs::create_directories(empty);
    fs::remove(empty / "MOUSE02.LBM");  // ensure absent
    REQUIRE_THROWS_AS(SpriteCursor::load(empty), std::runtime_error);
}

// --- Stage 50 (#183): cursor id -> frame (g_CursorShapeDefs) ---------------

TEST_CASE("Stage 50 #183: frameForCursorId follows input_LoadCursors' def table (0044f3f0), first match, def 0 "
          "otherwise (0044e8b0)") {
    // The result screen's five ids (0042d020 [0x583b40]).
    CHECK(SpriteCursor::frameForCursorId(0x17) == 22);
    CHECK(SpriteCursor::frameForCursorId(0x19) == 24);
    CHECK(SpriteCursor::frameForCursorId(0x1f) == 30);
    CHECK(SpriteCursor::frameForCursorId(0x21) == 32);
    CHECK(SpriteCursor::frameForCursorId(0x27) == 38);
    // The irregular head of the table: ids 0 and 1 share frame 0, 0x0e/0x0d are swapped, 0x0d/0x0f/0x10
    // draw frame 0, and 0x11/0x12 are registered twice (the first wins).
    CHECK(SpriteCursor::frameForCursorId(0x00) == 0);
    CHECK(SpriteCursor::frameForCursorId(0x01) == 0);
    CHECK(SpriteCursor::frameForCursorId(0x02) == 1);
    CHECK(SpriteCursor::frameForCursorId(0x0c) == 0x0b);
    CHECK(SpriteCursor::frameForCursorId(0x0e) == 0x0c);
    CHECK(SpriteCursor::frameForCursorId(0x0d) == 0);
    CHECK(SpriteCursor::frameForCursorId(0x0f) == 0);
    CHECK(SpriteCursor::frameForCursorId(0x10) == 0);
    CHECK(SpriteCursor::frameForCursorId(0x11) == 0x0e);
    CHECK(SpriteCursor::frameForCursorId(0x12) == 0x0f);
    CHECK(SpriteCursor::frameForCursorId(0x13) == 0x12);
    CHECK(SpriteCursor::frameForCursorId(0x2a) == 0x29);
    // An id no def carries resolves to def 0's frame.
    CHECK(SpriteCursor::frameForCursorId(0x2b) == 0);
    CHECK(SpriteCursor::frameForCursorId(-1) == 0);
}

TEST_CASE("corpus: Stage 50 #183: the result screen's five cursor frames are one sabre drawn in palette indices "
          "192..196") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    const auto drawn = [&](int frame) {
        IndexedFramebuffer fb;
        fb.clear(0);
        cur.setShape(frame);
        cur.draw(fb, 0, 0);
        std::vector<uint8_t> px;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) px.push_back(fb.pixel(x, y));
        return px;
    };
    const std::vector<uint8_t> sabre = drawn(22);
    int ink = 0;
    for (uint8_t p : sabre) {
        if (p == 0) continue;
        ++ink;
        CHECK((p >= 192 && p <= 196));
    }
    CHECK(ink > 50);
    for (int f : {24, 30, 32, 38}) CHECK(drawn(f) == sabre);
}
