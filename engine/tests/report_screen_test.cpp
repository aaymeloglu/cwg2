#include <catch2/catch_test_macros.hpp>

#include <optional>

#include "shell/screens/report_screen.h"
#include "shell/screen.h"
#include "shell_test_util.h"

using namespace cwg2;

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
    l.eliminated = {9, 10};        // "Men Surrendered" row source
    l.supplyCaptured = {0, 0};     // honest zero-placeholder
    l.weaponCostCaptured = {0, 0}; // honest zero-placeholder
    return l;
}

ReportInputs midInputs() {
    ReportInputs in;
    in.mode = ReportMode::kMidBattle;
    in.losses = makeLosses();
    in.vpHexValue = {25, 10};   // "Value of Controlled Victory Hexes"
    in.vpAccrued = {129, 275};  // "Victory Points"
    in.turn = 5;
    in.totalTurns = 48;
    in.side = 0;
    return in;
}

ReportInputs endgameInputs() {
    ReportInputs in = midInputs();
    in.mode = ReportMode::kEndgame;
    in.vpHexValue = {25, 10};
    in.vpAccrued = {42, 729};  // "Victory Points from Victory Hexes" endgame source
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
    CHECK(r[6].conf == 0);   // Supply Captured: honest zero
    CHECK(r[7].conf == 0);   // Weapon Cost Captured: honest zero
}

TEST_CASE("the VP row is two distinct sources across mid-battle vs endgame") {
    ReportScreen mid(midInputs());
    ReportScreen end(endgameInputs());

    // Mid-battle row 8: "Value of Controlled Victory Hexes" <- vpHexValue.
    CHECK(mid.rows()[8].label == "Value of Controlled Victory Hexes");
    CHECK(mid.rows()[8].conf == 25);
    CHECK(mid.rows()[8].uni == 10);

    // Endgame row 8: "Victory Points from Victory Hexes" <- vpAccrued -- a
    // DIFFERENT label AND a different BattleState member.
    CHECK(end.rows()[8].label == "Victory Points from Victory Hexes");
    CHECK(end.rows()[8].conf == 42);
    CHECK(end.rows()[8].uni == 729);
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

TEST_CASE("backdrop art selection by mode/side/outcome") {
    // Mid-battle: hospital.
    CHECK(std::string(ReportScreen::backdropArtName(ReportMode::kMidBattle, std::nullopt, 0)) ==
          "HOSPITAL.LBM");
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

TEST_CASE("Enter dismisses like a click (ENTER = OK everywhere)") {
    ReportScreen s(midInputs());
    bool fired = false;
    s.setOnDismiss([&](AppContext&) { fired = true; });
    AppContext ctx{};
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    CHECK(fired);
}
