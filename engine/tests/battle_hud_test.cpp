// Tests for BattleHud (shell/screens/battle_hud.h, Stage 5 Task 11): the
// at-start battle HUD -- dual unit panels (independent per-side persistence),
// button strip + hover hints, message strip, and the floating minimap window
// (drag, click-recenter, map-proportional unit dots, clamped viewport rect).
// Font/harness pattern follows briefing_screen_test.cpp: a solid-ink
// synthetic sheet carved with the real kMenuFontSpec, and a rectHasInk probe
// (Stage 4's origin-pin pattern) rather than pixel-exact glyph shapes.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "battle/camera.h"
#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "platform/framebuffer.h"
#include "shell/screens/battle_hud.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::TempDir;

namespace {

// SCRNPART.LBM, synthetic: a 640x480 uncompressed PBM whose button-strip
// source rows are each filled with a distinct, easy-to-assert index --
// battle_hud.cpp's kStripSrcY = {418, 450} (pixel-dumped off the real sheet,
// see that file's citation) is what BattleHud::render blits from, so this
// fixture marks exactly those two 640x22 bands. Everything else is a filler
// index distinct from both strip markers, the font's ink index, and every
// literal color battle_hud.cpp itself uses (200/80/135/149/255/126), so a
// test can tell "real content drew here" from "background show-through".
constexpr int kSide0StripFill = 210;
constexpr int kSide1StripFill = 211;
constexpr int kBackgroundFill = 50;

void writeScrnpart(const fs::path& path) {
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

    std::vector<uint8_t> body(size_t(w) * h, uint8_t(kBackgroundFill));
    for (int y = 418; y < 440; ++y)
        for (int x = 0; x < w; ++x) body[size_t(y) * w + x] = uint8_t(kSide0StripFill);
    for (int y = 450; y < 472; ++y)
        for (int x = 0; x < w; ++x) body[size_t(y) * w + x] = uint8_t(kSide1StripFill);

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

    static IndexedImage fontSheet() {
        IndexedImage img;
        img.width = 640;
        img.height = 32;
        img.pixels.assign(size_t(img.width) * img.height, 1);  // solid ink, index 1
        for (auto& c : img.palette) c = Color{200, 200, 200};
        return img;
    }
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
    BattleModel m;
    m.set = makeSet(units, leaders, orgs, mapCols, mapRows);
    m.playerSide = side;
    return m;
}

// `men` also seeds `origMen` (a fresh/full-strength synthetic unit, men ==
// origMen -- the same shape every BULL1 corpus pair has at turn 1): Task 13
// found displayedStrength() reads `origMen`, not `men` (battlefield.md
// "STRENGTH NUMBER" OPEN QUESTION -- ANSWERED), so a caller that wants the
// boxed number to reflect its `men` argument needs both fields populated.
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

TEST_CASE("render blits the real SCRNPART button-strip row -- fixed layout for both sides",
         "[battle_hud]") {
    // KNOWN, NOT IMPLEMENTED DIVERGENCE (spec review): the original reorders
    // the whole strip for g_CurrentPlayer==1 (battle_hud.cpp's citation on
    // kTurnGroup); this port renders the g_CurrentPlayer==0 layout for both
    // sides, so both models below must produce the SAME strip content.
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);

    BattleModel confed = makeModel(/*side=*/0, {});
    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, confed, cam);
    // Source row 418-439 -> dest y=437, full width; sampled well clear of the
    // message-rect text overlay (x=194..451).
    CHECK(fb.pixel(50, 440) == kSide0StripFill);

    BattleModel unionM = makeModel(/*side=*/1, {});
    IndexedFramebuffer fb2;
    hud.render(h.ctx, fb2, unionM, cam);
    CHECK(fb2.pixel(50, 440) == kSide0StripFill);
}

