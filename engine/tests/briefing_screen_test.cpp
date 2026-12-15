// Tests for BriefingScreen (shell/screens/briefing_screen.h, Stage 5 Task
// 10.5): backdrop/palette install, .FTD word-wrap (title falls out as line
// 0, no field-level markup needed -- see briefing_screen.cpp's wrapFtd
// citation), commander names/portraits, scroll (button/PageUp/PageDown/
// wheel), and start (click/Enter) / BACK (Escape) routing. Harness mirrors
// battle_screen_test.cpp's synthetic-PICS-tree pattern; the ScenarioSet is a
// synthetic C++ struct (no real .SCF/.NSC needed) since BriefingScreen never
// touches map/roster data.
#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "battle/battle_model.h"
#include "corpus_util.h"
#include "gamedata/campaign.h"
#include "gamedata/game_set.h"
#include "platform/framebuffer.h"
#include "rules/campaign_run.h"
#include "shell/screens/briefing_screen.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;
using cwg2::test::writeMinimalLbm;
using cwg2::test::writeTextFile;

namespace {

// Minimal 8-bit single-plane PCX (pcx_test.cpp's makePcx pattern), 4x2,
// uncompressed rows via literal (< 0xC0) bytes only. Not shared with
// shell_test_util.h -- BriefingScreen is the only screen that decodes a PCX
// (.OVW), unlike the IFF/PBM LBM writer both battle_screen_test.cpp and this
// file need.
void writeMinimalOvw(const fs::path& path) {
    std::vector<uint8_t> v(128, 0);
    v[0] = 0x0A;  // manufacturer
    v[1] = 5;     // version
    v[2] = 1;     // encoding: RLE (but body below uses only literal bytes)
    v[3] = 8;     // bits per pixel
    v[8] = 3;     // xmax = width-1 = 3 (width 4)
    v[10] = 1;    // ymax = height-1 = 1 (height 2)
    v[65] = 1;    // planes
    v[66] = 4;    // bytesPerLine
    std::vector<uint8_t> body = {1, 2, 3, 4, 5, 6, 7, 8};  // 2 rows x 4 px, literal
    v.insert(v.end(), body.begin(), body.end());
    v.push_back(0x0C);
    for (int i = 0; i < 256; ++i) {
        v.push_back(uint8_t(i));
        v.push_back(uint8_t(i));
        v.push_back(uint8_t(i));
    }
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size()));
}

// A solid-fill PCX of arbitrary size (writeMinimalOvw's pattern, generalized
// -- literal-only encoding, so `fillIndex` must stay < 0xC0/192 to avoid the
// RLE run-length interpretation). Used to synthesize an oversized .OVW (e.g.
// Atlanta "Hardee's Attack"-scale, ~270x222 per scenario_select_screen.cpp's
// own citation) for the Wave 3 "stays inside the box" invariant below.
void writeSolidOvw(const fs::path& path, int width, int height, uint8_t fillIndex) {
    std::vector<uint8_t> v(128, 0);
    v[0] = 0x0A;
    v[1] = 5;
    v[2] = 1;
    v[3] = 8;
    v[8] = uint8_t(width - 1);
    v[9] = uint8_t((width - 1) >> 8);
    v[10] = uint8_t(height - 1);
    v[11] = uint8_t((height - 1) >> 8);
    v[65] = 1;
    v[66] = uint8_t(width);
    v[67] = uint8_t(width >> 8);
    std::vector<uint8_t> body(size_t(width) * size_t(height), fillIndex);
    v.insert(v.end(), body.begin(), body.end());
    v.push_back(0x0C);
    for (int i = 0; i < 256; ++i) {
        v.push_back(uint8_t(i));
        v.push_back(uint8_t(i));
        v.push_back(uint8_t(i));
    }
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size()));
}

// BULL2H.FTD's own line-ending pattern (ftd.md): title, two blank-line-
// producing \r\r\r\n runs, a paragraph, one \r\r\r\n (no blank line), a
// second paragraph.
const std::string kFtdText =
    "Test Title\r\r\r\n\r\r\r\n     Paragraph one here.\r\r\r\n     Paragraph two "
    "continues immediately.";

// 60 single-line paragraphs (one '\n' between each -- no blank lines), so
// wrapFtd emits exactly 60 lines: comfortably more than fit in kTextRect's
// ~37-line visible window, giving the scroll tests real room to move.
std::string makeLongFtdText() {
    std::string out;
    for (int i = 0; i < 60; ++i) out += "Line " + std::to_string(i) + "\n";
    return out;
}

struct Harness {
    TempDir dir{"briefing_screen"};
    AppContext ctx{};

