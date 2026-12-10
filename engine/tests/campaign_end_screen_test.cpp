// Stage 39 PR 1 (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md), lane C task C4:
// the campaign end / Battles Fought screen (0x3db, pins-screens §2.8). The screen takes its
// grade, history and totals as inputs, so none of this depends on lane A's advance.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "rules/campaign_run.h"
#include "shell/screen.h"
#include "shell/screens/campaign_end_screen.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::RecordingScreenManager;

namespace {

fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }
bool haveCorpus() { return fs::exists(corpusRoot() / "PICS" / "FONT5.LBM"); }

CampaignEndInputs bullRun(int side, int grade) {
    CampaignEndInputs in;
    in.side = side;
    in.grade = grade;
    in.history = {{"Blackburn's Ford", 1}, {"Bull Run ", 4}};
    in.killed = {812, 1490};
    in.wounded = {2204, 3011};
    in.vp = {57, 41};
    return in;
}

}  // namespace

TEST_CASE("campaign end: art, music and labels by grade and side (004019b0, 00430fc0)", "[stage39-c]") {
    struct Row {
        int grade, side;
        const char *art, *music, *label;
    };
    const Row rows[] = {
        {1, 0, "REBWIN3.LBM", "DIXIE.WAV", "Major Victory"},   {2, 0, "REBWIN3.LBM", "DIXIE.WAV", "Minor Victory"},
        {3, 0, "DRAW3.LBM", "JOHNYSAD.WAV", "Draw"},           {4, 0, "REBDEF3.LBM", "JOHNYSAD.WAV", "Minor Defeat"},
        {5, 0, "REBDEF3.LBM", "JOHNYSAD.WAV", "Major Defeat"}, {1, 1, "UNONDEF3.LBM", "JOHNYSAD.WAV", "Major Defeat"},
        {2, 1, "UNONDEF3.LBM", "JOHNYSAD.WAV", "Minor Defeat"}, {3, 1, "DRAW3.LBM", "JOHNYSAD.WAV", "Draw"},
        {4, 1, "UNONWIN3.LBM", "BATLHYMN.WAV", "Minor Victory"}, {5, 1, "UNONWIN3.LBM", "BATLHYMN.WAV", "Major Victory"},
    };
    for (const Row& r : rows) {
        CAPTURE(r.grade, r.side);
        CHECK(std::string(CampaignEndScreen::artName(r.grade, r.side)) == r.art);
        CHECK(std::string(CampaignEndScreen::musicTrack(r.grade, r.side)) == r.music);
        CHECK(CampaignEndScreen::outcomeLabel(r.grade, r.side) == r.label);
    }
    CHECK(CampaignEndScreen::headline(1, 0) == "CONFEDERATE MAJOR VICTORY");
    CHECK(CampaignEndScreen::headline(2, 1) == "UNION MINOR DEFEAT");
    CHECK(CampaignEndScreen::headline(3, 0).empty());  // a draw paints no headline
}

TEST_CASE("campaign end: the Battles Fought summary follows 00401c40's format strings", "[stage39-c]") {
    const std::string expected =
        "\n\n"
        "BATTLES FOUGHT\t\tVICTORY LEVEL\n\n"
        "BLACKBURN'S FORD\t\tMAJOR DEFEAT\n"  // column 1 from the Union side
        "BULL RUN \t\tMINOR VICTORY\n"
        "\n\n"
        "CONFEDERATE LOSSES\t\tUNION LOSSES\n\n"
        "Killed\tWounded\tKilled\tWounded\n\n"
        "812\t2204\t1490\t3011\n\n\n"
        "Confederate Victory Points\t\tUnion Victory Points\n\n"
        "57\t\t41\n";
    CHECK(CampaignEndScreen::summaryText(bullRun(1, 2)) == expected);
}

TEST_CASE("campaign end: the inputs come from the run, and the factory needs no campaign", "[stage39-c]") {
    CampaignRun run;
    run.side = 1;
    run.history = {{"Shiloh", 2}};
    run.killed = {1, 2};
    run.wounded = {3, 4};
    run.vp = {5, 6};
    const CampaignEndInputs in = campaignEndInputs(run);
    CHECK(in.side == 1);
    CHECK(in.history.size() == 1);
    CHECK(in.killed == std::array<int, 2>{1, 2});
    CHECK(in.wounded == std::array<int, 2>{3, 4});
    CHECK(in.vp == std::array<int, 2>{5, 6});

    AppContext ctx{};
    CHECK(makeCampaignEndScreen(ctx) != nullptr);
}

TEST_CASE("campaign end: any click off the arrows ends the campaign at the main menu, with 004015a0's quirk", "[stage39-c]") {
    struct Click {
        int x, y;
        bool leaves;
    };
    // 004015a0: x and y strictly inside, but the bottom bound compares y+h with the mouse x, so the
    // whole column 22 < x < 49 below y = 78 keeps the screen.
    const Click clicks[] = {{300, 300, true}, {30, 300, false}, {30, 470, false}, {30, 60, true},
                            {22, 300, true},  {49, 300, true},  {48, 79, false}, {23, 77, true},
                            {22, 80, true}};  // on the disabled up arrow's edge: no widget, so 004015a0 exits
    for (const Click& c : clicks) {
        CAPTURE(c.x, c.y);
        AppContext ctx{};
        ctx.campaign = CampaignRun{};
        RecordingScreenManager rec;
        ctx.screens = &rec;
        CampaignEndScreen s(bullRun(0, 1));
        s.enter(ctx);
        s.handleEvent(ctx, UiEvent::mouseDown(c.x, c.y));
        CHECK(rec.lastRequested.has_value() == c.leaves);
        if (c.leaves) CHECK(rec.lastRequested == GamePhase::MainMenu);
        s.exit(ctx);
        CHECK_FALSE(ctx.campaign.has_value());  // the campaign ends with the screen
    }
}

