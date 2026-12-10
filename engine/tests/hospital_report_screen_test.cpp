// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane D: the hospital report
// screen 0x3d8 (re/export/stage40-evidence/pins-interlude.md §4, re/export/stage39-evidence/pins-screens.md
// §2.5).
#include <catch2/catch_test_macros.hpp>

#include <SDL_mouse.h>
#include <filesystem>
#include <optional>
#include <string>
#include <tuple>

#include "assets/lbm.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "rules/campaign_run.h"
#include "shell/screen.h"
#include "shell/input_util.h"
#include "shell/screens/hospital_report_screen.h"
#include "shell/ui_widget_list.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::RecordingScreenManager;

namespace {

fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }
bool haveCorpus() { return fs::exists(corpusRoot() / "PICS" / "HOSPITAL.LBM"); }

// A report in 004ab480's format (pins-interlude §2): section 1's header and rows, the promotions table,
// and the replacements sentences, one of them longer than the 551 px rect.
std::string sampleReport() {
    std::string t = "Name\tHealth\tCondition\n\n";
    const char* names[] = {"J. Longstreet", "T. J. Jackson", "J. E. B. Stuart", "R. S. Ewell",
                           "A. P. Hill",    "J. B. Hood",    "D. H. Hill",      "J. A. Early",
                           "R. E. Rodes",   "W. D. Pender",  "G. E. Pickett",   "L. A. Armistead",
                           "R. B. Garnett", "J. L. Kemper",  "E. P. Alexander", "W. N. Pendleton"};
    int health = 99;
    for (const char* n : names) {
        t += std::string(n) + "\t" + std::to_string(health) + "\tFully Recovered\n";
        health -= 3;
    }
    t += "\n\n\n\tPromotions\n\nName\tUnit\tPromoted To\n\n";
    t += "J. B. Hood\tHood's Division\tMajor General\n";
    t += "\n\n\tReplacements\n\n";
    t += "Brigadier General R. B. Garnett has recovered from his wounds and returns to duty with the "
         "first brigade of Pickett's Division. His unit is now led by Brigadier General R. B. Garnett.\n";
    return t;
}

// `n` single-line rows ("Row 1".."Row n"), each short enough not to wrap.
std::string rows(int n) {
    std::string t;
    for (int i = 1; i <= n; ++i) t += "Row " + std::to_string(i) + "\n";
    return t;
}

struct Fixture {
    AppContext ctx{};
    RecordingScreenManager rec;
    explicit Fixture(bool corpus) {
        if (corpus) ctx.paths = GameDataPaths{corpusRoot()};
        ctx.screens = &rec;
    }
};

// A press and release at the rect's centre, batched into one frame, then a tenth of a second.
void click(HospitalReportScreen& s, AppContext& ctx, const Rect& r, bool right = false) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2, right));
    UiEvent up = UiEvent::mouseUp(r.x + r.w / 2, r.y + r.h / 2);
    up.rightButton = right;
    s.handleEvent(ctx, up);
    s.update(ctx, 0.1);
}

bool regionEquals(const IndexedFramebuffer& fb, const IndexedImage& art, const Rect& r) {
    for (int y = r.y; y < r.y + r.h; ++y)
        for (int x = r.x; x < r.x + r.w; ++x)
            if (fb.pixel(x, y) != art.pixels[size_t(y) * 640 + size_t(x)]) return false;
    return true;
}

bool regionEquals(const IndexedFramebuffer& a, const IndexedFramebuffer& b, const Rect& r) {
    for (int y = r.y; y < r.y + r.h; ++y)
        for (int x = r.x; x < r.x + r.w; ++x)
            if (a.pixel(x, y) != b.pixel(x, y)) return false;
    return true;
}

bool cutDrawnAt(const IndexedFramebuffer& fb, const IndexedImage& img, const Rect& src, int dx, int dy) {
    for (int j = 0; j < src.h; ++j)
        for (int i = 0; i < src.w; ++i) {
            const uint8_t p = img.pixels[size_t(src.y + j) * size_t(img.width) + size_t(src.x + i)];
            if (p != 0 && fb.pixel(dx + i, dy + j) != p) return false;
        }
    return true;
}