TEST_CASE("render fills the WHOLE bar height with real art -- no map show-through below the strip",
         "[battle_hud]") {
    // Live-session finding #1 ("bottom bar not flush with screen bottom --
    // map visible below the strip") + #2 ("panel body is a solid maroon fill
    // instead of real art"): the panel windows (74px) + button strip (22px)
    // don't union to the bar's own 115px height, and the old code only ever
    // filled the 74px panel rects with a flat color -- see battle_hud.cpp's
    // kPanelBgSrcY citation for why this is now ONE tiled blit of the sheet's
    // real (source y=0..74, confirmed clean) wood band covering all 115px.
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);
    BattleModel m = makeModel(0, {});

    IndexedFramebuffer fb;
    fb.clear(/*sentinel=*/99);  // distinct from every fill this test checks for
    hud.render(h.ctx, fb, m, cam);

    // Below the button strip (bar y=365..480, strip ends at 459): the old
    // code left this untouched (still the sentinel / map show-through); it
    // must now show the real background art, not the sentinel.
    CHECK(fb.pixel(50, 470) == kBackgroundFill);
    // The panel area itself (y=365..439, where the old flat-fill used to be)
    // is now the same real art, not a flat color.
    CHECK(fb.pixel(50, 370) == kBackgroundFill);
    // Full-bar coverage: every row of bottomBarRect() has SOME known fill
    // (background, or one of the two strip rows), never the sentinel.
    for (int y = 365; y < 480; y += 5) {
        const uint8_t px = fb.pixel(50, y);
        CHECK((px == kBackgroundFill || px == kSide0StripFill));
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

// Ink-presence only (not exact digits) -- see the dedicated displayedStrength
// tests below for the men-vs-origMen distinction and exact-value coverage.
TEST_CASE("boot number is movePoints; strength number is boxed (displayedStrength)",
         "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(10, 10);
    Camera cam(10, 10);

    UnitRecord u = makeUnit(1, 0, /*leaderId=*/99999, /*orgNodeId=*/99999, 0, /*movePoints=*/18,
                            /*men=*/31);
    BattleModel m = makeModel(0, {u});
    hud.noteSelection(0, 0);

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);

    // Boot number origin: panelRect(0) {0,365} + left stat rect {77,3,145,60}
    // -> abs {77,368,145,60}; drawn at (statRect.x+2, statRect.y+2) = (79,370).
    CHECK(rectHasIndex(fb, 79, 370, 20, 10, kFontInk));
    // Strength box: {statAbs.x + 145 - 30, statAbs.y, 28, 60} = {192,368,28,60}.
    // Task 13 re-pin (live-session finding #4): the oracle's boxed number is
    // BLACK-on-tan (font/kSmallFontSpec's own baked preserve ink -- same
    // mechanism and ink as the boot number above), not solid kInkGold -- only
    // the surrounding frame (a deferred-art placeholder marker, not real box
    // art) is still drawn in kInkGold.
    CHECK(fb.pixel(192, 368) == kInkGold);            // frame's own top-left corner
    CHECK(rectHasIndex(fb, 192, 368, 28, 60, kFontInk));  // the digits themselves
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
    hud.handleEvent(UiEvent::mouseMove(10, 440), cam);  // inside buttonRect(0), {3,437,37,22}
    CHECK(hud.messageText() == "Dig-in and Resupply this unit");

    IndexedFramebuffer fb;
    hud.render(h.ctx, fb, m, cam);
    // Task 13 re-pin (live-session finding #4): the message strip is drawn
    // with ctx.menuFont's own baked preserve ink (solid gold in the real
    // FONTS.LBM -- see battle_hud.cpp's font-routing citation on render()),
    // not an explicit kInkGold color-override draw; the harness carves
    // menuFont/smallFont from the same solid-ink sheet, so kFontInk is what
    // shows up either way.
    CHECK(rectHasIndex(fb, 194, 437, 257, 22, kFontInk));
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
    hud.handleEvent(UiEvent::mouseMove(10, 440), cam);  // inside buttonRect(0)
    CHECK(hud.messageText() == "Dig-in and Resupply this unit");

    // Moving off the button strip falls back to the map hint again.
    hud.handleEvent(UiEvent::mouseMove(10, 10), cam);
    CHECK(hud.messageText() == "LC - Move selected unit to this location");
}

TEST_CASE("Task 12: handleEvent reports whether the point is HUD chrome", "[battle_hud]") {
    Harness h;
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(20, 20);  // minimapRect starts {300,40,62,72}
    Camera cam(20, 20);

    CHECK(hud.handleEvent(UiEvent::mouseMove(10, 440), cam));    // bottom bar
    CHECK(hud.handleEvent(UiEvent::mouseMove(310, 60), cam));    // minimap content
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
    hud.resetMinimap(10, 10);  // minimapRect = {300,40,32,42}; content = {301,52,30,30}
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
    CHECK(fb.pixel(301 + 2 * 3, 52 + 2 * 3) == kRedDot);   // Confederate, col2 row2
    CHECK(fb.pixel(301 + 7 * 3, 52 + 7 * 3) == kBlueDot);  // Union, col7 row7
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

    // Drag the title bar 10px right, 5px down.
    hud.handleEvent(UiEvent::mouseDown(start.x + 5, start.y + 2), cam);
    CHECK(hud.minimapFocused());
    hud.handleEvent(UiEvent::mouseMove(start.x + 15, start.y + 7), cam);
    CHECK(hud.minimapRect().x == start.x + 10);
    CHECK(hud.minimapRect().y == start.y + 5);
    hud.handleEvent(UiEvent::mouseUp(start.x + 15, start.y + 7), cam);

    // Click inside the content area recenters the camera.
    const Rect content = hud.minimapContentRect();
    hud.handleEvent(UiEvent::mouseDown(content.x + 6, content.y + 9), cam);  // -> col2,row3
    CHECK(cam.scrollCol() == 2);
    CHECK(cam.scrollRow() == 3);

    // A click on the main map (outside the whole minimap window) drops focus.
    hud.handleEvent(UiEvent::mouseDown(10, 10), cam);
    CHECK_FALSE(hud.minimapFocused());
}

