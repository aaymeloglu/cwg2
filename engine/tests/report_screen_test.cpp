#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <set>

#include "assets/lbm.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "gamedata/turn_schedule.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "shell/music_player.h"
#include "shell/prefs.h"
#include "shell/screens/campaign_end_screen.h"
#include "shell/screens/report_screen.h"
#include "shell/screen.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"

using namespace cwg2;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;

namespace {

// A synthetic LossTotals with a distinct value per row/side so a mismapped
// accumulator (killed<->wounded, conf<->union) shows up as a wrong number.
LossTotals makeLosses() {
    LossTotals l;
    l.killed = {24, 2};
    l.wounded = {48, 8};
    l.leadersKilled = {3, 1};
    l.leadersWounded = {5, 4};
    l.deserted = {6, 7};
    l.surrendered = {9, 10};        // "Men Surrendered" row source
    l.supplyCaptured = {11, 12};
    l.weaponCostCaptured = {1041, 26877};  // capture 60's endgame pair
    return l;
}

ReportInputs midInputs() {
    ReportInputs in;
    in.mode = ReportMode::kMidBattle;
    in.losses = makeLosses();
    in.controlledVpHexValue = {25, 10};  // "Value of Controlled Victory Hexes" (00430c70)
    in.vpFromHexes = {17, 3};            // endgame row only
    in.vpAccrued = {129, 275};           // "Victory Points"
    in.turn = 5;
    in.totalTurns = 48;
    in.side = 0;
    return in;
}

ReportInputs endgameInputs() {
    ReportInputs in = midInputs();
    in.mode = ReportMode::kEndgame;
    in.vpFromHexes = {42, 729};  // "Victory Points from Victory Hexes" ([0x7d0fb8])
    in.vpAccrued = {106, 800};   // "Victory Points" ([0x7d0fb0])
    BattleGrade g;
    g.tier = 5;
    g.category = OutcomeCategory::kDefeat;
    g.label = "Major Defeat";
    g.headline = "The Confederacy has suffered a Major Defeat";
    in.grade = g;
    return in;
}

}  // namespace

TEST_CASE("report renders all ten rows with verbatim labels in capture order") {
    ReportScreen s(midInputs());
    const auto& rows = s.rows();
    REQUIRE(rows.size() == 10);
    CHECK(rows[0].label == "Men Killed");
    CHECK(rows[1].label == "Men Wounded");
    CHECK(rows[2].label == "Leaders Killed");
    CHECK(rows[3].label == "Leaders Wounded");
    CHECK(rows[4].label == "Men Deserted");
    CHECK(rows[5].label == "Men Surrendered");
    CHECK(rows[6].label == "Supply Captured");
    CHECK(rows[7].label == "Weapon Cost Captured");
    CHECK(rows[8].label == "Value of Controlled Victory Hexes");
    CHECK(rows[9].label == "Victory Points");
}

TEST_CASE("report row values come from the right accumulator and side column") {
    ReportScreen s(midInputs());
    const auto& r = s.rows();
    CHECK(r[0].conf == 24);  // Men Killed Conf
    CHECK(r[0].uni == 2);    // Men Killed Union
    CHECK(r[1].conf == 48);  // Men Wounded Conf
    CHECK(r[1].uni == 8);
    CHECK(r[2].conf == 3);   // Leaders Killed (LIVE pair, not leadersLost)
    CHECK(r[3].conf == 5);   // Leaders Wounded
    CHECK(r[4].conf == 6);   // Men Deserted
    CHECK(r[5].conf == 9);   // Men Surrendered <- eliminated set
    CHECK(r[6].conf == 11);  // Supply Captured
    CHECK(r[6].uni == 12);
    CHECK(r[7].conf == 1041);  // Weapon Cost Captured
    CHECK(r[7].uni == 26877);
}