    Harness() {
        fs::create_directories(dir / "PICS");
        fs::create_directories(dir / "SCENARIO");
        // Distinct fill indices from kInkGold(224) and the synthetic font
        // sheet's own baked ink (1, fontSheet()'s solid fill -- the nameplate
        // now draws PRESERVE-ink, GH #7 fix, so its test ink is whatever the
        // sheet bakes, not a hardcoded override color) so a test can tell
        // "text drew here" from "backdrop shows through".
        writeMinimalLbm(dir / "PICS" / "FULL_A.LBM", 640, 480, /*fillIndex=*/60);
        // gfxId 0 -> col 0, row 0: falls inside a 70x60 sheet (43x54 cell).
        writeMinimalLbm(dir / "PICS" / "CLEADER.LBM", 70, 60, /*fillIndex=*/70);
        writeMinimalLbm(dir / "PICS" / "ULEADER.LBM", 70, 60, /*fillIndex=*/80);
        writeTextFile(dir / "SCENARIO" / "TEST.FTD", kFtdText);
        writeTextFile(dir / "SCENARIO" / "LONG.FTD", makeLongFtdText());
        writeMinimalOvw(dir / "SCENARIO" / "TEST.OVW");
        ctx.paths = GameDataPaths{dir.path()};
        ctx.menuFont = std::make_unique<FontAtlas>(
            FontAtlas::carve(fontSheet(), kMenuFontSpec));
        ctx.nameplateFont = std::make_unique<FontAtlas>(
            FontAtlas::carve(fontSheet(), kNameplateFontSpec));
    }

    // A synthetic FONTS.LBM-shaped sheet: FontAtlas::carve asserts a 640px-
    // wide source (font_atlas.cpp's row-stride assumption), so this must
    // match exactly; solid ink gives every non-space glyph the same carved
    // width (10px, every shell CarveSpec's cellWidth) -- deterministic and
    // enough to exercise word-wrap without a real FONTS.LBM. Full 480-row
    // height (matching the real FONTS.LBM) so specs carving from deep rows
    // -- kNameplateFontSpec starts at row 0xac=172 -- land in-bounds; a
    // shorter sheet would read those rows as background (out-of-bounds =
    // transparent, font_atlas.cpp's sheetAt) and carve degenerate 2px-wide
    // "blank cell" glyphs instead.
    static IndexedImage fontSheet() {
        IndexedImage img;
        img.width = 640;
        img.height = 480;
        img.pixels.assign(size_t(img.width) * img.height, 1);  // solid ink
        for (auto& c : img.palette) c = Color{200, 200, 200};
        return img;
    }
};

ScenarioSet makeSet() {
    ScenarioSet set;
    set.manifest.scenario = "TEST.SCF";
    set.info.fullName = "Test Battle";
    set.info.fullDescription = "TEST.FTD";
    set.info.rebLeaderName = "Beau Reb";
    set.info.rebLeaderGfxId = 0;
    set.info.unionLeaderName = "Uni On";
    set.info.unionLeaderGfxId = 0;
    return set;
}

BattleModel makeTestModel() {
    BattleModel m(makeSet());
    m.playerSide = 0;
    return m;
}

BattleModel makeLongTestModel() {
    BattleModel m = makeTestModel();
    m.set.info.fullDescription = "LONG.FTD";
    return m;
}

void clickAt(BriefingScreen& s, AppContext& ctx, const Rect& r) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
    s.handleEvent(ctx, UiEvent::mouseUp(r.x + r.w / 2, r.y + r.h / 2));
}

}  // namespace

TEST_CASE("phase() is GamePhase::Briefing", "[briefing]") {
    BriefingScreen s(makeTestModel());
    CHECK(s.phase() == GamePhase::Briefing);
}

TEST_CASE("enter() installs the briefing palette", "[briefing]") {
    Harness h;
    BriefingScreen s(makeTestModel());
    REQUIRE_NOTHROW(s.enter(h.ctx));

    // Stage 4 rule: palette entry 0 forced black on install.
    const Color black = h.ctx.palette.master()[0];
    CHECK(black.r == 0);
    CHECK(black.g == 0);
    CHECK(black.b == 0);
}

TEST_CASE("enter() word-wraps the .FTD: title is line 0, blank-line rule matches the corpus", "[briefing]") {
    Harness h;
    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);

    REQUIRE(s.ftdLoaded());
    const std::vector<std::string>& lines = s.textLines();
    REQUIRE_FALSE(lines.empty());
    CHECK(lines[0] == "Test Title");
    // Two \r\r\r\n runs (4 \n total after the \r strip) -> exactly one blank
    // line before the first paragraph.
    REQUIRE(lines.size() > 1);
    CHECK(lines[1].empty());
    CHECK(lines[2] == "Paragraph one here.");
    // A single \r\r\r\n between the two paragraphs -> NO blank line: the
    // second paragraph's text is the very next line. (Its exact wrap depends on
    // kTextRect.w and the synthetic 10px test font; the rule under test is the
    // no-blank-line-between-paragraphs behavior, so match the line's start.)
    CHECK_FALSE(lines[3].empty());
    CHECK(lines[3].rfind("Paragraph two", 0) == 0);
}

