// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane D: the hospital report
// screen 0x3d8 (re/export/stage40-evidence/pins-interlude.md §4).
#include <catch2/catch_test_macros.hpp>

#include "shell/screen.h"
#include "shell/screens/hospital_report_screen.h"

using namespace cwg2;

TEST_CASE("the hospital report factory builds the 0x3d8 screen", "[stage40][hospital]") {
    const AppContext ctx{};
    const auto screen = makeHospitalReportScreen(ctx);
    REQUIRE(screen);
    CHECK(screen->phase() == GamePhase::HospitalReport);
}
