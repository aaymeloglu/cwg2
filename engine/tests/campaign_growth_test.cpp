// Stage 41 (docs/superpowers/plans/2026-12-04-stage41-experience-growth.md), lane D: growth 004aab80
// (re/export/stage40-evidence/pins-interlude.md §3, "PI"; re/export/stage41-evidence/pins-gaps.md).
// Hand-built armies over a hand-built parked state, rows hand-computed from PI §3 with a scripted Rng.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

#include "combat_test_util.h"
#include "rules/battle_state.h"
#include "rules/campaign_growth.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

using Calls = std::vector<std::pair<int, int>>;
constexpr int kNone = kNoneId;

// An army and its parked battle, index for index. Each org has f6 = f9 = f10 = 50 and f13 = f14 =
// 1000 (no loss), and by default a leader commanding it (u6 = u7 = u8 = 50), added in org order.
struct World {
    CampaignArmy army;
    BattleState st;
    std::vector<OrgGrowthMen> men;
    InterludeInputs in;
    InterludeReport report;

    explicit World(int scale, int totalTurns = 48) {
        in.scenarioLevel = scale;
        in.lyear = 1;
        in.totalTurns = totalTurns;
    }

    int org(int id, int level, std::array<int, 3> anc, int f23 = 0, bool commanded = true) {
        OrgRecord o;
        o.id = id;
        o.orgLevel = level;
        o.corpsOrgId = anc[0];
        o.divisionOrgId = anc[1];
        o.brigadeOrgId = anc[2];
        o.f6 = o.f9 = o.f10 = 50;
        o.men = o.f14 = 1000;
        o.f23 = f23;
        army.orgs.push_back(o);
        OrgState g;
        g.id = id;
        g.level = level;
        g.ancestorIds = anc;
        st.orgs.push_back(g);
        const int j = int(army.orgs.size()) - 1;
        if (commanded) st.orgs[size_t(j)].commanderIdx = leader(id);
        return j;
    }
    int leader(int homeOrgId) {
        LeaderRecord l;
        l.id = 5000 + int(army.leaders.size());
        l.u6 = l.u7 = l.u8 = 50;
        army.leaders.push_back(l);
        LeaderState s;
        s.id = l.id;
        s.homeOrgId = homeOrgId;
        st.leaders.push_back(s);
        return int(army.leaders.size()) - 1;
    }
    void unit(int orgIdx, bool removed = false, bool pending = false, int attachedOrgIdx = -1) {
        BattleUnit u;
        u.orgIdx = orgIdx;
        u.attachedOrgIdx = attachedOrgIdx;
        if (removed) u.outcomeCode = kOutcomeRemoved;
        (pending ? st.pendingReinforcements : st.units).push_back(u);
        st.orgs[size_t(orgIdx)].hasUnit = true;
    }
    void grow(Rng& rng) { growArmy(army, st, men, in, rng, report); }
    OrgRecord& o(int j) { return army.orgs[size_t(j)]; }
    LeaderRecord& L(int i) { return army.leaders[size_t(i)]; }
    int commander(int j) const { return st.orgs[size_t(j)].commanderIdx; }
};

}  // namespace

TEST_CASE("growEndedBattle: a run with no parked battle is left alone", "[stage41][growth]") {
    CampaignRun run;
    growEndedBattle(run);
    CHECK_FALSE(run.endedBattle.has_value());
    CHECK(run.report.leaderDeltas.empty());
}

TEST_CASE("growth (PI §3.1): f23 propagates into the ancestors, by scale", "[stage41][growth]") {
    for (const int scale : {2, 3}) {
        CAPTURE(scale);
        World w(scale);
        const int corps = w.org(100, 0, {100, kNone, kNone}, 2);
        const int div = w.org(110, 1, {100, 110, kNone}, 1);
        const int b1 = w.org(120, 2, {100, 110, 120}, 6);
        const int b2 = w.org(121, 2, {100, 110, 121}, 4);
        const int reg = w.org(122, 3, {100, 110, 121}, 5);
        ScriptedRng rng({});
        w.grow(rng);
        if (scale == 2) {  // each brigade into its division, then its corps; a regiment does not
            CHECK(w.o(div).f23 == 1 + 6 + 4);
            CHECK(w.o(corps).f23 == 2 + 6 + 4);
        } else {  // each regiment into its division (+0x9c), not its brigade or corps
            CHECK(w.o(div).f23 == 1 + 5);
            CHECK(w.o(corps).f23 == 2);
        }
        CHECK(w.o(b1).f23 == 6);
        CHECK(w.o(b2).f23 == 4);
        CHECK(w.o(reg).f23 == 5);
    }
}

