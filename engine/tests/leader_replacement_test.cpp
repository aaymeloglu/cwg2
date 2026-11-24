// The live leader chain 00462e60 (re/notes/combat.md, "Live leader casualty and
// replacement chain"): one test per tier and per tier filter, tier order, the tier-2
// refill, the mint and its single RNG draw, the apply step, the pool clear, the
// leader-id joins of 00408b70 and the 00462cf0 +0x90 write.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <stdexcept>
#include <utility>
#include <vector>

#include "combat_test_util.h"
#include "gamedata/branch_rank.h"
#include "gamedata/game_set.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/leader_replacement.h"
#include "rules/orders.h"
#include "rules/rng.h"
#include "rules_test_util.h"
#include "spread_fixture_text.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

using Pool = std::array<int, 4>;
constexpr Pool kEmptyPool{kNoneId, kNoneId, kNoneId, kNoneId};

// A .ORG f19 pool listing `ids` first, padded with the 99999 sentinel.
Pool poolOf(int a, int b = kNoneId, int c = kNoneId, int d = kNoneId) { return {a, b, c, d}; }

// UNITTYPE rows with the Branch column (+0x44): 9001 Infantry (1001), 9002 Cavalry (1002),
// 9003 an HQ (class 4, Infantry branch).
SpreadTable chainUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Branch"};
    t.rows = {{"9001", "5", "1", "1", "1001"}, {"9002", "5", "1", "1", "1002"}, {"9003", "5", "4", "1", "1001"}};
    return t;
}

// The shipped Infantry rank slots, and Cavalry with the same slots (branch-rank.md). As
// RANK indices: Confederate brigade band 6..8, regiment 7..12; Union regiment 8..12.
BranchTable chainBranches() {
    BranchTable t = test::infantryBranchTable();
    BranchRow cav = t.rows[0];
    cav.id = 1002;
    t.rows.push_back(cav);
    return t;
}

LeaderRecord leaderRec(int id, int rankId, int side = 0, int branchId = 1001, int health = 99) {
    LeaderRecord l;
    l.id = id;
    l.rankId = rankId;
    l.side = side;
    l.branchId = branchId;
    l.health = health;
    l.u6 = l.u7 = l.u8 = 60;
    return l;
}

// .ORG f18 equals f5 in 99.995% of corpus rows, so the f18 slot repeats the commander.
OrgRecord orgRec(int id, int level, std::array<int, 3> ancestors, int commanderId, Pool pool = kEmptyPool,
                 int side = 0, int unitTypeId = 9001) {
    OrgRecord o;
    o.id = id;
    o.orgLevel = level;
    o.corpsOrgId = ancestors[0];
    o.divisionOrgId = ancestors[1];
    o.brigadeOrgId = ancestors[2];
    o.leaderId = commanderId;
    o.u18 = commanderId;
    o.side = side;
    o.unitTypeId = unitTypeId;  // .ORG f3 read as a unit-type id -> the org's branch
    o.leaderPool.assign(pool.begin(), pool.end());
    return o;
}

UnitRecord unitRec(int id, int orgId, int leaderId, int hexId, int side = 0, int unitTypeId = 9001) {
    UnitRecord u = makeUnit(id, side, hexId, 0, unitTypeId);
    u.orgNodeId = orgId;
    u.leaderId = leaderId;
    u.weaponId = 501;
    return u;
}

// A Confederate corps (100) -> division (110) -> brigades 120 and 130. Brigade 120
// has regiments 121 and 122, brigade 130 has regiment 131. Org order puts regiment
// 131 before 122 and both brigades after their regiments (the tier-order, refill and
// last-naming-org cases depend on it). Units: state 0 in 120, 1 in 121, 2 in 122, 3 in
// 131; orgs 100, 110 and 130 have no unit. Every leader is a commander.
struct Command {
    std::vector<UnitRecord> units{unitRec(1, 120, 5120, 101), unitRec(2, 121, 5121, 102),
                                  unitRec(3, 122, 5122, 103), unitRec(4, 131, 5131, 104)};
    std::vector<LeaderRecord> leaders{leaderRec(5100, 1005), leaderRec(5110, 1006), leaderRec(5120, 1008),
                                      leaderRec(5121, 1009), leaderRec(5122, 1009), leaderRec(5130, 1008),
                                      leaderRec(5131, 1009)};
    std::vector<OrgRecord> orgs{orgRec(100, 0, {100, kNoneId, kNoneId}, 5100),
                                orgRec(110, 1, {100, 110, kNoneId}, 5110),
                                orgRec(121, 3, {100, 110, 120}, 5121),
                                orgRec(131, 3, {100, 110, 130}, 5131),
                                orgRec(122, 3, {100, 110, 120}, 5122),
                                orgRec(120, 2, {100, 110, 120}, 5120),
                                orgRec(130, 2, {100, 110, 130}, 5130)};
    void setPool(int orgId, Pool pool) { org(orgId).leaderPool.assign(pool.begin(), pool.end()); }
    OrgRecord& org(int id) {
        for (OrgRecord& o : orgs)
            if (o.id == id) return o;
        throw std::logic_error("no org");
    }
    LeaderRecord& leader(int id) {
        for (LeaderRecord& l : leaders)
            if (l.id == id) return l;
        throw std::logic_error("no leader");
    }
};

struct Chain {
    ScenarioSet set;
    BattleState st;
    // The LAST row with the id, as 00408b70 resolves it.
    int leader(int id) const { return set.roster.leaderIndexById(id); }
    const OrgState& org(int id) const {
        for (const OrgState& o : st.orgs)
            if (o.id == id) return o;
        throw std::logic_error("no org");
    }
};