TEST_CASE("enter() renders backdrop, portraits, and commander names", "[briefing]") {
    Harness h;
    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);

    // Backdrop drew (its fill index, not the framebuffer's clear(0) default).
    CHECK(fb.pixel(0, 0) == 60);

    // Portraits: gfxId 0 -> sheet cell (0,0), blitted to (503,63)/(503,144).
    CHECK(fb.pixel(503, 63) == 70);   // CLEADER.LBM fill
    CHECK(fb.pixel(503, 144) == 80);  // ULEADER.LBM fill

    // Commander names drew ink (kInkGold=224, briefing_screen.cpp) somewhere
    // in their rects -- {450,126,150,14} and {450,206,150,14}.
    auto rectHasInk = [&](int x0, int y0, int w, int h) {
        for (int y = y0; y < y0 + h; ++y)
            for (int x = x0; x < x0 + w; ++x)
                if (fb.pixel(x, y) == 224) return true;
        return false;
    };
    CHECK(rectHasInk(450, 126, 150, 14));
    CHECK(rectHasInk(450, 206, 150, 14));
}

TEST_CASE("Wave 3 fix [INV]: an oversized .OVW (Atlanta Hardee's Attack scale) scales to fit and "
          "stays entirely inside its box -- owner bug #1, the preview no longer spills onto the "
          "wood panel/start button",
          "[briefing]") {
    Harness h;
    // Overwrite the harness's default tiny .OVW with a big one -- wider AND
    // taller than kOvwRect's 150x150 box on both axes, like the real
    // Atlanta corpus map that triggered the bug (~270x222).
    constexpr int kFill = 111;  // distinct from every other fixture fill index
    writeSolidOvw(h.dir / "SCENARIO" / "TEST.OVW", 270, 222, kFill);

    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);
    REQUIRE(s.model().set.info.fullDescription == "TEST.FTD");  // sanity: right model

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);

    const Rect box = BriefingScreen::ovwRect();
    bool sawAny = false;
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y) {
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) {
            if (fb.pixel(x, y) != kFill) continue;
            sawAny = true;
            // Every drawn OVW pixel must land inside the box -- the bug this
            // closes was exactly pixels landing OUTSIDE it (onto the wood
            // panel / over the start button).
            CHECK(x >= box.x);
            CHECK(x < box.x + box.w);
            CHECK(y >= box.y);
            CHECK(y < box.y + box.h);
        }
    }
    CHECK(sawAny);  // the preview actually drew, not silently skipped
}

TEST_CASE("Wave 4 fix [RE FUN_00449750 -> DAT_004f2718 {453,33,597,45}, raw PE @0xf0b18 "
          "WIN95/Cwg2.exe]: the nameplate title text box is code-exact, centered on x=525",
          "[briefing]") {
    const Rect box = BriefingScreen::nameplateTextRect();
    CHECK(box.x == 453);
    CHECK(box.y == 33);
    CHECK(box.w == 144);
    CHECK(box.h == 12);
    // Right edge (597) is the pin's own bottom-right; this is the fact the
    // owner bug traced to (title sat ~6px left of it): center-x must be 525,
    // not the old asset-outline rect's 519.
    CHECK(box.x + box.w / 2 == 525);
}

TEST_CASE("Wave 5 fix [RE 0049fa20:30 DAT_005e0618]: the nameplate title requires its own "
          "font seam and draws nothing without it, rather than silently falling back to "
          "menuFont",
          "[briefing]") {
    Harness h;
    h.ctx.nameplateFont.reset();  // simulate the seam being unset
    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);

    // GH #7 fix: the nameplate now draws PRESERVE-ink (drawTextPreserve), so
    // its ink is whatever the font sheet bakes -- fontSheet()'s solid fill,
    // index 1 -- not a hardcoded override color. Scan the title box plus a
    // second line's worth of height (Wave 5's own 2-line cap) -- no pixel
    // there should be ink if the font seam is unset.
    const Rect box = BriefingScreen::nameplateTextRect();
    bool sawInk = false;
    for (int y = box.y; y < box.y + box.h + 9; ++y)
        for (int x = box.x; x < box.x + box.w; ++x)
            if (fb.pixel(x, y) == 1) sawInk = true;
    CHECK_FALSE(sawInk);
}

