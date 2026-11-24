// 0044acf0, the commanding-HQ partner (#56, #91; re/notes/orders.md "Stage 23", "Stage 24").
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>

#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules/org_chart.h"

using namespace cwg2;

namespace {

// Corps 100 (org 0), division 110 (org 1) under it, brigade 120 (org 2) under both.
struct HqChart {
    BattleState st;
    HqChart(int level) {
        OrgState corps, division, brigade;
        corps.id = 100;
        division.id = 110;
        division.ancestorIds = {100, kNoneId, kNoneId};
        brigade.id = 120;
        brigade.ancestorIds = {100, 110, kNoneId};
        st.orgs = {corps, division, brigade};
        st.scenarioLevel = level;
    }
    int add(int rosterIndex, int orgIdx, int attachedOrgIdx = -1, bool pending = false) {
        BattleUnit u;
        u.rosterIndex = rosterIndex;
        u.orgIdx = orgIdx;
        u.attachedOrgIdx = attachedOrgIdx;
        u.men = u.origMen = 100;
        u.hexId = 100 + rosterIndex;
        if (pending) {
            u.arrivalTurn = 3;
            st.pendingReinforcements.push_back(u);
            return -1;
        }
        st.units.push_back(u);
        return int(st.units.size()) - 1;
    }
    int partnerRoster(int unitIdx) const {
        const BattleUnit* p = commandingHqUnit(st, st.units[size_t(unitIdx)]);
        return p ? p->rosterIndex : -1;
    }
};

}  // namespace

TEST_CASE("#56 commandingHqUnit: level 2 reads the corps ancestor (+0x94), any other level the division (+0x9c)") {
    for (const int level : {2, 3}) {
        INFO("level " << level);
        HqChart c(level);
        const int brigade = c.add(0, 2);
        c.add(1, 0);  // corps HQ
        c.add(2, 1);  // division HQ
        CHECK(c.partnerRoster(brigade) == (level == 2 ? 1 : 2));
    }
}

TEST_CASE("#56 commandingHqUnit: an ancestor that is the unit's own org gives none; an unresolved id reads org 0") {
    HqChart c(2);
    const int corpsHq = c.add(0, 0);  // corps f15 is 99999: resolves to index 0, its own org
    c.add(1, 2);
    CHECK(c.partnerRoster(corpsHq) == -1);
    HqChart d(3);
    const int divisionHq = d.add(0, 1);  // division f16 is 99999: index 0, the corps (zeroed table)
    d.add(1, 0);
    d.add(2, 2);  // a later unit outside the corps
    CHECK(d.partnerRoster(divisionHq) == 1);
}

TEST_CASE("#56 commandingHqUnit: the last roster unit naming the org wins; removed units are skipped") {
    HqChart c(2);
    const int brigade = c.add(0, 2);
    c.add(7, 0);
    c.add(3, 0);  // later in the vector, earlier in the roster
    CHECK(c.partnerRoster(brigade) == 7);
    c.st.units[1].outcomeCode = kOutcomeRemoved;
    CHECK(c.partnerRoster(brigade) == 3);
    c.st.units[2].outcomeCode = kOutcomeRemoved;
    CHECK(c.partnerRoster(brigade) == -1);
}

TEST_CASE("#56 commandingHqUnit: an f22 attachment becomes the partner once the HQ is removed") {
    HqChart c(2);
    const int brigade = c.add(0, 2);
    c.add(1, 2, /*attachedOrgIdx=*/0);  // a brigade unit the corps commander rides with
    const int hq = c.add(2, 0);
    CHECK(c.partnerRoster(brigade) == 2);
    c.st.units[size_t(hq)].outcomeCode = kOutcomeRemoved;
    CHECK(c.partnerRoster(brigade) == 1);
    CHECK(c.partnerRoster(1) == 1);  // no self check: it is its own partner
}