Chain build(const Command& c) {
    Chain ch;
    ch.set.roster = resolveRoster(c.units, c.leaders, c.orgs, chainUnitTypes(), makeWeapons());
    ch.set.branches = chainBranches();
    ch.set.ranks = test::shippedRankTable();
    ch.st = buildBattleState(ch.set);
    return ch;
}

// state.units index of the unit in each org (Command's unit order).
constexpr int kBrigadeUnit = 0;   // brigade 120
constexpr int kRegimentUnit = 1;  // regiment 121

// The leader that replaced the casualty of `unitIdx` after one chain run.
int replace(Chain& ch, int unitIdx, Rng& rng) {
    REQUIRE(selectAndReplaceLeader(ch.st, unitIdx, rng));
    return ch.st.units[size_t(unitIdx)].leaderIdx;
}
int replace(Chain& ch, int unitIdx) {
    ScriptedRng rng({});
    return replace(ch, unitIdx, rng);
}

// A unit the original deletes through 0046c670: outcome 5, evicted from its hex.
void removeUnit(Chain& ch, int unitIdx) {
    BattleUnit& u = ch.st.units[size_t(unitIdx)];
    u.men = 0;
    u.outcomeCode = kOutcomeRemoved;
    ch.st.evictUnit(unitIdx);
}

}  // namespace

TEST_CASE("tier 1 (004636b0): own pool, lowest rank id, no health or band test; 004637e0 clears the slot",
          "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5201, 1012));
    c.leaders.push_back(leaderRec(5202, 1011, 0, 1001, /*health=*/5));  // wounded, and outside the 6..8 band
    c.setPool(120, poolOf(5201, 5202));
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
    CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5202));
    CHECK(ch.org(120).commanderIdx == ch.leader(5202));
    CHECK(ch.org(120).poolIdx == Pool{ch.leader(5201), -1, -1, -1});
    CHECK(ch.st.leaders.size() == 9);  // no mint
    CHECK(rng.calls.empty());          // tiers 1-5 draw nothing
}

TEST_CASE("tier 1 keeps the earliest slot on a rank tie (463704 jle)", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5201, 1009));
    c.leaders.push_back(leaderRec(5202, 1009));
    c.setPool(120, Pool{kNoneId, 5201, 5202, kNoneId});
    Chain ch = build(c);
    CHECK(replace(ch, kBrigadeUnit) == ch.leader(5201));
}

TEST_CASE("tier 2 (004634e0): promotes the senior subordinate commander and refills his org first",
          "[stage15][leaders]") {
    Command c;
    c.leader(5122).rankId = 1008;  // senior to 5121 (1009)
    c.leaders.push_back(leaderRec(5222, 1012));
    c.setPool(122, poolOf(5222));
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
    CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5122));
    CHECK(ch.org(120).commanderIdx == ch.leader(5122));
    CHECK(ch.org(122).commanderIdx == ch.leader(5222));  // the refill ran the chain on 122: its tier 1
    CHECK(ch.org(122).poolIdx[0] == -1);
    // The refill passes unit -1 (462ec8), so the subordinate's units keep their leader.
    CHECK(ch.st.units[2].leaderIdx == ch.leader(5122));
    CHECK(ch.org(121).commanderIdx == ch.leader(5121));
    CHECK(rng.calls.empty());
}

TEST_CASE("tier 2 takes health 99 and skips 98 (4635c2 cmp 0x63; jl)", "[stage15][leaders]") {
    Command c;
    c.leader(5122).rankId = 1008;
    c.leaders.push_back(leaderRec(5221, 1012));
    c.leaders.push_back(leaderRec(5222, 1012));
    c.setPool(121, poolOf(5221));  // both refills end in tier 1
    c.setPool(122, poolOf(5222));
    SECTION("health 98 is passed over") {
        c.leader(5122).health = 98;
        Chain ch = build(c);
        CHECK(replace(ch, kBrigadeUnit) == ch.leader(5121));
    }
    SECTION("health 99 qualifies") {
        c.leader(5122).health = 99;
        Chain ch = build(c);
        CHECK(replace(ch, kBrigadeUnit) == ch.leader(5122));
    }
}

TEST_CASE("tier 2 filters: one level down, the same parent, the same branch, +0x88 not this org, "
          "and a regiment never promotes (46351d..4635ba)",
          "[stage15][leaders]") {
    Command c;
    SECTION("a commander two levels down is not a subordinate (463563)") {
        c.units.push_back(unitRec(5, 110, 5110, 105));  // the division casualty
        c.leader(5121).rankId = 1006;                   // senior to both brigade commanders (1008)
        Chain ch = build(c);
        CHECK(replace(ch, 4) == ch.leader(5120));  // the earliest brigade
    }
    SECTION("a brigade of another division is not a subordinate (46357a)") {
        c.units.push_back(unitRec(5, 110, 5110, 105));
        c.leaders.push_back(leaderRec(5140, 1005));
        c.orgs.push_back(orgRec(140, 2, {100, 199, 140}, 5140));
        Chain ch = build(c);
        CHECK(replace(ch, 4) == ch.leader(5120));
    }
    SECTION("a subordinate of another branch is skipped (4635a1)") {
        c.units.push_back(unitRec(5, 110, 5110, 105));
        c.leaders.push_back(leaderRec(5150, 1005, 0, /*branchId=*/1002));
        c.orgs.insert(c.orgs.begin() + 2, orgRec(150, 2, {100, 110, 150}, 5150, kEmptyPool, 0, /*unitTypeId=*/9002));
        Chain ch = build(c);
        CHECK(replace(ch, 4) == ch.leader(5120));
    }
    SECTION("a commander whose last naming org is the casualty's own org is skipped (4635ba)") {
        // Brigade 120 (after 121 in org order) names 5121 in its f18 slot, so 5121's
        // +0x88 is 120; the first naming org would be 121.
        c.org(120).u18 = 5121;
        Chain ch = build(c);
        CHECK(replace(ch, kBrigadeUnit) == ch.leader(5122));
    }
    SECTION("a regiment never promotes, even over a hand-built level-4 org (46351d/46352e)") {
        c.leaders.push_back(leaderRec(5300, 1005));
        c.leaders.push_back(leaderRec(5301, 1012));  // free: tier 5 takes him
        c.orgs.push_back(orgRec(1211, 4, {100, 110, 120}, 5300));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5301));
    }
}