TEST_CASE("Wave 5 fix [RE FUN_004d5cb0, owner ruling]: a too-long title wraps onto exactly "
          "two centered lines and never draws a third",
          "[briefing]") {
    Harness h;
    // 45 unbroken 'A's: Harness's synthetic font gives every non-space glyph
    // a 10px advance, so this single run hard-cuts every 15 chars (150 > the
    // 144px box) -- three lines' worth (15+15+15) if nothing capped it,
    // exercising the owner's "never draw a 3rd+ line" deviation.
    BattleModel m = makeTestModel();
    m.set.info.fullName = std::string(45, 'A');
    BriefingScreen s(std::move(m));
    s.enter(h.ctx);

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);

    const Rect box = BriefingScreen::nameplateTextRect();
    // GH #7 fix: preserve-ink draw -> ink is the sheet's own baked index (1
    // here, fontSheet()'s solid fill), not a hardcoded override color.
    auto rowHasInk = [&](int y0, int h_) {
        for (int y = y0; y < y0 + h_; ++y)
            for (int x = box.x; x < box.x + box.w; ++x)
                if (fb.pixel(x, y) == 1) return true;
        return false;
    };
    CHECK(rowHasInk(box.y, 9));        // line 1 at rect.top
    CHECK(rowHasInk(box.y + 9, 9));    // line 2 at rect.top + lineAdv(9), the owner deviation
    CHECK_FALSE(rowHasInk(box.y + 18, 9));  // no 3rd line, matching the original's own bail
}

TEST_CASE("GH #7 fix [RE FUN_00449750 -> FUN_004d5c80(0xffffffff, ...)]: the nameplate "
          "draws PRESERVE-ink -- it keeps the font's OWN baked color, not a hardcoded "
          "override -- matching the original's literal 0xffffffff color argument",
          "[briefing]") {
    Harness h;
    // A second synthetic sheet baked with a DIFFERENT solid ink (77, distinct
    // from fontSheet()'s 1, kInkGold's 224, and the old hardcoded override
    // 34) wired in as the nameplate's own font only. If the draw call still
    // forced a hardcoded ink (the pre-fix bug), the box would show that fixed
    // color regardless of which font is bound here; preserve-ink instead
    // paints whatever THIS font bakes.
    IndexedImage distinct;
    distinct.width = 640;
    distinct.height = 480;
    distinct.pixels.assign(size_t(distinct.width) * distinct.height, 77);
    for (auto& c : distinct.palette) c = Color{100, 100, 100};
    h.ctx.nameplateFont =
        std::make_unique<FontAtlas>(FontAtlas::carve(distinct, kNameplateFontSpec));

    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);

    const Rect box = BriefingScreen::nameplateTextRect();
    bool sawBakedInk = false, sawOldOverrideInk = false;
    for (int y = box.y; y < box.y + box.h + 9; ++y)
        for (int x = box.x; x < box.x + box.w; ++x) {
            if (fb.pixel(x, y) == 77) sawBakedInk = true;
            if (fb.pixel(x, y) == 34) sawOldOverrideInk = true;
        }
    CHECK(sawBakedInk);            // this font's own baked ink shows through
    CHECK_FALSE(sawOldOverrideInk);  // the old hardcoded override ink does NOT
}

TEST_CASE("Briefing arrows repeat while captured and stop at either limit", "[briefing]") {
    Harness h;
    BriefingScreen s(makeLongTestModel());
    s.enter(h.ctx);
    // makeLongFtdText's 60 numbered lines, plus one trailing blank line from
    // its own trailing '\n' (wrapFtd treats a trailing newline the same as
    // any other -- an empty final segment).
    REQUIRE(s.textLines().size() == 61);

    clickAt(s, h.ctx, BriefingScreen::upArrowRect());
    CHECK(s.scrollLine() == 0);
    s.handleEvent(h.ctx, UiEvent::mouseDown(57, 408));  // inclusive bottom right
    CHECK(s.scrollLine() == 1);
    s.handleEvent(h.ctx, UiEvent::mouseMove(100, 420));
    s.update(h.ctx, 0.001);
    CHECK(s.scrollLine() == 2);
    s.update(h.ctx, 0.031);
    CHECK(s.scrollLine() == 2);
    s.update(h.ctx, 0.001);
    CHECK(s.scrollLine() == 3);
    s.handleEvent(h.ctx, UiEvent::mouseUp(100, 420));
    s.update(h.ctx, 0.1);
    CHECK(s.scrollLine() == 3);
    clickAt(s, h.ctx, BriefingScreen::upArrowRect());
    CHECK(s.scrollLine() == 1);  // press plus the first idle tick

    // Clicking far past the end clamps rather than going negative-visible.
    for (int i = 0; i < 100; ++i) clickAt(s, h.ctx, BriefingScreen::downArrowRect());
    const int clamped = s.scrollLine();
    REQUIRE(clamped > 2);  // it did move past the earlier clicks
    clickAt(s, h.ctx, BriefingScreen::downArrowRect());
    CHECK(s.scrollLine() == clamped);  // no further movement once maxed
}