TEST_CASE("growth: an ancestor id two orgs share resolves to the last of them (00408b70, no break)",
          "[stage41][growth]") {
    World w(2);
    const int first = w.org(110, 1, {kNone, 110, kNone}, 0, false);
    const int last = w.org(110, 1, {kNone, 110, kNone}, 0, false);
    w.org(120, 2, {kNone, 110, 120}, 6, false);
    ScriptedRng rng({});
    w.grow(rng);
    CHECK(w.o(first).f23 == 0);
    CHECK(w.o(last).f23 == 6);
}

TEST_CASE("growth (004ab0f0): a commander rolls n each for u7, u8, u6 in that order; leaders draw before orgs",
          "[stage41][growth]") {
    World w(2);
    const int b = w.org(120, 2, {kNone, kNone, 120}, 6);  // a brigade: raw f23 = 6, n = 3
    w.unit(b);
    const int c = w.commander(b);
    w.L(c).u7 = 50;
    w.L(c).u8 = 60;
    w.L(c).u6 = 70;
    w.report.leaderDeltas.assign(1, LeaderDelta{4, 3, 0, 0, true});  // the hospital pass's row: added to
    ScriptedRng rng({0, 40, 50,    // u7 50: r 0 gives -1, 40 and 50 nothing: -1 -> round(-0.5) = -1
                     1, 1, 99,     // u8 60: -2 -2 +1 = -3 -> round(-1.5) = -2
                     10, 75, 71,   // u6 70: +1 +1 = 2 -> 1
                     99, 99, 99}); // the brigade org: f6 50, +3 -> round(1.5) = 2
    w.grow(rng);
    CHECK(rng.calls == Calls(12, {0, 99}));
    CHECK(w.L(c).u7 == 49);
    CHECK(w.L(c).u8 == 58);
    CHECK(w.L(c).u6 == 71);
    CHECK(w.report.leaderDeltas[0] == LeaderDelta{4, 3 + 1, -1, -2, true});
    CHECK(w.o(b).f10 == 52);
    // Loss 0, so Δ9 is 0 and both bonuses pass: round(1.5) = 2 > 0 and round(0.6) = 1 > 0.
    CHECK(w.o(b).f9 == 52);
    CHECK(w.report.orgDeltas[size_t(b)] == OrgDelta{2, 2, false});
}

TEST_CASE("growth: n is f23 / 2 capped at 20; the step clamps to [-3, 5], or [-2, 3] under 30 turns; stats to 1..99",
          "[stage41][growth]") {
    struct Row {
        int turns, draw;
        int u7, u8, u6;     // after, from 98, 10, 2
        int f10;            // the org's, from 50, with a loss of 50 (two penalties)
    };
    // All 99s: sum +20 -> step 10 -> 5 (3); the org's 10 - 2 = 8 -> 5 (3).
    // All 0s: sum -20 -> step -10 -> -3 (-2); the org's -12 -> -3 (-2). u6 2 - 3 = -1 -> 1.
    const std::vector<Row> rows = {
        {30, 99, 99, 15, 7, 55}, {29, 99, 99, 13, 5, 53}, {30, 0, 95, 7, 1, 47}, {29, 0, 96, 8, 1, 48}};
    for (const Row& r : rows) {
        CAPTURE(r.turns, r.draw);
        World w(2, r.turns);
        const int b = w.org(120, 2, {kNone, kNone, 120}, 50);  // n = min(25, 20)
        w.o(b).f14 = 500;                                       // loss 50
        w.unit(b);
        const int c = w.commander(b);
        w.L(c).u7 = 98;
        w.L(c).u8 = 10;
        w.L(c).u6 = 2;
        ScriptedRng rng({r.draw});
        w.grow(rng);
        CHECK(rng.calls.size() == 3 * 20 + 20);
        CHECK(w.L(c).u7 == r.u7);
        CHECK(w.L(c).u8 == r.u8);
        CHECK(w.L(c).u6 == r.u6);
        CHECK(w.report.leaderDeltas[size_t(c)].u6 == r.u6 - 2);  // the applied step, not the rolled one
        CHECK(w.o(b).f10 == r.f10);
    }
}