TEST_CASE("tier 3 (00463390): first sibling org in index order with an in-band pool leader", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5123, 1009));
    c.leaders.push_back(leaderRec(5301, 1007));  // RANK idx 6: senior to the regiment band 7..12
    c.leaders.push_back(leaderRec(5302, 1013));  // idx 12: the band's junior bound
    c.leaders.push_back(leaderRec(5303, 1008));  // idx 7: the band's senior bound
    // Regiment 123 of brigade 120, listed first; 122 keeps a more senior leader.
    c.orgs.insert(c.orgs.begin() + 2, orgRec(123, 3, {100, 110, 120}, 5123, poolOf(5301, 5302)));
    c.setPool(122, poolOf(5303));
    SECTION("the first qualifying sibling wins, not the most senior leader") {
        c.units.push_back(unitRec(5, 123, 5123, 105));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5302));
        CHECK(ch.org(121).commanderIdx == ch.leader(5302));
        CHECK(ch.org(123).poolIdx == Pool{ch.leader(5301), -1, -1, -1});  // 004637e0 on 123
        CHECK(ch.org(122).poolIdx[0] == ch.leader(5303));
    }
    SECTION("a sibling with no unit (+0xd0) is skipped") {
        Chain ch = build(c);  // 123 has no unit
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5303));
    }
}

TEST_CASE("tier 3 filters: a corps never looks, and a sibling needs the casualty's level and branch "
          "(4633bb, 463418, 463485)",
          "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5208, 1010));  // idx 9, inside the Confederate regiment band
    c.leaders.push_back(leaderRec(5209, 1012));  // free: tier 5 takes him when tiers 3 and 4 find nothing
    SECTION("a corps casualty does not search (a Union corps would qualify without the refusal)") {
        c.units.push_back(unitRec(5, 100, 5100, 105));
        c.leader(5110).health = 98;  // the division commander does not qualify for tier 2
        c.leaders.push_back(leaderRec(5200, 1009, /*side=*/1));
        c.leaders.push_back(leaderRec(5600, 1005, /*side=*/1));  // idx 4, inside the Union corps band 4..7
        c.orgs.insert(c.orgs.begin(), orgRec(200, 0, {200, kNoneId, kNoneId}, 5200, poolOf(5600),
                                             /*side=*/1));
        c.units.push_back(unitRec(6, 200, 5200, 106, /*side=*/1));
        Chain ch = build(c);
        const int corpsUnit = 4;
        CHECK(replace(ch, corpsUnit) != ch.leader(5600));
        CHECK(ch.org(200).poolIdx[0] == ch.leader(5600));
    }
    SECTION("the parent brigade (level 2) is not a sibling of its regiment") {
        c.setPool(120, poolOf(5208));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5209));
    }
    SECTION("a Union sibling's pool is read in the Union band (463751): idx 7 is out") {
        c.leaders.push_back(leaderRec(5123, 1009, 1));
        c.leaders.push_back(leaderRec(5211, 1008, 1));  // idx 7: in the Confederate band 7..12 only
        c.orgs.insert(c.orgs.begin() + 2,
                      orgRec(123, 3, {100, 110, 120}, 5123, poolOf(5211), /*side=*/1));
        c.units.push_back(unitRec(5, 123, 5123, 105, /*side=*/1));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5208));  // tier 5: 5208 is in no pool here
    }
    SECTION("00463720 keeps the earliest slot on a rank tie (463789 jle)") {
        c.leaders.push_back(leaderRec(5210, 1010));
        c.setPool(122, Pool{kNoneId, 5208, 5210, kNoneId});
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5208));
    }
    SECTION("a cavalry regiment of the same brigade is not a sibling") {
        c.leaders.push_back(leaderRec(5123, 1009, 0, 1002));
        c.orgs.insert(c.orgs.begin() + 2,
                      orgRec(123, 3, {100, 110, 120}, 5123, poolOf(5208), 0, /*unitTypeId=*/9002));
        c.units.push_back(unitRec(5, 123, 5123, 105, 0, 9002));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5209));
    }
}

TEST_CASE("tier 4 (004632a0): same side, level and branch outside the parent; side filters", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5140, 1009, /*side=*/1));
    c.leaders.push_back(leaderRec(5401, 1010));
    c.leaders.push_back(leaderRec(5402, 1010, /*side=*/1));
    // A Union regiment listed before 131, with a unit and an in-band Union pool leader.
    c.orgs.insert(c.orgs.begin() + 2,
                  orgRec(140, 3, {200, 210, 140}, 5140, poolOf(5402), /*side=*/1));
    c.units.push_back(unitRec(6, 140, 5140, 106, /*side=*/1));
    c.setPool(131, poolOf(5401));
    Chain ch = build(c);
    CHECK(replace(ch, kRegimentUnit) == ch.leader(5401));
    CHECK(ch.org(131).poolIdx[0] == -1);
    CHECK(ch.org(140).poolIdx[0] == ch.leader(5402));
}

