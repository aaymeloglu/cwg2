// Stage 40 (docs/superpowers/plans/2026-12-04-stage40-army-carryover.md), lane A: the carried army and
// the next battle's reload (re/export/stage40-evidence/pins-reload.md).
#include <catch2/catch_test_macros.hpp>

#include "gamedata/game_set.h"
#include "rules/campaign_army.h"

using namespace cwg2;

TEST_CASE("seedArmy takes battle 1's org and leader records in file order", "[stage40][army]") {
    Roster roster;
    roster.orgs.resize(2);
    roster.orgs[0].id = 1000;
    roster.orgs[1].id = 2000;
    roster.leaders.resize(1);
    roster.leaders[0].id = 5000;
    const CampaignArmy army = seedArmy(roster);
    CHECK(army.orgs == roster.orgs);
    CHECK(army.leaders == roster.leaders);
}
