// Stage 39 PR 1 (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md), lane A1: the .BTL
// sections and the campaign advance (re/export/stage39-evidence/pins-flow.md §3, G2, headlines 6-7).
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "gamedata/campaign.h"
#include "rules/battle_state.h"
#include "rules/campaign_run.h"
#include "rules/campaign_writeback.h"

using namespace cwg2;

namespace {

const std::string kHeader =
    "Current Battle\tConfed Major\tCM text\tConfed Minor\tCm text\tDraw\tDraw text\t"
    "Union Minor\tUm text\tUnion Major\tUM text\r\n";

std::string marker(int n) { return "#Battle" + std::to_string(n) + "\t\t\t\t\t\t\t\t\t\t\r\n"; }

// One data row: `current` and its five next fields, value 99999 each.
std::string row(const std::string& current, const std::vector<std::string>& next) {
    std::string s = current;
    for (const std::string& n : next) s += "\t" + n + "\t99999";
    return s + "\r\n";
}

BattleTable parse(const std::string& text, const std::string& name = "t.btl") {
    return parseBattleTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), name);
}

CampaignRun runAt(const BattleTable& t, int side, const std::string& stem, int battleNum) {
    CampaignRun run = startCampaign(CampaignInfo{}, t, side);
    run.currentStem = stem;
    run.battleNum = battleNum;
    return run;
}

}  // namespace

TEST_CASE("BTL keeps its markers and each row's section, in file order", "[stage39]") {
    const BattleTable t = parse(kHeader + marker(1) + row("A1", {"B", "B", "B", "B", "B"}) + marker(2) +
                                row("B", {"EC", "EC", "EC", "EC", "EC"}) + row("C", {"EC", "EC", "EC", "EC", "EC"}) +
                                marker(3) + row("", {"1", "2", "3", "4", "5"}));
    REQUIRE(t.rows.size() == 4);
    REQUIRE(t.markers.size() == 3);
    CHECK(t.markers[0].label == "#Battle1");
    CHECK(t.markers[0].firstRow == 0);
    CHECK(t.markers[1].firstRow == 1);
    CHECK(t.markers[2].firstRow == 3);
    CHECK(t.rows[0].section == 1);
    CHECK(t.rows[2].section == 2);
    CHECK(t.rows[3].section == 3);
    CHECK(firstBattleStem(t) == "A1");
}

TEST_CASE("#179: only ALLWEST.BTL's #Battle9 2Vicks5 Union Major cell is corrected", "[stage39]") {
    const std::string body = kHeader + marker(8) +
                             row("2Vicks5", {"3Vicks3h", "3Vicks3h", "3Vicks4", "3Vicks4", "EC 3Vicks5"}) +
                             marker(9) +
                             row("2Vicks5", {"3Vicks3h", "3Vicks3h", "3Vicks4", "3Vicks4", "EC Stones4"});
    const BattleTable fixed = parse(body, "/x/CAMPAIGN/AllWest.btl");
    CHECK(fixed.rows[1].outcome[4].next == "EC 3Vicks5");
    CHECK(fixed.rows[0].outcome[4].next == "EC 3Vicks5");
    const BattleTable other = parse(body, "/x/CAMPAIGN/BIGWEST.BTL");
    CHECK(other.rows[1].outcome[4].next == "EC Stones4");
    // The same text in another section, and in another row of section 9, stays.
    const BattleTable near =
        parse(kHeader + marker(8) + row("2Vicks5", {"A", "A", "A", "A", "EC Stones4"}) + marker(9) +
                  row("3Vicks5", {"A", "A", "A", "A", "EC Stones4"}),
              "ALLWEST.BTL");
    CHECK(near.rows[0].outcome[4].next == "EC Stones4");
    CHECK(near.rows[1].outcome[4].next == "EC Stones4");
}

TEST_CASE("outcomeColumn: side 0 keeps the tier, side 1 mirrors it (pins-flow G2)", "[stage39]") {
    for (int tier = 1; tier <= 5; ++tier) {
        CHECK(outcomeColumn(tier, 0) == tier);
        CHECK(outcomeColumn(tier, 1) == 6 - tier);
    }
}