TEST_CASE("tier 4 filters: the candidate needs a unit, the casualty's level and branch (463302, 463312, 463342)",
          "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5208, 1010));  // idx 9, inside the Confederate regiment band
    c.leaders.push_back(leaderRec(5209, 1012));  // free: tier 5 takes him
    c.leaders.push_back(leaderRec(5132, 1009));
    SECTION("a regiment of another brigade without a unit") {
        c.orgs.push_back(orgRec(132, 3, {100, 110, 130}, 5132, poolOf(5208)));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5209));
    }
    SECTION("another brigade (level 2) with a unit") {
        c.setPool(130, poolOf(5208));
        c.units.push_back(unitRec(5, 130, 5130, 105));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5209));
    }
    SECTION("a cavalry regiment of another brigade with a unit") {
        c.leader(5132).branchId = 1002;
        c.orgs.push_back(orgRec(132, 3, {100, 110, 130}, 5132, poolOf(5208), 0, 9002));
        c.units.push_back(unitRec(5, 132, 5132, 105, 0, 9002));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5209));
    }
}

TEST_CASE("Union side: a sibling pool leader must sit in the Union band, read at the candidate's side "
          "(463751), and a Union mint takes the Union minimum rank and id counter",
          "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5141, 1009, 1));
    c.leaders.push_back(leaderRec(5240, 1008, 1));
    c.orgs.push_back(orgRec(141, 3, {200, 210, 240}, 5141, kEmptyPool, 1));
    c.orgs.push_back(orgRec(240, 2, {200, 210, 240}, 5240, kEmptyPool, 1));
    c.units.push_back(unitRec(5, 141, 5141, 105, 1));
    c.units.push_back(unitRec(6, 240, 5240, 106, 1));
    const int unionRegimentUnit = 4;
    const int unionBrigadeUnit = 5;
    SECTION("Union regiment band 8..12: idx 7 is out, idx 9 is in") {
        c.leaders.push_back(leaderRec(5142, 1009, 1));
        c.leaders.push_back(leaderRec(5901, 1008, 1));  // idx 7: inside the Confederate band 7..12 only
        c.leaders.push_back(leaderRec(5902, 1010, 1));  // idx 9
        c.orgs.push_back(orgRec(142, 3, {200, 210, 240}, 5142, poolOf(5901, 5902), 1));
        c.units.push_back(unitRec(7, 142, 5142, 107, 1));
        Chain ch = build(c);
        CHECK(replace(ch, unionRegimentUnit) == ch.leader(5902));
        CHECK(ch.org(142).poolIdx == Pool{ch.leader(5901), -1, -1, -1});
    }
    SECTION("a Union brigade mint: rank 1010 (Union brigade minimum), id 80001") {
        c.leader(5141).health = 50;  // too weak for tier 2
        Chain ch = build(c);
        ScriptedRng rng({});
        REQUIRE(selectAndReplaceLeader(ch.st, unionBrigadeUnit, rng));
        const LeaderState& minted = ch.st.leaders.back();
        CHECK(ch.st.units[unionBrigadeUnit].leaderIdx == int(ch.st.leaders.size()) - 1);
        CHECK(minted.side == 1);
        CHECK(minted.rankId == 1010);
        CHECK(minted.rankIdx == 9);
        CHECK(minted.id == 80001);
        CHECK(rng.calls.size() == 1);
    }
}

TEST_CASE("tier 5 (004631d0): the first free leader by index that passes every test", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5500, 1012));                   // named by org 131's f18 slot: referenced
    c.leaders.push_back(leaderRec(5501, 1012, /*side=*/1));        // wrong side
    c.leaders.push_back(leaderRec(5502, 1012, 0, 1001, /*health=*/0));
    c.leaders.push_back(leaderRec(5503, 1012));                   // +0x90 set below
    c.leaders.push_back(leaderRec(5504, 1012, 0, /*branchId=*/1002));
    c.leaders.push_back(leaderRec(5505, 1007));                   // idx 6, outside the regiment band
    c.leaders.push_back(leaderRec(5507, 1012, 0, 1001, /*health=*/40));
    c.leaders.push_back(leaderRec(5508, 1008));                   // passes, more senior, later index
    c.leader(5503).outOfAction = true;
    c.org(131).u18 = 5500;
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE(selectAndReplaceLeader(ch.st, kRegimentUnit, rng));
    CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5507));
    CHECK(ch.org(121).commanderIdx == ch.leader(5507));
    CHECK(ch.st.leaders.size() == c.leaders.size());  // no mint
    CHECK(rng.calls.empty());
}

TEST_CASE("tier 5 references by leader id: a pending unit's leader, every row of a duplicated id; the "
          "rank sentinel (00408b70 408c9c/408d9a, 463247)",
          "[stage15][leaders]") {
    Command c;
    SECTION("a leader only a pending reinforcement names is referenced") {
        c.leaders.push_back(leaderRec(5510, 1012));
        c.leaders.push_back(leaderRec(5511, 1012));
        UnitRecord pending = unitRec(9, 120, 5510, kNoneId);
        pending.arrivalTurn = 3;
        c.units.push_back(pending);
        Chain ch = build(c);
        REQUIRE(ch.st.pendingReinforcements.size() == 1);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5511));
    }
    SECTION("an earlier row of a pool leader's duplicated id is referenced") {
        c.leaders.push_back(leaderRec(5600, 1012));  // row 7, named only through its id
        c.leaders.push_back(leaderRec(5601, 1012));
        c.leaders.push_back(leaderRec(5600, 1011));  // row 9: brigade 130's pool resolves to this last row
        c.setPool(130, poolOf(5600));
        Chain ch = build(c);
        REQUIRE(ch.org(130).poolIdx[0] == 9);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5601));
    }
    SECTION("rank id 99999 is never free, whatever its RANK index") {
        c.leaders.push_back(leaderRec(5512, 1012));
        c.leaders.push_back(leaderRec(5513, 1012));
        Chain ch = build(c);
        ch.st.leaders[size_t(ch.leader(5512))].rankId = kNoneId;  // rankIdx stays 11, in band
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5513));
    }
}

