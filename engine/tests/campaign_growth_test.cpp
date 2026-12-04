#include <catch2/catch_test_macros.hpp>

#include "rules/campaign_growth.h"

using namespace cwg2;

TEST_CASE("growEndedBattle: a run with no parked battle is left alone", "[stage41][growth]") {
    CampaignRun run;
    growEndedBattle(run);
    CHECK_FALSE(run.endedBattle.has_value());
}