TEST_CASE("campaign end: Enter leaves like done", "[stage39-c]") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignEndScreen s(bullRun(0, 1));
    s.enter(ctx);
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    CHECK(rec.lastRequested == GamePhase::MainMenu);
}

// --- Corpus: the art, the carved [0x5f2904] font, the arrows --------------------

namespace {

bool regionEquals(const IndexedFramebuffer& fb, const IndexedImage& art, const Rect& r) {
    for (int y = r.y; y < r.y + r.h; ++y)
        for (int x = r.x; x < r.x + r.w; ++x)
            if (fb.pixel(x, y) != art.pixels[size_t(y) * 640 + size_t(x)]) return false;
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

}  // namespace

TEST_CASE("campaign end: renders the *3 art, the headline, the summary, and no disabled arrows", "[corpus][stage39-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    for (int grade : {1, 3}) {
        CAPTURE(grade);
        AppContext ctx{};
        ctx.paths = GameDataPaths{corpusRoot()};
        RecordingScreenManager rec;
        ctx.screens = &rec;
        CampaignEndScreen s(bullRun(0, grade));
        s.enter(ctx);
        REQUIRE_FALSE(rec.noticeShown);
        const IndexedImage art = loadLbm(corpusRoot() / "PICS" / CampaignEndScreen::artName(grade, 0));
        IndexedFramebuffer fb;
        s.render(ctx, fb);

        CHECK(ctx.palette.color(0).r == 0);  // the art's index-0 band shows black, not its key green
        // Headline row (y 0x5b..+14): drawn over the art unless the campaign is a draw.
        CHECK(regionEquals(fb, art, Rect{0xc6, 0x5b, 640 - 0xc6, 14}) == (grade == 3));
        // The summary paints inside (83,100)-(527,454): its first text line is the third (two "\n").
        CHECK_FALSE(regionEquals(fb, art, Rect{83, 128, 444, 14}));
        CHECK(regionEquals(fb, art, Rect{83, 100, 0xc6 - 83, 28}));  // left of the headline
        // A short summary fits one page: both arrows are disabled and show the painting (00448380, #198).
        CHECK(s.lineCount() <= CampaignEndScreen::visibleLines());
        CHECK(regionEquals(fb, art, CampaignEndScreen::upArrowRect()));
        CHECK(regionEquals(fb, art, CampaignEndScreen::downArrowRect()));
    }
}

TEST_CASE("campaign end: a long campaign scrolls a line per arrow click, bounded at both ends", "[corpus][stage39-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    CampaignEndInputs in = bullRun(1, 4);
    for (int i = 0; i < 14; ++i) in.history.push_back({"Battle " + std::to_string(i), 3});
    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignEndScreen s(in);
    s.enter(ctx);
    const int extra = s.lineCount() - CampaignEndScreen::visibleLines();
    REQUIRE(extra > 0);

    const Rect up = CampaignEndScreen::upArrowRect();
    const Rect down = CampaignEndScreen::downArrowRect();
    s.handleEvent(ctx, UiEvent::mouseDown(up.x + 5, up.y + 5));
    CHECK(s.scrollLine() == 0);  // already at the top
    for (int i = 0; i < extra + 3; ++i) s.handleEvent(ctx, UiEvent::mouseDown(down.x + 5, down.y + 5));
    CHECK(s.scrollLine() == extra);  // stops with the last line on the page
    s.handleEvent(ctx, UiEvent::mouseDown(up.x + 5, up.y + 5));
    CHECK(s.scrollLine() == extra - 1);
    CHECK_FALSE(rec.lastRequested.has_value());  // arrow clicks never leave

    const IndexedImage mouse = loadLbm(corpusRoot() / "PICS" / "MOUSE01.LBM");
    IndexedFramebuffer fb;
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, mouse, Rect{17, 314, 25, 33}, 22, 78));   // both live mid-way
    CHECK(cutDrawnAt(fb, mouse, Rect{46, 314, 25, 33}, 22, 386));

    // Back at the top: the up arrow is disabled and shows the painting, the down arrow is drawn.
    for (int i = 0; i < extra; ++i) s.handleEvent(ctx, UiEvent::mouseDown(up.x + 5, up.y + 5));
    REQUIRE(s.scrollLine() == 0);
    s.render(ctx, fb);
    const IndexedImage art = loadLbm(corpusRoot() / "PICS" / CampaignEndScreen::artName(in.grade, in.side));
    CHECK(regionEquals(fb, art, up));
    CHECK(cutDrawnAt(fb, mouse, Rect{46, 314, 25, 33}, 22, 386));
}