TEST_CASE("00463600 installs the LAST row of the chosen leader's id: a tier-5 pick of an earlier "
          "duplicated row leads through the later row (463630/46366f, then 4636a1)",
          "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5700, 1012));            // row 7: free, passes tier 5
    c.leaders.push_back(leaderRec(5700, 1001, /*side=*/1));  // row 8: nothing names id 5700
    Chain ch = build(c);
    REQUIRE(ch.leader(5700) == 8);
    CHECK(replace(ch, kRegimentUnit) == 8);
    CHECK(ch.org(121).commanderIdx == 8);
}

TEST_CASE("004637e0 empties the slot in the pool leader's LAST naming org, not the casualty's", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5800, 1012));
    c.setPool(121, poolOf(5800));
    c.setPool(122, poolOf(5800));  // 122 follows 121 in org order
    Chain ch = build(c);
    CHECK(replace(ch, kRegimentUnit) == ch.leader(5800));
    CHECK(ch.org(121).poolIdx[0] == ch.leader(5800));  // stale in the casualty's own pool, as in the original
    CHECK(ch.org(122).poolIdx[0] == -1);
}

TEST_CASE("tier 6 (00462f90): mints 50/50/50 at health 99 and the branch minimum rank, with exactly one draw",
          "[stage15][leaders]") {
    Command c;
    c.leader(5121).health = 30;  // forced band after a 0-damage hit
    Chain ch = build(c);
    ScriptedRng rng({0, 0, 7});  // casualty roll, damage roll, portrait roll
    const LeaderCasualtyOutcome out =
        rollLeaderCasualty(ch.st, kRegimentUnit, /*severity=*/0.5, /*rearAttack=*/false, chainUnitTypes(), rng);
    REQUIRE(out.rolled);
    REQUIRE(out.replaced);
    REQUIRE(ch.st.leaders.size() == 8);
    const LeaderState& minted = ch.st.leaders[7];
    CHECK(minted.u6 == 50);  // 463038..463048
    CHECK(minted.u7 == 50);
    CHECK(minted.u8 == 50);
    CHECK(minted.health == 99);      // 46304f..46305b
    CHECK(minted.side == 0);         // 462fd7
    CHECK(minted.branchId == 1001);  // 462fdb
    CHECK(minted.rankId == 1013);    // Confederate regiment min rank, 462ff3/462ffd
    CHECK(minted.rankIdx == 12);
    CHECK_FALSE(minted.outOfAction);  // 46306b
    CHECK(minted.id == 40001);        // 0041de30: the Confederate counter starts at 40000
    CHECK(ch.org(121).commanderIdx == 7);
    CHECK(ch.st.units[kRegimentUnit].leaderIdx == 7);
    CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 99}, {0, 129}, {0, 19}});  // 462c29, 462c49, 463084
}

TEST_CASE("0041de30: a minted id is one above the larger of the side's counter base and its largest id",
          "[stage15][leaders]") {
    std::vector<LeaderState> leaders;
    CHECK(nextMintedLeaderId(leaders, 0) == 40001);
    CHECK(nextMintedLeaderId(leaders, 1) == 80001);
    LeaderState conf, uni;
    conf.side = 0;
    conf.id = 45000;
    uni.side = 1;
    uni.id = 80006;
    leaders = {conf, uni};
    CHECK(nextMintedLeaderId(leaders, 0) == 45001);
    CHECK(nextMintedLeaderId(leaders, 1) == 80007);
    CHECK(nextMintedLeaderId(leaders, 2) == kNoneId);
}

TEST_CASE("tier order: every earlier tier wins over every later one (462e8b..462f7c)", "[stage15][leaders]") {
    Command c;
    ScriptedRng rng({});
    SECTION("own pool (1) beats a promotable subordinate (2)") {
        c.leaders.push_back(leaderRec(5201, 1012));
        c.setPool(120, poolOf(5201));
        Chain ch = build(c);
        CHECK(replace(ch, kBrigadeUnit, rng) == ch.leader(5201));
    }
    SECTION("a promotable subordinate (2) beats a sibling pool (3)") {
        c.leaders.push_back(leaderRec(5202, 1008));  // in the Confederate brigade band 6..8
        c.leaders.push_back(leaderRec(5221, 1012));
        c.setPool(130, poolOf(5202));
        c.setPool(121, poolOf(5221));  // the refill of 121 ends in tier 1, no draw
        c.units.push_back(unitRec(5, 130, 5130, 105));             // brigade 130 needs a unit for tier 3
        Chain ch = build(c);
        CHECK(replace(ch, kBrigadeUnit, rng) == ch.leader(5121));  // first of two rank-1009 subordinates
    }
    SECTION("a sibling pool (3) beats a same-echelon pool (4)") {
        c.leaders.push_back(leaderRec(5203, 1012));
        c.leaders.push_back(leaderRec(5204, 1010));
        c.setPool(122, poolOf(5203));
        c.setPool(131, poolOf(5204));  // 131 precedes 122 in org order
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit, rng) == ch.leader(5203));
    }
    SECTION("a same-echelon pool (4) beats a free leader (5)") {
        c.leaders.push_back(leaderRec(5204, 1010));
        c.leaders.push_back(leaderRec(5207, 1012));  // free
        c.setPool(131, poolOf(5204));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit, rng) == ch.leader(5204));
    }
    SECTION("a free leader (5) beats the mint (6)") {
        c.leaders.push_back(leaderRec(5207, 1012));
        Chain ch = build(c);
        CHECK(replace(ch, kRegimentUnit, rng) == ch.leader(5207));
        CHECK(ch.st.leaders.size() == c.leaders.size());
    }
    CHECK(rng.calls.empty());
}

