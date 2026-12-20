#include <catch2/catch_test_macros.hpp>

#include "assets/lbm.h"
#include "battle_screen_test_util.h"
#include "shell_test_util.h"
#include "corpus_util.h"

using namespace cwg2;

namespace {
void installHalfArt(test::Harness& h) {
    const auto pics = h.dir / "PICS";
    for (const char* name : {"HALFBITS.LBM", "NHALFBIT.LBM", "HALFMOD.LBM", "NHALFMOD.LBM"})
        test::writeMinimalLbm(pics / name, 320, 240, 0);
    for (const char* name : {"S1.LBM", "S2.LBM", "S3.LBM", "S4.LBM", "N1.LBM", "N2.LBM", "N3.LBM", "N4.LBM"})
        test::writeMinimalLbm(pics / name, 320, 240, 61);
    test::writeMinimalLbm(pics / "HALF1.LBM", 320, 240, 41);
    test::writeMinimalLbm(pics / "NHALF1.LBM", 320, 240, 42);
    test::writeMinimalLbm(pics / "FONTS.LBM", 640, 480, 0);
}
}  // namespace

TEST_CASE("#308: the counter-battery pair draws the gun's mirrored muzzle on the final hex, then the burst on the "
          "attacker's hex (4910f4..49114a, 491178)", "[map-zoom][duel308]") {
    test::Harness h;
    installHalfArt(h);
    const auto pics = test::bundledGamePaths().picsDir();
    for (const char* file : {"MOUSE01.LBM", "MAPBITS.LBM", "HALFBITS.LBM"})
        std::filesystem::copy_file(pics / file, h.dir / "PICS" / file, std::filesystem::copy_options::overwrite_existing);
    for (bool half : {false, true}) for (int side : {0, 1}) {
        CAPTURE(half, side);
        BattleScreen s(test::makeTestModel());
        s.enter(h.ctx);
        test::pressEnter(s, h.ctx);
        if (half) s.handleEvent(h.ctx, UiEvent::text('z'));
        REQUIRE(s.camera()->halfZoom() == half);
        AttackResult r;
        r.ok = true;
        r.dispatch = CombatDispatch::kRangedMutual;
        r.counterBatteryShots = {{.gunIdx = 1 - side}};
        r.attackerIdx = side;
        r.defenderIdx = 1 - side;
        r.attackerHexIdAtStart = s.model().state.units[side].hexId;
        r.defenderHexIdAtStart = s.model().state.units[1 - side].hexId;
        const auto checkCut = [&](const char* file, Rect cut, int hex, int offset) {
            IndexedFramebuffer fb;
            s.render(h.ctx, fb);
            const auto pos = hexToScreen(*s.camera(), hex / 100, hex % 100);
            const auto sheet = loadLbm(pics / file);
            int ink = 0, matched = 0;
            for (int y = 0; y < cut.h; ++y) for (int x = 0; x < cut.w; ++x) {
                const auto pixel = sheet.pixels[(cut.y + y) * sheet.width + cut.x + x];
                if (!pixel) continue;
                ++ink;
                if (fb.pixel(pos.x + offset + x, pos.y + y) == pixel) ++matched;
            }
            CHECK(ink > 0);
            CHECK(matched == ink);
        };
        s.presentAttackResult(h.ctx, r);
        s.update(h.ctx, .300);
        s.update(h.ctx, .300);  // the attacker's pair is done; the gun's starts
        REQUIRE(s.shellAnimating());
        // The current player's mirror: side 0 draws the side-1 cut shifted left, side 1 the side-0 cut right.
        const int mirrored = 1 - side;
        checkCut("MOUSE01.LBM", half ? Rect{mirrored ? 206 : 170, 399, 27, 32} : Rect{mirrored ? 86 : 16, 386, 55, 67},
                 r.defenderHexIdAtStart, (mirrored ? -1 : 1) * (half ? 18 : 45));
        s.update(h.ctx, .300);
        checkCut(half ? "HALFBITS.LBM" : "MAPBITS.LBM", half ? Rect{140, 180, 35, 30} : Rect{280, 360, 70, 60},
                 r.attackerHexIdAtStart, 0);
        s.update(h.ctx, .300);
        CHECK_FALSE(s.shellAnimating());
    }
}