TEST_CASE("PageDown/PageUp scroll by a page and clamp at both ends", "[briefing]") {
    Harness h;
    BriefingScreen s(makeLongTestModel());
    s.enter(h.ctx);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::PageDown));
    const int afterPageDown = s.scrollLine();
    REQUIRE(afterPageDown > 0);  // 60 lines is more than one page
    s.handleEvent(h.ctx, UiEvent::key(UiKey::PageUp));
    CHECK(s.scrollLine() == 0);  // back to the top, not negative
}

TEST_CASE("mouse wheel scrolls 3 lines per notch, matching listbox.h's kWheelRows", "[briefing]") {
    Harness h;
    BriefingScreen s(makeLongTestModel());
    s.enter(h.ctx);

    s.handleEvent(h.ctx, UiEvent::mouseWheel(0, 0, -1));  // down/away
    CHECK(s.scrollLine() == 3);
    s.handleEvent(h.ctx, UiEvent::mouseWheel(0, 0, -1));
    CHECK(s.scrollLine() == 6);
    s.handleEvent(h.ctx, UiEvent::mouseWheel(0, 0, 1));  // up/toward
    CHECK(s.scrollLine() == 3);
}

TEST_CASE("start button pushes GamePhase::Battle with the model", "[briefing]") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);

    CHECK_FALSE(s.started());
    s.handleEvent(h.ctx, UiEvent::mouseDown(560, 392));
    CHECK_FALSE(s.started());
    s.handleEvent(h.ctx, UiEvent::mouseUp(603, 411));
    CHECK_FALSE(s.started());
    s.handleEvent(h.ctx, UiEvent::mouseDown(602, 411));
    s.handleEvent(h.ctx, UiEvent::mouseUp(602, 411));
    CHECK(s.started());
    REQUIRE(rec.lastRequested.has_value());
    CHECK(*rec.lastRequested == GamePhase::Battle);
    REQUIRE(h.ctx.pendingBattle != nullptr);
    CHECK(h.ctx.pendingBattle->set.info.fullName == "Test Battle");
    CHECK(h.ctx.pendingBattle->intelligenceNoticePending);
}

TEST_CASE("Briefing and Objectives show distinct MOUSE01 buttons and hide unavailable arrows", "[briefing]") {
    Harness h;
    const fs::path mouse = cwg2::test::bundledGamePaths().picsDir() / "MOUSE01.LBM";
    fs::copy_file(mouse, h.ctx.paths.picsDir() / "MOUSE01.LBM");
    const auto sheet = loadLbm(mouse);
    BriefingScreen s(makeLongTestModel());
    int closes = 0;
    bool objectives = false;
    SECTION("Start") {}
    SECTION("Done") {
        objectives = true;
        s.setObjectivesReportMode([&](AppContext&) { ++closes; });
    }
    s.enter(h.ctx);
    IndexedFramebuffer fb;
    const auto matches = [&](Rect cut, int x, int y) {
        for (int j = 0; j < cut.h; ++j)
            for (int i = 0; i < cut.w; ++i) {
                const auto ink = sheet.pixels[size_t((cut.y + j) * sheet.width + cut.x + i)];
                if (fb.pixel(x + i, y + j) != (ink ? ink : 60)) return false;  // 60 is the backdrop
            }
        return true;
    };
    s.render(h.ctx, fb);
    CHECK_FALSE(matches({17, 240, 27, 35}, 30, 29));
    CHECK(matches({44, 240, 27, 35}, 30, 373));
    CHECK(matches(objectives ? Rect{222, 352, 35, 17} : Rect{76, 240, 42, 19}, 560, 392));
    s.handleEvent(h.ctx, UiEvent::mouseDown(31, 374));
    s.render(h.ctx, fb);
    CHECK(matches({17, 240, 27, 35}, 30, 29));
    CHECK(matches({44, 276, 27, 35}, 30, 373));
    s.handleEvent(h.ctx, UiEvent::mouseUp(31, 374));
    s.handleEvent(h.ctx, UiEvent::mouseDown(599, 398));
    s.render(h.ctx, fb);
    CHECK(matches(objectives ? Rect{257, 352, 35, 17} : Rect{76, 260, 42, 19}, 560, 392));
    CHECK(closes == 0);
    s.handleEvent(h.ctx, UiEvent::mouseUp(599, 398));
    CHECK(closes == (objectives ? 1 : 0));
    CHECK(s.started() == !objectives);
}

TEST_CASE("Enter also starts; a second start is a no-op", "[briefing]") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s.started());
    CHECK(rec.requestCount == 1);

    // A second Enter (or a click) must not re-stage a moved-from model.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(rec.requestCount == 1);
}