TEST_CASE("the tier-2 refill runs before the outer apply: the outgoing commander is still referenced "
          "while his subordinate org is refilled (462edd before 462ee8)",
          "[stage15][leaders]") {
    Command c;
    c.org(120).u18 = kNoneId;  // only the commander slot and unit 0 name 5120
    Chain ch = build(c);
    REQUIRE(replace(ch, kBrigadeUnit) == ch.leader(5121));
    // Applied first, 5120 would be free (side 0, health 99, rank idx 7 in the regiment
    // band) and tier 5 would hand him to regiment 121.
    CHECK(ch.org(121).commanderIdx == 7);  // the mint
    CHECK(ch.st.leaders.size() == 8);
}

TEST_CASE("a tier-2 refill runs the whole chain and can mint, drawing before the outer apply", "[stage15][leaders]") {
    Command c;
    c.leader(5120).health = 30;
    Chain ch = build(c);
    ScriptedRng rng({0, 0, 3});
    const LeaderCasualtyOutcome out = rollLeaderCasualty(ch.st, kBrigadeUnit, 0.5, false, chainUnitTypes(), rng);
    REQUIRE(out.replaced);
    CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5121));
    CHECK(ch.org(120).commanderIdx == ch.leader(5121));
    REQUIRE(ch.st.leaders.size() == 8);
    CHECK(ch.org(121).commanderIdx == 7);    // regiment 121 got the minted leader
    CHECK(ch.st.leaders[7].rankId == 1013);  // regiment min rank: minted for 121, not 120
    CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5121));
    CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 99}, {0, 129}, {0, 19}});
}

TEST_CASE("00462cf0 sets +0x90 on a replacement except at health 0", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5201, 1012));
    c.setPool(121, poolOf(5201));  // tier 1: no extra draw
    const auto run = [&](int startHealth, int damage) {
        c.leader(5121).health = startHealth;
        Chain ch = build(c);
        ScriptedRng rng({0, damage});
        const LeaderCasualtyOutcome out = rollLeaderCasualty(ch.st, kRegimentUnit, 0.5, false, chainUnitTypes(), rng);
        return std::pair{out.replaced, ch.st.leaders[size_t(ch.leader(5121))].outOfAction};
    };
    CHECK(run(30, 0) == std::pair{true, true});     // 1..40
    CHECK(run(50, 0) == std::pair{true, true});     // 41..60, the AI's Yes
    CHECK(run(30, 129) == std::pair{true, false});  // 0: replaced, +0x90 untouched
    CHECK(run(99, 0) == std::pair{false, false});   // > 60
}

TEST_CASE("a tier-2 refill cycle stops at the port's depth guard instead of overflowing the stack",
          "[stage15][leaders]") {
    // Org order B, D, A, C: divisions A and C, brigade B under A and D under C. A is
    // commanded by D's commander and C by B's, so A promotes Lb and refills C (Lb's
    // +0x88), C promotes Ld and refills A, and so on. Only a corrupt or hand-edited save
    // reaches this; the original recurses without a bound.
    Command c;
    c.leaders = {leaderRec(5001, 1008), leaderRec(5002, 1008)};
    c.orgs = {orgRec(20, 2, {1, 10, 20}, 5001), orgRec(40, 2, {1, 30, 40}, 5002),
              orgRec(10, 1, {1, 10, kNoneId}, 5002), orgRec(30, 1, {1, 30, kNoneId}, 5001)};
    c.units = {unitRec(1, 10, 5002, 101)};
    Chain ch = build(c);
    ScriptedRng rng({});
    CHECK_THROWS_AS(selectAndReplaceLeader(ch.st, 0, rng), std::logic_error);
}

TEST_CASE("a legitimate three-level refill chain passes the depth guard", "[stage15][leaders]") {
    // Corps 100 promotes division commander 5110, whose refill promotes brigade
    // commander 5120, whose refill promotes regiment commander 5121, whose regiment mints.
    Command c;
    c.units.push_back(unitRec(5, 100, 5100, 105));
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE_NOTHROW(selectAndReplaceLeader(ch.st, 4, rng));
    CHECK(ch.org(100).commanderIdx == ch.leader(5110));
    CHECK(ch.org(110).commanderIdx == ch.leader(5120));
    CHECK(ch.org(120).commanderIdx == ch.leader(5121));
    CHECK(ch.org(121).commanderIdx == 7);  // the mint
}

TEST_CASE("a removed unit (outcome 5, deleted by 0046c670) no longer gives its org a unit nor references "
          "its leader",
          "[stage15][leaders]") {
    Command c;
    SECTION("its org is no longer a tier 3 candidate") {
        c.leaders.push_back(leaderRec(5123, 1009));
        c.leaders.push_back(leaderRec(5302, 1013));
        c.leaders.push_back(leaderRec(5303, 1008));
        c.orgs.insert(c.orgs.begin() + 2, orgRec(123, 3, {100, 110, 120}, 5123, poolOf(5302)));
        c.setPool(122, poolOf(5303));
        c.units.push_back(unitRec(5, 123, 5123, 105));
        Chain ch = build(c);
        REQUIRE(ch.org(123).hasUnit);
        removeUnit(ch, 4);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5303));
    }
    SECTION("a leader only its unit named is free for tier 5") {
        c.leaders.push_back(leaderRec(5600, 1012));
        c.units.push_back(unitRec(5, 130, 5600, 105));  // led by 5600; brigade 130 is commanded by 5130
        Chain ch = build(c);
        removeUnit(ch, 4);
        CHECK(replace(ch, kRegimentUnit) == ch.leader(5600));
    }
}