TEST_CASE("#308: firing and impact draw the keyed cuts at both scales and wait 300 ms each", "[map-zoom]") {
    test::Harness h;
    installHalfArt(h);
    const auto pics = test::bundledGamePaths().picsDir();
    for (const char* file : {"MOUSE01.LBM", "MAPBITS.LBM", "HALFBITS.LBM"})
        std::filesystem::copy_file(pics / file, h.dir / "PICS" / file, std::filesystem::copy_options::overwrite_existing);
    for (bool half : {false, true}) for (int side : {0, 1}) {
        CAPTURE(half, side);
        BattleScreen s(test::makeTestModel());
        s.enter(h.ctx);
        test::pressEnter(s, h.ctx);
        if (half) s.handleEvent(h.ctx, UiEvent::text('z'));
        REQUIRE(s.camera()->halfZoom() == half);
        AttackResult r;
        r.ok = true;
        r.dispatch = CombatDispatch::kRangedMutual;
        r.attackerIdx = side;
        r.defenderIdx = 1 - side;
        r.attackerHexIdAtStart = s.model().state.units[side].hexId;
        r.defenderHexIdAtStart = s.model().state.units[1 - side].hexId;
        const auto checkCut = [&](const char* file, Rect cut, int hex, int offset) {
            IndexedFramebuffer fb;
            s.render(h.ctx, fb);
            const auto pos = hexToScreen(*s.camera(), hex / 100, hex % 100);
            const auto sheet = loadLbm(pics / file);
            int ink = 0, matched = 0;
            for (int y = 0; y < cut.h; ++y) for (int x = 0; x < cut.w; ++x) {
                const auto pixel = sheet.pixels[(cut.y + y) * sheet.width + cut.x + x];
                if (!pixel) continue;
                ++ink;
                if (fb.pixel(pos.x + offset + x, pos.y + y) == pixel) ++matched;
            }
            CHECK(ink > 0);
            CHECK(matched == ink);
        };
        s.presentAttackResult(h.ctx, r);
        REQUIRE(s.shellAnimating());
        s.handleEvent(h.ctx, UiEvent::ctrl('T'));
        s.update(h.ctx, .299);
        CHECK_FALSE(s.turnModalOpen());
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 0);
        checkCut("MOUSE01.LBM", half ? Rect{side ? 206 : 170, 399, 27, 32} : Rect{side ? 86 : 16, 386, 55, 67},
                 r.attackerHexIdAtStart, (side ? -1 : 1) * (half ? 18 : 45));
        s.update(h.ctx, .002);
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 1);
        s.update(h.ctx, .298);
        CHECK_FALSE(s.turnModalOpen());
        checkCut(half ? "HALFBITS.LBM" : "MAPBITS.LBM", half ? Rect{140, 180, 35, 30} : Rect{280, 360, 70, 60},
                 r.defenderHexIdAtStart, 0);
        s.update(h.ctx, .002);
        CHECK_FALSE(s.shellAnimating());
        CHECK(s.turnModalOpen());
    }
}

TEST_CASE("Zoom preserves the centre and distinguishes toggle, scroll and focus bounds", "[map-zoom]") {
    Camera cam(80, 60);
    cam.scrollTo(23, 18);
    cam.toggleZoom();
    CHECK(cam.scrollCol() == 17);
    CHECK(cam.scrollRow() == 15);
    CHECK(cam.maxScrollCol() == 56);
    CHECK(cam.maxScrollRow() == 47);
    cam.toggleZoom();
    CHECK(cam.scrollCol() == 23);
    CHECK(cam.scrollRow() == 18);
    cam.scrollTo(80, 60);
    cam.toggleZoom();
    CHECK(cam.scrollCol() == 56);
    CHECK(cam.scrollRow() == 46);
    cam.scrollBy(1, 1);
    CHECK(cam.scrollCol() == 56);
    CHECK(cam.scrollRow() == 47);
    cam.scrollToFocus(79, 59);
    CHECK(cam.scrollCol() == 55);
    CHECK(cam.scrollRow() == 47);
    Camera tiny(4, 3);
    tiny.toggleZoom();
    CHECK(tiny.scrollCol() == 0);
    CHECK(tiny.scrollRow() == 0);
}

TEST_CASE("Half-map screen coordinates and picking follow column parity and the menu", "[map-zoom]") {
    Camera cam(80, 60);
    cam.toggleZoom();
    cam.scrollTo(5, 4);
    cam.setContentTopY(16);
    CHECK(hexToScreen(cam, 5, 4).x == -6);
    CHECK(hexToScreen(cam, 5, 4).y == 1);
    CHECK(hexToScreen(cam, 6, 5).x == 21);
    CHECK(hexToScreen(cam, 6, 5).y == 46);
    for (int col = 5; col < 29; ++col) {
        for (int row = 5; row < 16; ++row) {
            const auto p = hexToScreen(cam, col, row);
            const auto hit = pixelToHex(cam, p.x + 17, p.y + 15);
            REQUIRE(hit);
            REQUIRE(hit->col == col);
            REQUIRE(hit->row == row);
        }
    }
    // 00417a50, centre y at blit+16. Tie between rows 5 and 6 goes to 6.
    const auto near = pixelToHex(cam, 41, 76);
    const auto tie = pixelToHex(cam, 41, 77);
    REQUIRE(near);
    REQUIRE(tie);
    CHECK(near->row == 5);
    CHECK(tie->row == 6);
}