TEST_CASE("the VP row is two distinct sources across mid-battle vs endgame") {
    ReportScreen mid(midInputs());
    ReportScreen end(endgameInputs());

    // Mid-battle row 8: "Value of Controlled Victory Hexes" <- the 00430c70 live scan.
    CHECK(mid.rows()[8].label == "Value of Controlled Victory Hexes");
    CHECK(mid.rows()[8].conf == 25);
    CHECK(mid.rows()[8].uni == 10);

    // Endgame row 8: "Victory Points from Victory Hexes" <- [0x7d0fb8] pts_from_VPs (004306e0
    // 430a00..430a31) -- a DIFFERENT label AND a different source.
    CHECK(end.rows()[8].label == "Victory Points from Victory Hexes");
    CHECK(end.rows()[8].conf == 42);
    CHECK(end.rows()[8].uni == 729);

    // "Victory Points" <- [0x7d0fb0] in both modes (430a42..430a6a).
    CHECK(mid.rows()[9].conf == 129);
    CHECK(mid.rows()[9].uni == 275);
    CHECK(end.rows()[9].conf == 106);
    CHECK(end.rows()[9].uni == 800);
}

TEST_CASE("endgame report shows the grading headline; mid-battle has none") {
    ReportScreen mid(midInputs());
    ReportScreen end(endgameInputs());
    CHECK(mid.headline().empty());
    CHECK(end.headline() == "The Confederacy has suffered a Major Defeat");
}

TEST_CASE("turn-of-total footer line") {
    ReportScreen s(midInputs());
    CHECK(s.turnLine() == "Turn 5 of 48");
}

TEST_CASE("#257: Turn and Ending Time are the casualty report's alone (004306e0 430a6d..430a77)", "[stage52]") {
    ReportInputs mid = midInputs();
    mid.endingTime = "19:00";
    mid.endingDate = "July 22, 1861";
    ReportInputs end = mid;
    end.mode = ReportMode::kEndgame;
    const ReportScreen m(mid), e(end);
    CHECK(m.turnLine() == "Turn 5 of 48");
    CHECK(m.endingTimeLine() == "Ending Time : 19:00 on July 22, 1861");
    CHECK(e.turnLine().empty());
    CHECK(e.endingTimeLine().empty());
}