// --- Task 13: strength-display formula ------------------------------------

TEST_CASE("displayedStrength: synthetic round-trip and the round-vs-truncate distinction",
         "[battle_hud]") {
    UnitRecord u;
    // u7==u8==100 is the "full quality" identity case every other test in
    // this file relies on via makeUnit()'s defaults: f(100)==1.0, so
    // displayed == origMen exactly.
    u.u7 = 100;
    u.u8 = 100;
    u.origMen = 781;
    CHECK(displayedStrength(u) == 781);

    // A case that only reconciles under ROUND-to-nearest, not truncation:
    // Potomac Army's own real numbers (u7=80,u8=79,origMen=43) give an
    // unrounded product of 30.7934 -- truncating would show 30, the real
    // oracle (and this formula, round-to-nearest) shows 31.
    u.u7 = 80;
    u.u8 = 79;
    u.origMen = 43;
    CHECK(displayedStrength(u) == 31);
}

TEST_CASE("displayedStrength: reads origMen (starting strength), not men (current strength)",
         "[battle_hud]") {
    // battlefield.md "STRENGTH NUMBER" OPEN QUESTION -- ANSWERED by
    // instruction-level disassembly (both the multiplicand load and the
    // min-1 floor guard in FUN_00475180 use literal displacement +0xbc,
    // which loader_ReadUdtUnits maps to .UDT field 21 "origMen", not field
    // 20 "men"). This is the one synthetic case that can actually tell the
    // two fields apart -- every BULL1 corpus pair has men == origMen at
    // turn 1, so the corpus test alone can't distinguish them.
    UnitRecord halfLosses;
    halfLosses.u7 = 100;
    halfLosses.u8 = 100;  // f(100) == 1.0, so displayed == origMen exactly
    halfLosses.origMen = 1000;
    halfLosses.men = 400;  // this unit has taken heavy casualties
    CHECK(displayedStrength(halfLosses) == 1000);  // NOT 400
}

TEST_CASE("displayedStrength: floors a unit with authorized strength at 1, but leaves an "
         "unauthorized (origMen==0) one at 0",
         "[battle_hud]") {
    // FUN_00475180:21-23: `if (0 < origMen && result < 1) result = 1`.
    // f(0) = 0.25, its minimum -- f(0)*f(0)*origMen = 0.0625*origMen, which
    // rounds to 0 for any origMen < 8. origMen=1 with u7==u8==0 is the
    // smallest such unit.
    UnitRecord tiny;
    tiny.u7 = 0;
    tiny.u8 = 0;
    tiny.origMen = 1;
    CHECK(displayedStrength(tiny) == 1);  // NOT 0 -- the floor clamp fires

    // origMen == 0 (no unit was ever authorized here) is NOT covered by the
    // `0 < origMen` guard -- it stays 0 regardless of u7/u8/men.
    UnitRecord none;
    none.u7 = 100;
    none.u8 = 100;
    none.origMen = 0;
    none.men = 50;  // even if `men` alone would suggest a live unit
    CHECK(displayedStrength(none) == 0);
}

TEST_CASE("corpus: strength-display formula matches all 5 BULL1 oracle pairs "
         "(battlefield.md STRENGTH NUMBER)",
         "[corpus]") {
    const fs::path root = std::getenv("CWG2_DATA") ? fs::path(std::getenv("CWG2_DATA"))
                                                    : fs::path(CWG2_REPO_ROOT) / "iso" / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());

    const std::vector<UnitRecord> units = loadUnits(root / "SCENARIO" / "BULL1.UDT");
    auto find = [&](int id) -> const UnitRecord& {
        const auto it = std::find_if(units.begin(), units.end(),
                                     [id](const UnitRecord& u) { return u.id == id; });
        REQUIRE(it != units.end());
        return *it;
    };

    // re/notes/battlefield.md "STRENGTH NUMBER -- ANSWERED": all 5 corpus
    // pairs verified exact against the oracle screenshots. displayedStrength()
    // reads origMen (starting strength), not men (current strength) -- BULL1
    // is turn 1/pre-combat, where every pair below has men == origMen, so
    // this test alone can't tell the two fields apart (the synthetic
    // "reads origMen, not men" test above covers that distinction directly).
    CHECK(displayedStrength(find(1003)) == 31);    // Potomac Army: 43 origMen
    CHECK(displayedStrength(find(1001)) == 147);   // Case's Engineers: 200 origMen
    CHECK(displayedStrength(find(1006)) == 781);   // Evans' Brigade: 1100 origMen
    CHECK(displayedStrength(find(1021)) == 111);   // Pendleton's Bn: 152 origMen
    CHECK(displayedStrength(find(2009)) == 2625);  // Porter's Brigade: 3700 origMen
}