TEST_CASE("advance: won/lost by side, a draw is won for both (004aa150)", "[stage39]") {
    // Every column "L W": the lost pick is L, the won pick is the choice of both.
    const BattleTable t = parse(kHeader + marker(1) + row("S", {"L W", "L W", "L W", "L W", "L W"}));
    const struct { int side, column; bool won; } cases[] = {
        {0, 1, true}, {0, 2, true}, {0, 3, true}, {0, 4, false}, {0, 5, false},
        {1, 1, false}, {1, 2, false}, {1, 3, true}, {1, 4, true}, {1, 5, true},
    };
    for (const auto& c : cases) {
        INFO("side " << c.side << " column " << c.column);
        CampaignRun run = runAt(t, c.side, "S", 0);
        const CampaignAdvance a = advanceCampaign(run, c.column);
        CHECK(run.battleNum == 1);
        if (c.won) {
            CHECK(a.step == CampaignStep::kChoice);
            CHECK(a.choices == std::vector<std::string>{"L", "W"});
            CHECK(run.pendingChoices == a.choices);
            CHECK(run.currentStem == "S");
        } else {
            CHECK(a.step == CampaignStep::kNextBattle);
            CHECK(a.nextStem == "L");
            CHECK(run.currentStem == "L");
        }
    }
}

TEST_CASE("advance: EC token rules and exact sentinels (004aa150, 0042d020)", "[stage39]") {
    // Columns from side 0: 1..3 won, 4..5 lost.
    const BattleTable t =
        parse(kHeader + marker(1) + row("S", {"EC X", "X EC", "ECX Y", "EC X", "X  Y "}));
    auto step = [&](int column) {
        CampaignRun run = runAt(t, 0, "S", 0);
        return advanceCampaign(run, column);
    };
    // Won, "EC X": the second token.
    CHECK(step(1).step == CampaignStep::kNextBattle);
    CHECK(step(1).nextStem == "X");
    // Won, "X EC": the second token starts with EC and is exactly EC: the campaign ends.
    CHECK(step(2).step == CampaignStep::kCampaignEnd);
    // Won, "ECX Y": the first token starts with EC, so the second is picked.
    CHECK(step(3).nextStem == "Y");
    // Lost, "EC X": the first token, exactly EC: the end.
    CHECK(step(4).step == CampaignStep::kCampaignEnd);
    // Lost, "X  Y ": the first token; spaces collapse.
    CHECK(step(5).nextStem == "X");
    // Won with runs of spaces: two choices, no empty token.
    const BattleTable t2 = parse(kHeader + marker(1) + row("S", {"X  Y ", "LC", "WC", "ECa", "EC"}));
    CampaignRun run = runAt(t2, 0, "S", 0);
    CHECK(advanceCampaign(run, 1).choices == std::vector<std::string>{"X", "Y"});
    for (int column : {2, 3, 5}) {
        CampaignRun r = runAt(t2, 0, "S", 0);
        CHECK(advanceCampaign(r, column).step == CampaignStep::kCampaignEnd);
    }
    // "ECa" alone is a stem, not the sentinel (the compare is exact).
    CampaignRun r4 = runAt(t2, 0, "S", 0);
    CHECK(advanceCampaign(r4, 4).nextStem == "ECa");
}

TEST_CASE("advance: the row is a case-insensitive prefix match from the marker to EOF (004a6590)", "[stage39]") {
    const BattleTable t = parse(kHeader + marker(1) + row("Cross1", {"Early", "E", "E", "E", "E"}) +
                                marker(2) + row("CROSS1b", {"Wrong", "E", "E", "E", "E"}) +
                                row("Cross1", {"Right", "E", "E", "E", "E"}) + marker(3) +
                                row("Late", {"Found", "E", "E", "E", "E"}));
    // battleNum 1 -> 2 seeks #Battle2; "cross1" prefix-matches CROSS1b first.
    CampaignRun run = runAt(t, 0, "cross1", 1);
    CHECK(advanceCampaign(run, 1).nextStem == "Wrong");
    // A row under a later marker is found: the scan is not bounded by the next marker.
    CampaignRun late = runAt(t, 0, "Late", 1);
    CHECK(advanceCampaign(late, 1).nextStem == "Found");
    // A row only above the marker is not found.
    CampaignRun early = runAt(t, 0, "Early", 2);
    CHECK(advanceCampaign(early, 1).step == CampaignStep::kNotFound);
    CHECK(early.battleNum == 3);
}

TEST_CASE("advance: the marker seek uses max(1, n) and fails when absent", "[stage39]") {
    const BattleTable t = parse(kHeader + marker(1) + row("S", {"N", "N", "N", "N", "N"}));
    CampaignRun neg = runAt(t, 0, "S", -1);  // -1 + 1 = 0 -> #Battle1
    CHECK(advanceCampaign(neg, 3).nextStem == "N");
    CampaignRun past = runAt(t, 0, "S", 1);  // #Battle2 is absent
    CHECK(advanceCampaign(past, 3).step == CampaignStep::kNotFound);
    CHECK_THROWS(advanceCampaign(past, 0));
    CHECK_THROWS(advanceCampaign(past, 6));
}

TEST_CASE("commitBattleChoice makes the pick current and clears the choices", "[stage39]") {
    CampaignRun run;
    run.pendingChoices = {"A", "B"};
    commitBattleChoice(run, "B");
    CHECK(run.currentStem == "B");
    CHECK(run.pendingChoices.empty());
}