TEST_CASE("growth: only an org's commander (+0x64) rolls; a leader whose +0x88 names it without commanding it "
          "does not",
          "[stage41][growth]") {
    World w(2);
    const int b = w.org(120, 2, {kNone, kNone, 120}, 6);  // the commander: n 3
    const int pool = w.leader(120);                         // a pool leader: +0x88 is the brigade too
    w.unit(b);
    ScriptedRng rng({99});
    w.grow(rng);
    CHECK(rng.calls.size() == 3 * 3 + 3);  // the commander's nine, then the org's three
    CHECK(w.L(w.commander(b)).u7 == 52);
    CHECK(w.L(pool).u7 == 50);
    CHECK(w.L(pool).u6 == 50);
    CHECK(w.report.leaderDeltas[size_t(pool)] == LeaderDelta{});
}

TEST_CASE("growth (004aae70): the loss penalties are strict, > 20 and > 40", "[stage41][growth]") {
    const std::vector<std::array<int, 2>> rows = {{800, 50}, {790, 49}, {600, 49}, {590, 48}};  // f14, f10
    for (const auto& [f14, f10] : rows) {
        CAPTURE(f14);
        World w(2);
        const int b = w.org(120, 2, {kNone, kNone, 120}, 0, false);  // n 0
        w.o(b).f14 = f14;                                              // loss 20, 21, 40, 41
        w.unit(b);
        ScriptedRng rng({});
        w.grow(rng);
        CHECK(w.o(b).f10 == f10);
    }
}

TEST_CASE("growth (#194 ii): a corps commander at brigade scale takes the average over brigades with a unit",
          "[stage41][growth]") {
    // Leader rows follow org rows here, and the corps' own row has no unit, so the original's
    // org[leader index].+0xd0 read (4aad2d) sees 99999 and takes the raw total, 18 -> n 9. The
    // ruling takes round(18 / 2) = 9 -> n 4.
    World w(2);
    const int corps = w.org(100, 0, {100, kNone, kNone});
    const int b1 = w.org(120, 2, {100, kNone, 120}, 8, false);
    const int b2 = w.org(121, 2, {100, kNone, 121}, 4, false);
    w.org(122, 2, {100, kNone, 122}, 6, false);  // no unit: not counted
    w.unit(b1);
    w.unit(b2);
    const int c = w.commander(corps);
    REQUIRE_FALSE(w.st.orgs[size_t(c)].hasUnit);  // org[leader index]: the slip's branch would differ
    w.L(c).u7 = w.L(c).u8 = w.L(c).u6 = 10;
    ScriptedRng rng({99});  // n 4: +4 -> 2 each (n 9 would give round(4.5) = 5)
    w.grow(rng);
    CHECK(w.o(corps).f23 == 18);
    CHECK(w.L(c).u7 == 12);
    CHECK(w.L(c).u8 == 12);
    CHECK(w.L(c).u6 == 12);
}

TEST_CASE("growth (#194 ii): a division commander at regiment scale takes the average over regiments with a unit",
          "[stage41][growth]") {
    World w(3);
    const int div = w.org(110, 1, {100, 110, kNone});
    const int r1 = w.org(121, 3, {100, 110, 120}, 7, false);
    const int r2 = w.org(122, 3, {100, 110, 120}, 9, false);
    w.org(123, 3, {100, 110, 120}, 6, false);  // no unit
    w.unit(r1);
    w.unit(r2);
    const int c = w.commander(div);
    w.L(c).u7 = w.L(c).u8 = w.L(c).u6 = 10;
    ScriptedRng rng({99});
    w.grow(rng);
    // round(22 / 2) = 11 -> n 5 -> +5 -> round(2.5) = 3. The raw 22 would give n 11 -> 6 -> clamped 5.
    CHECK(w.o(div).f23 == 22);
    CHECK(w.L(c).u7 == 13);
}