TEST_CASE("#56 commandingHqUnit: a pending reinforcement counts; commandingHqNearInLine measures its stored hex") {
    HqChart c(2);
    const int brigade = c.add(0, 2);
    c.add(1, 0);
    c.add(5, 0, -1, /*pending=*/true);
    CHECK(c.partnerRoster(brigade) == 5);
    BattleUnit& pending = c.st.pendingReinforcements[0];
    c.st.units[size_t(brigade)].hexId = 1010;
    pending.formation = 1;
    pending.hexId = 1013;  // 3 hexes down the column
    CHECK(commandingHqNearInLine(c.st, c.st.units[size_t(brigade)]));
    pending.hexId = 1014;
    CHECK_FALSE(commandingHqNearInLine(c.st, c.st.units[size_t(brigade)]));
    pending.hexId = 1013;
    pending.formation = 0;
    CHECK_FALSE(commandingHqNearInLine(c.st, c.st.units[size_t(brigade)]));
    c.st.orgs.clear();  // no org chart (hand-built fixtures): none
    c.st.units[size_t(brigade)].orgIdx = -1;
    CHECK(commandingHqUnit(c.st, c.st.units[size_t(brigade)]) == nullptr);
}

namespace {

// 00434080 as pinned (re/notes/orders.md, "Stage 23 -- #56 pins"): 00475530 split, 00434190's
// y = row + (W-col)/2 ((W-col-1)/2 for odd W), then |dx+dy| for same-sign deltas, else max.
int distance00434080(int a, int b, int width) {
    const auto y = [width](int col, int row) { return row + (width % 2 ? (width - col - 1) / 2 : (width - col) / 2); };
    const int dx = b / 100 - a / 100;
    const int dy = y(b / 100, b % 100) - y(a / 100, a % 100);
    if ((dx >= 0) == (dy >= 0)) return std::abs(dx + dy);
    return std::max(std::abs(dx), std::abs(dy));
}

}  // namespace

TEST_CASE("#91 hexDistance from hex -1 equals 00434080's: (col 0, row -1), with no special case") {
    for (const int width : {20, 21})
        for (int col = 0; col < width; ++col)
            for (int row = 0; row < 30; ++row) {
                const int hex = col * 100 + row;
                INFO("width " << width << " hex " << hex);
                CHECK(hexDistance(-1, hex) == distance00434080(-1, hex, width));
                CHECK(hexDistance(hex, -1) == distance00434080(hex, -1, width));
            }
    CHECK(hexDistance(-1, 2) == 3);
    CHECK(hexDistance(-1, 3) == 4);
}

TEST_CASE("#91 commandingHqNearInLine: a partner trapped earlier in the same attack is measured from hex -1 "
          "(004974c0 at 498e0b) until the wrapper tail deletes it") {
    HqChart c(2);
    const int brigade = c.add(0, 2);
    const int hq = c.add(1, 0);
    BattleUnit& partner = c.st.units[size_t(hq)];
    BattleUnit& unit = c.st.units[size_t(brigade)];
    partner.formation = 1;
    partner.hexId = 1012;
    unit.hexId = 1010;
    REQUIRE(commandingHqNearInLine(c.st, unit));

    partner.outcomeCode = kOutcomeRemoved;  // the trapped path (498e1f)
    c.st.removalsPendingThisAttack = {hq};
    REQUIRE(c.partnerRoster(brigade) == 1);  // still the partner until the tail
    CHECK(c.st.recordHexId(partner) == -1);
    CHECK(c.st.recordHexId(unit) == 1010);
    CHECK_FALSE(commandingHqNearInLine(c.st, unit));  // 1010 is far from (0, -1)
    unit.hexId = 2;                                    // (0, 2): 3 from (0, -1)
    CHECK(commandingHqNearInLine(c.st, unit));
    unit.hexId = 3;
    CHECK_FALSE(commandingHqNearInLine(c.st, unit));

    c.st.removalsPendingThisAttack.clear();  // the tail: deleted, no partner at all
    CHECK(c.partnerRoster(brigade) == -1);
}