TEST_CASE("recordBattle accumulates totals and keys history by full name (00430da0, 004aa710)", "[stage39]") {
    CampaignRun run;
    recordBattle(run, "First", 2, {10, 20}, {1, 2}, {5, 6});
    recordBattle(run, "Second", 4, {1, 1}, {1, 1}, {1, 1});
    recordBattle(run, "First", 5, {0, 0}, {0, 0}, {0, 0});
    CHECK(run.killed == std::array<int, 2>{11, 21});
    CHECK(run.wounded == std::array<int, 2>{2, 3});
    CHECK(run.vp == std::array<int, 2>{6, 7});
    REQUIRE(run.history.size() == 2);
    CHECK(run.history[0] == CampaignBattleRecord{"First", 5});
    CHECK(run.history[1] == CampaignBattleRecord{"Second", 4});
}

TEST_CASE("startCampaign starts empty, at battle 0, on the first stem (DEVIATION #180)", "[stage39]") {
    const BattleTable t = parse(kHeader + marker(1) + row("Opening", {"N", "N", "N", "N", "N"}));
    const CampaignRun run = startCampaign(CampaignInfo{}, t, 1);
    CHECK(run.side == 1);
    CHECK(run.battleNum == 0);
    CHECK(run.currentStem == "Opening");
    CHECK(run.history.empty());
    CHECK(run.killed == std::array<int, 2>{});
    CHECK(run.wounded == std::array<int, 2>{});
    CHECK(run.vp == std::array<int, 2>{});
}

TEST_CASE("campaignGrade: the history mean against 1.5/2.5/3.5/4.5 (004019b0)", "[stage39]") {
    auto grade = [](std::vector<int> columns) {
        CampaignRun run;
        for (size_t i = 0; i < columns.size(); ++i) run.history.push_back({std::to_string(i), columns[i]});
        return campaignGrade(run);
    };
    CHECK(grade({1, 2}) == 1);     // 1.5: <=
    CHECK(grade({1, 3}) == 2);     // 2.0
    CHECK(grade({2, 3}) == 2);     // 2.5: <=
    CHECK(grade({3, 3, 4}) == 3);  // 3.33
    CHECK(grade({3, 4}) == 4);     // 3.5: not <
    CHECK(grade({4, 5}) == 5);     // 4.5: not <
    CHECK(grade({5}) == 5);
    CHECK(grade({}) == 1);  // 0/0 compares unordered: the first arm
}

TEST_CASE("closeEndedBattle writes the parked battle's units into the army first, and the fold keeps them",
          "[stage41][writeback]") {
    // 004adf70's unit pass runs before its vacate, the hospital pass and the fold (pins-gaps §1.1,
    // §1.4); the fold copies no f14, f23 or f24 (pins-gaps §1.1), so the write-back's values survive.
    CampaignRun run;
    run.army.orgs.resize(3);
    for (size_t i = 0; i < 3; ++i) {
        run.army.orgs[i].id = 50 + int(i);
        run.army.orgs[i].leaderId = kNoneId;
        run.army.orgs[i].brigadeOrgId = 50;
        run.army.orgs[i].orgLevel = i == 0 ? 2 : 3;
        run.army.orgs[i].men = 400;
        run.army.orgs[i].f14 = 400;
        run.army.orgs[i].f23 = 12;  // stale
    }
    EndedBattle ended;
    ended.inputs.scenarioLevel = 3;
    ended.state.orgs.resize(3);
    for (size_t i = 0; i < 3; ++i) ended.state.orgs[i].id = 50 + int(i);
    BattleUnit u;
    u.orgIdx = 1;
    u.men = 300;
    u.menAtStart = 400;
    u.combatCounter = 5;
    ended.state.units.push_back(u);
    run.endedBattle = std::move(ended);

    closeEndedBattle(run);
    const std::vector<OrgRecord>& o = run.army.orgs;
    CHECK(o[1].f14 == 300);
    CHECK(o[1].f23 == 5);
    CHECK(o[1].f24 == 1);
    CHECK(o[2].f23 == 0);  // DEVIATION (#190)
    CHECK(o[2].f24 == 0);
    // The brigade: sums 800/700, mean round(5/2) = 3, OR 1.
    CHECK(o[0].men == 800);
    CHECK(o[0].f14 == 700);
    CHECK(o[0].f23 == 3);
    CHECK(o[0].f24 == 1);
    REQUIRE(run.endedBattle.has_value());
    CHECK(run.endedBattle->growthMen ==
          std::vector<OrgGrowthMen>{OrgGrowthMen{400, 300}, OrgGrowthMen{400, 300}, OrgGrowthMen{}});
}
