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

#include "battle/battle_model.h"
#include "gamedata/game_set.h"
#include "platform/framebuffer.h"
#include "shell/screens/briefing_screen.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;

namespace {

// --- Minimal IFF PBM writer (battle_screen_test.cpp's pattern) ------------

void pushBe16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(uint8_t(x >> 8));
    v.push_back(uint8_t(x & 0xFF));
}
void pushBe32(std::vector<uint8_t>& v, uint32_t x) {
    pushBe16(v, uint16_t(x >> 16));
    pushBe16(v, uint16_t(x & 0xFFFF));
}
void pushTag(std::vector<uint8_t>& v, const char* tag) { v.insert(v.end(), tag, tag + 4); }
void pushChunk(std::vector<uint8_t>& v, const char* id, const std::vector<uint8_t>& body) {
    pushTag(v, id);
    pushBe32(v, uint32_t(body.size()));
    v.insert(v.end(), body.begin(), body.end());
    if (body.size() & 1) v.push_back(0);
}

void writeMinimalLbm(const fs::path& path, int w, int h, uint8_t fillIndex) {
    std::vector<uint8_t> bmhd;
    pushBe16(bmhd, uint16_t(w));
    pushBe16(bmhd, uint16_t(h));
    pushBe16(bmhd, 0);
    pushBe16(bmhd, 0);
    bmhd.push_back(8);
    bmhd.push_back(0);
    bmhd.push_back(0);  // uncompressed
    bmhd.push_back(0);
    pushBe16(bmhd, 0);
    bmhd.push_back(10);
    bmhd.push_back(11);
    pushBe16(bmhd, uint16_t(w));
    pushBe16(bmhd, uint16_t(h));

    std::vector<uint8_t> cmap(256 * 3, 0);
    for (int i = 0; i < 256; ++i) {
        cmap[size_t(i) * 3 + 0] = uint8_t(i);
        cmap[size_t(i) * 3 + 1] = uint8_t(i);
        cmap[size_t(i) * 3 + 2] = uint8_t(i);
    }

    std::vector<uint8_t> body(size_t(w) * h, fillIndex);

    std::vector<uint8_t> inner;
    pushTag(inner, "PBM ");
    pushChunk(inner, "BMHD", bmhd);
    pushChunk(inner, "CMAP", cmap);
    pushChunk(inner, "BODY", body);
    std::vector<uint8_t> bytes;
    pushTag(bytes, "FORM");
    pushBe32(bytes, uint32_t(inner.size()));
    bytes.insert(bytes.end(), inner.begin(), inner.end());

    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

// Minimal 8-bit single-plane PCX (pcx_test.cpp's makePcx pattern), 4x2,
// uncompressed rows via literal (< 0xC0) bytes only.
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

void writeTextFile(const fs::path& path, const std::string& content) {
    std::ofstream f(path, std::ios::binary);
    f.write(content.data(), std::streamsize(content.size()));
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
        // Distinct fill indices from kInkGold(224)/kInkDark(34) so a test can
        // tell "text drew here" from "backdrop shows through".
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
    }

    // A synthetic FONTS.LBM-shaped sheet: FontAtlas::carve asserts a 640px-
    // wide source (font_atlas.cpp's row-stride assumption), so this must
    // match exactly; solid ink gives every non-space glyph the same carved
    // width (10px, kMenuFontSpec's cellWidth) -- deterministic and enough to
    // exercise word-wrap without a real FONTS.LBM.
    static IndexedImage fontSheet() {
        IndexedImage img;
        img.width = 640;
        img.height = 32;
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
    BattleModel m;
    m.set = makeSet();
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
    // second paragraph's text is the very next line.
    CHECK(lines[3] == "Paragraph two continues immediately.");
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

TEST_CASE("scroll button advances one line per click; clamps at the end", "[briefing]") {
    Harness h;
    BriefingScreen s(makeLongTestModel());
    s.enter(h.ctx);
    // makeLongFtdText's 60 numbered lines, plus one trailing blank line from
    // its own trailing '\n' (wrapFtd treats a trailing newline the same as
    // any other -- an empty final segment).
    REQUIRE(s.textLines().size() == 61);

    CHECK(s.scrollLine() == 0);
    clickAt(s, h.ctx, BriefingScreen::scrollButtonRect());
    CHECK(s.scrollLine() == 1);
    clickAt(s, h.ctx, BriefingScreen::scrollButtonRect());
    CHECK(s.scrollLine() == 2);

    // Clicking far past the end clamps rather than going negative-visible.
    for (int i = 0; i < 100; ++i) clickAt(s, h.ctx, BriefingScreen::scrollButtonRect());
    const int clamped = s.scrollLine();
    REQUIRE(clamped > 2);  // it did move past the earlier clicks
    clickAt(s, h.ctx, BriefingScreen::scrollButtonRect());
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
    clickAt(s, h.ctx, BriefingScreen::startButtonRect());
    CHECK(s.started());
    REQUIRE(rec.lastRequested.has_value());
    CHECK(*rec.lastRequested == GamePhase::Battle);
    REQUIRE(h.ctx.pendingBattle != nullptr);
    CHECK(h.ctx.pendingBattle->set.info.fullName == "Test Battle");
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