// The 0x4eb0b8 cuts (MOUSE01.LBM) the screen draws: up, down, done, and their pressed cuts.
constexpr Rect kUpLive{302, 1, 27, 35};
constexpr Rect kDownLive{329, 1, 27, 35};
constexpr Rect kDoneCut{302, 37, 35, 17};
constexpr Rect kUpPressed{358, 1, 27, 35};
constexpr Rect kDonePressed{338, 37, 35, 17};

}  // namespace

TEST_CASE("the hospital report factory builds the 0x3d8 screen", "[stage40][hospital]") {
    const AppContext ctx{};
    const auto screen = makeHospitalReportScreen(ctx);
    REQUIRE(screen);
    CHECK(screen->phase() == GamePhase::HospitalReport);
}

TEST_CASE("hospital report: the factory shows only the human side's text", "[stage40][hospital]") {
    for (int side : {0, 1}) {
        CAPTURE(side);
        AppContext ctx{};
        ctx.campaign = CampaignRun{};
        ctx.campaign->side = side;
        ctx.campaign->report.text = {"confederate text", "union text"};
        const auto screen = makeHospitalReportScreen(ctx);
        const auto& s = dynamic_cast<const HospitalReportScreen&>(*screen);
        CHECK(s.text() == (side == 0 ? "confederate text" : "union text"));
    }
}

TEST_CASE("hospital report: widget and text geometry (0x4eb1f8, 0x4eb1d0, 0x4eb248)", "[stage40][hospital]") {
    const auto same = [](const Rect& a, const Rect& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; };
    CHECK(same(HospitalReportScreen::upArrowRect(), Rect{22, 78, 27, 35}));
    CHECK(same(HospitalReportScreen::downArrowRect(), Rect{22, 386, 27, 35}));
    CHECK(same(HospitalReportScreen::doneButtonRect(), Rect{590, 439, 42, 19}));
    CHECK(same(HospitalReportScreen::textRect(), Rect{71, 45, 551, 384}));
    CHECK(HospitalReportScreen::visibleLines() == 27);
    CHECK(HospitalReportScreen::kTabStep == 180);
}