TEST_CASE("growth: a division commander at brigade scale averages only when attached (+0x9c); a count of 0 "
          "gives n 0",
          "[stage41][growth]") {
    for (const bool attached : {false, true}) {
        CAPTURE(attached);
        World w(2);
        const int div = w.org(110, 1, {100, 110, kNone});
        const int b1 = w.org(120, 2, {100, 110, 120}, 12, false);
        const int b2 = w.org(121, 2, {100, 110, 121}, 8, false);
        w.unit(b1, false, false, attached ? div : -1);
        w.unit(b2);
        const int c = w.commander(div);
        w.L(c).u7 = 10;
        ScriptedRng rng({99});
        w.grow(rng);
        // attached: round(20 / 2) = 10 -> n 5 -> round(2.5) = 3; not: the raw 20 -> n 10 -> 5.
        CHECK(w.L(c).u7 == (attached ? 13 : 15));
    }
    for (const bool attached : {false, true}) {
        CAPTURE(attached);
        World w(2);
        const int div = w.org(110, 1, {100, 110, kNone});
        const int b1 = w.org(120, 2, {100, 110, 120}, 12, false);
        w.unit(b1, /*removed=*/true, false, attached ? div : -1);
        w.unit(div, false, false, attached ? div : -1);  // an HQ unit keeps the attachment live
        const int c = w.commander(div);
        w.L(c).u7 = 10;
        ScriptedRng rng({99});
        w.grow(rng);
        // b1's only unit is gone, so no brigade has a unit: attached reads count 0 -> n 0; not
        // attached reads the raw 12 -> n 6 -> step 3.
        CHECK(w.L(c).u7 == (attached ? 10 : 13));
    }
}

TEST_CASE("growth (#190): only an org a unit names, or an ancestor of one, regrows", "[stage41][growth]") {
    for (const int scale : {2, 3}) {
        CAPTURE(scale);
        World w(scale);
        const int corps = w.org(100, 0, {100, kNone, kNone});
        const int div = w.org(110, 1, {100, 110, kNone});
        const int b1 = w.org(120, 2, {100, 110, 120});
        const int idle = w.org(121, 2, {100, 110, 121});
        const int brig = w.org(122, 2, {100, 110, 122});
        const int reg = w.org(123, 3, {100, 110, 122});
        const int late = w.org(124, 2, {100, 110, 124});
        w.unit(b1, /*removed=*/true);         // its only unit is gone: it fought
        w.unit(reg);                          // the brigade above it fought only at regiment scale
        w.unit(late, false, /*pending=*/true);  // an unarrived reinforcement names it
        for (OrgRecord& o : w.army.orgs) o.f14 = 500;  // a loss of 50: f10 -2 for any org that regrows
        ScriptedRng rng({});
        w.grow(rng);
        CHECK(w.o(corps).f10 == 48);
        CHECK(w.o(div).f10 == 48);
        CHECK(w.o(b1).f10 == 48);
        CHECK(w.o(reg).f10 == 48);
        CHECK(w.o(late).f10 == 48);
        CHECK(w.o(idle).f10 == 50);  // DEVIATION (#190): the original takes the stale loss here
        CHECK(w.o(idle).f9 == 50);
        CHECK(w.report.orgDeltas[size_t(idle)] == OrgDelta{});
        CHECK(w.o(brig).f10 == (scale == 3 ? 48 : 50));
    }
}

TEST_CASE("growth (004aae70): an org's f10 and f9 from its draws, loss and the two n bonuses", "[stage41][growth]") {
    World w(2);
    const int b = w.org(120, 2, {kNone, kNone, 120}, 20, false);  // n = 10
    w.o(b).f14 = 990;                                              // loss 100 - 99 = 1
    w.unit(b);
    w.report.orgDeltas.assign(1, OrgDelta{1, -1, true});  // added to
    // f6 50: six 99s +6, two 0s -2, 10 and 20 nothing: 4 -> step 2.
    ScriptedRng rng({99, 99, 99, 99, 99, 99, 0, 0, 10, 20});
    w.grow(rng);
    CHECK(rng.calls.size() == 10);
    CHECK(w.o(b).f10 == 52);
    // T (side 0, lyear 1) = 53: round((53 * 10 + 50 * 990) / 1000) = round(50.03) = 50, so Δ9 0;
    // round(10 * 0.5) = 5 > 1 and round(10 * 0.2) = 2 > 1: +2.
    CHECK(w.o(b).f9 == 52);
    CHECK(w.report.orgDeltas[0] == OrgDelta{3, 1, true});
}