TEST_CASE("BriefingScreen Escape returns to the caller (previousPhase)", "[briefing]") {
    Harness h;
    RecordingScreenManager rec;
    rec.cannedPrevious = GamePhase::ScenarioSelect;
    h.ctx.screens = &rec;
    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    REQUIRE(rec.lastRequested.has_value());
    CHECK(*rec.lastRequested == GamePhase::ScenarioSelect);
    CHECK_FALSE(s.started());
}

TEST_CASE("Stage 39: in a campaign, Escape on the briefing does nothing (port-designed: BACK would rebuild "
          "the Battle phase it came from, with no pendingBattle)",
          "[briefing]") {
    Harness h;
    RecordingScreenManager rec;
    rec.cannedPrevious = GamePhase::Battle;  // battle 2 on: result screen -> continueCampaign -> briefing
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BriefingScreen s(makeTestModel());
    s.enter(h.ctx);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(rec.lastRequested.has_value());
    CHECK_FALSE(s.started());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // START still works
    CHECK(rec.lastRequested == GamePhase::Battle);
    CHECK(s.started());
}

// ---- Stage 39 audit F1: a campaign's first battle shows the .CMP's names and text --------------
// (004493b0 / 00449550 / 00449750; briefing_screen.cpp's briefingShown has the addresses.)

namespace {

CampaignRun syntheticCampaign(int battleNum) {
    CampaignInfo c;
    c.fullName = "Test Campaign";
    c.rebLeaderName = "Camp Reb";
    c.rebLeaderGfxId = 1;
    c.unionLeaderName = "Camp Union";
    c.unionLeaderGfxId = 2;
    c.text = "camp.ftd";  // mixed case: resolved case-insensitively in CAMPAIGN/
    CampaignRun run;
    run.info = c;
    run.battleNum = battleNum;
    return run;
}

void checkScenarioShown(const BriefingScreen& s) {
    CHECK(s.shown().title == "Test Battle");
    CHECK(s.shown().rebLeaderName == "Beau Reb");
    CHECK(s.shown().unionLeaderName == "Uni On");
    CHECK(s.shown().rebLeaderGfxId == 0);
    CHECK(s.shown().unionLeaderGfxId == 0);
    REQUIRE(s.ftdLoaded());
    CHECK(s.textLines()[0] == "Test Title");
}

}  // namespace

TEST_CASE("Stage 39 F1: only a campaign's first briefing, outside the Objectives reuse, shows the .CMP's "
          "title, leaders and .FTD",
          "[briefing]") {
    Harness h;
    fs::create_directories(h.dir / "CAMPAIGN");
    writeTextFile(h.dir / "CAMPAIGN" / "CAMP.FTD", "Campaign Title\r\r\r\nCampaign text.");

    SECTION("battle 1 of a campaign") {
        h.ctx.campaign = syntheticCampaign(0);
        BriefingScreen s(makeTestModel());
        s.enter(h.ctx);
        CHECK(s.shown().title == "Test Campaign");
        CHECK(s.shown().rebLeaderName == "Camp Reb");
        CHECK(s.shown().rebLeaderGfxId == 1);
        CHECK(s.shown().unionLeaderName == "Camp Union");
        CHECK(s.shown().unionLeaderGfxId == 2);
        REQUIRE(s.ftdLoaded());
        CHECK(s.textLines()[0] == "Campaign Title");
        CHECK(s.model().set.info.fullName == "Test Battle");  // display only
    }
    SECTION("battle 2 of a campaign (g_CampaignBattleNum 1)") {
        h.ctx.campaign = syntheticCampaign(1);
        BriefingScreen s(makeTestModel());
        s.enter(h.ctx);
        checkScenarioShown(s);
    }
    SECTION("the battle-menu Objectives reuse during battle 1 ([0x4fec98])") {
        h.ctx.campaign = syntheticCampaign(0);
        BriefingScreen s(makeTestModel());
        s.setObjectivesReportMode([](AppContext&) {});
        s.enter(h.ctx);
        checkScenarioShown(s);
    }
    SECTION("a standalone battle") {
        BriefingScreen s(makeTestModel());
        s.enter(h.ctx);
        checkScenarioShown(s);
    }
}