TEST_CASE("hospital report: done is a left button-up on its rect, or a key, and fires once", "[stage40][hospital]") {
    const Rect done = HospitalReportScreen::doneButtonRect();
    SECTION("a left click on done") {
        Fixture f(false);
        HospitalReportScreen s("text");
        s.enter(f.ctx);
        click(s, f.ctx, done);
        CHECK(s.doneCount() == 1);
        click(s, f.ctx, done);
        s.handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
        CHECK(s.doneCount() == 1);  // the phase is already leaving
    }
    SECTION("the rect is inclusive (00447d00): x 590..632, y 439..458; one pixel outside does not count") {
        for (const auto& [x, y, hit] :
             {std::tuple{590, 439, true}, std::tuple{632, 458, true}, std::tuple{632, 439, true},
              std::tuple{589, 445, false}, std::tuple{600, 438, false}, std::tuple{633, 450, false},
              std::tuple{600, 459, false}}) {
            CAPTURE(x, y);
            Fixture f(false);
            HospitalReportScreen s("text");
            s.enter(f.ctx);
            s.handleEvent(f.ctx, UiEvent::mouseDown(x, y));
            s.handleEvent(f.ctx, UiEvent::mouseUp(x, y));
            CHECK(s.doneCount() == (hit ? 1 : 0));
        }
    }
    SECTION("done acts on the button-up inside it, not on the press (00448400, 448456..44847b)") {
        Fixture f(false);
        HospitalReportScreen s("text");
        s.enter(f.ctx);
        s.handleEvent(f.ctx, UiEvent::mouseDown(600, 445));
        CHECK(s.doneCount() == 0);
        s.handleEvent(f.ctx, UiEvent::mouseMove(300, 300));  // dragged off: a release here is no click
        s.handleEvent(f.ctx, UiEvent::mouseUp(300, 300));
        CHECK(s.doneCount() == 0);
        s.handleEvent(f.ctx, UiEvent::mouseDown(600, 445));
        s.handleEvent(f.ctx, UiEvent::mouseMove(300, 300));
        s.handleEvent(f.ctx, UiEvent::mouseMove(610, 450));  // and back on before the release
        s.update(f.ctx, 0.1);                                 // the idle pass does nothing to a button
        CHECK(s.doneCount() == 0);
        s.handleEvent(f.ctx, UiEvent::mouseUp(610, 450));
        CHECK(s.doneCount() == 1);
    }
    SECTION("a press off done and a release on it is no click") {
        Fixture f(false);
        HospitalReportScreen s("text");
        s.enter(f.ctx);
        s.handleEvent(f.ctx, UiEvent::mouseDown(300, 300));
        s.handleEvent(f.ctx, UiEvent::mouseMove(600, 445));
        s.handleEvent(f.ctx, UiEvent::mouseUp(600, 445));
        CHECK(s.doneCount() == 0);
    }
    SECTION("a right click on done, a left click elsewhere, a mouse-up and a disabled arrow do nothing") {
        Fixture f(false);
        HospitalReportScreen s("text");
        s.enter(f.ctx);
        click(s, f.ctx, done, /*right=*/true);
        s.handleEvent(f.ctx, UiEvent::mouseDown(300, 300));
        s.handleEvent(f.ctx, UiEvent::mouseUp(done.x + 5, done.y + 5));
        click(s, f.ctx, HospitalReportScreen::upArrowRect());
        click(s, f.ctx, HospitalReportScreen::downArrowRect());
        CHECK(s.doneCount() == 0);
        CHECK(s.scrollLine() == 0);
        CHECK_FALSE(f.rec.lastRequested.has_value());
    }
    SECTION("Enter, Escape and Space are done; a key repeat is not") {
        for (UiKey k : {UiKey::Enter, UiKey::Escape, UiKey::Space}) {
            Fixture f(false);
            HospitalReportScreen s("text");
            s.enter(f.ctx);
            s.handleEvent(f.ctx, UiEvent::key(k, false, /*isRepeat=*/true));
            CHECK(s.doneCount() == 0);
            s.handleEvent(f.ctx, UiEvent::key(k));
            CHECK(s.doneCount() == 1);
        }
    }
    SECTION("done hands the campaign on through continueAfterHospitalReport") {
        Fixture f(false);
        f.ctx.campaign = CampaignRun{};  // no stem: the seam's continue abandons to the main menu
        HospitalReportScreen s("text");
        s.enter(f.ctx);
        f.rec.noticeShown = false;  // enter's missing-art notice
        click(s, f.ctx, done);
        CHECK((f.rec.lastRequested.has_value() || f.rec.noticeShown));
    }
}

// --- Corpus: hospital.lbm, the [0x5f4128] carve, the MOUSE01 widgets ---------------