TEST_CASE("Zoom button flashes, Z and menu switch immediately, and inspection tracks the new view", "[map-zoom]") {
    test::Harness h;
    installHalfArt(h);
    test::installMenuFont(h.ctx);
    BattleScreen s(test::makeTestModel());
    s.enter(h.ctx);
    REQUIRE(s.camera());
    REQUIRE(s.menuBar().enabled(menu_cmd::kZoom));
    s.handleEvent(h.ctx, UiEvent::text('z'));
    CHECK_FALSE(s.camera()->halfZoom());  // turn modal
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const auto before = s.model().state.units;
    const auto r = BattleHud::buttonRect(7, s.hud().currentSide());
    s.handleEvent(h.ctx, UiEvent::mouseDown(r.x + 4, r.y + 5));
    REQUIRE(BattleScreenTestApi::buttonPressActive(s));
    CHECK_FALSE(s.camera()->halfZoom());
    REQUIRE(BattleScreenTestApi::finishButtonPress(s, h.ctx));
    REQUIRE(s.camera()->halfZoom());
    CHECK(s.menuBar().checked(menu_cmd::kZoom));
    CHECK(s.model().state.units == before);
    const auto viewport = s.hud().minimapViewportRect(*s.camera());
    CHECK(viewport.w == 72);
    CHECK(viewport.h == 36);
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    CHECK(fb.pixel(212, 100) == 41);
    const auto pos = hexToScreen(*s.camera(), 10, 10);
    CHECK(fb.pixel(pos.x + 17, pos.y + 15) == 61);
    UiEvent click = UiEvent::mouseDown(pos.x + 17, pos.y + 15);
    click.rightButton = true;
    s.handleEvent(h.ctx, click);
    CHECK(s.model().selectedUnit == 1);
    const auto inspected = s.model().state.units;
    REQUIRE(test::clickMenuItem(s, h.ctx, menu_cmd::kZoom));
    CHECK_FALSE(s.camera()->halfZoom());
    CHECK_FALSE(s.menuBar().checked(menu_cmd::kZoom));
    s.handleEvent(h.ctx, UiEvent::text('Z'));
    CHECK(s.camera()->halfZoom());
    CHECK(s.model().state.units == inspected);
}

TEST_CASE("The half-size map keeps an unspotted enemy out of rendering and selection", "[map-zoom]") {
    test::Harness h;
    installHalfArt(h);
    Prefs prefs;
    prefs.fullVisibility = false;
    h.ctx.prefs = &prefs;
    BattleScreen s(test::makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, UiEvent::text('z'));
    REQUIRE(s.camera()->halfZoom());
    REQUIRE_FALSE(s.model().state.unitVisible(1));
    const auto pos = hexToScreen(*s.camera(), 10, 10);
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    CHECK(fb.pixel(pos.x + 17, pos.y + 15) == 1);  // only the unreachable-hex shade
    UiEvent click = UiEvent::mouseDown(pos.x + 17, pos.y + 15);
    click.rightButton = true;
    s.handleEvent(h.ctx, click);
    CHECK(s.model().selectedUnit == 0);
}

TEST_CASE("A half-size battlefield changes sheets at dusk and returns to the full night map", "[map-zoom]") {
    test::Harness h;
    installHalfArt(h);
    BattleModel model = test::makeTestModel();
    model.set.info.lastTurn.hour = 2;
    BattleScreen s(std::move(model), 11, 23);
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, UiEvent::text('z'));
    REQUIRE(s.camera()->halfZoom());
    for (int half = 0; half < 4; ++half) s.devFinishEndTurn(h.ctx);
    REQUIRE(s.model().night);
    REQUIRE(s.camera()->halfZoom());
    const auto tile = BattleScreenTestApi::periodArtForTest(s).tiles.cellForTileId(1);
    REQUIRE(tile);
    CHECK(tile->sheet->pixels.front() == 42);
    while (s.turnModalOpen()) cwg2::test::pressEnter(s, h.ctx);
    s.handleEvent(h.ctx, UiEvent::text('z'));
    CHECK_FALSE(s.camera()->halfZoom());
    CHECK(BattleScreenTestApi::periodArtForTest(s).tiles.cellForTileId(1)->w == 70);
}