TEST_CASE("#257: turnDateText steps the first date to the last turn, month-end quirk included", "[stage52][corpus]") {
    const std::filesystem::path root = test::corpusDataRoot() / "CWG2DATA";
    if (!std::filesystem::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    auto line = [&](const char* stem) {
        const ScenarioInfo info = loadScenarioInfo(paths.scenarioDir() / (std::string(stem) + ".SCF"));
        const TurnDateText t = turnDateText(paths, info, battleTurnCount(paths, info));
        return t.time + " on " + t.date;
    };
    // gameplay.md §4's capture 45 (BULL1, mid-battle): "Ending Time : 19:00 on July 22, 1861".
    CHECK(line("BULL1") == "19:00 on July 22, 1861");
    // 7PINES runs May 31 -> June 1 1862 (lday=0): the month end sets the 0-based day to 1 (47053f), so the
    // original shows June 2.
    CHECK(line("7PINES") == "13:00 on June 2, 1862");
    // STONES1 runs Dec 31 1862 -> Jan 2 1863: the year rolls, and the month end shifts the day to Jan 3.
    CHECK(line("STONES1") == "19:00 on January 3, 1863");
}

TEST_CASE("backdrop art selection by mode/side/outcome") {
    // Mid-battle: 0x3dc's gameover.lbm (0042cdd0 WM_CREATE, #182), not the hospital report's art.
    CHECK(std::string(ReportScreen::backdropArtName(ReportMode::kMidBattle, std::nullopt, 0)) ==
          "GAMEOVER.LBM");
    // Confederate defeat (gameplay.md §11 capture 59): the clean no-suffix
    // per-battle scene, NOT the "3" campaign-summary art (which bakes its own
    // headline -- see backdropArtName's citation).
    BattleGrade def;
    def.category = OutcomeCategory::kDefeat;
    CHECK(std::string(ReportScreen::backdropArtName(ReportMode::kEndgame, def, 0)) == "REBDEF.LBM");
    // Union victory.
    BattleGrade win;
    win.category = OutcomeCategory::kVictory;
    CHECK(std::string(ReportScreen::backdropArtName(ReportMode::kEndgame, win, 1)) == "UNONWIN.LBM");
    // Draw.
    BattleGrade draw;
    draw.category = OutcomeCategory::kDraw;
    CHECK(std::string(ReportScreen::backdropArtName(ReportMode::kEndgame, draw, 0)) == "DRAW.LBM");
}

TEST_CASE("Stage 39 B3: the result screen's stage-2 art is the outcome art with a 2 suffix (0042d020 click 1, "
          "00474f20 + \"2.lbm\"; pins-screens.md §2.2)") {
    BattleGrade win, def, draw;
    win.category = OutcomeCategory::kVictory;
    def.category = OutcomeCategory::kDefeat;
    draw.category = OutcomeCategory::kDraw;
    // Stage 1: the bare outcome art, by the human's side.
    CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, win, 0) == "REBWIN.LBM");
    CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, def, 1) == "UNONDEF.LBM");
    // Stage 2.
    CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, win, 0, true) == "REBWIN2.LBM");
    CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, def, 0, true) == "REBDEF2.LBM");
    CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, win, 1, true) == "UNONWIN2.LBM");
    CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, def, 1, true) == "UNONDEF2.LBM");
    CHECK(ReportScreen::backdropArtName(ReportMode::kEndgame, draw, 1, true) == "DRAW2.LBM");
    // The casualty report has one stage.
    CHECK(ReportScreen::backdropArtName(ReportMode::kMidBattle, std::nullopt, 0, true) == "GAMEOVER.LBM");
}

TEST_CASE("Stage 39 B3: the result screen's music is MUSIC.TXT ids 7-11 by side and outcome (0042d020 "
          "WM_CREATE; pins-screens.md §2.2, §3)") {
    BattleGrade win, def, draw;
    win.category = OutcomeCategory::kVictory;
    def.category = OutcomeCategory::kDefeat;
    draw.category = OutcomeCategory::kDraw;
    const auto track = [](const BattleGrade& g, int side) {
        return std::string(ReportScreen::musicTrack(ReportMode::kEndgame, g, side));
    };
    CHECK(track(win, 0) == "DIXIE.WAV");      // id 8, Rebel Victory
    CHECK(track(def, 0) == "JOHNYSAD.WAV");   // id 10, Rebel Defeat
    CHECK(track(win, 1) == "BATLHYMN.WAV");   // id 7, Union Victory
    CHECK(track(def, 1) == "JOHNYSAD.WAV");   // id 9, Union Defeat
    CHECK(track(draw, 0) == "JOHNYSAD.WAV");  // id 11, Draw
    CHECK(track(draw, 1) == "JOHNYSAD.WAV");
    // The casualty report: 0043cce0 case 0x3dc plays id 6 (#182).
    CHECK(std::string(ReportScreen::musicTrack(ReportMode::kMidBattle, std::nullopt, 0)) == "TAPS.WAV");
}