TEST_CASE("Stage 39 F1 [corpus]: Bull Run battle 1 (Blackburn's Ford) renders the campaign's nameplate, "
          "leaders and BULLRUN.FTD; battle 2 renders its scenario's",
          "[briefing][corpus]") {
    const fs::path root = cwg2::test::corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root / "CAMPAIGN" / "BULLRUN.CMP") || !fs::exists(root / "PICS" / "FONTS.LBM"))
        SKIP("game data not present at " + root.string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{root};
    const IndexedImage fontSheet = loadLbm(ctx.paths.picsDir() / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kMenuFontSpec));
    ctx.nameplateFont = std::make_unique<FontAtlas>(FontAtlas::carve(fontSheet, kNameplateFontSpec));

    CampaignFiles files = loadCampaignFiles(ctx.paths.campaignDir() / "BULLRUN.CMP");
    const CampaignRun run = startCampaign(files.info, files.table, /*side=*/1);
    REQUIRE(run.currentStem == "BlackH");
    const BattleModel blackH(loadScenarioSet(ctx.paths, ctx.paths.scenarioDir() / "BLACKH.NSC"));
    REQUIRE(blackH.set.info.rebLeaderName == "James Longstreet");  // the scenario's own differ

    auto renderBriefing = [&ctx](const BattleModel& m, IndexedFramebuffer& fb) {
        BriefingScreen s(m);
        s.enter(ctx);
        s.render(ctx, fb);
        return s.shown();
    };

    ctx.campaign = run;
    IndexedFramebuffer campaignFb;
    BriefingScreen first(blackH);
    first.enter(ctx);
    first.render(ctx, campaignFb);
    CHECK(first.shown().title == "Bull Run Campaign");
    CHECK(first.shown().rebLeaderName == "PGT Beauregard");
    CHECK(first.shown().rebLeaderGfxId == 21);
    CHECK(first.shown().unionLeaderName == "Irvin McDowell");
    CHECK(first.shown().unionLeaderGfxId == 39);
    REQUIRE(first.ftdLoaded());
    CHECK(first.textLines()[0] == "The Bull Run Campaign");  // CAMPAIGN/BULLRUN.FTD's first line

    // The render: outside the text panel, exactly a standalone briefing whose .SCF carried the .CMP's
    // fields; and not the plain Blackburn's Ford briefing.
    ctx.campaign.reset();
    BattleModel patched = blackH;
    patched.set.info.fullName = files.info.fullName;
    patched.set.info.rebLeaderName = files.info.rebLeaderName;
    patched.set.info.rebLeaderGfxId = files.info.rebLeaderGfxId;
    patched.set.info.unionLeaderName = files.info.unionLeaderName;
    patched.set.info.unionLeaderGfxId = files.info.unionLeaderGfxId;
    IndexedFramebuffer refFb, plainFb;
    renderBriefing(patched, refFb);
    renderBriefing(blackH, plainFb);
    const Rect text = BriefingScreen::textRect();
    auto inText = [&text](int x, int y) {
        return x >= text.x && x < text.x + text.w && y >= text.y && y < text.y + text.h;
    };
    int mismatches = 0, differsFromPlain = 0;
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) {
            if (inText(x, y)) continue;
            if (campaignFb.pixel(x, y) != refFb.pixel(x, y)) ++mismatches;
            if (campaignFb.pixel(x, y) != plainFb.pixel(x, y)) ++differsFromPlain;
        }
    CHECK(mismatches == 0);
    CHECK(differsFromPlain > 0);

    // Battle 2 (g_CampaignBattleNum 1): the scenario's own fields.
    CampaignRun second = run;
    second.battleNum = 1;
    ctx.campaign = second;
    IndexedFramebuffer secondFb;
    const BriefingScreen::Shown shown = renderBriefing(blackH, secondFb);
    CHECK(shown.title == "Blackburn's Ford");
    CHECK(shown.rebLeaderName == "James Longstreet");
    CHECK(shown.rebLeaderGfxId == 2);
    CHECK(shown.unionLeaderGfxId == 20);
    CHECK(shown.ftdName == blackH.set.info.fullDescription);
    int differsFromStandalone = 0;
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x)
            if (secondFb.pixel(x, y) != plainFb.pixel(x, y)) ++differsFromStandalone;
    CHECK(differsFromStandalone == 0);
}

// ---- Stage 50 #187: the description fallback and "File not found" when the .FTD does not load ----------
// (00449550 reads the .FTD; 004496e0 draws +0x46 when +0x82c == 0; 00471a30/00471b30 -> 00483a60.)

namespace {

// Enough words to wrap past one page of kTextRect, so a scroll that should not happen would show.
std::string longDescription() {
    std::string out;
    for (int i = 0; i < 400; ++i) out += "word" + std::to_string(i) + " ";
    return out;
}

BattleModel missingFtdModel(const std::string& ftdName) {
    BattleModel m = makeTestModel();
    m.set.info.fullDescription = ftdName;
    m.set.info.shortDescription = "Scenario synopsis here.";
    return m;
}

void checkDoesNotScroll(BriefingScreen& s, AppContext& ctx) {
    clickAt(s, ctx, BriefingScreen::downArrowRect());
    s.handleEvent(ctx, UiEvent::key(UiKey::PageDown));
    s.handleEvent(ctx, UiEvent::mouseWheel(0, 0, -1));
    CHECK(s.scrollLine() == 0);
}

}  // namespace