TEST_CASE("hospital report: the report wraps to the rect and pages 27 lines", "[corpus][stage40][hospital]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    Fixture f(true);
    HospitalReportScreen s(sampleReport());
    s.enter(f.ctx);
    REQUIRE_FALSE(f.rec.noticeShown);
    REQUIRE(s.lineCount() > HospitalReportScreen::visibleLines());

    // The long sentence wraps after a space, every piece inside 551 px.
    const FontAtlas font =
        FontAtlas::carve(loadLbm(corpusRoot() / "PICS" / "FONTS.LBM"), kHospitalReportFontSpec);
    int sentenceLines = 0;
    for (const std::string& l : s.lines()) {
        CHECK(font.textWidth(l) <= 551);
        if (l.rfind("Brigadier", 0) == 0 || l.find("Garnett.") != std::string::npos ||
            l.find("brigade") != std::string::npos)
            ++sentenceLines;
    }
    CHECK(sentenceLines >= 2);

    // A line exactly at the wrap width stays whole; one more word breaks it.
    std::string fits = "ab";
    while (font.textWidth(fits + " ab") <= 551) fits += " ab";
    while (font.textWidth(fits + "i") <= 551) fits += "i";
    REQUIRE(font.textWidth(fits) > 545);
    {
        Fixture g(true);
        HospitalReportScreen whole(fits + "\n");
        whole.enter(g.ctx);
        CHECK(whole.lineCount() == 1);
        HospitalReportScreen broken(fits + " abcd\n");
        broken.enter(g.ctx);
        CHECK(broken.lineCount() == 2);
    }

    IndexedFramebuffer fb;
    s.render(f.ctx, fb);
    const IndexedImage art = loadLbm(corpusRoot() / "PICS" / "HOSPITAL.LBM");
    const IndexedImage mouse = loadLbm(corpusRoot() / "PICS" / "MOUSE01.LBM");
    CHECK_FALSE(regionEquals(fb, art, Rect{71, 45, 551, 14}));     // the header line is painted
    int ink = 0;  // [0x5f4128]'s row-0x41 ink, preserved (colour -1)
    for (int y = 45; y < 59; ++y)
        for (int x = 71; x < 200; ++x) ink += fb.pixel(x, y) == 115 && art.pixels[size_t(y) * 640 + size_t(x)] != 115;
    CHECK(ink > 20);
    CHECK(regionEquals(fb, art, Rect{71, 423, 551, 429 - 423}));   // line 28 is not: 423 + 14 > 429
    CHECK(regionEquals(fb, art, Rect{55, 45, 71 - 55, 384}));      // nothing left of x = 71
    // At the top with more than a page: up disabled (the art shows), down live, done drawn.
    CHECK(regionEquals(fb, art, HospitalReportScreen::upArrowRect()));
    CHECK(cutDrawnAt(fb, mouse, kDownLive, 22, 386));
    CHECK(cutDrawnAt(fb, mouse, kDoneCut, 590, 439));
    // The art's index-1 key rows show black, not key green.
    CHECK(art.pixels[size_t(470) * 640 + 10] == 1);
    CHECK(f.ctx.palette.color(1).g == 0);
    CHECK(f.ctx.palette.color(115).r == art.palette[115].r);  // the art's own entries are installed
}

TEST_CASE("hospital report: the [0x5f4128] carve starts at FONTS.LBM row 0x41", "[corpus][stage40][hospital]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    // Worked by hand: 16 px cells from x = 0, 40 a row, from ' ' at (0, 0x41); so 'H' (0x48, 40th after
    // ' ') is the cell at (0, 0x41 + 14) = (0, 0x4f), 16x14.
    const IndexedImage sheet = loadLbm(corpusRoot() / "PICS" / "FONTS.LBM");
    const FontAtlas font = FontAtlas::carve(sheet, kHospitalReportFontSpec);
    IndexedFramebuffer fb;
    fb.clear(0);
    font.drawTextPreserve(fb, 100, 100, "H", false);
    int ink = 0;
    for (int j = 0; j < 14; ++j)
        for (int i = 0; i < 16; ++i) {
            const uint8_t p = sheet.pixels[size_t(0x4f + j) * size_t(sheet.width) + size_t(i)];
            CHECK(fb.pixel(100 + i, 100 + j) == p);
            ink += p != 0;
        }
    CHECK(ink > 10);
}

TEST_CASE("hospital report: a tab moves the anchor 180 px, whatever the text before it", "[corpus][stage40][hospital]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const FontAtlas font =
        FontAtlas::carve(loadLbm(corpusRoot() / "PICS" / "FONTS.LBM"), kHospitalReportFontSpec);
    const std::string wide = "WWWWWWWWWWWWWW";  // wider than 180 px, so the tab stop lands inside it
    REQUIRE(font.textWidth(wide) > 180);
    REQUIRE(font.textWidth(wide) + font.textWidth("X") < 551);

    Fixture f(true);
    HospitalReportScreen s(wide + "\tX\nA\tB\tC\n");
    s.enter(f.ctx);
    REQUIRE(s.lineCount() == 2);
    IndexedFramebuffer got;
    s.render(f.ctx, got);

    // The same art, with each field drawn by hand at 71 + 180k.
    const IndexedImage art = loadLbm(corpusRoot() / "PICS" / "HOSPITAL.LBM");
    IndexedFramebuffer want;
    blitImage(want, art, 0, 0);
    font.drawTextPreserve(want, 71, 45, wide, false);
    font.drawTextPreserve(want, 251, 45, "X", false);
    font.drawTextPreserve(want, 71, 59, "A", false);
    font.drawTextPreserve(want, 251, 59, "B", false);
    font.drawTextPreserve(want, 431, 59, "C", false);
    CHECK(regionEquals(got, want, Rect{60, 45, 622 - 60, 28}));
}