TEST_CASE("Stage 50 #183: the result screen's cursor is [0x583b40] by side and outcome (0042d020 WM_CREATE), "
          "through g_CursorShapeDefs") {
    BattleGrade win, def, draw;
    win.category = OutcomeCategory::kVictory;
    def.category = OutcomeCategory::kDefeat;
    draw.category = OutcomeCategory::kDraw;
    const auto frame = [](const std::optional<BattleGrade>& g, int side) {
        return ReportScreen::cursorFrame(ReportMode::kEndgame, g, side);
    };
    CHECK(frame(win, 0) == SpriteCursor::frameForCursorId(0x19));  // rebwin
    CHECK(frame(def, 0) == SpriteCursor::frameForCursorId(0x17));  // rebdef
    CHECK(frame(win, 1) == SpriteCursor::frameForCursorId(0x21));  // unonwin
    CHECK(frame(def, 1) == SpriteCursor::frameForCursorId(0x1f));  // unondef
    CHECK(frame(draw, 0) == SpriteCursor::frameForCursorId(0x27));
    CHECK(frame(draw, 1) == SpriteCursor::frameForCursorId(0x27));
    CHECK(frame(std::nullopt, 1) == SpriteCursor::frameForCursorId(0x27));  // ungraded: the draw art
    // The raw frames, so a wrong table entry shows here too.
    CHECK(frame(win, 0) == 24);
    CHECK(frame(def, 0) == 22);
    CHECK(frame(win, 1) == 32);
    CHECK(frame(def, 1) == 30);
    CHECK(frame(draw, 0) == 38);
    // The casualty report keeps the hand.
    CHECK(ReportScreen::cursorFrame(ReportMode::kMidBattle, std::nullopt, 0) == 0);
}

TEST_CASE("Stage 50 #183: resultCursorId maps a Confederate-relative outcome and side as 0042d020 and 004019b0 "
          "do") {
    for (int side : {0, 1}) CHECK(ReportScreen::resultCursorId(3, side) == 0x27);
    for (int outcome : {1, 2}) {
        CHECK(ReportScreen::resultCursorId(outcome, 0) == 0x19);
        CHECK(ReportScreen::resultCursorId(outcome, 1) == 0x1f);
    }
    for (int outcome : {4, 5}) {
        CHECK(ReportScreen::resultCursorId(outcome, 0) == 0x17);
        CHECK(ReportScreen::resultCursorId(outcome, 1) == 0x21);
    }
}

