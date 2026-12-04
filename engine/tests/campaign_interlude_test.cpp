// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane B: the hospital pass
// 004ab480 (re/export/stage40-evidence/pins-interlude.md §2).
#include <catch2/catch_test_macros.hpp>

#include "rules/campaign_interlude.h"

using namespace cwg2;

TEST_CASE("an InterludeReport starts with no text for either side", "[stage40][interlude]") {
    const InterludeReport report;
    CHECK(report.text[0].empty());
    CHECK(report.text[1].empty());
}