TEST_CASE("Both map scales use the HUD's MOUSE01 sheet for grid masks", "[map-zoom][map-overlays]") {
    test::Harness h;
    installHalfArt(h);
    // A nontransparent center distinguishes this custom sheet from the stock masks.
    test::writeMinimalLbm(h.dir / "PICS" / "MOUSE01.LBM", 640, 480, 7);
    BattleScreen s(test::makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, UiEvent::ctrl('M'));  // remove range shading
    s.handleEvent(h.ctx, UiEvent::text('G'));
    IndexedFramebuffer fb;
    for (bool half : {false, true}) {
        if (half) s.handleEvent(h.ctx, UiEvent::text('z'));
        REQUIRE(s.camera());
        REQUIRE(s.camera()->halfZoom() == half);
        s.render(h.ctx, fb);
        const auto pos = hexToScreen(*s.camera(), 4, 4);
        CHECK(fb.pixel(pos.x + HexGeometry::width(half) / 2, pos.y + HexGeometry::height(half) / 2) == 0x76);
    }
}

TEST_CASE("The half map uses the bundled unit and status sheets and the 36 by 31 oracle outline", "[map-zoom]") {
    const auto paths = test::bundledGamePaths();
    const auto sprites = UnitSpriteSet::load(paths, true);
    const auto bits = MapBitsSet::load(paths, true, true);
    const auto mods = ModifierCells::load(paths, false, true);
    const auto sprite = sprites.cell(6, 1, 1, 1, 2);
    REQUIRE(sprite);
    CHECK(sprite->srcX == 175);
    CHECK(sprite->srcY == 150);
    CHECK(sprite->sheet->pixels == loadLbm(paths.picsDir() / "N2.LBM").pixels);
    CHECK(bits.moveRangeUnreachable()->srcY == 210);
    CHECK(bits.counter(0)->sheet->pixels == loadLbm(paths.picsDir() / "NHALFBIT.LBM").pixels);
    CHECK(mods.cellForIndex(9)->sheet->pixels == loadLbm(paths.picsDir() / "HALFMOD.LBM").pixels);
    CHECK(mods.cellForIndex(9)->srcX == 35);
    CHECK(mods.cellForIndex(9)->srcY == 30);
    std::array<Color, 256> palette{};
    palette[9] = Color{255, 255, 255};
    const auto mouse = loadLbm(paths.picsDir() / "MOUSE01.LBM");
    const auto chrome = UnitChromeSet::generate(palette, &mouse, true);
    const auto ring = chrome.outline(UnitChromeSet::Outline::kWhiteSelected);
    REQUIRE(ring);
    CHECK(ring->w == 36);
    CHECK(ring->h == 31);
    const auto ink = [&](int x, int y) { return ring->sheet->pixels[y * ring->sheet->width + ring->srcX + x]; };
    CHECK(ink(8, 0) == 0);
    CHECK(ink(9, 0) == 9);
    CHECK(ink(0, 15) == 9);
    CHECK(ink(8, 30) == 9);
}

TEST_CASE("Missing half-map art leaves the full view and Zoom check unchanged", "[map-zoom]") {
    test::Harness h;
    BattleScreen s(test::makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, UiEvent::text('z'));
    REQUIRE(s.camera());
    CHECK_FALSE(s.camera()->halfZoom());
    CHECK_FALSE(s.menuBar().checked(menu_cmd::kZoom));
    installHalfArt(h);
    s.handleEvent(h.ctx, UiEvent::text('z'));
    CHECK(s.camera()->halfZoom());
}

TEST_CASE("Changing zoom during a walk preserves the original voice and step timing", "[battle-options][map-zoom]") {
    test::Harness h;
    installHalfArt(h);
    Prefs prefs;
    prefs.moveSpeed = 10;
    h.ctx.prefs = &prefs;
    BattleScreen s(test::makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(h.ctx, UiEvent::text('z'));
    REQUIRE(s.camera()->halfZoom());
    REQUIRE(s.devIssueMove(5, 7).ok);
    const double duration = 2 * (kMoveStepSeconds + 9 * .01);
    const auto voice = BattleScreenTestApi::devLastWalkVoice(s);
    REQUIRE(voice);
    CHECK(std::abs(voice->second - duration) < 1e-8);
    s.update(h.ctx, .05);
    s.handleEvent(h.ctx, UiEvent::text('z'));
    REQUIRE_FALSE(s.camera()->halfZoom());
    s.update(h.ctx, duration - .06);
    REQUIRE(s.moveAnimating());
    s.update(h.ctx, .02);
    CHECK_FALSE(s.moveAnimating());
}