TEST_CASE("Stage 50 #187: a standalone briefing whose .FTD is missing shows File not found and draws the "
          ".SCF description=, unscrolled",
          "[briefing]") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BriefingScreen s(missingFtdModel("MISSING.FTD"));
    s.enter(h.ctx);
    CHECK_FALSE(s.ftdLoaded());
    CHECK(rec.noticeShown);
    CHECK(rec.noticeText == "File not found: MISSING.FTD");
    REQUIRE(s.textLines().size() == 1);
    CHECK(s.textLines()[0] == "Scenario synopsis here.");

    BattleModel longer = missingFtdModel("MISSING.FTD");
    longer.set.info.shortDescription = longDescription();
    BriefingScreen l(std::move(longer));
    l.enter(h.ctx);
    REQUIRE(l.textLines().size() > 60);  // more than a page
    checkDoesNotScroll(l, h.ctx);
}

TEST_CASE("Stage 50 #187: a scenario with an empty text= reads nothing: no notice, the description", "[briefing]") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BriefingScreen s(missingFtdModel(""));
    s.enter(h.ctx);
    CHECK_FALSE(s.ftdLoaded());
    CHECK_FALSE(rec.noticeShown);
    REQUIRE(s.textLines().size() == 1);
    CHECK(s.textLines()[0] == "Scenario synopsis here.");
}

TEST_CASE("Stage 50 #187: a present but empty .FTD loads: a blank panel, no notice, no description",
          "[briefing]") {
    Harness h;
    writeTextFile(h.dir / "SCENARIO" / "EMPTY.FTD", "");
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BriefingScreen s(missingFtdModel("EMPTY.FTD"));
    s.enter(h.ctx);
    CHECK(s.ftdLoaded());
    CHECK_FALSE(rec.noticeShown);
    for (const std::string& line : s.textLines()) CHECK(line.empty());
}

TEST_CASE("Stage 50 #187: a campaign's first briefing with its .CMP .FTD missing draws the .CMP description=; "
          "the Objectives reuse draws the scenario's",
          "[briefing]") {
    Harness h;
    fs::create_directories(h.dir / "CAMPAIGN");  // no CAMP.FTD in it
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    CampaignRun run = syntheticCampaign(0);
    run.info.description = "Campaign synopsis here.";

    SECTION("battle 1") {
        h.ctx.campaign = run;
        BriefingScreen s(makeTestModel());  // the scenario's TEST.FTD exists; the .CMP's is read instead
        s.enter(h.ctx);
        CHECK_FALSE(s.ftdLoaded());
        CHECK(rec.noticeText == "File not found: camp.ftd");
        REQUIRE(s.textLines().size() == 1);
        CHECK(s.textLines()[0] == "Campaign synopsis here.");
        checkDoesNotScroll(s, h.ctx);
    }
    SECTION("battle 1 with an empty .CMP text=: 00471a30 is still called, so the box shows") {
        run.info.text.clear();
        h.ctx.campaign = run;
        BriefingScreen s(makeTestModel());
        s.enter(h.ctx);
        CHECK_FALSE(s.ftdLoaded());
        CHECK(rec.noticeShown);
        CHECK(s.textLines()[0] == "Campaign synopsis here.");
    }
    SECTION("the battle-menu Objectives reuse during battle 1, scenario .FTD missing") {
        h.ctx.campaign = run;
        BriefingScreen s(missingFtdModel("MISSING.FTD"));
        s.setObjectivesReportMode([](AppContext&) {});
        s.enter(h.ctx);
        CHECK_FALSE(s.ftdLoaded());
        CHECK(rec.noticeText == "File not found: MISSING.FTD");
        CHECK(s.textLines()[0] == "Scenario synopsis here.");
    }
    SECTION("battle 2, scenario .FTD missing") {
        run.battleNum = 1;
        h.ctx.campaign = run;
        BriefingScreen s(missingFtdModel("MISSING.FTD"));
        s.enter(h.ctx);
        CHECK(rec.noticeText == "File not found: MISSING.FTD");
        CHECK(s.textLines()[0] == "Scenario synopsis here.");
    }
}

TEST_CASE("Stage 55 #290: a right press on the scroll arrow or START does nothing (00449030's widgets, 0x201 only)",
          "[stage55]") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BriefingScreen s(makeLongTestModel());
    s.enter(h.ctx);
    for (const Rect& r : {BriefingScreen::downArrowRect(), BriefingScreen::startButtonRect()})
        s.handleEvent(h.ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2, /*right=*/true));
    CHECK(s.scrollLine() == 0);
    CHECK_FALSE(s.started());
    CHECK_FALSE(rec.lastRequested.has_value());
    clickAt(s, h.ctx, BriefingScreen::downArrowRect());
    CHECK(s.scrollLine() == 2);
}