TEST_CASE("growth (004aae70): T is 0x4fb870[side * 5 + lyear]", "[stage41][growth]") {
    const int target[2][5] = {{60, 53, 46, 39, 32}, {55, 53, 51, 49, 47}};
    for (int side = 0; side < 2; ++side)
        for (int lyear = 0; lyear < 5; ++lyear) {
            CAPTURE(side, lyear);
            World w(2);
            w.in.lyear = lyear;
            const int b = w.org(120, 2, {kNone, kNone, 120}, 0, false);
            w.o(b).side = side;
            w.o(b).f14 = 0;  // every man lost: Δ9 = round(T * 1000 / 1000) - f9, so f9 becomes T
            w.unit(b);
            ScriptedRng rng({});
            w.grow(rng);
            CHECK(w.o(b).f9 == target[side][lyear]);
        }
}

TEST_CASE("growth (#206): an org's loss reads the write-back's men pair when it has a start, else f13/f14",
          "[stage41][growth]") {
    World w(2);
    const int div = w.org(110, 1, {kNone, 110, kNone}, 0, false);  // a brigade-scale division: pair 0
    const int b = w.org(120, 2, {kNone, 110, 120}, 0, false);
    const int phantom = w.org(121, 2, {kNone, 110, 121}, 0, false);
    w.unit(b);
    w.unit(phantom);
    w.o(div).men = 5000;
    w.o(div).f14 = 3500;  // the faithful loss 30
    w.o(b).men = w.o(b).f14 = 2000;  // regeneration's redraw: no loss in the file values
    w.o(phantom).men = 2000;
    w.o(phantom).f14 = 1000;
    w.men = {{0, 0}, {1000, 700}};  // the unit started with 1000 and ended with 700; phantom's row is missing
    ScriptedRng rng({});
    w.grow(rng);
    // b, from the pair: loss 30 -> f10 -1; Δ9 = round((53 * 300 + 50 * 700) / 1000) - 50 = round(50.9) - 50 = 1.
    CHECK(w.o(b).f10 == 49);
    CHECK(w.o(b).f9 == 51);
    // The division, pair 0: f13/f14, loss 30 -> f10 -1; Δ9 = round((53 * 1500 + 50 * 3500) / 5000) - 50 = 1.
    CHECK(w.o(div).f10 == 49);
    CHECK(w.o(div).f9 == 51);
    // phantom, no row: f13/f14, loss 50 -> f10 -2; Δ9 = round((53 * 1000 + 50 * 1000) / 2000) - 50 = 2.
    CHECK(w.o(phantom).f10 == 48);
    CHECK(w.o(phantom).f9 == 52);
}

TEST_CASE("growth (PI §0.9): f13 == 0 gives a loss of 100 and f9 1", "[stage41][growth]") {
    for (const int f14 : {0, 300}) {
        CAPTURE(f14);
        World w(2);
        const int b = w.org(120, 2, {kNone, kNone, 120}, 0, false);
        w.o(b).men = 0;
        w.o(b).f14 = f14;
        w.unit(b);
        ScriptedRng rng({});
        w.grow(rng);
        CHECK(w.o(b).f10 == 48);  // the non-finite ratio rounds to 0: loss 100, two penalties
        CHECK(w.o(b).f9 == 1);    // the non-finite Δ9 quotient rounds to 0: f9 - f9, clamped to 1
        CHECK(w.report.orgDeltas[size_t(b)] == OrgDelta{-2, -49, false});
    }
}

TEST_CASE("growth: n 0 still clamps; a hand-built run with an empty parked state touches nothing",
          "[stage41][growth]") {
    World w(2);
    const int b = w.org(120, 2, {kNone, kNone, 120});
    const int c = w.commander(b);
    w.L(c).u7 = 120;  // out of range: 004ab0f0 runs whole at n 0, and clamps it
    w.L(c).u6 = 0;
    ScriptedRng rng({});
    w.grow(rng);
    CHECK(rng.calls.empty());
    CHECK(w.L(c).u7 == 99);
    CHECK(w.L(c).u6 == 1);
    CHECK(w.report.leaderDeltas[size_t(c)] == LeaderDelta{0, 1, -21, 0, false});

    World empty(2);
    empty.org(120, 2, {kNone, kNone, 120});
    empty.st = BattleState{};  // as campaign_flow_test's parked runs: no state to read
    const CampaignArmy before = empty.army;
    empty.grow(rng);
    CHECK(empty.army == before);
    CHECK(empty.report.leaderDeltas.size() == 1);
    CHECK(empty.report.orgDeltas.size() == 1);
}