TEST_CASE("hospital report: 27 lines fit one page; 28 scroll one line, bounded at both ends", "[corpus][stage40][hospital]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const IndexedImage mouse = loadLbm(corpusRoot() / "PICS" / "MOUSE01.LBM");
    const Rect up = HospitalReportScreen::upArrowRect();
    const Rect down = HospitalReportScreen::downArrowRect();

    SECTION("27 lines: neither arrow is drawn, and neither scrolls") {
        Fixture f(true);
        HospitalReportScreen s(rows(27));
        s.enter(f.ctx);
        REQUIRE(s.lineCount() == 27);
        CHECK_FALSE(s.canScrollUp());
        CHECK_FALSE(s.canScrollDown());
        click(s, f.ctx, down);
        click(s, f.ctx, up);
        CHECK(s.scrollLine() == 0);
        IndexedFramebuffer fb;
        s.render(f.ctx, fb);
        const IndexedImage art = loadLbm(corpusRoot() / "PICS" / "HOSPITAL.LBM");
        CHECK(regionEquals(fb, art, up));    // a disabled widget shows the painting (00448380)
        CHECK(regionEquals(fb, art, down));
        // Line 27 is painted at y = 45 + 26 * 14 = 409.
        CHECK_FALSE(regionEquals(fb, art, Rect{71, 409, 551, 14}));
    }
    SECTION("28 lines: one step down, then down stops and up is live") {
        Fixture f(true);
        HospitalReportScreen s(rows(28));
        s.enter(f.ctx);
        REQUIRE(s.lineCount() == 28);
        CHECK_FALSE(s.canScrollUp());
        CHECK(s.canScrollDown());
        {
            // At the top, "Row 28" (y = 423, bottom 437 > 429) is not painted.
            IndexedFramebuffer top;
            s.render(f.ctx, top);
            const IndexedImage art = loadLbm(corpusRoot() / "PICS" / "HOSPITAL.LBM");
            CHECK_FALSE(regionEquals(top, art, Rect{71, 409, 551, 14}));
            CHECK(regionEquals(top, art, Rect{71, 423, 551, 429 - 423}));
        }
        click(s, f.ctx, up);
        CHECK(s.scrollLine() == 0);
        click(s, f.ctx, down, /*right=*/true);
        CHECK(s.scrollLine() == 0);  // the widgets take the left button only
        click(s, f.ctx, down);
        CHECK(s.scrollLine() == 1);
        click(s, f.ctx, down);
        CHECK(s.scrollLine() == 1);
        CHECK(s.canScrollUp());
        CHECK_FALSE(s.canScrollDown());
        CHECK(s.doneCount() == 0);  // arrow clicks never leave
        CHECK_FALSE(f.rec.lastRequested.has_value());

        IndexedFramebuffer fb;
        s.render(f.ctx, fb);
        CHECK(cutDrawnAt(fb, mouse, kUpLive, 22, 78));
        CHECK(regionEquals(fb, loadLbm(corpusRoot() / "PICS" / "HOSPITAL.LBM"), down));
        // Scrolled one line: the first painted line is "Row 2", the last "Row 28".
        IndexedFramebuffer want;
        const IndexedImage art = loadLbm(corpusRoot() / "PICS" / "HOSPITAL.LBM");
        const FontAtlas font =
            FontAtlas::carve(loadLbm(corpusRoot() / "PICS" / "FONTS.LBM"), kHospitalReportFontSpec);
        blitImage(want, art, 0, 0);
        for (int i = 0; i < 27; ++i) font.drawTextPreserve(want, 71, 45 + 14 * i, "Row " + std::to_string(i + 2), false);
        CHECK(regionEquals(fb, want, HospitalReportScreen::textRect()));

        click(s, f.ctx, up);
        CHECK(s.scrollLine() == 0);
    }
}