TEST_CASE("a unit trapped by the attack in progress still counts until the wrapper tail deletes it "
          "(0046c670 at 48b7da/48b7e4, 48f618/48f622, after every 00462a60 roll)",
          "[stage15][leaders]") {
    // The same boards as the case above, with unit 4 removed by the attack being
    // resolved: the chain still sees its org's unit and its leader.
    Command c;
    SECTION("its org is still a tier 3 candidate") {
        c.leaders.push_back(leaderRec(5123, 1009));
        c.leaders.push_back(leaderRec(5302, 1013));
        c.leaders.push_back(leaderRec(5303, 1008));
        c.orgs.insert(c.orgs.begin() + 2, orgRec(123, 3, {100, 110, 120}, 5123, poolOf(5302)));
        c.setPool(122, poolOf(5303));
        c.units.push_back(unitRec(5, 123, 5123, 105));
        Chain removed = build(c);
        removeUnit(removed, 4);
        const int afterRemoval = replace(removed, kRegimentUnit);
        Chain pending = build(c);
        removeUnit(pending, 4);
        pending.st.removalsPendingThisAttack = {4};
        CHECK(replace(pending, kRegimentUnit) != afterRemoval);
        Chain kept = build(c);
        CHECK(replace(kept, kRegimentUnit) == pending.st.units[kRegimentUnit].leaderIdx);
    }
    SECTION("its leader is still referenced (not free for tier 5)") {
        c.leaders.push_back(leaderRec(5600, 1012));
        c.units.push_back(unitRec(5, 130, 5600, 105));
        Chain pending = build(c);
        removeUnit(pending, 4);
        pending.st.removalsPendingThisAttack = {4};
        CHECK(replace(pending, kRegimentUnit) != pending.leader(5600));
    }
}

