// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane C: the battle-end
// vacate and fold (re/export/stage40-evidence/pins-writeback.md §1, §6).
#include <catch2/catch_test_macros.hpp>

#include "rules/campaign_writeback.h"

using namespace cwg2;

TEST_CASE("folding an empty battle into an empty army leaves it empty", "[stage40][writeback]") {
    CampaignArmy army;
    foldBattleIntoArmy(army, BattleState{});
    CHECK(army.orgs.empty());
    CHECK(army.leaders.empty());
}