namespace {

// Notes how many samples the screen had resolved when the continue routed.
struct OrderRecorder : RecordingScreenManager {
    const HospitalReportScreen* screen = nullptr;
    std::optional<size_t> samplesAtRoute;
    void requestPhase(GamePhase p) override {
        RecordingScreenManager::requestPhase(p);
        if (screen && !samplesAtRoute) samplesAtRoute = screen->samples().size();
    }
};

}  // namespace

TEST_CASE("hospital report: done plays sample 3 (Butpress) before the continue", "[corpus][stage40][hospital]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    OrderRecorder rec;
    ctx.screens = &rec;
    ctx.campaign = CampaignRun{};  // no stem: the seam's continue abandons to the main menu
    HospitalReportScreen s("text");
    rec.screen = &s;
    s.enter(ctx);
    click(s, ctx, HospitalReportScreen::doneButtonRect());
    REQUIRE(s.samples().size() == 1);
    CHECK(s.samples()[0] == "Butpress.wav");
    REQUIRE(rec.samplesAtRoute.has_value());
    CHECK(*rec.samplesAtRoute == 1);
}

TEST_CASE("hospital report: an empty report paints the bare art and widgets", "[corpus][stage40][hospital]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    Fixture f(true);
    HospitalReportScreen s("");
    s.enter(f.ctx);
    CHECK(s.lineCount() == 0);
    IndexedFramebuffer fb;
    s.render(f.ctx, fb);
    const IndexedImage art = loadLbm(corpusRoot() / "PICS" / "HOSPITAL.LBM");
    CHECK(regionEquals(fb, art, HospitalReportScreen::textRect()));
}

// --- #199: the ui.c widget list the two report screens share (UiWidgetList) ----------------------

TEST_CASE("ui.c widgets: the hit test is inclusive on every edge (00447d00)", "[s50-widgets]") {
    const Rect r{22, 78, 27, 35};
    for (const auto& [x, y, hit] :
         {std::tuple{22, 78, true}, std::tuple{49, 113, true}, std::tuple{49, 78, true}, std::tuple{22, 113, true},
          std::tuple{21, 90, false}, std::tuple{50, 90, false}, std::tuple{30, 77, false}, std::tuple{30, 114, false}}) {
        CAPTURE(x, y);
        CHECK(widgetHit(r, x, y) == hit);
    }
}

TEST_CASE("ui.c widgets: the repeat gate passes only after more than the gap (004485b0)", "[s50-widgets]") {
    double last = 0;
    CHECK_FALSE(widgetRepeatDue(last, 31, 31));
    CHECK(last == 0);
    CHECK(widgetRepeatDue(last, 32, 31));
    CHECK(last == 32);
    CHECK_FALSE(widgetRepeatDue(last, 32, 31));
}