TEST_CASE("resolveAttack: a stacked defender trapped first still counts when the second defender's leader roll "
          "runs the chain later in the same attack (deletion at the wrapper tail)",
          "[stage15][leaders]") {
    // Defenders on 202, in state order: unit 5 (org 130, led by 5600, a leader only it
    // names) and the regiment-121 unit (5121, health 45). Every neighbour of 202 but the
    // attacker's 302 is unresolved, so the routed unit 5 is trapped. The regiment unit's
    // roll (FixedRng 0 wounds it; health 45 is a replacing band) then runs the chain: with
    // unit 5 still on the roster 5600 is referenced and not free for tier 5 (the case
    // above, "its leader is still referenced"); were unit 5 already deleted, tier 5 would
    // take 5600 (the case before it).
    Command c;
    c.leaders.push_back(leaderRec(5600, 1012));
    c.leader(5121).health = 45;
    c.units.insert(c.units.begin(), unitRec(5, 130, 5600, 202));
    c.units[2].hexId = 202;              // the regiment-121 unit
    c.units[1].hexId = 400;              // brigade 120's unit, away from 202
    c.units[3].hexId = 401;
    c.units[4].hexId = 404;
    UnitRecord attacker = makeUnit(9, 1, 302, 0, 9001, 18, 3000, 3000);
    attacker.weaponId = 501;
    c.units.push_back(attacker);
    Chain ch = build(c);
    const int trapped = 0, regiment = 2, att = 5;
    REQUIRE(ch.st.units[size_t(trapped)].hexId == 202);
    REQUIRE(ch.st.units[size_t(regiment)].hexId == 202);
    REQUIRE(ch.st.unitsAt(202) == std::vector<int>{trapped, regiment});
    BattleUnit& t = ch.st.units[size_t(trapped)];
    t.stat7 = t.stat8 = 10;
    BattleUnit& a = ch.st.units[size_t(att)];
    a.stat7 = a.stat8 = 60;
    a.supply = 8;
    passMeleeLadder(a);
    ch.st.currentSide = 1;

    const SpreadTable types = chainUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(6, 6);
    const TileInfoTable tiles = makeUniformTileInfo();
    for (const int hex : {201, 303, 203, 103, 102}) setHexTerrain(hexRef(map, hex), -1, tiles);
    FixedRng rng(0);
    const AttackResult r = resolveAttack(ch.st, att, 202,
                                         {types, weapons, map, tiles, makeUniformTerrFx(), makeUniformTransFx()},
                                         rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(ch.st.units[size_t(trapped)].outcomeCode == 5);
    REQUIRE(r.leadersReplaced >= 1);
    CHECK(ch.st.units[size_t(regiment)].leaderIdx != ch.leader(5600));
    CHECK(ch.st.removalsPendingThisAttack.empty());
}

TEST_CASE("a casualty replaces the commander of the unit's own org (+0x08, 462e80), not of its leader's "
          "+0x88 org",
          "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5221, 1012));
    c.setPool(121, poolOf(5221));
    Chain ch = build(c);
    REQUIRE(replace(ch, kBrigadeUnit) == ch.leader(5121));  // 5121 now commands 120 and still leads unit 1
    REQUIRE(ch.org(121).commanderIdx == ch.leader(5221));
    CHECK(replace(ch, kRegimentUnit) == 8);  // the mint, appended after the eight .LDR rows
    CHECK(ch.st.leaders.size() == 9);
    CHECK(ch.org(120).commanderIdx == ch.leader(5121));
    CHECK(ch.org(121).commanderIdx == 8);
}

TEST_CASE("the commander of a unit-less org that no f18 or pool slot names is referenced (408d46)",
          "[stage15][leaders]") {
    Command c;
    c.org(130).u18 = kNoneId;  // 5130 (idx 7, in the regiment band) is named only as 130's commander
    Chain ch = build(c);
    CHECK(replace(ch, kRegimentUnit) != ch.leader(5130));
    CHECK(ch.st.leaders.size() == 8);  // the mint
}

TEST_CASE("tier 3 at brigade level compares the division (+0x98, 46344d)", "[stage15][leaders]") {
    Command c;
    c.leader(5121).health = 98;  // no tier-2 promotion
    c.leader(5122).health = 98;
    c.leaders.push_back(leaderRec(5202, 1009, /*side=*/1));  // idx 8, inside the Union brigade band 7..9
    c.org(130).side = 1;  // a Union sibling: tier 4's side test rejects it, tier 3 has none
    c.setPool(130, poolOf(5202));
    c.units.push_back(unitRec(5, 130, 5130, 105, /*side=*/1));
    Chain ch = build(c);
    CHECK(replace(ch, kBrigadeUnit) == ch.leader(5202));
}

TEST_CASE("the tier-2 refill runs on the promoted leader's +0x88 org, the last org naming him (462ed5)",
          "[stage15][leaders]") {
    Command c;
    c.setPool(130, poolOf(5121));  // 130 follows 121 in org order
    Chain ch = build(c);
    REQUIRE(replace(ch, kBrigadeUnit) == ch.leader(5121));
    CHECK(ch.org(130).commanderIdx == ch.leader(5121));  // 130's refill took him from its own pool
    CHECK(ch.org(130).poolIdx[0] == -1);
    CHECK(ch.org(121).commanderIdx == ch.leader(5121));  // 121 is not refilled
}

TEST_CASE("rank id 99999 never wins a rank compare, whatever its RANK index (463704, 4635cb)", "[stage15][leaders]") {
    Command c;
    SECTION("tier 1") {
        c.leaders.push_back(leaderRec(5201, 1012));
        c.leaders.push_back(leaderRec(5202, kNoneId));  // RANK index -1
        c.setPool(120, poolOf(5201, 5202));
        Chain ch = build(c);
        CHECK(replace(ch, kBrigadeUnit) == ch.leader(5201));
    }
    SECTION("tier 2") {
        c.leader(5121).rankId = kNoneId;
        c.leaders.push_back(leaderRec(5222, 1012));
        c.setPool(122, poolOf(5222));
        Chain ch = build(c);
        CHECK(replace(ch, kBrigadeUnit) == ch.leader(5122));
    }
}

TEST_CASE("00462b80: an HQ (class 4) halves the casualty chance", "[stage15][leaders]") {
    // Units built by makeUnit carry stat7 = stat8 = 0 and 50 men: S = organizationStrength(0, 0, 50) = 3,
    // so the chance is round(100 * (3 * 3 + 1500) / 6000 * 0.5) = 13, halved 6. Roll 8 sits between.
    Command c;
    c.units.push_back(unitRec(5, 120, 5120, 105, 0, /*unitTypeId=*/9003));
    Chain ch = build(c);
    FixedRng infantryRng(8), hqRng(8);
    CHECK(rollLeaderCasualty(ch.st, kBrigadeUnit, 0.5, false, chainUnitTypes(), infantryRng).rolled);
    CHECK_FALSE(rollLeaderCasualty(ch.st, 4, 0.5, false, chainUnitTypes(), hqRng).rolled);
}

TEST_CASE("00462b80 rolls nothing for a unit without a resolved leader", "[stage15][leaders]") {
    Command c;
    c.units.push_back(unitRec(5, 120, kNoneId, 105));
    Chain ch = build(c);
    REQUIRE(ch.st.units[4].leaderIdx == -1);
    ScriptedRng rng({0});
    const LeaderCasualtyOutcome out = rollLeaderCasualty(ch.st, 4, 0.5, false, chainUnitTypes(), rng);
    CHECK_FALSE(out.rolled);
    CHECK_FALSE(out.replaced);
    CHECK(rng.calls.empty());
}

TEST_CASE("a minted leader's u7 = 50 caps rest/dig-in at 70 [INV] [RE 00462f90 463038..463048, 466704-46671d]",
          "[stage15][leaders]") {
    Command c;
    c.leader(5121).health = 30;  // forced band; regiment 121 finds nothing in tiers 1-5 and mints
    Chain ch = build(c);
    FixedRng castRng(0);
    REQUIRE(rollLeaderCasualty(ch.st, kRegimentUnit, 0.5, false, chainUnitTypes(), castRng).replaced);
    REQUIRE(ch.st.units[kRegimentUnit].leaderIdx == 7);
    REQUIRE(ch.st.leaders[7].u7 == 50);

    // cap = clamp(round(u7 * strengthFactor * 1.4), 1, 99) with strengthFactor =
    // ((50 - 50) * 0.5 + 50) / 50 = 1.0: round(50 * 1.0 * 1.4) = 70 (orders.cpp applyRestDigInCap).
    constexpr int kExpectedCap = 70;
    BattleUnit& unit = ch.st.units[kRegimentUnit];
    unit.stat7 = 99;
    unit.stat8 = 99;
    ch.st.supplyPool[0] = 10000;
    const ScenarioMap map = makeUniformMap(3, 3);
    const OrderResult r = applyRest(ch.st, kRegimentUnit, chainUnitTypes(), map, makeUniformTileInfo(),
                                    makeUniformTerrFx(), makeUniformTransFx(), makeWeapons(), SupplyTier::kFull,
                                    kBeginnerNoLog, nullptr);
    REQUIRE(r.ok);
    CHECK(ch.st.units[kRegimentUnit].stat7 == kExpectedCap);
    CHECK(ch.st.units[kRegimentUnit].stat8 == kExpectedCap);
}

// ---------------------------------------------------------------------------
// 0044acf0, commandingHqUnit (#56; re/notes/orders.md "Stage 23").
// ---------------------------------------------------------------------------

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