TEST_CASE("corpus: Stage 50 #183: the campaign end sets the result screen's cursor by grade and side (004019b0)") {
    const auto pics = cwg2::test::corpusDataRoot() / "CWG2DATA" / "PICS";
    if (!std::filesystem::exists(pics / "MOUSE02.LBM")) SKIP("game data not present at " + pics.string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{pics.parent_path()};
    ctx.cursor = SpriteCursor::load(pics);
    const auto shapeFor = [&](int grade, int side) {
        CampaignEndInputs in;
        in.grade = grade;
        in.side = side;
        CampaignEndScreen s(in);
        ctx.cursor->setShape(9);
        s.enter(ctx);
        return ctx.cursor->shape();
    };
    CHECK(shapeFor(1, 0) == 24);  // 0x19
    CHECK(shapeFor(5, 0) == 22);  // 0x17
    CHECK(shapeFor(2, 1) == 30);  // 0x1f
    CHECK(shapeFor(4, 1) == 32);  // 0x21
    CHECK(shapeFor(3, 1) == 38);  // 0x27
}

TEST_CASE("corpus: Stage 50 #183: the result screen sets its cursor on enter and keeps it through stage 2") {
    const auto pics = cwg2::test::corpusDataRoot() / "CWG2DATA" / "PICS";
    if (!std::filesystem::exists(pics / "MOUSE02.LBM")) SKIP("game data not present at " + pics.string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{pics.parent_path()};
    ctx.cursor = SpriteCursor::load(pics);
    ctx.cursor->setShape(9);  // whatever the battle left

    ReportScreen s(endgameInputs());  // side 0, Major Defeat -> rebdef, cursor 0x17
    s.enter(ctx);
    CHECK(ctx.cursor->shape() == 22);
    s.handleEvent(ctx, UiEvent::mouseMove(100, 100));
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    REQUIRE(s.showsReport());
    CHECK(ctx.cursor->shape() == 22);

    ReportScreen mid(midInputs());
    mid.enter(ctx);
    CHECK(ctx.cursor->shape() == 0);
}

TEST_CASE("Stage 39 B3: the result screen starts its music on enter; No Music stops instead") {
    // A MusicPlayer over a directory with no WAVs self-disables when play() is called (the file load
    // fails before any audio device), so enabled() tells whether enter() asked for a track.
    const TempDir dir("report_music");
    {
        MusicPlayer music(dir.path() / "no-music");
        AppContext ctx{};
        ctx.music = &music;
        ReportScreen s(endgameInputs());
        s.enter(ctx);
        CHECK_FALSE(music.enabled());
    }
    {
        MusicPlayer music(dir.path() / "no-music");
        Prefs prefs;
        prefs.music = MusicMode::None;
        AppContext ctx{};
        ctx.music = &music;
        ctx.prefs = &prefs;
        ReportScreen s(endgameInputs());
        s.enter(ctx);
        CHECK(music.enabled());  // stop(), not play()
    }
    {
        MusicPlayer music(dir.path() / "no-music");
        AppContext ctx{};
        ctx.music = &music;
        ReportScreen s(midInputs());
        s.enter(ctx);
        CHECK_FALSE(music.enabled());  // the casualty report starts Taps (0043cce0 case 0x3dc, #182)
    }
}

TEST_CASE("corpus: Stage 39 B3: result stage 1 paints only the outcome art, no band or done; stage 2 the faded 2 art under "
          "the report (0042d020, pins-screens.md §2.2)",
          "[corpus]") {
    const auto pics = cwg2::test::corpusDataRoot() / "CWG2DATA" / "PICS";
    for (const char* file : {"FONTS.LBM", "FONT5.LBM", "REBDEF.LBM", "REBDEF2.LBM"})
        if (!std::filesystem::exists(pics / file)) SKIP("game data not present at " + (pics / file).string());
    const IndexedImage art1 = loadLbm(pics / "REBDEF.LBM");
    const IndexedImage art2 = loadLbm(pics / "REBDEF2.LBM");
    // Index 0 is excluded: PaletteManager::setMaster forces the colour key to black.
    const auto samePalette = [](const std::array<Color, 256>& a, const std::array<Color, 256>& b) {
        for (size_t i = 1; i < a.size(); ++i)
            if (a[i].r != b[i].r || a[i].g != b[i].g || a[i].b != b[i].b) return false;
        return true;
    };
    REQUIRE_FALSE(samePalette(art1.palette, art2.palette));  // the fade is in the palette

    AppContext ctx{};
    ctx.paths = GameDataPaths{pics.parent_path()};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(loadLbm(pics / "FONTS.LBM"), kMenuFontSpec));
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ReportScreen s(endgameInputs());  // side 0, Major Defeat -> REBDEF
    s.enter(ctx);
    REQUIRE_FALSE(rec.noticeShown);

    // Stage 1 is the art alone, the whole screen pixel for pixel: no text, wood band or `done` button.
    IndexedFramebuffer fb;
    s.render(ctx, fb);
    CHECK_FALSE(s.showsReport());
    CHECK(samePalette(ctx.palette.master(), art1.palette));
    int stage1Diffs = 0;
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 640; ++x)
            if (fb.pixel(x, y) != art1.pixels[size_t(y * 640 + x)]) ++stage1Diffs;
    CHECK(stage1Diffs == 0);

    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    REQUIRE_FALSE(s.dismissed());
    REQUIRE(s.showsReport());
    CHECK(samePalette(ctx.palette.master(), art2.palette));
    s.render(ctx, fb);
    // Stage 2: the 2 art above the wood band (kChromeBandTop, y 433), with the report's text inks drawn
    // over it and nothing else.
    constexpr int kArtRows = 433;
    int stage2Diffs = 0;
    for (int y = 0; y < kArtRows; ++y)
        for (int x = 0; x < 640; ++x)
            if (fb.pixel(x, y) != art2.pixels[size_t(y * 640 + x)]) ++stage2Diffs;
    CHECK(stage2Diffs > 1000);  // the headline and ten rows

    // The second click dismisses.
    bool fired = false;
    s.setOnDismiss([&](AppContext&) { fired = true; });
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    CHECK(fired);
}