TEST_CASE("ui.c widgets: an arrow posts on the press and repeats while held (004484d0)", "[s50-widgets]") {
    UiWidgetList w;
    const Rect r{22, 78, 27, 35};
    const int arrow = w.add(UiWidgetList::Kind::kArrow, r, 7, 2);
    CHECK(w.sprite(arrow) == 2);
    CHECK(w.handleEvent(UiEvent::mouseDown(30, 90)) == 7);
    CHECK(w.captured());
    CHECK(w.pressed(arrow));
    CHECK(w.sprite(arrow) == 3);  // 00448210: first + 1 while pressed
    // The press leaves +0x2c alone, so the first idle pass after it posts at once.
    CHECK(w.update(0.0) == 7);
    CHECK(w.update(0.020) == UiWidgetList::kNone);  // 20 ms
    CHECK(w.update(0.020) == 7);                    // 40 ms since the last
    // Off the arrow it still repeats; the pressed look follows the pointer (0x200 and 0x505).
    CHECK(w.handleEvent(UiEvent::mouseMove(300, 300)) == UiWidgetList::kNone);
    CHECK_FALSE(w.pressed(arrow));
    CHECK(w.update(0.040) == 7);
    CHECK_FALSE(w.pressed(arrow));
    CHECK(w.handleEvent(UiEvent::mouseMove(40, 100)) == UiWidgetList::kNone);
    CHECK(w.pressed(arrow));
    // The release posts nothing (an idle pass already ran) and lets go.
    CHECK(w.handleEvent(UiEvent::mouseUp(40, 100)) == UiWidgetList::kNone);
    CHECK_FALSE(w.pressed(arrow));
    CHECK_FALSE(w.captured());
    CHECK(w.update(1.0) == UiWidgetList::kNone);
    // The timer is the widget's own and outlives the press: a press 10 ms after a repeat posts, but
    // the idle pass after it waits for the gap.
    CHECK(w.handleEvent(UiEvent::mouseDown(30, 90)) == 7);
    CHECK(w.update(0.0) == 7);  // more than 31 ms since the last repeat
    CHECK(w.handleEvent(UiEvent::mouseUp(30, 90)) == UiWidgetList::kNone);
    CHECK(w.update(0.010) == UiWidgetList::kNone);
    CHECK(w.handleEvent(UiEvent::mouseDown(30, 90)) == 7);
    CHECK(w.update(0.0) == UiWidgetList::kNone);  // 10 ms
}

TEST_CASE("ui.c widgets: a press and release in one frame still gets the arrow's idle pass", "[s50-widgets]") {
    UiWidgetList w;
    w.add(UiWidgetList::Kind::kArrow, Rect{22, 78, 27, 35}, 1, 0);
    CHECK(w.handleEvent(UiEvent::mouseDown(30, 90)) == 1);
    CHECK(w.handleEvent(UiEvent::mouseUp(30, 90)) == 1);
    CHECK_FALSE(w.captured());
}

TEST_CASE("ui.c widgets: a button posts on the button-up inside it (00448400)", "[s50-widgets]") {
    UiWidgetList w;
    const int button = w.add(UiWidgetList::Kind::kButton, Rect{590, 439, 42, 19}, 3, 4);
    CHECK(w.handleEvent(UiEvent::mouseDown(632, 458)) == UiWidgetList::kNone);
    CHECK(w.sprite(button) == 5);
    CHECK(w.update(1.0) == UiWidgetList::kNone);  // 0x505 is not a button's
    CHECK(w.handleEvent(UiEvent::mouseMove(633, 458)) == UiWidgetList::kNone);
    CHECK(w.sprite(button) == 4);
    CHECK(w.handleEvent(UiEvent::mouseUp(633, 458)) == UiWidgetList::kNone);
    CHECK_FALSE(w.captured());
    CHECK(w.handleEvent(UiEvent::mouseDown(600, 440)) == UiWidgetList::kNone);
    CHECK(w.handleEvent(UiEvent::mouseUp(632, 458)) == 3);
    CHECK(w.sprite(button) == 4);
}

TEST_CASE("ui.c widgets: the first widget hit takes the capture; right presses and misses take nothing",
          "[s50-widgets]") {
    UiWidgetList w;
    const int a = w.add(UiWidgetList::Kind::kArrow, Rect{0, 0, 10, 10}, 1, 0);
    const int b = w.add(UiWidgetList::Kind::kArrow, Rect{10, 0, 10, 10}, 2, 2);
    CHECK(w.handleEvent(UiEvent::mouseDown(10, 5, /*right=*/true)) == UiWidgetList::kNone);
    CHECK_FALSE(w.captured());
    CHECK(w.handleEvent(UiEvent::mouseDown(50, 50)) == UiWidgetList::kNone);
    CHECK_FALSE(w.captured());
    CHECK(w.update(1.0) == UiWidgetList::kNone);
    CHECK(w.handleEvent(UiEvent::mouseUp(5, 5)) == UiWidgetList::kNone);
    CHECK(w.handleEvent(UiEvent::mouseDown(10, 5)) == 1);  // the shared edge column: the first in the list
    CHECK(w.pressed(a));
    CHECK_FALSE(w.pressed(b));
}

TEST_CASE("Stage 52 #271: a held arrow survives the right button's press and release; the left release lets go",
          "[stage52]") {
    UiWidgetList w;
    const int a = w.add(UiWidgetList::Kind::kArrow, Rect{0, 0, 10, 10}, 1, 0);
    CHECK(w.handleEvent(UiEvent::mouseDown(5, 5)) == 1);
    // The right click as the app loop delivers it (mouseButtonEvent): each event carries the button.
    w.handleEvent(*mouseButtonEvent(true, SDL_BUTTON_RIGHT, 5, 5, 1));
    w.handleEvent(*mouseButtonEvent(false, SDL_BUTTON_RIGHT, 5, 5, 1));
    CHECK(w.captured());
    CHECK(w.pressed(a));
    CHECK(w.update(0.0) == 1);  // still auto-repeating (#199)
    w.handleEvent(*mouseButtonEvent(false, SDL_BUTTON_LEFT, 5, 5, 1));
    CHECK_FALSE(w.captured());
    CHECK_FALSE(w.pressed(a));
}

TEST_CASE("hospital report: held widgets draw their pressed cut; a held arrow repeats", "[corpus][stage40][hospital][s50-widgets]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const IndexedImage mouse = loadLbm(corpusRoot() / "PICS" / "MOUSE01.LBM");
    const Rect done = HospitalReportScreen::doneButtonRect();
    const Rect up = HospitalReportScreen::upArrowRect();
    const Rect down = HospitalReportScreen::downArrowRect();
    Fixture f(true);
    HospitalReportScreen s(rows(40));
    s.enter(f.ctx);
    REQUIRE(s.lineCount() == 40);
    IndexedFramebuffer fb;

    s.handleEvent(f.ctx, UiEvent::mouseDown(done.x + 5, done.y + 5));
    s.render(f.ctx, fb);
    CHECK(cutDrawnAt(fb, mouse, kDonePressed, 590, 439));
    s.handleEvent(f.ctx, UiEvent::mouseMove(300, 300));
    s.render(f.ctx, fb);
    CHECK(cutDrawnAt(fb, mouse, kDoneCut, 590, 439));
    s.handleEvent(f.ctx, UiEvent::mouseUp(300, 300));
    CHECK(s.doneCount() == 0);

    // Down held: the press, the first idle pass at once, then one per > 31 ms, to the last page.
    s.handleEvent(f.ctx, UiEvent::mouseDown(down.x + 5, down.y + 5));
    CHECK(s.scrollLine() == 1);
    s.update(f.ctx, 0.0);
    CHECK(s.scrollLine() == 2);
    for (int i = 0; i < 10; ++i) s.update(f.ctx, 0.016);  // 60 fps frames: every other one repeats
    CHECK(s.scrollLine() == 7);
    for (int i = 0; i < 40; ++i) s.update(f.ctx, 0.016);
    CHECK(s.scrollLine() == 40 - HospitalReportScreen::visibleLines());  // bounded by 004012e0
    s.handleEvent(f.ctx, UiEvent::mouseUp(down.x + 5, down.y + 5));

    s.handleEvent(f.ctx, UiEvent::mouseDown(up.x + 5, up.y + 5));
    s.render(f.ctx, fb);
    CHECK(cutDrawnAt(fb, mouse, kUpPressed, 22, 78));
    s.handleEvent(f.ctx, UiEvent::mouseUp(up.x + 5, up.y + 5));
    s.render(f.ctx, fb);
    CHECK(cutDrawnAt(fb, mouse, kUpLive, 22, 78));
    CHECK(s.doneCount() == 0);
    CHECK_FALSE(f.rec.lastRequested.has_value());
}