TEST_CASE("#292 both reports draw the two original faces at fixed coordinates", "[corpus]") {
    const auto pics = cwg2::test::corpusDataRoot() / "CWG2DATA" / "PICS";
    for (const char* file : {"FONTS.LBM", "FONT5.LBM", "GAMEOVER.LBM", "REBDEF.LBM", "REBDEF2.LBM"})
        if (!std::filesystem::exists(pics / file)) SKIP("game data not present at " + (pics / file).string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{pics.parent_path()};
    for (bool mid : {true, false}) {
        CAPTURE(mid);
        auto inputs = mid ? midInputs() : endgameInputs();
        inputs.endingTime = "19:00";
        inputs.endingDate = "July 22, 1861";
        ReportScreen report(inputs);
        report.enter(ctx);
        if (!mid) report.handleEvent(ctx, UiEvent::mouseDown(320, 240));
        IndexedFramebuffer actual, expected;
        report.render(ctx, actual);

        // Independent carve coordinates from 0049fa20, including the different result sheet.
        const auto sheet = loadLbm(pics / (mid ? "FONTS.LBM" : "FONT5.LBM"));
        const auto heading = FontAtlas::carve(sheet, {0, mid ? 65 : 398, 224, mid ? 93 : 426,
                                                       16, 14, 14, "heading"});
        const auto body = FontAtlas::carve(sheet, {0, mid ? 212 : 346, 300, mid ? 221 : 355,
                                                    10, 9, 9, "body"});
        blitImage(expected, loadLbm(pics / (mid ? "GAMEOVER.LBM" : "REBDEF2.LBM")), 0, 0);
        heading.drawTextPreserve(expected, 367, 100, "Conf.");
        heading.drawTextPreserve(expected, 421, 100, "Union");
        if (mid) {
            heading.drawTextPreserve(expected, 175, 350, report.turnLine());
            heading.drawTextPreserve(expected, 175, 380, report.endingTimeLine());
        } else {
            heading.drawTextPreserve(expected, 175, 70, report.headline());
        }
        for (size_t i = 0; i < report.rows().size(); ++i) {
            const auto& row = report.rows()[i];
            const int y = 130 + 20 * int(i);
            body.drawTextPreserve(expected, 175, y, row.label);
            body.drawTextPreserve(expected, 385, y, std::to_string(row.conf));
            body.drawTextPreserve(expected, 435, y, std::to_string(row.uni));
        }
        for (int y = 0; y < 433; ++y)
            for (int x = 0; x < 640; ++x)
                if (actual.pixel(x, y) != expected.pixel(x, y))
                    FAIL("report differs at " << x << ", " << y);
    }
}

TEST_CASE("corpus: #257: the Ending Time line draws below the Turn line and above the wood band", "[corpus][stage52]") {
    const auto pics = cwg2::test::corpusDataRoot() / "CWG2DATA" / "PICS";
    for (const char* file : {"FONTS.LBM", "GAMEOVER.LBM"})
        if (!std::filesystem::exists(pics / file)) SKIP("game data not present at " + (pics / file).string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{pics.parent_path()};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(loadLbm(pics / "FONTS.LBM"), kMenuFontSpec));
    RecordingScreenManager rec;
    ctx.screens = &rec;
    // The rows each footer line occupies: the pixels that change when only that line's text changes.
    auto rowsChanged = [&](const ReportInputs& a, const ReportInputs& b) {
        IndexedFramebuffer fa, fb;
        ReportScreen sa(a), sb(b);
        sa.enter(ctx);
        sa.render(ctx, fa);
        sb.enter(ctx);
        sb.render(ctx, fb);
        std::set<int> rows;
        for (int y = 0; y < 480; ++y)
            for (int x = 0; x < 640; ++x)
                if (fa.pixel(x, y) != fb.pixel(x, y)) rows.insert(y);
        return rows;
    };
    ReportInputs base = midInputs();
    base.endingTime = "19:00";
    base.endingDate = "July 22, 1861";
    // Change only the last digit of each line. A wider turn number also shifts
    // the words that follow it, so its changed rows include other glyphs.
    ReportInputs total45 = base, total44 = base;
    total45.totalTurns = 45;
    total44.totalTurns = 44;
    const std::set<int> turn = rowsChanged(total45, total44);
    ReportInputs date5 = base, date4 = base;
    date5.endingDate = "5";
    date4.endingDate = "4";
    const std::set<int> ending = rowsChanged(date5, date4);
    REQUIRE_FALSE(turn.empty());
    std::set<int> expected;
    for (int y : turn) expected.insert(y + 30);  // 004306e0: 0x17c - 0x15e
    CHECK(ending == expected);
    ReportInputs noEnding = base;
    noEnding.endingTime = noEnding.endingDate = "";
    const std::set<int> whole = rowsChanged(base, noEnding);
    REQUIRE_FALSE(whole.empty());
    CHECK(*turn.rbegin() < *whole.begin());
    CHECK(*whole.rbegin() < 433);  // kChromeBandTop: the wood band and `done` start here
    CHECK_FALSE(rec.noticeShown);
}

TEST_CASE("mid-battle report dismisses on a single click and fires the callback") {
    ReportScreen s(midInputs());
    CHECK(s.dismissClicksRequired() == 1);
    bool fired = false;
    s.setOnDismiss([&](AppContext&) { fired = true; });

    AppContext ctx{};
    s.handleEvent(ctx, UiEvent::mouseDown(600, 445));
    CHECK(s.dismissed());
    CHECK(fired);
}

TEST_CASE("endgame report needs two clicks (two-stage) before dismissing") {
    ReportScreen s(endgameInputs());
    CHECK(s.dismissClicksRequired() == 2);
    int fired = 0;
    s.setOnDismiss([&](AppContext&) { ++fired; });

    AppContext ctx{};
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    CHECK_FALSE(s.dismissed());  // first click: still up
    CHECK(fired == 0);
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    CHECK(s.dismissed());  // second click dismisses
    CHECK(fired == 1);

    // A stray third click does not re-fire the callback.
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    CHECK(fired == 1);
}

TEST_CASE("Stage 39: a held key's auto-repeat does not advance the result screen") {
    ReportScreen s(endgameInputs());
    int fired = 0;
    s.setOnDismiss([&](AppContext&) { ++fired; });
    AppContext ctx{};
    for (UiKey k : {UiKey::Enter, UiKey::Escape, UiKey::Space})
        for (int i = 0; i < 5; ++i) s.handleEvent(ctx, UiEvent::key(k, false, /*isRepeat=*/true));
    CHECK(s.dismissClicks() == 0);
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    CHECK(fired == 1);  // fresh presses still advance
}

TEST_CASE("Stage 39: the result screen advances on a left click only (0042d020, WM_LBUTTONDOWN)") {
    ReportScreen s(endgameInputs());
    int fired = 0;
    s.setOnDismiss([&](AppContext&) { ++fired; });
    AppContext ctx{};
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240, /*right=*/true));
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240, /*right=*/true));
    CHECK(s.dismissClicks() == 0);
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    CHECK(fired == 1);
}

TEST_CASE("Enter dismisses like a click (ENTER = OK everywhere)") {
    ReportScreen s(midInputs());
    bool fired = false;
    s.setOnDismiss([&](AppContext&) { fired = true; });
    AppContext ctx{};
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    CHECK(fired);
}

TEST_CASE("Stage 55 #290: a right press does not dismiss the mid-battle casualty report (0042cdd0, 0x201 only)",
          "[stage55]") {
    ReportScreen s(midInputs());
    int fired = 0;
    s.setOnDismiss([&](AppContext&) { ++fired; });
    AppContext ctx{};
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240, /*right=*/true));
    CHECK(fired == 0);
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));
    CHECK(fired == 1);
}
